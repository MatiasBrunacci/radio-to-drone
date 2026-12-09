/* SPDX-License-Identifier: MPL-2.0 */
/* Included after radio_net.c's HTTP transport. One TLS connection at a time.
 * Keep 32 locations per cached context. A cold worldwide start reads a
 * prefix of the index. A manual world scan samples the entire catalogue. */
#include "../aporee.h"
#include "../aporee_json.h"
#include "../regions.c"
#include "../near.h"
volatile int ap_state, ap_indexing;
enum { AP_QUICK_LOCATIONS = 96, AP_QUICK_BYTES = 128 * 1024 };
volatile uint32_t ap_bytes;
char ap_why[32];
ap_track_t ap_track __attribute__((section(".pool")));
static ap_loc_t *ap_locs, *ap_world_locs; /* two 32-location caches, allocated together */
static unsigned ap_world_n;
static uint16_t ap_cache_region;
static uint8_t ap_cache_near,ap_refresh;
static int32_t ap_cache_lat,ap_cache_lon;
static unsigned ap_n, ap_seen;
static uint32_t ap_rng, ap_last;
static unsigned ap_rand(unsigned n)
{
    ap_rng ^= ap_rng << 13; ap_rng ^= ap_rng >> 17; ap_rng ^= ap_rng << 5;
    return n ? ap_rng % n : 0;
}
/* Parse signed coordinates without strtod, doubles or libm. */
static int ap_coord(const char *s, int32_t *out, int max)
{
    int neg = *s == '-', digits = 0;
    int32_t v = 0, f = 0, scale = 1000;
    if (neg) s++;
    while (*s >= '0' && *s <= '9') {
        v = v*10 + *s++-'0'; if (++digits > 3) return 0;
    }
    if (!digits) return 0;
    if (*s == '.') {
        s++; while (*s >= '0' && *s <= '9') {
            if (scale) f += (*s-'0')*scale, scale /= 10;
            s++;
        }
    }
    if (*s || v > max || (v == max && f)) return 0;
    *out = (v*10000+f)*(neg ? -1 : 1); return 1;
}
typedef struct {
    ap_json_t json;
    ap_loc_t loc;
    unsigned lat_ok, lon_ok, playlist, tracks;
    ap_track_t cur;
} ap_reader_t;
static uint32_t ap_id(const char *s)
{
    uint32_t v = 0;
    for (; *s; s++) { if (*s < '0' || *s > '9' || v > 100000000u) return 0; v = v*10+*s-'0'; }
    return v;
}
static void ap_field(void *ctx, const char *k, const char *v, int cut)
{
    ap_reader_t *r = ctx;
    if (!r->playlist) {
        if (!strcmp(k, "locid")) r->loc.id = ap_id(v);
        if (!strcmp(k, "lat")) r->lat_ok = ap_coord(v, &r->loc.lat, 90);
        if (!strcmp(k, "lng")) r->lon_ok = ap_coord(v, &r->loc.lon, 180);
    } else {
        if (!strcmp(k, "mp3") && !cut && !strncmp(v, "https://aporee.org/maps/files/", 29))
            js_put(r->cur.url, sizeof r->cur.url, v, strlen(v));
        if (!strcmp(k, "ctitle")) js_put(r->cur.title, sizeof r->cur.title, v, strlen(v));
        if (!strcmp(k, "ltitle")) js_put(r->cur.place, sizeof r->cur.place, v, strlen(v));
        if (!strcmp(k, "artist")) js_put(r->cur.artist, sizeof r->cur.artist, v, strlen(v));
        if (!strcmp(k, "licence")) js_put(r->cur.licence, sizeof r->cur.licence, v, strlen(v));
        if (!strcmp(k, "sndid")) js_put(r->cur.id, sizeof r->cur.id, v, strlen(v));
    }
}
static void ap_object(void *ctx)
{
    ap_reader_t *r = ctx;
    if (!r->playlist) {
        if (r->loc.id && r->lat_ok && r->lon_ok && (ap_cache_near?
            ap_near_contains(r->loc.lat,r->loc.lon,ap_cache_lat,ap_cache_lon):ap_region_matches(r->loc.id,ap_cache_region))) {
            unsigned pick = ap_rand(++ap_seen);
            if (ap_n < 32) ap_locs[ap_n++] = r->loc;
            else if (pick < 32) ap_locs[pick] = r->loc;
        }
        memset(&r->loc, 0, sizeof r->loc); r->lat_ok = r->lon_ok = 0;
    } else {
        if (r->cur.url[0] && !ap_rand(++r->tracks)) ap_track = r->cur;
        memset(&r->cur, 0, sizeof r->cur);
    }
}
static int ap_get(ap_reader_t *r, char *u, unsigned cap, int quick)
{
    conn_t c = {-1, 0, 0, ap_why};
    uint8_t b[256];
    int got = 0, rc, tries, prefix = 0;
    memset(&r->json, 0, sizeof r->json);
    r->json.field = ap_field; r->json.object = ap_object; r->json.ctx = r;
    for (tries = 0; tries < 3; ++tries) { rc = http_open(&c, u, cap, 1); if (rc != 1) break; }
    if (rc) { conn_close(&c); return -1; }
    {
        uint32_t start = shim_ms(), bytes = 0;
        while ((got = conn_read(&c, b, sizeof b)) > 0) {
            ap_bytes += (uint32_t)got; bytes += (uint32_t)got;
            apj_feed(&r->json, b, (unsigned)got);
            if (r->json.failed) break;
            while (bytes > (shim_ms()-start)*48u) os_time_dly(1);
            if (quick && (ap_seen >= AP_QUICK_LOCATIONS || bytes >= AP_QUICK_BYTES)) {
                prefix = ap_n == 32;
                break;
            }
        }
    }
    conn_close(&c);
    if (got < 0 || (!prefix && !apj_ok(&r->json))) { why_to(ap_why, "Aporee response incomplete"); return -1; }
    return 0;
}
static void ap_task(void *arg)
{
    ap_reader_t *r = malloc(sizeof *r);
    ap_loc_t loc;
    char u[128];
    int err = 1, full = ap_refresh;
    (void)arg;
    ap_refresh = 0;
    if (!r) { why_to(ap_why, "no memory for Aporee"); ap_state = AP_ERROR; return; }
    memset(r, 0, sizeof *r);
    if (!ap_n && !full)
        ap_n=ap_cache_load(ap_cache_region,ap_cache_near,ap_cache_lat,ap_cache_lon,ap_locs);
    if (!ap_n || full) {
        int quick = !full && !ap_cache_region && !ap_cache_near;
        ap_seen = ap_n = 0;
        ap_indexing = quick ? AP_INDEX_QUICK : AP_INDEX_FULL;
        strcpy(u, "https://aporee.org/api/maps/getAllLocations");
        if (ap_get(r, u, sizeof u, quick)) { ap_n = 0; goto done; }
        ap_indexing = AP_INDEX_NONE;
        if (ap_n)
            ap_cache_save(ap_cache_region,ap_cache_near,ap_cache_lat,ap_cache_lon,ap_locs,ap_n);
    }
    if (!ap_n) { why_to(ap_why, ap_cache_near?"no locations within 50 km":"no locations in region"); goto done; }
    {
        unsigned k = ap_rand(ap_n);
        if(ap_n>1 && ap_locs[k].id==ap_last) k=(k+1u)%ap_n;
        loc = ap_locs[k]; ap_locs[k] = ap_locs[--ap_n];
    }
    memset(r, 0, sizeof *r); r->playlist = 1;
    snprintf(u, sizeof u, "https://aporee.org/api/maps/getPlaylist?locids%%5B%%5D=%u", (unsigned)loc.id);
    if (ap_get(r, u, sizeof u, 0)) goto done;
    if (!r->tracks) { why_to(ap_why, "no playable MP3 here"); goto done; }
    ap_track.lat = loc.lat; ap_track.lon = loc.lon; ap_last = loc.id; err = 0;
done:
    ap_indexing = AP_INDEX_NONE;
    free(r);
    __asm__ volatile("" ::: "memory");
    ap_state = err ? AP_ERROR : AP_DONE;
}
static int ap_begin(uint16_t region,int near,int32_t lat,int32_t lon,int full)
{
    if (ap_state == AP_BUSY || radio_net_running() || tls_taken) return -1;
    if(!ap_locs) {
        ap_locs=malloc(64u*sizeof *ap_locs);
        if(!ap_locs) {why_to(ap_why,"no location memory");return -1;}
        ap_world_locs=ap_locs+32;
    }
    if(region>=ap_region_total()) return -1;
    if(near && (lat < -900000 || lat > 900000 || lon < -1800000 || lon > 1800000)) return -1;
    if(region && !ap_regions_ready()) {why_to(ap_why,"no region memory");return -1;}
    if(region!=ap_cache_region || near!=ap_cache_near || (near && (lat!=ap_cache_lat || lon!=ap_cache_lon))) {
        if(!ap_cache_region && !ap_cache_near) {memcpy(ap_world_locs,ap_locs,32u*sizeof *ap_locs);ap_world_n=ap_n;}
        ap_n=0;
        if(!region && !near) {memcpy(ap_locs,ap_world_locs,32u*sizeof *ap_locs);ap_n=ap_world_n;ap_world_n=0;}
        ap_cache_region=region;ap_cache_near=(uint8_t)near;ap_cache_lat=lat;ap_cache_lon=lon;
    }
    if (!ap_rng) { radio_entropy((uint8_t *)&ap_rng, sizeof ap_rng); if (!ap_rng) ap_rng = 0xA90832u; }
    ap_refresh = (uint8_t)full;
    ap_why[0] = 0; ap_bytes = 0; ap_state = AP_BUSY;
    if (task_create(ap_task, 0, "aporee")) { why_to(ap_why, "no Aporee task"); ap_state = AP_ERROR; return -1; }
    return 0;
}
int ap_start(uint16_t region) {return ap_begin(region,0,0,0,0);}
int ap_start_near(int32_t lat,int32_t lon) {return ap_begin(0,1,lat,lon,0);}
int ap_start_full(void) {return ap_begin(0,0,0,0,1);}
