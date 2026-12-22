/* SPDX-License-Identifier: MPL-2.0 */
static uint32_t mosaic_quality_hash(const char *url,uint32_t key)
{
    while(*url) key=(key^(uint8_t)*url++)*16777619u;
    return key;
}

static uint32_t mosaic_quality_key(const char *url)
{
    uint32_t key=mosaic_quality_hash(url,2166136261u);
    return key?key:1u;
}

static int mosaic_quality_allowed_key(uint32_t key)
{
    if(!radio_memory) return 1;
    const RadioQuality *q=&radio_memory->quality;
    if(!q->rejected_urls[0]) return 1;
    for(unsigned i=0;i<sizeof q->rejected_urls/sizeof *q->rejected_urls;i++)
        if(q->rejected_urls[i]==key) return 0;
    return 1;
}

static int mosaic_quality_allowed(const char *url)
{
    if(!radio_memory || !radio_memory->quality.rejected_urls[0]) return 1;
    return mosaic_quality_allowed_key(mosaic_quality_key(url));
}

static const char *mosaic_quality_live_url(unsigned station)
{
    const char *url=live_stations[station].url;
    return live_stations[station].kbps<=RADIO_MAX_KBPS && mosaic_quality_allowed(url)?url:0;
}

static void mosaic_quality_prepare(const char *url)
{
    if(!radio_memory) return;
    RadioQuality *q=&radio_memory->quality;
    q->key=mosaic_quality_key(url);
    q->observed=q->sum=q->frames=q->admitted=q->rejected=q->above=q->unavailable=q->catalog_item=0;
}

static int mosaic_quality_frame(unsigned kbps)
{
    if(!radio_memory || radio_url!=play_url || !kbps) return 1;
    RadioQuality *q=&radio_memory->quality;
    if(!q->key) mosaic_quality_prepare(play_url);
    if(q->rejected) return 0;
    q->sum+=(uint16_t)kbps;
    if(++q->frames<(q->admitted?16u:5u)) return 1;
    unsigned measured=(q->sum+q->frames-1u)/q->frames;
    q->sum=q->frames=0;
    q->observed=(uint16_t)measured;
    /* Allow brief VBR peaks after admission and finish active captures. */
    if(measured<=RADIO_MAX_KBPS || radio_recording) {
        q->above=0;
        return 1;
    }
    if(q->admitted && ++q->above<4u) return 1;
    q->rejected_urls[q->next]=q->key;
    q->next=(uint8_t)((q->next+1u)%(sizeof q->rejected_urls/sizeof *q->rejected_urls));
    q->rejected=1;
    return 0;
}

static void mosaic_quality_admit(void)
{
    if(!radio_memory || radio_url!=play_url) return;
    radio_memory->quality.admitted=1;
    radio_memory->quality.retries=0;
}

typedef struct {
    uint16_t url, title, place, artist;
    uint32_t id_licence_region;
    int32_t lat, lon;
    uint8_t kbps, themes;
    uint16_t duration;
} AporeeCatalogEntry;

#include "aporee_catalog.h"

enum { APOREE_CATALOG_COUNT=sizeof aporee_catalog/sizeof *aporee_catalog };
_Static_assert(APOREE_CATALOG_COUNT>0 && APOREE_CATALOG_COUNT<=32*RADIO_CATALOG_WORDS,"soundscape shuffle mask");
_Static_assert((int)APOREE_CATALOG_MAX_KBPS==(int)RADIO_MAX_KBPS,"soundscape bitrate limit");

enum { AP_LENGTH_ALL, AP_LENGTH_SHORT, AP_LENGTH_MEDIUM, AP_LENGTH_LONG, AP_LENGTH_COUNT, AP_THEME_COUNT=9, AP_REGION_COUNT=8, AP_END_COUNT=3, AP_FADE_COUNT=3 };
static uint8_t ap_length_filter, ap_theme_filter;
static const char aporee_media_prefix[]="https://aporee.org/maps/files/";

static uint32_t mosaic_catalog_key(unsigned item)
{
    uint32_t prefix=mosaic_quality_hash(aporee_media_prefix,2166136261u);
    uint32_t key=mosaic_quality_hash(aporee_strings+aporee_catalog[item].url,prefix);
    return key?key:1u;
}

static int mosaic_catalog_allowed(unsigned item)
{
    if(!radio_memory->quality.rejected_urls[0]) return 1;
    return mosaic_quality_allowed_key(mosaic_catalog_key(item));
}

static int mosaic_catalog_matches(unsigned item)
{
    const AporeeCatalogEntry *entry=&aporee_catalog[item];
    unsigned seconds=entry->duration;
    unsigned length=seconds<120u?AP_LENGTH_SHORT:seconds<300u?AP_LENGTH_MEDIUM:AP_LENGTH_LONG;
    return (!radio_memory->ap_region || (entry->id_licence_region>>28)==radio_memory->ap_region) &&
        (!ap_theme_filter || (entry->themes & (1u<<(ap_theme_filter-1u)))) &&
        (!ap_length_filter || (seconds && length==ap_length_filter)) && mosaic_catalog_allowed(item);
}

static void mosaic_catalog_mark(RadioQuality *q,unsigned item)
{
    q->catalog_seen[item/32u]|=1u<<(item%32u);
}

#ifdef PLAT_HOST
static unsigned mosaic_catalog_seen_count(void)
{
    unsigned seen=0;
    for(unsigned i=0;i<RADIO_CATALOG_WORDS;i++) seen+=(unsigned)__builtin_popcount(radio_memory->quality.catalog_seen[i]);
    return seen;
}
#endif

static const char *const aporee_licences[]={"CC-BY-SA","PUBLIC-DOMAIN","CC-BY-NC-ND","CC-BY"};

static const char *mosaic_catalog_licence(const AporeeCatalogEntry *entry)
{
    unsigned index=(entry->id_licence_region>>24)&15u;
    return index<sizeof aporee_licences/sizeof *aporee_licences?aporee_licences[index]:"";
}

static const char *mosaic_licence_label(const char *licence)
{
    static const char *const labels[]={"CC BY-SA","PUBLIC DOMAIN","CC BY-NC-ND","CC BY"};
    for(unsigned i=0;i<sizeof aporee_licences/sizeof *aporee_licences;i++)
        if(!strcmp(licence,aporee_licences[i])) return labels[i];
    return *licence?licence:"CHECK LICENSE";
}

static void mosaic_catalog_track(ap_track_t *track,unsigned item)
{
    const AporeeCatalogEntry *entry=&aporee_catalog[item];
    snprintf(track->url,sizeof track->url,"%s%s",aporee_media_prefix,aporee_strings+entry->url);
    w_cpy(track->title,aporee_strings+entry->title,sizeof track->title);
    w_cpy(track->place,aporee_strings+entry->place,sizeof track->place);
    w_cpy(track->artist,aporee_strings+entry->artist,sizeof track->artist);
    w_cpy(track->licence,mosaic_catalog_licence(entry),sizeof track->licence);
    snprintf(track->id,sizeof track->id,"%u",(unsigned)(entry->id_licence_region&0xffffffu));
    track->lat=entry->lat;track->lon=entry->lon;
}

static int mosaic_catalog_play(unsigned item)
{
    RadioQuality *q=&radio_memory->quality;
    if(!mosaic_catalog_allowed(item)) return 0;
    mosaic_catalog_mark(q,item);
    mosaic_punch_reset();
    if(!(sam_active && sam_usb)) sam_finish();
    radio_stop();
    ap_audio_ended=0;
    live_station=0;
    ap_pending=ap_full_pending=radio_unplayable=0;
    ap_recalled=radio_want=1;
    ap_play_at=plat_ms();
    mosaic_catalog_track(&ap_now,item);
    w_cpy(play_url,ap_now.url,sizeof play_url);
    radio_url=play_url;
    unsigned retries=q->retries;
    mosaic_quality_prepare(play_url);
    q->retries=(uint8_t)retries;
    q->catalog_item=(uint8_t)(item+1u);
    if(wifi_st==WS_OFF) wifi_power(1);
    return 1;
}

static int mosaic_catalog_next(int repeat)
{
    RadioQuality *q=&radio_memory->quality;
    uint8_t candidates[APOREE_CATALOG_COUNT];
    unsigned count=0;
    for(unsigned pass=0;pass<2 && !count;pass++) {
        for(unsigned i=0;i<APOREE_CATALOG_COUNT;i++)
            if(!(q->catalog_seen[i/32u]&(1u<<(i%32u))) && mosaic_catalog_matches(i))
                candidates[count++]=(uint8_t)i;
        if(!count) {
            memset(q->catalog_seen,0,sizeof q->catalog_seen);
            if(q->catalog_item) mosaic_catalog_mark(q,q->catalog_item-1u);
        }
    }
    if(!count && repeat && q->catalog_item && !q->retries && mosaic_catalog_matches(q->catalog_item-1u))
        candidates[count++]=q->catalog_item-1u;
    if(!count) return 0;
    return mosaic_catalog_play(candidates[plat_ticks24()%count]);
}

static void mosaic_aporee_unavailable(void)
{
    radio_want=ap_pending=0;
    play_url[0]=0;
    radio_memory->quality.unavailable=1;
    mosaic_notice("NO SOUNDSCAPE READY");
}

static int mosaic_soundscape_loop(void)
{
    if(!radio_want || live_station || !ap_recalled || !play_url[0]) return 0;
    if(mosaic_tuned_source!=SOURCE_WORLD && radio_memory->quality.catalog_item && radio_memory->ap_end) {
        mosaic_soundscape_end();
        return 1;
    }
    ap_play_at=plat_ms();
    return 1;
}

static void mosaic_quality_reject_aporee(void)
{
    RadioQuality *q=&radio_memory->quality;
    if(++q->retries<4u) {
        ap_shuffle();
        return;
    }
    mosaic_aporee_unavailable();
}

static void mosaic_quality_reject_pending(void)
{
    if(!radio_memory || !radio_memory->quality.rejected) return;
    radio_memory->quality.rejected=0;
    if(!radio_want || radio_url!=play_url || (radio_st!=RS_BUFFERING && radio_st!=RS_PLAYING)) return;
    if(radio_memory->quality.catalog_item) {
        radio_stop();
        mosaic_aporee_unavailable();
        return;
    }
    radio_stop();
    if(!live_station && !ap_recalled) mosaic_quality_reject_aporee();
    else {
        radio_want=ap_pending=0;
        mosaic_notice("ABOVE 192 KBPS");
    }
}
