/* SPDX-License-Identifier: MPL-2.0 */
/* The catalog lives in the two free extended-data banks, outside the OTA
 * image and scene/take storage. Publish a replacement only after its CRC
 * and record offsets validate. */
enum { LIVE_BANK_A=0xE7000u, LIVE_BANK_B=0xF1000u, LIVE_BANK_BYTES=0xA000u, LIVE_DATA_OFFSET=32 };
#define LIVE_CATALOG_MAGIC 0x3143564Cu
enum { GENRE_ALL, GENRE_AMBIENT, GENRE_TALK, GENRE_JAZZ, GENRE_CLASSICAL, GENRE_ELECTRO,
    GENRE_WORLD, GENRE_ECLECTIC, GENRE_DUB, GENRE_FOLK, GENRE_SOUL, GENRE_INDIE, GENRE_ROCK,
    GENRE_LATIN, GENRE_ASIA, GENRE_CHILL, GENRE_EXPERIMENTAL, GENRE_COUNT };
static const char *const live_genres[]={"ALL","AMBIENT","TALK","JAZZ","CLASSICAL","ELECTRO",
    "EXTRA","ECLECTIC","DUB","FOLK","SOUL","INDIE","ROCK","LATIN","ASIA","CHILL","EXPERIMENTAL"};
typedef struct {
    uint32_t magic, generation, crc;
    uint16_t size, stations, countries, reserved;
} LiveCatalog;
typedef struct { uint16_t title, url; int16_t lat, lon; uint8_t genre, country, kbps, located; } LiveEntry;
typedef struct { uint16_t name; int16_t lat, lon; } LiveCountry;
_Static_assert(sizeof(LiveCatalog)==20 && sizeof(LiveEntry)==12 && sizeof(LiveCountry)==6,"catalog layout");
static const char *const live_legacy_countries[]={"USA","GERMANY","FRANCE"};
static const uint8_t live_legacy_country[]={0,1,2,0,0};
static const uint8_t live_legacy_genre[]={GENRE_ECLECTIC,GENRE_TALK,GENRE_ECLECTIC,GENRE_ECLECTIC,GENRE_ECLECTIC};

static const LiveEntry *live_entries(const LiveCatalog *catalog)
{
    return (const LiveEntry *)((const uint8_t *)catalog+LIVE_DATA_OFFSET);
}
static const LiveCountry *live_countries(const LiveCatalog *catalog)
{
    return (const LiveCountry *)(live_entries(catalog)+catalog->stations);
}
static const char *live_string(const LiveCatalog *catalog,unsigned offset)
{
    return (const char *)catalog+LIVE_DATA_OFFSET+offset;
}
static RTD_MINSIZE int live_string_valid(const LiveCatalog *catalog,unsigned offset,unsigned start)
{
    if(offset<start || offset>=catalog->size || !*live_string(catalog,offset)) return 0;
    for(unsigned i=offset;i<catalog->size;i++)
        if(!*live_string(catalog,i)) return 1;
    return 0;
}
static RTD_MINSIZE int live_catalog_valid(const LiveCatalog *catalog)
{
    if(!catalog || catalog->magic!=LIVE_CATALOG_MAGIC || !catalog->generation ||
       !catalog->stations || catalog->countries<3 || catalog->countries>255 ||
       catalog->size>LIVE_BANK_BYTES-LIVE_DATA_OFFSET) return 0;
    unsigned start=catalog->stations*sizeof(LiveEntry)+catalog->countries*sizeof(LiveCountry);
    if(start>=catalog->size || clip_crc(live_entries(catalog),catalog->size)!=catalog->crc) return 0;
    const LiveEntry *entries=live_entries(catalog);
    for(unsigned i=0;i<catalog->stations;i++) {
        const LiveEntry *e=&entries[i];
        if(!e->genre || e->genre>=GENRE_COUNT || e->country>=catalog->countries ||
           !e->kbps || e->kbps>RADIO_MAX_KBPS || e->located>1 ||
           !live_string_valid(catalog,e->title,start) || !live_string_valid(catalog,e->url,start)) return 0;
    }
    const LiveCountry *countries=live_countries(catalog);
    for(unsigned i=0;i<catalog->countries;i++)
        if(!live_string_valid(catalog,countries[i].name,start)) return 0;
    return 1;
}
static const LiveCatalog *live_catalog(void)
{
    return (const LiveCatalog *)radio_memory->live_catalog;
}
static RTD_MINSIZE uint32_t live_catalog_erase(unsigned size)
{
    uint32_t base=live_catalog()==(const LiveCatalog *)plat_data(LIVE_BANK_A)?LIVE_BANK_B:LIVE_BANK_A;
    if(!plat_data(base)) return 0;
    for(unsigned off=0;off<size+LIVE_DATA_OFFSET;off+=4096)
        if(plat_data_erase(base+off)) return 0;
    return base;
}
static RTD_MINSIZE int live_catalog_publish(uint32_t base,LiveCatalog *header)
{
    const LiveCatalog *old=live_catalog(),*next=(const LiveCatalog *)plat_data(base);
    header->generation=old && old->generation!=UINT32_MAX?old->generation+1u:1u;
    if(clip_crc(live_entries(next),header->size)!=header->crc ||
       plat_data_write(base,header,sizeof *header) || !live_catalog_valid(next)) return 1;
    radio_memory->live_catalog=next;
    radio_memory->live_country=radio_memory->live_genre=0;
    mosaic_focus[SOURCE_LIVE]=mosaic_focus[SOURCE_WORLD]=0;
    mosaic_focus[SOURCE_MICS]=LIVE_COUNT+header->stations;
    mosaic_tuned_source=SOURCE_COUNT;
    ui_dirty=1;
    return 0;
}

/* The recovery copy is immutable. Pin the content because the radio TLS
 * client has no trust store. The host simulator uses a local fixture. */
static const char live_scan_url[]=
    "https://raw.githubusercontent.com/MatiasBrunacci/radio-to-drone/"
    "gh-pages/emulator/stations-1a926083.bin";
enum { LIVE_SCAN_BYTES=39216, LIVE_SCAN_STATIONS=496, LIVE_SCAN_COUNTRIES=82 };
#define LIVE_SCAN_CRC UINT32_C(0x1a926083)
static RTD_MINSIZE int live_scan_needed(void)
{
    const LiveCatalog *catalog=live_catalog();
    return !catalog || catalog->stations<LIVE_SCAN_STATIONS || catalog->countries<LIVE_SCAN_COUNTRIES;
}
#ifndef PLAT_HOST
#include "third_party/bearssl/inc/bearssl_hash.h"
static RTD_MINSIZE int live_scan_matches(const void *payload)
{
    static const uint8_t expected[]=
        "\x90\x85\xe4\xd4\xfd\xb9\x40\xc9\x4b\x13\x9e\x6e\xcb\x76\x62\x7d"
        "\xe6\x4a\x51\x68\x83\xc9\x5f\x49\xd1\x6f\x70\x3f\xa3\x9a\x7d\x75";
    br_sha256_context sha;
    uint8_t digest[32];
    br_sha256_init(&sha);
    br_sha256_update(&sha,radio_memory->live_scan_header,LIVE_DATA_OFFSET);
    br_sha256_update(&sha,payload,LIVE_SCAN_BYTES-LIVE_DATA_OFFSET);
    br_sha256_out(&sha,digest);
    return !memcmp(digest,expected,sizeof digest);
}
#else
static RTD_MINSIZE int live_scan_matches(const void *payload)
{
    return clip_crc(payload,LIVE_SCAN_BYTES-LIVE_DATA_OFFSET)==LIVE_SCAN_CRC;
}
#endif

static RTD_MINSIZE void live_scan_finish(const char *message)
{
    radio_memory->live_scan=0;
    ap_play_at=plat_ms();
    mosaic_notice(message);
}
static RTD_MINSIZE void live_scan_start(void)
{
    if(!live_scan_needed()) return;
#ifdef PLAT_WEB
    mosaic_notice("SCAN ON THE FM-1");
#else
    if(wifi_st!=WS_CONNECTED) {
        mosaic_notice("CONNECT WI-FI TO SCAN");
        return;
    }
    if(!plat_data(LIVE_BANK_A) || !net_buf) {
        mosaic_notice("RADIO SCAN UNAVAILABLE");
        return;
    }
    radio_memory->catalog_write_size=0;
    radio_stop();
    radio_memory->live_scan=1;
    radio_memory->live_scan_until=plat_ms()+30000u;
    mosaic_notice_until=0;
    ui_dirty=1;
#endif
}
static RTD_MINSIZE int live_scan_write(void)
{
    RadioMemory *m=radio_memory;
    if(!radio_rd) {
        if(radio_wr<LIVE_DATA_OFFSET) return 0;
        memcpy(m->live_scan_header,net_buf,LIVE_DATA_OFFSET);
        LiveCatalog header;
        memcpy(&header,m->live_scan_header,sizeof header);
        if(header.magic!=LIVE_CATALOG_MAGIC || header.size!=LIVE_SCAN_BYTES-LIVE_DATA_OFFSET ||
           header.stations!=LIVE_SCAN_STATIONS || header.countries!=LIVE_SCAN_COUNTRIES ||
           header.crc!=LIVE_SCAN_CRC) return 1;
        m->catalog_write_base=live_catalog_erase(header.size);
        if(!m->catalog_write_base) return 1;
        radio_rd=LIVE_DATA_OFFSET;
    }
    unsigned size=radio_wr-radio_rd, at=radio_rd%radio_ring_size;
    if(size>LIVE_SCAN_BYTES-radio_rd) size=LIVE_SCAN_BYTES-radio_rd;
    if(size>radio_ring_size-at) size=radio_ring_size-at;
    if(size>2048u) size=2048u;
    if(size) {
        if(plat_data_write(m->catalog_write_base+radio_rd,net_buf+at,size)) return 1;
        radio_rd+=size;
    }
    return 0;
}
static RTD_MINSIZE int live_scan_service(void)
{
    unsigned state=radio_memory->live_scan;
    if(!state) return 0;
    if(wifi_st!=WS_CONNECTED || (int32_t)(plat_ms()-radio_memory->live_scan_until)>=0 ||
       (state==2 && (radio_wr>LIVE_SCAN_BYTES || live_scan_write()))) {
        radio_net_stop();
        live_scan_finish("RADIO SCAN FAILED");
    } else if(state==2 && radio_rd==LIVE_SCAN_BYTES) {
        /* The complete pinned file is enough even if TLS closes without an alert. */
        radio_net_stop();
        LiveCatalog header;
        memcpy(&header,radio_memory->live_scan_header,sizeof header);
        uint32_t base=radio_memory->catalog_write_base;
        int error=!live_scan_matches(plat_data(base+LIVE_DATA_OFFSET)) || live_catalog_publish(base,&header);
        live_scan_finish(error?"RADIO SCAN FAILED":"RADIOS READY");
    } else if(!radio_net_running()) {
        if(state==1) {
            if(ap_fetching && ap_state==AP_BUSY) return 1;
            if(radio_net_start(live_scan_url,net_buf,radio_ring_size,0))
                live_scan_finish("RADIO SCAN FAILED");
            else radio_memory->live_scan=2;
        } else if(radio_wr!=LIVE_SCAN_BYTES) live_scan_finish("RADIO SCAN FAILED");
    }
    return 1;
}
static RTD_MINSIZE void live_catalog_open(void)
{
    const LiveCatalog *a=(const LiveCatalog *)plat_data(LIVE_BANK_A);
    const LiveCatalog *b=(const LiveCatalog *)plat_data(LIVE_BANK_B);
    if(!live_catalog_valid(a)) a=0;
    if(!live_catalog_valid(b)) b=0;
    radio_memory->live_catalog=b && (!a || (int32_t)(b->generation-a->generation)>0)?b:a;
}
static RTD_MINSIZE unsigned live_count(void)
{
    const LiveCatalog *catalog=live_catalog();
    return LIVE_COUNT+(catalog?catalog->stations:0u);
}
static RTD_MINSIZE unsigned live_country_count(void)
{
    const LiveCatalog *catalog=live_catalog();
    return catalog?catalog->countries:sizeof live_legacy_countries/sizeof *live_legacy_countries;
}
static const char *live_country_name(unsigned country)
{
    const LiveCatalog *catalog=live_catalog();
    return catalog?live_string(catalog,live_countries(catalog)[country].name):live_legacy_countries[country];
}
static const LiveEntry *live_entry(unsigned station)
{
    return &live_entries(live_catalog())[station-LIVE_COUNT];
}
static RTD_MINSIZE unsigned live_station_country(unsigned station)
{
    return station<LIVE_COUNT?live_legacy_country[station]:live_entry(station)->country;
}
static RTD_MINSIZE unsigned live_station_genre(unsigned station)
{
    return station<LIVE_COUNT?live_legacy_genre[station]:live_entry(station)->genre;
}
static const char *live_stream_url(unsigned station)
{
    return station<LIVE_COUNT?live_stations[station].url:live_string(live_catalog(),live_entry(station)->url);
}
static int live_is_field_stream(const char *url)
{
    /* The Locustream pilot uses this endpoint for its open microphones. */
    static const char prefix[]="https://locus.creacast.com:9443/";
    const char *part=prefix;
    while(*part && *part==*url) {part++;url++;}
    return !*part;
}
static RTD_MINSIZE void live_station_display(unsigned station,RadioStation *s)
{
    if(station<LIVE_COUNT) {
        s->name=live_stations[station].title;s->place=live_stations[station].place;
        s->lat=live_stations[station].lat;s->lon=live_stations[station].lon;
        s->located=s->center=1;s->kbps=(uint8_t)live_stations[station].kbps;
        return;
    }
    const LiveEntry *e=live_entry(station);
    const LiveCountry *c=&live_countries(live_catalog())[e->country];
    s->name=live_string(live_catalog(),e->title);s->place=live_country_name(e->country);
    s->located=e->located;s->center=1;s->kbps=e->kbps;
    if(live_is_field_stream(live_string(live_catalog(),e->url))) s->licence="CHECK LICENSE";
    s->lat=(e->located?e->lat:c->lat)*100;
    s->lon=(e->located?e->lon:c->lon)*100;
}
