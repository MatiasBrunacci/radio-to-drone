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
static int live_string_valid(const LiveCatalog *catalog,unsigned offset,unsigned start)
{
    if(offset<start || offset>=catalog->size || !*live_string(catalog,offset)) return 0;
    for(unsigned i=offset;i<catalog->size;i++)
        if(!*live_string(catalog,i)) return 1;
    return 0;
}
static int live_catalog_valid(const LiveCatalog *catalog)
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
static void live_catalog_open(void)
{
    const LiveCatalog *a=(const LiveCatalog *)plat_data(LIVE_BANK_A);
    const LiveCatalog *b=(const LiveCatalog *)plat_data(LIVE_BANK_B);
    if(!live_catalog_valid(a)) a=0;
    if(!live_catalog_valid(b)) b=0;
    radio_memory->live_catalog=b && (!a || (int32_t)(b->generation-a->generation)>0)?b:a;
}
static unsigned live_count(void)
{
    const LiveCatalog *catalog=live_catalog();
    return LIVE_COUNT+(catalog?catalog->stations:0u);
}
static unsigned live_country_count(void)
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
static unsigned live_station_country(unsigned station)
{
    return station<LIVE_COUNT?live_legacy_country[station]:live_entry(station)->country;
}
static unsigned live_station_genre(unsigned station)
{
    return station<LIVE_COUNT?live_legacy_genre[station]:live_entry(station)->genre;
}
static const char *live_stream_url(unsigned station)
{
    return station<LIVE_COUNT?live_stations[station].url:live_string(live_catalog(),live_entry(station)->url);
}
static void live_station_display(unsigned station,RadioStation *s)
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
    s->lat=(e->located?e->lat:c->lat)*100;
    s->lon=(e->located?e->lon:c->lon)*100;
}
