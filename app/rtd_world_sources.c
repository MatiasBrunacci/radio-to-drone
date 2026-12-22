/* SPDX-License-Identifier: MPL-2.0 */
/* Combined browsing order: broadcast radio, live microphones, recordings.
 * The persistent choice stores the source URL key, never the transient index. */
typedef struct {
    const char *name,*path;
    int16_t lat,lon;
    uint16_t id;
    uint8_t kbps,country;
} LiveMic;

#include "world_sources.h"

enum { LIVE_MIC_COUNT=sizeof live_mics/sizeof *live_mics,
       FIELD_COUNTRY_COUNT=sizeof field_countries/sizeof *field_countries };
_Static_assert(sizeof aporee_countries==APOREE_CATALOG_COUNT,"WORLD recording country map");

static unsigned mosaic_browse_first(unsigned source)
{
    return source==SOURCE_MICS?live_count():0;
}
static unsigned mosaic_browse_limit(unsigned source)
{
    unsigned count=live_count();
    if(source!=SOURCE_LIVE) count+=LIVE_MIC_COUNT;
    if(source==SOURCE_WORLD) count+=APOREE_CATALOG_COUNT;
    return count;
}
static RTD_MINSIZE uint32_t mosaic_browse_key(unsigned item)
{
    unsigned count=live_count();
    if(item<count) return mosaic_quality_key(live_stream_url(item));
    item-=count;
    if(item<LIVE_MIC_COUNT) {
        uint32_t key=mosaic_quality_hash(live_mics[item].path,
            mosaic_quality_hash(locustream_prefix,2166136261u));
        return key?key:1u;
    }
    item-=LIVE_MIC_COUNT;
    return item<APOREE_CATALOG_COUNT?mosaic_catalog_key(item):0;
}
static const char *mosaic_field_country(unsigned item)
{
    item-=live_count();
    return field_countries[item<LIVE_MIC_COUNT?live_mics[item].country:aporee_countries[item-LIVE_MIC_COUNT]];
}
static RTD_MINSIZE unsigned mosaic_radio_country(const char *name)
{
    unsigned count=live_country_count(),i;
    for(i=0;i<count;i++) if(!strcmp(live_country_name(i),name)) break;
    return i;
}
static RTD_MINSIZE unsigned mosaic_world_country_count(void)
{
    unsigned base=live_country_count(),count=base;
    for(unsigned i=0;i<FIELD_COUNTRY_COUNT;i++)
        if(mosaic_radio_country(field_countries[i])==base) count++;
    return count;
}
static RTD_MINSIZE const char *mosaic_world_country(unsigned country)
{
    unsigned count=live_country_count();
    if(country<count) return live_country_name(country);
    country-=count;
    for(unsigned i=0;i<FIELD_COUNTRY_COUNT;i++)
        if(mosaic_radio_country(field_countries[i])==count && !country--) return field_countries[i];
    return 0;
}
static RTD_MINSIZE unsigned mosaic_world_item_country(unsigned item)
{
    if(item<live_count()) return live_station_country(item);
    const char *name=mosaic_field_country(item);
    unsigned base=live_country_count(),country=mosaic_radio_country(name);
    if(country<base) return country;
    for(unsigned i=0;i<FIELD_COUNTRY_COUNT;i++) {
        const char *field=field_countries[i];
        if(field==name) break;
        if(mosaic_radio_country(field)==base) country++;
    }
    return country;
}
static RTD_MINSIZE void mosaic_aporee_display(unsigned item,RadioStation *s)
{
    const AporeeCatalogEntry *entry=&aporee_catalog[item];
    s->name=aporee_strings+entry->title;s->place=aporee_strings+entry->place;
    s->lat=entry->lat;s->lon=entry->lon;s->located=s->center=1;s->kbps=entry->kbps;
    s->licence=mosaic_licence_label(mosaic_catalog_licence(entry));
}
static RTD_MINSIZE void mosaic_field_display(unsigned item,RadioStation *s)
{
    item-=live_count();
    if(item>=LIVE_MIC_COUNT) {
        mosaic_aporee_display(item-LIVE_MIC_COUNT,s);
        return;
    }
    const LiveMic *mic=&live_mics[item];
    s->name=mic->name;s->place=field_countries[mic->country];s->licence="CREDIT LOCUS SONUS";
    s->lat=100*mic->lat;s->lon=100*mic->lon;s->located=s->center=1;s->kbps=mic->kbps;
}
static RTD_MINSIZE void mosaic_mic_track(ap_track_t *track,unsigned item)
{
    const LiveMic *mic=&live_mics[item];
    snprintf(track->url,sizeof track->url,"%s%s",locustream_prefix,mic->path);
    w_cpy(track->title,mic->name,sizeof track->title);
    w_cpy(track->place,field_countries[mic->country],sizeof track->place);
    w_cpy(track->artist,"Locus Sonus Vitae",sizeof track->artist);
    w_cpy(track->licence,"CREDIT LOCUS SONUS",sizeof track->licence);
    snprintf(track->id,sizeof track->id,"ls:%u",mic->id);
    track->lat=100*mic->lat;track->lon=100*mic->lon;
}
