/* SPDX-License-Identifier: MPL-2.0 */
/* The device unity build includes panel, world, HUD and USB after the audio
 * engine. Limit size optimization to selected functions in these modules. */
#if defined(__clang__) && !defined(PLAT_HOST) && !defined(PLAT_WEB)
#define RTD_MINSIZE __attribute__((minsize))
#define RTD_UI __attribute__((minsize,noinline))
#else
#define RTD_MINSIZE
#define RTD_UI
#endif

#define RB(button) (1u<<B_##button)
#define MOSAIC_SHIFT RB(OCTDN)

enum { SOURCE_LIVE,SOURCE_APOREE,SOURCE_DEMO,SOURCE_FAVORITES,SOURCE_WORLD,SOURCE_MICS,SOURCE_USB,SOURCE_COUNT };
enum { FX_FILTER,FX_ECHO,FX_PLATE,FX_COUNT };
enum { PAT_STEPS,PAT_EUCLID,PAT_MIX,PAT_MORPH,PAT_ENV,PAT_ORBIT,PAT_ARP,PAT_COUNT };
static const uint8_t mosaic_home_sources[]={SOURCE_LIVE,SOURCE_APOREE,SOURCE_WORLD,SOURCE_FAVORITES,SOURCE_MICS,SOURCE_USB};
enum { MIX_LEVEL,MIX_PAN,MIX_FX,MIX_COUNT };
static const char *const mosaic_sources[]={"LIVE RADIOS","SOUNDSCAPES","DEMO","FAVORITES","WORLD","LIVE MICS","USB IN"};
static const char *const mosaic_fx[]={"FILTER","DELAY","REVERB"};
static const char *const mosaic_patterns[]={"STEPS","EUCLID","MIX","MORPH","ENV","ORBIT","ARP"};
static const char *const mosaic_loops[]={"ONE SHOT","FORWARD","REVERSE","PING-PONG"};
static const char *const mosaic_sequencers[]={"STEPS","CONT","EUCLID","ORBIT"};
static const char *const mosaic_filters[]={"OFF","LP","HP","BP"};
static const char *const mosaic_morphs[]={"OFF","HOLD","LOOP"};
static const char *const mosaic_demos[]={"Canal Berlin","Canal Buenos Aires","Canal Tokyo","USB INPUT"};
static const char *const mosaic_places[]={"Berlin, Germany","Buenos Aires, Argentina","Tokyo, Japan"};
static const int32_t mosaic_coords[3][2]={{525200,134100},{-346000,-583800},{356800,1396900}};

typedef struct {
    const char *name,*place,*licence;
    int32_t lat,lon;
    uint8_t located,center,kbps;
} RadioStation;

/* A computer or phone has configured the FM-1. A charger or power bank never does. */
#ifdef PLAT_HOST
static int host_usb_off, host_usb_link=1;
#endif
/* A number that changes at each new connection, or -1 without one. */
static RTD_UI int mosaic_usb_link(void)
{
#ifdef PLAT_WEB
    return -1;
#elif defined(PLAT_HOST)
    return host_usb_off?-1:host_usb_link;
#else
    return plat_screen_link();
#endif
}
static RTD_UI int mosaic_usb_host(void) {return mosaic_usb_link()>=0;}

static const uint8_t mosaic_white[]=PLAT_WHITE_KEYS;
static const uint8_t mosaic_sampler_pages[]={PG_SYNTH,PG_GRAIN,PG_STRETCH};

enum { PG_DIAL=PG_STRETCH+1 };
static RTD_UI int mosaic_sampler_page(int page)
{
    return page==PG_SYNTH || page==PG_GRAIN || page==PG_STRETCH;
}
static RTD_UI int mosaic_page(int page)
{
    return page==PG_HOME || page==PG_REGION || page==PG_DIAL || mosaic_sampler_page(page) || page==PG_FILTER || page==PG_PATTERN;
}
static RTD_UI int mosaic_shift_options(uint32_t buttons)
{
    return (buttons&MOSAIC_SHIFT) && mosaic_sampler_page(ui_page) &&
        !radio_recording && !mosaic_bank && !mosaic_usb_view;
}
static RTD_UI int mosaic_fx_shift(uint32_t buttons)
{
    return (buttons&MOSAIC_SHIFT) && ui_page==PG_FILTER &&
        (mosaic_fxpage==FX_ECHO || mosaic_fxpage==FX_PLATE) &&
        !radio_recording && !mosaic_bank && !mosaic_usb_view;
}
static RTD_UI void mosaic_notice(const char *message)
{
    w_cpy(mosaic_notice_text,message,sizeof mosaic_notice_text);
    mosaic_notice_until=plat_ms()+2500u;
    ui_dirty=1;
}
enum { SAVE_MENU=1, RESAMPLE_MENU=2, REPLACE_MENU=3, RADIO_REPLACE_MENU };
static const char *mosaic_resample_radio_label(void)
{
    return radio_memory->resample_live?"INCLUDE LIVE RADIO: ON":"INCLUDE LIVE RADIO: OFF";
}
#include "rtd_world.c"
#include "rtd_radio_quality.c"
#include "rtd_world_sources.c"
#include "rtd_mic_clock.h"

static RTD_UI void mosaic_arp_clear(unsigned slot)
{
    uint32_t lock=plat_lock();
    if(radio_voices[slot].kind==RADIO_ARP) radio_voices[slot].kind=0;
    radio_memory->arp[slot].notes=0;
    plat_unlock(lock);
}
static RTD_UI void mosaic_arp_release_keys(void)
{
    unsigned slot=radio_memory->arp_key_slot;
    if(slot<RADIO_TRACKS && !radio_memory->arp[slot].hold) mosaic_arp_clear(slot);
    radio_memory->arp_key_slot=RADIO_TRACKS;
}
static RTD_UI void mosaic_edit_arp(uint32_t keys,uint32_t on,uint32_t previous,uint32_t down,const int32_t *k)
{
    RadioMemory *m=radio_memory;
    unsigned slot=mosaic.slot;
    MosaicArp *arp=&m->arp[slot];
    uint32_t lock=plat_lock();
    if(m->arp_key_slot!=slot) {
        mosaic_arp_release_keys();
        m->arp_key_slot=(uint8_t)slot;
        m->arp_ignored=previous;
    }
    m->arp_ignored&=keys;
    keys&=~m->arp_ignored;
    previous&=~m->arp_ignored;
    arp->rate=(uint8_t)mosaic_limit(arp->rate+k[0],0,2);
    arp->order=(uint8_t)mosaic_limit(arp->order+k[1],0,2);
    arp->gate=(uint8_t)mosaic_limit(arp->gate+k[2],10,100);
    if(k[3]) arp->hold=k[3]>0;
    if(down&(RB(SEL)|RB(PLAY))) {
        mosaic_arp_clear(slot);
        m->arp_ignored|=keys;
    } else {
        uint32_t notes=arp->hold?(on?(previous?arp->notes|keys:keys):arp->notes):keys;
        if(notes!=arp->notes) {
            arp->notes=notes;arp->index=0;arp->wait=0;
            m->sync.stopped=0;
        }
    }
    plat_unlock(lock);
}

static RTD_UI void mosaic_home_changed(void);
static RTD_UI void mosaic_open(int page)
{
    radio_memory->home_knob_until=0;
    mosaic_bank=mosaic_usb_view=0;
    if(page==PG_DIAL) radio_memory->dial.on=1;
    if(page==PG_HOME && radio_memory->dial.on) {
        radio_memory->dial.on=0;mosaic_home_changed();
    }
    ui_page_set(page);
}
static RTD_UI void mosaic_refresh_edit_slot(void)
{
    if(mosaic_sampler_page(ui_page) && !mosaic_usb_view)
        ui_page_set(mosaic_sampler_pages[mosaic_slot_engine(mosaic.slot)]);
}
static RTD_UI void mosaic_edit_open(int32_t step)
{
    unsigned engine=mosaic_slot_engine(mosaic.slot);
    if(mosaic_sampler_page(ui_page)) {
        unsigned page=ui_page==PG_SYNTH?TRACK_CLIP:ui_page==PG_GRAIN?TRACK_GRAIN:TRACK_STRETCH;
        engine=mosaic_wrap((int)page+step,sizeof mosaic_sampler_pages);
        if(!radio_voices[mosaic.slot].kind) mosaic_set_engine(mosaic.slot,engine);
    }
    mosaic_open(mosaic_sampler_pages[engine]);
}
typedef struct {
    uint8_t favorites, autoplay, source, playing;
    uint32_t item;
} HomePreferences;
enum { HOME_LIVE_URL_KEY=0x80 };
static RTD_UI void mosaic_fav_focus(int step);
static RTD_UI int mosaic_browse_source(unsigned source);

static RTD_UI unsigned mosaic_restore_live(unsigned item)
{
    unsigned count=live_count();
    const LiveCatalog *catalog=live_catalog();
    if(catalog && catalog->crc==LIVE_SCAN_CRC) {
        /* These 1.0.9 positions were reused by different stations. */
        static const uint16_t replaced[]={5,6,7,8,14,19,23,26,27,30,37,40,41,49,53,68,
            105,109,132,138,140,142,144,152,159,203,213,231,237,268,271,
            307,340,372,377,381,384,417,437,439,446,454,458,460,476,477,487};
        for(unsigned i=0;i<sizeof replaced/sizeof *replaced;i++) if(item==replaced[i]) return count;
    }
    return item;
}

static RTD_UI int mosaic_preferences_save(void)
{
    unsigned item=mosaic_focus[mosaic_source];
    HomePreferences prefs={mosaic.live_favs,mosaic.autoplay,(uint8_t)mosaic_source,
        radio_want && radio_monitor && mosaic_tuned_source==mosaic_source && mosaic_tuned_item==item,item};
    if(mosaic_source==SOURCE_APOREE && item<APOREE_CATALOG_COUNT)
        prefs.item=mosaic_catalog_key(item);
    else if(mosaic_browse_source(mosaic_source)) {
        prefs.source|=HOME_LIVE_URL_KEY;
        prefs.item=mosaic_browse_key(item);
    }
    radio_memory->home_save_at=0;
    /* Resume and reselect can request the exact preferences already in flash.
     * Skip the redundant write. A new station is appended: erasing a sector
     * would cut the reverb and delay tails for 14 ms. Favorites and autoplay
     * take a full save, the only one that older firmware reads. */
    HomePreferences saved;
    if(plat_store_load(OBJ_LIVE_FAV,&saved,sizeof saved)==sizeof saved) {
        if(!memcmp(&saved,&prefs,sizeof prefs)) return 0;
        if(saved.favorites==prefs.favorites && saved.autoplay==prefs.autoplay)
            return plat_store_append(OBJ_LIVE_FAV,&prefs,sizeof prefs);
    }
    return plat_store_save(OBJ_LIVE_FAV,&prefs,sizeof prefs);
}

static RTD_UI void mosaic_home_changed(void)
{
    radio_memory->home_save_at=(plat_ms()+1800u)|1u;
}

static RTD_UI void mosaic_stage_init(void)
{
    HomePreferences prefs={0};
    mosaic_source=SOURCE_APOREE;mosaic_focus[SOURCE_LIVE]=live_focus?live_focus-1u:0u;
    live_catalog_open();
    for(unsigned i=0;i<RADIO_TRACKS;i++) {
        radio_memory->arp[i].rate=1;radio_memory->arp[i].gate=60;
    }
    radio_memory->arp_key_slot=RADIO_TRACKS;
    radio_memory->live_genre=radio_memory->live_country=0;
    mosaic_focus[SOURCE_WORLD]=mosaic_focus[SOURCE_DEMO]=mosaic_focus[SOURCE_FAVORITES]=0;
    mosaic_focus[SOURCE_APOREE]=mosaic_focus[SOURCE_USB]=0;
    mosaic_focus[SOURCE_MICS]=live_count();
    mosaic_tuned_source=SOURCE_COUNT;mosaic_tuned_item=0;
    mosaic_bookmarked=mosaic_fav_live=mosaic_bank=mosaic_clip_shift=mosaic_shift_down=mosaic_usb_view=0;
    mosaic_fxpage=mosaic_patpage=mosaic_mix_page=mosaic_hit=0;mosaic_keys=0;mosaic_notice_until=0;
    mosaic_tune_lat=mosaic_tune_lon=0;
    globe_center_lat=mosaic_coords[0][0];globe_center_lon=mosaic_coords[0][1];
    radio_memory->previous_aporee.url[0]=0;
    int n=plat_store_load(OBJ_LIVE_FAV,&prefs,sizeof prefs);
    if((n==2 || n==sizeof prefs) && prefs.favorites<=LIVE_FAV_MASK && prefs.autoplay<=1u) {
        mosaic.live_favs=prefs.favorites;mosaic.autoplay=prefs.autoplay;
    }
    radio_memory->home_save_at=radio_memory->home_resume=0;
    radio_memory->home_started=plat_ms();
    radio_want=ap_pending=0;
    if(n!=sizeof prefs || prefs.playing>1u) return;
    unsigned source=prefs.source&~HOME_LIVE_URL_KEY;
    if(prefs.source==SOURCE_APOREE) {
        unsigned item=0;
        while(item<APOREE_CATALOG_COUNT && mosaic_catalog_key(item)!=prefs.item) item++;
        if(item==APOREE_CATALOG_COUNT) return;
        mosaic_focus[SOURCE_APOREE]=item;
    } else if(mosaic_browse_source(source)) {
        unsigned limit=mosaic_browse_limit(source);
        unsigned item=0;
        if(prefs.source&HOME_LIVE_URL_KEY) {
            for(item=mosaic_browse_first(source);item<limit;item++)
                if(mosaic_browse_key(item)==prefs.item) break;
        } else item=mosaic_restore_live(prefs.item);
        if(item<mosaic_browse_first(source) || item>=limit) return;
        mosaic_focus[source]=item;
        if(source==SOURCE_WORLD) radio_memory->live_country=mosaic_world_item_country(item);
    } else if(prefs.source==SOURCE_FAVORITES && prefs.item<256u) {
        mosaic_fav_focus((int)prefs.item);
        if(!mosaic_fav_count) return;
    } else if(prefs.source!=SOURCE_USB) return;
    mosaic_source=source;
    radio_memory->home_resume=prefs.playing;
}
static RTD_UI void mosaic_fav_focus(int step)
{
    radio_memory->home_title=0;
    unsigned i,pos;
    int have=ap_fav_open();
    mosaic_fav_count=0;
    mosaic_bookmarked=mosaic_fav_live=0;
    for(i=0;i<LIVE_COUNT;i++)
        if((mosaic.live_favs&(1u<<i)) && mosaic_quality_live_url(i)) mosaic_fav_count++;
    if(have) for(i=0;i<ap_favs->count;i++)
        if(mosaic_quality_allowed(field_favs_string(ap_favs,i,0))) mosaic_fav_count++;
    if(mosaic_fav_count) {
        pos=mosaic_focus[SOURCE_FAVORITES]=mosaic_wrap((int)mosaic_focus[SOURCE_FAVORITES]+step,mosaic_fav_count);
        for(i=0;i<LIVE_COUNT;i++) {
            if(!(mosaic.live_favs&(1u<<i)) || !mosaic_quality_live_url(i)) continue;
            if(!pos) {mosaic_fav_live=(uint8_t)(i+1u);break;}
            pos--;
        }
        if(!mosaic_fav_live && have) for(i=0;i<ap_favs->count;i++) {
            if(!mosaic_quality_allowed(field_favs_string(ap_favs,i,0))) continue;
            if(!pos--) {
                field_favs_read(ap_favs,i,&mosaic_bookmark);
                mosaic_bookmarked=1;
                break;
            }
        }
    }
    ap_fav_close();
}
static RTD_UI int mosaic_browse_source(unsigned source)
{
    return source==SOURCE_LIVE || source==SOURCE_WORLD || source==SOURCE_MICS;
}
static RTD_UI int mosaic_browse_match(unsigned item,unsigned source,const char *country)
{
    if(source==SOURCE_WORLD) {
        if(item<live_count()) {
            if(live_station_country(item)!=radio_memory->live_country) return 0;
        } else if(!country || strcmp(mosaic_field_country(item),country)) return 0;
    } else if(source==SOURCE_LIVE && radio_memory->live_genre &&
              live_station_genre(item)!=radio_memory->live_genre) return 0;
    return !radio_memory->quality.rejected_urls[0] || mosaic_quality_allowed_key(mosaic_browse_key(item));
}
typedef struct {
    unsigned next[3],end[3],turn,active;
} BrowseCursor;

/* WORLD rotates among origins, skipping each exhausted range. */
static RTD_UI unsigned mosaic_browse_next(BrowseCursor *cursor,unsigned source,const char *country)
{
    while(cursor->active) {
        unsigned kind=cursor->turn;
        cursor->turn=kind==2u?0u:kind+1u;
        if(!(cursor->active&(1u<<kind))) continue;
        while(cursor->next[kind]<cursor->end[kind]) {
            unsigned item=cursor->next[kind]++;
            if(mosaic_browse_match(item,source,country)) return item;
        }
        cursor->active&=~(1u<<kind);
    }
    return cursor->end[2];
}
static RTD_UI void mosaic_live_focus(unsigned source,int step)
{
    unsigned count=0,current=0,limit=mosaic_browse_limit(source),radio=live_count();
    const char *country=source==SOURCE_WORLD?mosaic_world_country(radio_memory->live_country):0;
    BrowseCursor start={{mosaic_browse_first(source),radio,radio+LIVE_MIC_COUNT},
        {source==SOURCE_WORLD?radio:limit,radio+LIVE_MIC_COUNT,limit},0,source==SOURCE_WORLD?7u:1u};
    BrowseCursor cursor=start;
    unsigned item;
    while((item=mosaic_browse_next(&cursor,source,country))<limit) {
        if(item==mosaic_focus[source]) current=count;
        count++;
    }
    if(!count) {mosaic_focus[source]=limit;return;}
    unsigned target=mosaic_wrap((int)current+step,count);
    cursor=start;
    while((item=mosaic_browse_next(&cursor,source,country))<limit && target) target--;
    mosaic_focus[source]=item;
}
static RTD_UI void mosaic_live_filter(unsigned source,int step)
{
    if(source==SOURCE_WORLD) {
        radio_memory->live_country=(uint16_t)mosaic_wrap((int)radio_memory->live_country+step,mosaic_world_country_count());
    } else {
        unsigned genre=radio_memory->live_genre;
        unsigned available=1;
        for(unsigned i=0;i<live_count();i++)
            if(mosaic_quality_allowed(live_stream_url(i))) available|=1u<<live_station_genre(i);
        int direction=step<0?-1:1;
        for(;step;step-=direction) {
            do genre=mosaic_wrap((int)genre+direction,GENRE_COUNT);
            while(!(available&(1u<<genre)));
        }
        radio_memory->live_genre=(uint8_t)genre;
    }
    mosaic_live_focus(source,0);
}
static RTD_UI void mosaic_aporee_focus(int step)
{
    int direction=step<0?-1:1;
    int item=(int)mosaic_focus[SOURCE_APOREE];
    if(item==APOREE_CATALOG_COUNT && direction>0) item=-1;
    for(;step;step-=direction) {
        unsigned n=0;
        do item=mosaic_wrap(item+direction,APOREE_CATALOG_COUNT);
        while(++n<APOREE_CATALOG_COUNT && !mosaic_catalog_matches((unsigned)item));
        if(!mosaic_catalog_matches((unsigned)item)) return;
    }
    mosaic_focus[SOURCE_APOREE]=(unsigned)item;
    radio_memory->quality.unavailable=0;
}

static RTD_UI void mosaic_station(unsigned source,unsigned item,RadioStation *s)
{
    memset(s,0,sizeof *s);
    s->name="APOREE / RANDOM";s->place="WORLD SOUNDSCAPES";
    if(mosaic_browse_source(source) || (source==SOURCE_FAVORITES && mosaic_fav_live)) {
        unsigned station=mosaic_browse_source(source)?item:mosaic_fav_live-1u;
        if(station<live_count()) live_station_display(station,s);
        else if(station<mosaic_browse_limit(source)) mosaic_field_display(station,s);
        else {s->name="NO SOURCES";s->place="";}
    } else if(source==SOURCE_USB) {
        s->name="USB INPUT";s->place=!mosaic_usb_host()?"CONNECT USB":sam_usb_ready?"COMPUTER AUDIO":"PLAY ON COMPUTER";
    } else if(source==SOURCE_DEMO) {
        s->name=mosaic_demos[item];s->place=mosaic_places[item];
        s->lat=mosaic_coords[item][0];s->lon=mosaic_coords[item][1];s->located=s->center=1;
    } else if(source==SOURCE_FAVORITES && !mosaic_bookmarked) {
        s->name="NO FAVORITES";s->place="OCT+ SAVE A SOURCE";
    } else if(source==SOURCE_FAVORITES) {
        const ap_track_t *t=&mosaic_bookmark;
        s->name=t->title;s->place=t->place;s->lat=t->lat;s->lon=t->lon;
        s->located=s->center=(t->lat || t->lon)!=0;
        if(!strcmp(t->artist,"LIVE RADIO")) {
            if(live_is_field_stream(t->url)) s->licence=mosaic_licence_label(t->licence);
            for(unsigned i=LIVE_COUNT;i<live_count();i++) if(!strcmp(t->url,live_stream_url(i))) {
                const LiveEntry *entry=live_entry(i);
                s->kbps=entry->kbps;
                if(s->licence) s->located=entry->located;
                break;
            }
        } else {
            s->licence=live_is_field_stream(t->url)?"CREDIT LOCUS SONUS":mosaic_licence_label(t->licence);
            if(!memcmp(t->url,aporee_media_prefix,sizeof aporee_media_prefix-1u)) {
                const char *path=t->url+sizeof aporee_media_prefix-1u;
                for(unsigned i=0;i<APOREE_CATALOG_COUNT;i++) if(!strcmp(path,aporee_strings+aporee_catalog[i].url)) {
                    const char *licence=mosaic_catalog_licence(&aporee_catalog[i]);
                    s->kbps=aporee_catalog[i].kbps;
                    if(*licence) s->licence=mosaic_licence_label(licence);
                    break;
                }
            }
        }
    } else if(source==SOURCE_APOREE && item<APOREE_CATALOG_COUNT) {
        mosaic_aporee_display(item,s);
    }
}
static RTD_UI int mosaic_is_selected(void)
{
    return mosaic_tuned_source==mosaic_source &&
        mosaic_tuned_item==mosaic_focus[mosaic_source];
}
static const char *mosaic_on_air(void)
{
    if(radio_demo_on) return mosaic_demos[radio_demo-1u];
    return ap_now.title[0]?ap_now.title:"RADIO";
}
static RTD_UI int mosaic_receiving(void)
{
    return radio_demo_on || radio_st==RS_PLAYING;
}
static RTD_UI void mosaic_set_station(const char *url,unsigned station)
{
    radio_stop();ap_audio_ended=0;live_station=station;
    mosaic_quality_prepare(url);
    w_cpy(play_url,url,sizeof play_url);radio_url=play_url;
    ap_pending=ap_full_pending=radio_unplayable=0;
    ap_recalled=radio_want=1;ap_play_at=plat_ms();
    if(wifi_st==WS_OFF) wifi_power(1);
}
static RTD_UI void mosaic_fill_station(ap_track_t *out,unsigned station)
{
    RadioStation s;
    live_station_display(station,&s);
    memset(out,0,sizeof *out);
    w_cpy(out->url,live_stream_url(station),sizeof out->url);
    w_cpy(out->title,s.name,sizeof out->title);
    w_cpy(out->place,s.place,sizeof out->place);
    w_cpy(out->artist,"LIVE RADIO",sizeof out->artist);
    out->lat=s.lat;out->lon=s.lon;
}
static uint32_t last_station_select_ms, last_station_select_us;
enum { TUNE_RESUME, TUNE_SELECT, TUNE_RANDOM };
static RTD_UI int mosaic_bookmark_playable(const ap_track_t *track)
{
    if(!strcmp(track->licence,"CC-BY-NC-ND") || !mosaic_quality_allowed(track->url)) return 0;
    if(!strcmp(track->artist,"LIVE RADIO")) {
        for(unsigned i=LIVE_COUNT;i<live_count();i++) if(!strcmp(track->url,live_stream_url(i))) return 1;
        return 0;
    }
    return 1;
}
static RTD_UI void mosaic_tune(int action)
{
    radio_memory->home_resume=0;
    unsigned source=mosaic_source,item=mosaic_focus[source];
    unsigned station=live_count();
    uint32_t began=0;
    if(source==SOURCE_USB && !mosaic_usb_host()) {mosaic_notice("CONNECT USB");return;}
    if(mosaic_browse_source(source)) station=item;
    if(source==SOURCE_FAVORITES) {
        if(!mosaic_fav_count) {mosaic_notice("NO FAVORITES");return;}
        if(mosaic_fav_live) station=mosaic_fav_live-1u;
        else if(!mosaic_bookmark_playable(&mosaic_bookmark)) {mosaic_notice("STATION UNAVAILABLE");return;}
    }
    if((mosaic_browse_source(source) &&
        (station>=mosaic_browse_limit(source) || !mosaic_quality_allowed_key(mosaic_browse_key(station)))) ||
       (station<live_count() && !mosaic_quality_allowed(live_stream_url(station)))) {
        mosaic_notice("STATION UNAVAILABLE");return;
    }
    RadioQuality *quality=&radio_memory->quality;
    quality->retries=quality->unavailable=0;
    if(action!=TUNE_RESUME) {
        began=plat_ticks24();
        last_station_select_ms=plat_ms();
        if(stretch_quality==ST_AUTO) stretch_auto_station_select(last_station_select_ms);
    }
    mosaic_punch_reset();
    radio_demo_on=0;radio_monitor=1;
    if(station<LIVE_COUNT) live_tune(station+1u);
    else if(station<live_count()) {
        mosaic_fill_station(&ap_now,station);
        mosaic_set_station(ap_now.url,station+1u);
    } else if(mosaic_browse_source(source)) {
        if(item<live_count()+LIVE_MIC_COUNT) {
            mosaic_mic_track(&ap_now,item-live_count());
            mosaic_set_station(ap_now.url,live_count()+1u);
        } else if(!mosaic_catalog_play(item-live_count()-LIVE_MIC_COUNT)) return;
    } else if(source==SOURCE_DEMO || source==SOURCE_USB) {
        radio_stop();radio_want=ap_pending=0;quality->catalog_item=0;
        radio_demo=(uint8_t)(source==SOURCE_USB?DEMO_USB:item+1u);demo_frame=0;radio_demo_on=1;
    } else if(source==SOURCE_FAVORITES) {
        ap_now=mosaic_bookmark;
        mosaic_set_station(ap_now.url,!strcmp(ap_now.artist,"LIVE RADIO") || live_is_field_stream(ap_now.url)?
            live_count()+1u:0u);
    } else {
        ap_active_region=0;ap_near_leave();
        int ok=action!=TUNE_RANDOM && item<APOREE_CATALOG_COUNT?
            mosaic_catalog_play(item):mosaic_catalog_next(1);
        if(!ok) {mosaic_notice("NO SOUNDSCAPE MATCH");return;}
        item=mosaic_focus[source]=quality->catalog_item-1u;
    }
    RadioStation next;
    mosaic_tuned_source=source;mosaic_tuned_item=item;
    mosaic_station(source,item,&next);
    mosaic_tune_lat=next.center?next.lat:INT32_MIN;mosaic_tune_lon=next.lon;
    mosaic_home_changed();
    if(action!=TUNE_RESUME) last_station_select_us=(plat_ticks24()-began)/PLAT_TICKS_PER_US;
}
static RTD_UI void mosaic_soundscape_end(void)
{
    /* Keep the selection where it is while browsing past the current file. */
    int follow=mosaic_focus[SOURCE_APOREE]==mosaic_tuned_item;
    if(radio_memory->ap_end==1u && mosaic_catalog_next(0)) {
        mosaic_tuned_item=radio_memory->quality.catalog_item-1u;
        if(follow) mosaic_focus[SOURCE_APOREE]=mosaic_tuned_item;
        mosaic_tune_lat=ap_now.lat;
        mosaic_tune_lon=ap_now.lon;
    } else {
        if(!(sam_active && sam_usb)) sam_finish();
        radio_want=0;
        if(radio_memory->ap_end==1u) mosaic_notice("NO SOUNDSCAPE MATCH");
    }
    mosaic_home_changed();
    ui_dirty=1;
}
/* Plugging in the cable selects USB IN and leaves the sound alone. The computer
 * waking up keeps its connection number. Starting with the cable in keeps the
 * saved source. DIAL, captures and menus finish first. */
static RTD_UI void mosaic_usb_plugged(void)
{
    RadioMemory *m=radio_memory;
    int link=mosaic_usb_link(),started=plat_ms()-m->home_started>10000u;
    if(link<0 || link==m->usb_link ||
       (started && (ui_page==PG_DIAL || radio_recording || mosaic_bank || m->usb_receiving))) return;
    m->usb_link=link;
    if(!started) return;
    mosaic_source=SOURCE_USB;
    m->home_knob_until=0;
    ui_dirty=1;
}
static RTD_UI void mosaic_home_service(void)
{
    if(!radio_memory) return;
    mosaic_usb_plugged();
    if(radio_memory->home_resume && wifi_st==WS_CONNECTED) {
        radio_memory->home_resume=0;
        mosaic_tune(TUNE_RESUME);
    }
    if(!radio_memory->home_save_at || ap_audio_ended || radio_st!=RS_OFF || radio_net_running() || radio_demo_on ||
       radio_pattern || radio_recording || radio_memory->usb_receiving) return;
    for(unsigned i=0;i<RADIO_TRACKS;i++) if(mosaic_track_playing(i)) return;
    /* A solo radio can save while still silent, before opening its stream. */
    if((radio_want || (int32_t)(plat_ms()-radio_memory->home_save_at)>=0) && mosaic_preferences_save())
        mosaic_notice("OPTIONS SAVE FAILED");
}

static RTD_UI void mosaic_favorite_toggle(void)
{
    unsigned station=mosaic_browse_source(mosaic_source)?mosaic_focus[mosaic_source]:
        mosaic_fav_live && mosaic_source==SOURCE_FAVORITES?mosaic_fav_live-1u:live_count();
    if(station<LIVE_COUNT) {
        uint8_t f=(uint8_t)(1u<<station);
        mosaic.live_favs^=f;
        if(mosaic_preferences_save()) {
            mosaic.live_favs^=f;mosaic_notice("SAVE FAILED");return;
        }
        mosaic_notice(mosaic.live_favs&f?"FAVORITE SAVED":"FAVORITE REMOVED");
    } else if(ap_fav_open()) {
        ap_track_t *t=&radio_memory->previous_aporee;
        unsigned item=mosaic_focus[SOURCE_APOREE];
        if(station<live_count()) mosaic_fill_station(t,station);
        else if(mosaic_source==SOURCE_FAVORITES && mosaic_bookmarked) *t=mosaic_bookmark;
        else if(mosaic_browse_source(mosaic_source) && station<mosaic_browse_limit(mosaic_source)) {
            if(station<live_count()+LIVE_MIC_COUNT) mosaic_mic_track(t,station-live_count());
            else mosaic_catalog_track(t,station-live_count()-LIVE_MIC_COUNT);
        } else if(mosaic_source==SOURCE_APOREE && item<APOREE_CATALOG_COUNT)
            mosaic_catalog_track(t,item);
        else {ap_fav_close();mosaic_notice("SELECT A SOURCE");return;}
        unsigned i;
        for(i=0;i<ap_favs->count;i++) if(!strcmp(t->url,field_favs_string(ap_favs,i,0))) break;
        int add=i==ap_favs->count;
        if(add && field_favs_add(ap_favs,t)) mosaic_notice("FAVORITES FULL");
        else {
            if(!add) field_favs_delete(ap_favs,i);
            mosaic_notice(plat_store_save(OBJ_FAV,ap_favs,8u+ap_favs->used)?"SAVE FAILED":
                add?"FAVORITE SAVED":"FAVORITE REMOVED");
        }
        ap_fav_close();
    }
    if(mosaic_source==SOURCE_FAVORITES) mosaic_fav_focus(0);
    if(mosaic_tuned_source==SOURCE_FAVORITES) mosaic_tuned_source=SOURCE_COUNT;
}
static RTD_UI int mosaic_auto_db(unsigned frames)
{
    int16_t pcm[64];
    unsigned peak=0;
    float energy=0;
    for(unsigned i=0;i<frames;i+=64) {
        adpcm_decode_in_ram(pcm,sam_data+(i/64)*SAM_BLOCK,clip_adpcm_steps,clip_adpcm_adjust);
        for(unsigned j=0;j<64;j++) {
            int v=pcm[j];
            unsigned a=v<0?-v:v;
            if(a>peak) peak=a;
            energy+=(float)(v*v);
        }
    }
    float power=energy/(float)frames;
    int db=0;
    if(frames>=4096) {
        /* Below -56 dBFS taper the boost to zero at -68 dBFS.
         * The two limits meet at +12 dB. Compare powers, not amplitudes. */
        float floor=191.f,original=power;
        while(power<38097.f && original>floor) {
            floor*=1.2589254f;power*=1.2589254f;db++;
        }
        /* Never below -6 dB: the live radio takes the same cut at LEVEL 100. */
        while(db> -6 && power>47962.f) {power*=.7943282f;db--;}
    }
    while(db> -12 && peak*fm_exp2f(db*.1660964f)>16422.f) db--;
    return db;
}
static RTD_UI void mosaic_capture_event(void)
{
    unsigned slot=radio_memory->capture_slot;
    int resampled=radio_resampling;
    int audition=!resampled && radio_capture_done>=0 && mosaic.autoplay;
    unsigned frames=(unsigned)sam_len&~63u;
    if(!radio_recording || sam_state==SAM_CAPTURE) return;
    radio_recording=0;
    radio_resampling=0;
    uint8_t *audio=sam_data;
    int used_canvas=sam_capture_data==mosaic_canvas_capture();
    if(used_canvas) {
        if(frames>=64 && slot<RADIO_TRACKS) {
            uint32_t key=plat_lock();
            audio=(uint8_t *)takes[slot].data;
            radio_voices[slot].kind=0;
            takes[slot].frames=0;
            plat_unlock(key);
            memcpy(audio,sam_capture_data,clip_bytes(frames));
        }
        sam_capture_data=sam_data;
        cv_pixel_limit=CV_MAX;
        radio_memory->mix_redraw_until=plat_ms()+300u;
        ui_dirty=1;
    }
    if(frames<64 || slot>=RADIO_TRACKS) {
        if(radio_memory->replace_frames && slot<RADIO_TRACKS) {
            uint32_t key=plat_lock();
            memcpy(sam_data,radio_memory->replace_block,SAM_BLOCK);
            takes[slot].frames=radio_memory->replace_frames;
            radio_memory->replace_frames=0;
            plat_unlock(key);
        } else if(!used_canvas) radio_ram_slot=RADIO_SLOTS;
        mosaic_notice("NO AUDIO CAPTURED");return;
    }
    RadioLayer *l=&mosaic.layer[slot];
    if(!(mosaic.manual_gain&(1u<<slot))) {
        int db=resampled || radio_usb || (radio_demo_on && !radio_usb_live)?0:mosaic_auto_db(frames);
        l->clip_trim=db?db+13:0;
    }
    mosaic_publish_capture(slot,audio,frames,sam_rate_shift,mosaic_capture_name);
    radio_memory->replace_frames=0;
    if(audition) {
        radio_monitor=0;
        mosaic_preview(slot,RADIO_DIRECT,0,0);
    }
    mosaic_notice(resampled?"RESAMPLE READY":volatile_take_bank?"CAPTURE READY / RAM":"CAPTURE READY");
}
static RTD_UI void mosaic_capture_button(uint32_t now)
{
    int result;
    unsigned slot=mosaic.slot;
    if(radio_recording) {
        mosaic_close_capture(1);
        mosaic_capture_event();return;
    }
    int choosing_mix=mosaic_bank==RESAMPLE_MENU;
    int confirmed=choosing_mix || mosaic_bank==REPLACE_MENU || mosaic_bank==RADIO_REPLACE_MENU;
    int editing=mosaic_sampler_page(ui_page);
    /* USB IN already plays the computer through the RADIO channel. */
    if(!confirmed) radio_usb=!radio_usb_live && ((now&MOSAIC_SHIFT)!=0 || mosaic_usb_view);
    unsigned active=0;
    while(active<RADIO_TRACKS && (!radio_voices[active].kind || mosaic.layer[active].mute ||
          mosaic_solo_excludes(active))) active++;
    unsigned i=0;
    while(i<RADIO_TRACKS && takes[(slot+i)%RADIO_TRACKS].frames) i++;
    if(confirmed) slot=mosaic_bank_item;
    else if(!editing && i<RADIO_TRACKS) slot=(slot+i)%RADIO_TRACKS;
    else if(takes[slot].frames) {
        int home_radio=(ui_page==PG_HOME || ui_page==PG_REGION || ui_page==PG_DIAL) && (radio_want || mosaic_receiving());
        if(!mosaic_page(ui_page)) mosaic_open(PG_HOME);
        mosaic_bank_item=(uint8_t)slot;
        mosaic_bank=editing || radio_usb?REPLACE_MENU:home_radio?RADIO_REPLACE_MENU:RESAMPLE_MENU;
        mosaic_notice_until=0;
        ui_dirty=1;
        return;
    }
    mosaic_bank=0;
    int resample=choosing_mix || (!confirmed && !radio_usb && !editing &&
        ((ui_page==PG_PATTERN && mosaic_patpage==PAT_MIX) ||
         (!mosaic_receiving() && active<RADIO_TRACKS)));
    mosaic_storage_error=0;
    if(resample) {
        int live_in_mix=radio_memory->resample_live && radio_monitor && mosaic_receiving();
        if(active==RADIO_TRACKS && !live_in_mix) {mosaic_notice("PLAY A TRACK FIRST");return;}
    } else if(!mosaic_receiving() && !radio_usb) {
        mosaic_notice("TUNE FIRST");return;
    }
    radio_resampling=(uint8_t)resample;
    result=mosaic_record(slot);
    if(result) {
        radio_resampling=0;
        const char *message=result==TAKE_ERASE_FAILED?"CLIP FLASH ERASE FAILED":
            result==TAKE_WRITE_FAILED?"CLIP FLASH WRITE FAILED":
            result==TAKE_VERIFY_FAILED?"CLIP FLASH VERIFY FAILED":"CLIP STORAGE UNAVAILABLE";
        mosaic_notice(message);
        mosaic_storage_error=(uint8_t)(-result);
        plat_log(message);
        return;
    }
    mosaic.slot=(uint8_t)slot;
    w_cpy(mosaic_capture_name,resample?"RESAMPLE":radio_usb?"USB INPUT":mosaic_on_air(),sizeof mosaic_capture_name);
    mosaic_open(PG_SYNTH);
}
static RTD_UI void mosaic_pattern_set(int run)
{
    uint32_t key=plat_lock();
    if(run) {
        unsigned length=mosaic.orbit.length;
        for(unsigned i=0;i<RADIO_TRACKS;i++) {
            const OrbitHead *head=&mosaic.orbit.head[i];
            int reverse=head->direction==ORBIT_REVERSE;
            unsigned start=head->start%length;
            radio_memory->orbit_motion[i]=(OrbitMotion){
                .next=(uint8_t)(reverse?length-1u-start:start),
                .reverse=(uint8_t)reverse,.played=RADIO_STEPS,.rng=0x9E3779B9u*(i+1u)
            };
        }
    }
    radio_pattern=(uint8_t)run;
    radio_memory->pattern_paused=0;
    pattern_pos=pattern_step=radio_memory->radio_gate_closed=radio_memory->step_repeats=0;
    MidiSync *sync=&radio_memory->sync;
    sync->paused=sync->stopped=0;
    if(run && sync->on) pattern_pos=(SYNC_STEP-sync->at%SYNC_STEP)%SYNC_STEP;   /* on the next sixteenth */
    radio_memory->orbit_pos=pattern_pos;
    radio_memory->step_unit=0;
    mosaic_tempo_changed();
    for(unsigned i=0;i<RADIO_TRACKS;i++) {
        unsigned kind=radio_voices[i].kind;
        if(kind==RADIO_ORBIT || (!run && (kind==RADIO_PULSE || mosaic_sequenced_cloud(kind))))
            radio_voices[i].kind=0;
    }
    plat_unlock(key);
}
static RTD_UI void mosaic_edit_tempo(int32_t turn)
{
    if(!turn || radio_memory->sync.on) return;
    mosaic.bpm=(uint16_t)mosaic_limit(mosaic.bpm+turn,40,240);
    mosaic_tempo_changed();
}
static RTD_UI void mosaic_row_silence(unsigned channel)
{
    if(channel==RADIO_INPUT) {radio_memory->radio_gate_closed=0;return;}
    unsigned kind=radio_voices[channel].kind;
    radio_memory->step_repeats&=(uint8_t)~(1u<<channel);
    if(kind==RADIO_PULSE || mosaic_sequenced_cloud(kind)) radio_voices[channel].kind=0;
}
static RTD_UI void mosaic_set_sequencer(unsigned channel,unsigned sequencer)
{
    if(mosaic_sequencer(channel)==sequencer) return;
    uint32_t key=plat_lock();
    if(sequencer==SEQ_ORBIT) mosaic.full_length|=(uint8_t)(16u<<channel);
    else {
        if(channel<RADIO_TRACKS) mosaic.full_length&=(uint8_t)~(16u<<channel);
        mosaic_fx_layer(channel)->mode=(uint8_t)sequencer;
    }
    if(radio_pattern) mosaic_row_silence(channel);
    plat_unlock(key);
}
/* The sequencer PLAY gives the track on this page. CONT belongs to EUCLID, and ENV serves any. */
static RTD_UI unsigned mosaic_page_sequencer(unsigned channel)
{
    unsigned now=mosaic_sequencer(channel);
    return mosaic_patpage==PAT_STEPS?SEQ_STEPS:mosaic_patpage==PAT_ORBIT?SEQ_ORBIT:
        mosaic_patpage==PAT_EUCLID && now!=SEQ_CONT?SEQ_EUCLID:now;
}
static RTD_UI int mosaic_row_running(unsigned channel)
{
    return mosaic_channel_running(channel) && mosaic_sequencer(channel)==mosaic_page_sequencer(channel);
}
/* Editing a stopped track readies it for this page. One that plays elsewhere is left alone. */
static RTD_UI void mosaic_row_touch(unsigned channel)
{
    if(!mosaic_channel_running(channel)) mosaic_set_sequencer(channel,mosaic_page_sequencer(channel));
}
static RTD_UI int mosaic_radio_row_empty(void)
{
    const RadioLayer *layer=&mosaic.radio_fx.layer;
    unsigned hits=layer->mode==SEQ_EUCLID;
    for(unsigned i=0;i<RADIO_STEPS;i++) hits|=layer->hits[i];
    return !hits;
}
/* PLAY gives the track in view the sequencer of the page and starts it, or stops it when it
 * already plays there. The clock stops with the last track. */
static RTD_UI void mosaic_row_play(unsigned channel)
{
    RadioMemory *m=radio_memory;
    unsigned all=(1u<<(RADIO_INPUT+1u))-1u,bit=1u<<channel;
    uint32_t key=plat_lock();
    int stop=mosaic_row_running(channel);
    mosaic_set_sequencer(channel,mosaic_page_sequencer(channel));
    if(!radio_pattern) {
        mosaic_pattern_set(1);
        m->pattern_paused=(uint8_t)(all&~bit);
    } else if(!stop) m->pattern_paused&=(uint8_t)~bit;
    else {
        m->pattern_paused|=(uint8_t)bit;
        if((m->pattern_paused|(mosaic_radio_row_empty()?1u<<RADIO_INPUT:0u))==all) mosaic_pattern_set(0);
        else mosaic_row_silence(channel);
    }
    plat_unlock(key);
}
static RTD_UI void mosaic_steps_defaults(unsigned channel)
{
    mosaic.step_order&=(uint8_t)~(3u<<channel*2u);
    mosaic.step_short[channel/2u]&=(uint8_t)~(15u<<channel%2u*4u);
}
static RTD_UI void mosaic_edit_orbit(const int32_t *k,int32_t turn,int shifted,uint32_t down,uint32_t on)
{
    if(!(turn || k[0] || k[1] || k[2] || k[3] || on || (down&RB(SEL)))) return;
    OrbitPhrase *phrase=&mosaic.orbit;
    OrbitHead *head=&phrase->head[mosaic.slot];
    int preview=0;
    uint32_t lock=plat_lock();
    if(shifted) {
        phrase->length=(uint8_t)mosaic_limit(phrase->length+k[0],1,RADIO_STEPS);
        mosaic_edit_tempo(k[1]);
        phrase->swing=(uint8_t)mosaic_limit(phrase->swing+k[2],0,ORBIT_MAX_SWING);
        if(k[3]) head->start=(uint8_t)mosaic_limit(head->start%phrase->length+k[3],0,phrase->length-1);
    } else {
        if(k[0] || k[1] || k[2] || k[3]) mosaic_row_touch(mosaic.slot);
        head->rate=(uint8_t)mosaic_limit(head->rate+k[0],0,ORBIT_RATES-1);
        head->direction=(uint8_t)mosaic_limit(head->direction+k[1],0,ORBIT_DIRECTIONS-1);
        head->transpose=(int8_t)mosaic_limit(head->transpose+k[2],-ORBIT_TRANSPOSE,ORBIT_TRANSPOSE);
        head->enabled=(uint8_t)mosaic_limit(head->enabled+k[3],0,1);
    }
    unsigned cursor=(unsigned)mosaic_wrap(radio_memory->orbit_cursor+turn,phrase->length);
    if(down&RB(SEL)) phrase->notes[cursor]=0;
    for(unsigned i=0;i<NKEYS;i++) if(on>>i&1u) {
        phrase->notes[cursor]=(uint8_t)(i+1u);
        cursor=(cursor+1u)%phrase->length;
        preview=(int)i+1;
    }
    radio_memory->orbit_cursor=(uint8_t)cursor;
    plat_unlock(lock);
    if(preview && !radio_pattern && radio_voices[mosaic.slot].kind!=RADIO_STRETCH)
        mosaic_preview(mosaic.slot,RADIO_ORBIT,preview-8+head->transpose,0);
}
#ifdef PLAT_HOST
/* At IMA index zero, nibble zero holds the predictor unchanged. */
static RTD_UI int mosaic_auto_gain_test(void)
{
    static const int levels[]={0,9,19,52,207,4096,-32768};
    static const int expected[]={0,0,3,12,0,-6,-7};
    uint8_t blocks[64*SAM_BLOCK]={0}, *previous=sam_data;
    int ok=1;
    sam_data=blocks;
    for(unsigned j=0;j<sizeof levels/sizeof levels[0];j++) {
        unsigned v=(uint16_t)levels[j];
        for(unsigned i=0;i<sizeof blocks;i+=SAM_BLOCK) {
            blocks[i]=(uint8_t)v;
            blocks[i+1]=(uint8_t)(v>>8);
        }
        if(mosaic_auto_db(4096)!=expected[j]) ok=0;
        if(v==52 && mosaic_auto_db(4032)!=0) ok=0;
        if(v==32768 && mosaic_auto_db(64)>-6) ok=0;
    }
    sam_data=previous;
    return ok;
}

/* Simulate the largest rejected capture, including a partial ADPCM write. */
static RTD_UI int mosaic_short_rec_test(void)
{
    unsigned slot=mosaic.slot;
    RadioClip old=takes[slot];
    if(!old.frames || old.data!=sam_data || radio_ram_slot!=slot) return 0;
    uint32_t crc=clip_crc(sam_data,clip_bytes(old.frames));
    if(mosaic_record(slot) || takes[slot].frames) return 0;
    memset(sam_data,0x55,SAM_BLOCK);
    sam_len=63;
    mosaic_close_capture(0);
    mosaic_capture_event();
    return radio_ram_slot==slot && takes[slot].frames==old.frames && takes[slot].serial==old.serial &&
           takes[slot].data==sam_data && clip_crc(sam_data,clip_bytes(old.frames))==crc;
}

static RTD_UI int mosaic_orbit_expect(const char *what,int *got)
{
    const OrbitPhrase *phrase=&mosaic.orbit;
    const OrbitHead *head=&phrase->head[mosaic.slot];
    unsigned row=radio_memory->sequence_radio_focus?RADIO_INPUT:mosaic.slot;
    if(!strcmp(what,"orbit_running")) {
        *got=0;
        for(unsigned i=0;i<RADIO_TRACKS;i++) *got|=mosaic_channel_running(i) && mosaic_sequencer(i)==SEQ_ORBIT;
    }
    else if(!strcmp(what,"orbit_drift")) {             /* Samples ORBIT is off the grid, without swing */
        int apart=(int)(radio_memory->orbit_pos+radio_memory->orbit_motion[mosaic.slot].wait-pattern_pos);
        int unit=(int)radio_memory->step_unit;         /* Every rate meets the grid on a quarter step */
        apart=(apart<0?-apart:apart)*4%unit;
        *got=mosaic_limit(apart,0,unit-apart)/4;
    }
    else if(!strcmp(what,"orbit_sequencer")) *got=(int)mosaic_sequencer(row);
    else if(!strcmp(what,"orbit_step")) *got=radio_memory->orbit_motion[mosaic.slot].played;
    else if(!strcmp(what,"orbit_cursor")) *got=radio_memory->orbit_cursor;
    else if(!strcmp(what,"orbit_note")) *got=phrase->notes[radio_memory->orbit_cursor];
    else if(!strcmp(what,"orbit_length")) *got=phrase->length;
    else if(!strcmp(what,"orbit_swing")) *got=phrase->swing;
    else if(!strcmp(what,"orbit_rate")) *got=head->rate;
    else if(!strcmp(what,"orbit_direction")) *got=head->direction;
    else if(!strcmp(what,"orbit_transpose")) *got=head->transpose;
    else if(!strcmp(what,"orbit_offset")) *got=head->start;
    else if(!strcmp(what,"orbit_enabled")) *got=head->enabled;
    else if(!strcmp(what,"orbit_age")) *got=(int)radio_voices[mosaic.slot].elapsed;
    else if(!strcmp(what,"orbit_step_show")) *got=radio_memory->step_show;
    else if(!strcmp(what,"orbit_step_chance")) *got=100-10*mosaic.step[mosaic.slot][radio_memory->step_edit].skip;
    else if(!strcmp(what,"orbit_step_repeat")) *got=mosaic.step[mosaic.slot][radio_memory->step_edit].repeat+1;
    else if(!strcmp(what,"orbit_step_gate")) *got=mosaic.step[mosaic.slot][radio_memory->step_edit].gate;
    else if(!strcmp(what,"orbit_step_random")) *got=mosaic.step[mosaic.slot][radio_memory->step_edit].random*10;
    else if(!strcmp(what,"orbit_step_running")) {      /* A bit per STEPS row */
        *got=0;
        for(unsigned i=0;i<=RADIO_INPUT;i++) *got|=mosaic_steps_running(i)<<i;
    }
    else if(!strcmp(what,"orbit_rows")) *got=radio_pattern?15&~radio_memory->pattern_paused:0;
    else if(!strcmp(what,"orbit_step_length")) *got=(int)mosaic_step_length(row);
    else if(!strcmp(what,"orbit_step_order")) *got=(int)mosaic_step_order(row);
    else if(!strcmp(what,"orbit_step_at")) *got=radio_memory->step_tick[row]+1;
    else if(!strcmp(what,"orbit_step_scale")) *got=mosaic.scale[SCALE_STEPS];
    else if(!strcmp(what,"orbit_step_notes")) {        /* A bit per note RAND reaches, from -12 to +12 */
        *got=0;
        for(unsigned i=0;i<4096;i++) *got|=1<<(mosaic_step_note()+12);
    }
    else if(!strcmp(what,"orbit_step_mask")) {
        *got=0;
        for(unsigned i=0;i<RADIO_STEPS;i++) if(mosaic.layer[mosaic.slot].hits[i]) *got|=1<<i;
    }
    else if(!strcmp(what,"orbit_scene_bytes")) *got=plat_store_size(OBJ_SCENE)-(int)STEP_SCENE_BYTES;
    else if(!strcmp(what,"orbit_full")) *got=mosaic.full_length>>mosaic.slot&1u;
    else if(!strcmp(what,"orbit_env_length")) *got=mosaic.layer[mosaic.slot].length;
    else if(!strcmp(what,"orbit_life")) *got=(int)radio_voices[mosaic.slot].life;
    else if(!strcmp(what,"orbit_clip_tune")) *got=mosaic.stretch_pitch[mosaic.slot].tune;
    else if(!strcmp(what,"orbit_stride")) *got=(int)radio_voices[mosaic.slot].stride;
    else return 0;
    return 1;
}
#endif
static RTD_UI void mosaic_scene_demo(void)
{
    static const int8_t pans[]={-20,45,-45};
    static const uint8_t levels[]={85,65,100};
    unsigned i;
    if(radio_pattern) return;
    for(i=0;i<RADIO_TRACKS;i++)
        if(takes[i].frames) {mosaic_notice("DEMO NEEDS EMPTY SLOTS");return;}
    for(i=0;i<RADIO_TRACKS;i++) {
        RadioLayer *l=&mosaic.layer[i];
        mosaic_layer_default(l);mosaic.full_length=0;
        memset(mosaic.step[i],0,sizeof mosaic.step[i]);
        mosaic_steps_defaults(i);
        l->mode=(uint8_t)(i<2u?1:2);l->level=levels[i];l->pan=pans[i];l->size=(uint8_t)(55u+i*9u);
        mosaic.morph_routes[i]=mosaic_morph_defaults(l);
        mosaic.morph_timing[i]=(MorphTiming){.seconds={0}};
        memset(mosaic.morph_timing[i].seconds,l->seconds,MORPH_COUNT);
        morph_time[i]=0;
        memset(morph_offsets[i],0,sizeof morph_offsets[i]);
        mosaic_publish(i,0,16000,1,mosaic_demo_names[i],DEMO_SERIAL+i,0);
    }
    mosaic.layer[0].morph=2;mosaic.layer[0].b[0]=90;mosaic.layer[0].b[3]=62;mosaic.layer[0].b[4]=72;
    mosaic.layer[2].steps=13;mosaic.layer[2].rotation=2;
    mosaic.slot=0;radio_memory->sequence_radio_focus=0;mosaic_patpage=PAT_EUCLID;
}
#ifdef PLAT_WEB
static RTD_UI int mosaic_load_local_demo(void);

static RTD_UI void mosaic_load_browser_demo(void)
{
    static const unsigned reverb[]={45,32,55};
    static const unsigned delay[]={12,25,32};
    for(unsigned i=0;i<RADIO_SLOTS;i++) {
        if(takes[i].frames) {mosaic_notice("SAVE YOUR CLIPS FIRST");return;}
    }
    mosaic_pattern_set(0);
    if(mosaic_load_local_demo()) return;
    mosaic_scene_demo();
    mosaic.bpm=84;
    mosaic_tempo_changed();
    for(unsigned i=0;i<RADIO_TRACKS;i++) {
        RadioLayer *l=&mosaic.layer[i];
        l->room=(uint8_t)reverb[i];
        mosaic_echo_settings(l,delay[i],mosaic.echo.time,mosaic.echo.feedback,mosaic.echo.tone);
    }
    mosaic.layer[0].spread=55;
    mosaic.layer[1].position=28;
    mosaic.layer[1].spread=70;
    mosaic.layer[2].pulses=4;
    mosaic.layer[2].chance=80;
    radio_stop();
    radio_want=radio_demo_on=ap_pending=0;
    mosaic_open(PG_PATTERN);
    mosaic_notice("DEMO SCENE LOADED");
}
#endif
static __attribute__((noinline)) int mosaic_fine_trim_available(void)
{
    return ui_page==PG_SYNTH && takes[mosaic.slot].frames && !radio_recording &&
        !mosaic_bank && !mosaic_usb_view && !radio_memory->usb_receiving;
}
static uint8_t mosaic_trim_out;

static __attribute__((noinline)) int mosaic_fine_trim(uint32_t buttons)
{
    return (buttons&RB(OCTUP)) && !(buttons&MOSAIC_SHIFT) && mosaic_fine_trim_available();
}
/* A sounding clip or cloud follows the knob without restarting. */
static RTD_UI void mosaic_tune_clip(unsigned slot,int turn)
{
    RadioVoice *v=&radio_voices[slot];
    int old=mosaic.stretch_pitch[slot].tune,tune=mosaic_limit(old+turn,-CLIP_TUNE_LIMIT,CLIP_TUNE_LIMIT);
    float ratio=fm_exp2f((float)(tune-old)/1200.0f);
    uint32_t key=plat_lock();
    mosaic.stretch_pitch[slot].tune=(int8_t)tune;
    v->stride=(uint32_t)((float)v->stride*ratio+.5f);
    v->dry_stride=(uint32_t)((float)v->dry_stride*ratio+.5f);
    v->grain_stride=(uint32_t)((float)v->grain_stride*ratio+.5f);
    plat_unlock(key);
}
static RTD_UI void mosaic_edit_clip(RadioLayer *l,const int32_t *k,int shifted,int fine)
{
    if(shifted) {
        if(takes[mosaic.slot].frames && k[0]) {
            int slices=mosaic_limit((l->slices?l->slices-1:0)+k[0],0,7);
            l->slices=(uint8_t)(slices?slices+1:0);
        }
        mosaic.autoplay=(uint8_t)mosaic_limit(mosaic.autoplay+k[1],0,1);
        l->fade=(uint8_t)mosaic_limit(l->fade+k[2],0,5);
        if(k[3]) {
            int db=mosaic_limit(mosaic_clip_db(l->clip_trim)+k[3],-12,18);
            mosaic.manual_gain|=1u<<mosaic.slot;
            l->clip_trim=(uint8_t)(db?db+13:0);
        }
        return;
    }
    if(takes[mosaic.slot].frames && !radio_recording) {
        unsigned old_in=l->in,old_out=l->out;
        if(k[0] || k[1]) mosaic_trim_out=!k[0];
        int step=fine?1:3;
        l->in=(uint8_t)mosaic_limit(l->in+k[0]*step,0,l->out-3);
        l->out=(uint8_t)mosaic_limit(l->out+k[1]*step,l->in+3,127);
        if(l->in!=old_in || l->out!=old_out) mosaic_preview_trim(mosaic.slot);
        if(k[2]) {
            unsigned loop=(unsigned)mosaic_limit(l->loop+k[2],0,3);
            if(loop!=l->loop) {
                RadioVoice *v=&radio_voices[mosaic.slot];
                uint32_t key=plat_lock();
                l->loop=(uint8_t)loop;
                if((v->kind==RADIO_DIRECT || v->kind==RADIO_CLOUD) && !v->sliced) {
                    v->loop=(uint8_t)loop;
                    if(loop!=3u) v->reverse=loop==2u;
                }
                plat_unlock(key);
            }
        }
    }
    if(k[3]) {
        if(fine) mosaic_tune_clip(mosaic.slot,k[3]);
        else radio_monitor=k[3]>0;
    }
}
static RTD_UI void mosaic_edit_grain(RadioLayer *l,const int32_t *k)
{
    l->position=(uint8_t)mosaic_limit(l->position+k[0],0,127);
    l->size=(uint8_t)mosaic_limit(l->size+k[1],0,127);
    l->density=(uint8_t)mosaic_limit(l->density+k[2],0,127);
    l->spread=(uint8_t)mosaic_limit(l->spread+k[3],0,127);
}
static RTD_UI void mosaic_stretch_play(unsigned slot,int test_mix)
{
    const RadioClip *clip=&takes[slot];
    const RadioLayer *layer=&mosaic.layer[slot];
    if(test_mix && stretch_test_slot<RADIO_TRACKS) {
        mosaic_stretch_cancel(stretch_test_slot);return;
    }
    if(radio_voices[slot].kind==RADIO_STRETCH) {
        mosaic_stretch_cancel(slot);return;
    }
    unsigned first=mosaic_bound(clip->frames,layer->in),last=mosaic_bound(clip->frames,layer->out);
    if(!clip->frames || ((last-first)<<clip->rate)<4u) {
        mosaic_notice("NO CLIP IN SLOT");return;
    }
    if(!stretch_buffer) {
        mosaic_notice("STRETCH MEMORY LOW");return;
    }
    if(test_mix) for(unsigned i=0;i<RADIO_TRACKS;i++) {
        const RadioLayer *l=&mosaic.layer[i];
        if(mosaic_bound(takes[i].frames,l->out)<mosaic_bound(takes[i].frames,l->in)+2u || l->mute || !l->level) {
            mosaic_notice("TEST NEEDS 3 AUDIBLE CLIPS");return;
        }
    }
    if(test_mix) {
        for(unsigned i=0;i<RADIO_TRACKS;i++)
            if(mosaic_stretch_for(i)) mosaic_stretch_cancel(i);
    }
    MosaicResume resume=test_mix?(MosaicResume){0}:mosaic_resume(slot);
    if(!mosaic_stretch_start(slot,resume)) {mosaic_notice("STRETCH ENGINES BUSY");return;}
    if(!test_mix) mosaic_set_engine(slot,TRACK_STRETCH);
    mosaic_notice_until=0;
    if(test_mix) {
        stretch_test_slot=(uint8_t)slot;
        unsigned companion=0;
        mosaic_pattern_set(0);
        uint32_t key=plat_lock();
        for(unsigned i=0;i<RADIO_TRACKS;i++) if(i!=slot) {
            mosaic_voice(i,companion++?RADIO_CLOUD:RADIO_DIRECT,0,0);
            if(!radio_voices[i].loop) radio_voices[i].loop=1;
            stretch_test_mask|=(uint8_t)(1u<<i);
        }
        plat_unlock(key);
    }
}
static RTD_UI void mosaic_fx_play(unsigned slot)
{
    unsigned kind=radio_voices[slot].kind;
    unsigned engine=mosaic_slot_engine(slot);
    if(kind==RADIO_STRETCH) mosaic_stretch_cancel(slot);
    else if(kind) mosaic_stop(slot);
    else if(engine==TRACK_STRETCH) mosaic_stretch_play(slot,0);
    else {
        mosaic_sampler_play(slot,engine==TRACK_CLIP?RADIO_DIRECT:RADIO_CLOUD);
    }
}

static RTD_UI void mosaic_fx_key(unsigned slot,unsigned key)
{
    RadioLayer *l=&mosaic.layer[slot];
    switch(mosaic_slot_engine(slot)) {
    case TRACK_STRETCH:
        if(radio_voices[slot].kind!=RADIO_STRETCH) mosaic_stretch_play(slot,0);
        break;
    case TRACK_GRAIN:
        l->pitch=(int8_t)((int)key-7);
        mosaic_preview(slot,RADIO_CLOUD,0,0);
        break;
    default:
        mosaic_preview(slot,RADIO_DIRECT,(int)key-7,l->slices?key+1u:0u);
        break;
    }
}

static RTD_UI int mosaic_channel_surface(void)
{
    return ui_page==PG_FILTER || (ui_page==PG_PATTERN && (mosaic_patpage==PAT_MORPH || mosaic_patpage==PAT_MIX));
}

static RTD_UI int mosaic_grid_surface(void)
{
    return ui_page==PG_PATTERN && (mosaic_patpage==PAT_STEPS || mosaic_patpage==PAT_EUCLID);
}

static RTD_UI unsigned mosaic_surface_channel(void)
{
    int radio=ui_page==PG_DIAL?1:mosaic_grid_surface()?radio_memory->sequence_radio_focus:
        mosaic_channel_surface() && radio_memory->radio_focus;
    return radio?RADIO_INPUT:mosaic.slot;
}

static RTD_UI void mosaic_select_morph(unsigned slot,int turn)
{
    unsigned options=mosaic_morph_available(slot);
    unsigned dest=mosaic_morph_selected(slot);
    int direction=turn<0?-1:1;
    for(;turn;turn-=direction) {
        do dest=mosaic_wrap((int)dest+direction,MORPH_DEST_COUNT);
        while(!(options&(1u<<dest)));
    }
    mosaic_fx_routes(slot)->selected=(uint8_t)dest;
}

static RTD_UI int mosaic_select_page(int32_t step)
{
    if(ui_page==PG_FILTER) mosaic_fxpage=(uint8_t)mosaic_wrap(mosaic_fxpage+step,FX_COUNT);
    else if(mosaic_sampler_page(ui_page) && !mosaic_usb_view) mosaic_edit_open(step);
    else if(ui_page==PG_PATTERN && mosaic_patpage==PAT_MIX)
        mosaic_mix_page=(uint8_t)mosaic_wrap(mosaic_mix_page+step,MIX_COUNT);
    else return 0;
    ui_dirty=1;
    return 1;
}

static RTD_UI void mosaic_mix_shift(unsigned channel,int32_t turn)
{
    uint8_t *mute=channel==RADIO_INPUT?&mosaic.input.mute:&mosaic.layer[channel].mute;
    unsigned bit=1u<<channel;
    uint32_t lock=plat_lock();
    int state=*mute?-1:(radio_memory->solo_mask&bit)?1:0;
    state=mosaic_limit(state+(turn>0?1:-1),-1,1);
    *mute=state<0;
    if(state==1) radio_memory->solo_mask=(uint8_t)bit;
    else radio_memory->solo_mask&=(uint8_t)~bit;
    if(channel==RADIO_INPUT && state>=0) radio_monitor=1;
    plat_unlock(lock);
}

static RTD_UI void mosaic_mix_play(unsigned channel)
{
    if(channel==RADIO_INPUT) {
        if(radio_want || radio_demo_on) {
            radio_monitor^=1u;
            mosaic_home_changed();
        }
        else mosaic_tune(TUNE_RESUME);
        return;
    }
    if(radio_memory->arp[channel].notes) {
        mosaic_arp_clear(channel);
        return;
    }
    unsigned bit=1u<<channel;
    uint32_t key=plat_lock();
    if(radio_pattern) {
        int has_steps=0;
        for(unsigned i=0;i<RADIO_STEPS;i++) has_steps|=mosaic.layer[channel].hits[i];
        unsigned sequencer=mosaic_sequencer(channel);
        int sequenced=sequencer==SEQ_ORBIT?mosaic.orbit.head[channel].enabled:sequencer || has_steps;
        if(sequenced && (radio_memory->pattern_paused&bit)) {
            radio_memory->pattern_paused&=(uint8_t)~bit;
            plat_unlock(key);
            return;
        }
        if(sequenced) {
            radio_memory->pattern_paused|=(uint8_t)bit;
            if(radio_voices[channel].kind!=RADIO_STRETCH) radio_voices[channel].kind=0;
            else {
                if(stretch_test_slot==channel) {
                    stretch_test_slot=RADIO_SLOTS;
                    stretch_test_mask=0;
                }
                mosaic_stretch_cancel(channel);
            }
            plat_unlock(key);
            return;
        }
    }
    if(stretch_test_slot==channel) {
        stretch_test_slot=RADIO_SLOTS;
        stretch_test_mask=0;
    }
    plat_unlock(key);
    mosaic_fx_play(channel);
}

static const char *mosaic_shift_hint(void)
{
    if(radio_recording || mosaic_bank || mosaic_usb_view || radio_memory->usb_receiving) return "";
    switch(ui_page) {
    case PG_HOME: case PG_REGION:
        if(mosaic_browse_source(mosaic_source) ||
           (mosaic_source==SOURCE_APOREE && mosaic_focus[SOURCE_APOREE]<APOREE_CATALOG_COUNT) ||
           (mosaic_source==SOURCE_FAVORITES && (mosaic_fav_live || mosaic_bookmarked)))
            return "OCT+ SAVE:FAV";
        break;
    case PG_SYNTH: return "OCT-:SLICES/GAIN";
    case PG_GRAIN: return "OCT-:SCAN/WET";
    case PG_STRETCH: return "OCT- PLAY:TEST";
    case PG_FILTER:
        if(mosaic_fxpage==FX_ECHO) return "OCT-:SYNC/WIDTH";
        if(mosaic_fxpage==FX_PLATE) return "OCT-:RETURN/MOD";
        break;
    case PG_PATTERN:
        if(mosaic_patpage==PAT_ORBIT) return "OCT-:LENGTH/BPM";
        if(mosaic_patpage==PAT_STEPS || mosaic_patpage==PAT_EUCLID || mosaic_patpage==PAT_ENV) return "OCT- PLAY:ALL";
        if(mosaic_patpage==PAT_MIX) return "OCT-:MUTE/SOLO";
        if(mosaic_patpage==PAT_MORPH) return "OCT-:ROUTES";
        break;
    }
    return "";
}

static RTD_UI unsigned mosaic_shift_led(void)
{
    unsigned has_hint=*mosaic_shift_hint()!='\0';
    if(ui_page==PG_HOME || ui_page==PG_REGION)
        return RB(OCTDN)|(has_hint?RB(OCTUP):0u)|(plat_buttons()&RB(OCTUP)?RB(SAVE):0u);
    return has_hint?MOSAIC_SHIFT:0u;
}

static RTD_UI uint32_t mosaic_section_led(void)
{
    if(mosaic_sampler_page(ui_page)) return RB(EDIT);
    if(ui_page==PG_FILTER) return RB(FX);
    if(ui_page==PG_PATTERN) {
        if(mosaic_patpage==PAT_MIX) return RB(GLO);
        if(mosaic_patpage==PAT_MORPH) return RB(LFO);
        if(mosaic_patpage==PAT_ENV) return RB(ENV);
        if(mosaic_patpage==PAT_ARP) return RB(ARP);
        return RB(SEQ);
    }
    return RB(HOME);
}

static int stretch_radio_running(void) { return (radio_want && radio_mode==0) || radio_usb_live; }

/* The buttons that act on the page in view. Those that only lead to another page stay dark. */
static RTD_UI uint32_t mosaic_page_buttons(void)
{
    uint32_t b=mosaic_section_led()|mosaic_shift_led()|RB(SEL)|RB(PLAY);
    int track=mosaic_surface_channel()!=RADIO_INPUT;
    if(ui_page==PG_HOME || ui_page==PG_REGION || ui_page==PG_DIAL || mosaic_sampler_page(ui_page)) b|=RB(REC);
    if(mosaic_fine_trim_available()) b|=RB(OCTUP);
    if(ui_page==PG_STRETCH) b&=~RB(SEL);
    if(ui_page==PG_FILTER) {
        if(!track) b&=~RB(PLAY);
        if(!(mosaic_fxpage==FX_PLATE?plate_pcm!=0:
             mosaic_fxpage==FX_FILTER && track && radio_voices[mosaic.slot].kind==RADIO_DIRECT)) b&=~RB(SEL);
    }
    if(ui_page==PG_PATTERN) {
        if(mosaic_patpage==PAT_MIX) b|=RB(REC)|RB(OCTUP);      /* OCT+ REC: LIVE in the resample */
        if(mosaic_patpage==PAT_MORPH) b&=~RB(PLAY);
        if(mosaic_patpage==PAT_ENV) b&=~RB(SEL);
    }
    return b;
}

static RTD_UI int mosaic_play_led(void)
{
    if(!mosaic_page(ui_page) || radio_recording) return 0;
    if(ui_page==PG_PATTERN && mosaic_patpage!=PAT_MORPH && mosaic_patpage!=PAT_MIX && mosaic_patpage!=PAT_ARP)
        return mosaic_row_running(mosaic_surface_channel());
    if(ui_page==PG_HOME || ui_page==PG_REGION || mosaic_surface_channel()==RADIO_INPUT)
        return mosaic_receiving() && !mosaic_radio_muted();
    return mosaic_track_playing(mosaic.slot);
}

static RTD_UI void mosaic_edit_fx(RadioLayer *l,const int32_t *k,int shifted)
{
    unsigned channel=mosaic_surface_channel();
    switch(mosaic_fxpage) {
    case FX_FILTER:
        l->filter=(uint8_t)mosaic_limit(l->filter+k[0],0,3);
        l->cutoff=(uint8_t)mosaic_limit(l->cutoff+k[1],0,127);
        l->res=(uint8_t)mosaic_limit(l->res+k[2],0,127);break;
    case FX_ECHO:
        if(k[0] || k[1] || k[2] || k[3]) {
            EchoSettings echo=mosaic.echo;
            uint32_t key=plat_lock();
            if(shifted) {
                echo.ping=(uint8_t)mosaic_limit(echo.ping+k[0],0,1);
                echo.sync=(uint8_t)mosaic_limit(echo.sync+k[1],0,EF_ECHO_COMB);
                echo.width=(uint8_t)mosaic_limit(echo.width+k[2],0,100);
                echo.level=(uint8_t)mosaic_limit(echo.level+k[3],0,100);
            } else {
                unsigned send=(unsigned)mosaic_limit((int)mosaic_channel_base(channel,MORPH_DELAY)+k[0],0,100);
                if(channel==RADIO_INPUT) mosaic.radio_sends.delay=(uint8_t)send;
                else mosaic_echo_settings(l,send,mosaic_echo_time(l),mosaic_echo_feedback(l),mosaic_echo_tone(l));
                echo.time=(uint8_t)mosaic_limit(echo.time+k[1],0,100);
                echo.feedback=(uint8_t)mosaic_limit(echo.feedback+k[2],0,90);
                echo.tone=(int8_t)mosaic_limit(echo.tone+k[3],ECHO_TONE_MIN,ECHO_TONE_MAX);
            }
            if(shifted) mosaic.echo=echo;
            else if(k[1] || k[2] || k[3]) mosaic_echo_publish(echo);
            plat_unlock(key);
        }
        break;
    case FX_PLATE:
        if(!(k[0] || k[1] || k[2] || k[3])) break;
        if(shifted) {
            PlateShift shift=mosaic.plate_shift;
            shift.level=(uint8_t)mosaic_limit(shift.level+k[0],0,100);
            shift.tone=(uint8_t)mosaic_limit(shift.tone+k[1],0,100);
            shift.mod_depth=(uint8_t)mosaic_limit(shift.mod_depth+k[2],0,100);
            shift.delay_send=(uint8_t)mosaic_limit(shift.delay_send+k[3],0,100);
            uint32_t key=plat_lock();
            mosaic.plate_shift=shift;
            plat_unlock(key);
            break;
        }
        if(channel==RADIO_INPUT)
            mosaic.radio_sends.reverb=(uint8_t)mosaic_limit(mosaic.radio_sends.reverb+k[0],0,100);
        else l->room=(uint8_t)mosaic_limit(l->room+k[0],0,100);
        if(k[1] || k[2] || k[3]) {
            uint16_t config=mosaic.plate_config;
            unsigned decay=(unsigned)mosaic_limit((int)plate_setting(config,PLATE_DECAY)+k[1],0,PLATE_SETTING_MAX);
            unsigned damp=(unsigned)mosaic_limit((int)plate_setting(config,PLATE_DAMP)+k[2],0,PLATE_SETTING_MAX);
            unsigned pre=(unsigned)mosaic_limit((int)plate_setting(config,PLATE_PRE_MS)+k[3],0,PLATE_SETTING_MAX);
            uint32_t key=plat_lock();
            mosaic.plate_config=(uint16_t)(PLATE_CONFIGURED|(pre<<PLATE_PRE_MS)|(damp<<PLATE_DAMP)|decay);
            plat_unlock(key);
        }
        break;
    }
}
static RTD_UI void mosaic_edit_pattern(RadioLayer *l,const int32_t *k,int32_t turn,int shifted)
{
    unsigned i;
    switch(mosaic_patpage) {
    case PAT_STEPS:
        mosaic_edit_tempo(k[0]);
        if(mosaic_surface_channel()!=RADIO_INPUT)
            mosaic_hit=(uint8_t)mosaic_limit(mosaic_hit+k[1],0,l->slices);
        if(k[2] || k[3]) {
            unsigned channel=mosaic_surface_channel();
            unsigned length=(unsigned)mosaic_limit((int)mosaic_step_length(channel)+k[2],1,RADIO_STEPS);
            unsigned order=(unsigned)mosaic_limit((int)mosaic_step_order(channel)+k[3],0,STEP_ORDERS-1);
            uint32_t key=plat_lock();
            mosaic_steps_defaults(channel);
            mosaic.step_short[channel/2u]|=(uint8_t)((RADIO_STEPS-length)<<channel%2u*4u);
            mosaic.step_order|=(uint8_t)(order<<channel*2u);
            plat_unlock(key);
        }
        break;
    case PAT_EUCLID: {
        if(!(k[0] || k[1] || k[2] || k[3])) break;
        unsigned channel=mosaic_surface_channel();
        uint32_t key=plat_lock();
        if((k[0] || k[1] || k[2]) && (mosaic_sequencer(channel)==SEQ_CONT || !mosaic_channel_running(channel)))
            mosaic_set_sequencer(channel,SEQ_EUCLID);
        l->steps=(uint8_t)mosaic_limit(l->steps+k[0],1,16);
        l->pulses=(uint8_t)mosaic_limit(l->pulses+k[1],0,l->steps);
        l->rotation=(uint8_t)mosaic_wrap(l->rotation+k[2],l->steps);
        l->chance=(uint8_t)mosaic_limit(l->chance+k[3],0,100);
        plat_unlock(key);
        break;
    }
    case PAT_MIX:
        if(!shifted && mosaic_mix_page==MIX_FX) {
            for(i=0;i<=RADIO_INPUT;i++) if(k[i])
                mosaic.fx_send[i]=(uint8_t)mosaic_limit(mosaic.fx_send[i]+k[i],0,100);
            break;
        }
        for(i=0;i<RADIO_TRACKS;i++) {
            RadioLayer *mix=&mosaic.layer[i];
            if(!k[i]) continue;
            if(shifted) mosaic_mix_shift(i,k[i]);
            else if(mosaic_mix_page==MIX_PAN) mix->pan=(int8_t)mosaic_limit(mix->pan+k[i],-100,100);
            else mix->level=(uint8_t)mosaic_limit(mix->level+k[i],0,100);
        }
        if(k[RADIO_INPUT]) {
            int32_t delta=k[RADIO_INPUT];
            if(shifted) {
                mosaic_mix_shift(RADIO_INPUT,delta);
            } else if(mosaic_mix_page==MIX_PAN) {
                mosaic.input.pan=(int8_t)mosaic_limit(mosaic.input.pan+delta,-100,100);
            } else {
                mosaic.input.level=(uint8_t)mosaic_limit(mosaic.input.level+delta,0,100);
            }
        }
        break;
    case PAT_MORPH: {
        unsigned slot=mosaic_surface_channel();
        MorphRoutes *routes=mosaic_fx_routes(slot);
        uint32_t key=plat_lock();
        if(turn) mosaic_select_morph(slot,turn);
        unsigned dest=mosaic_morph_selected(slot);
        unsigned bit=1u<<dest;
        if(shifted) {
            l->morph=(uint8_t)mosaic_limit(l->morph+k[1],0,2);
            if(k[2]>0 && !(routes->mask&bit)) {
                if(dest!=MORPH_FINE) morph_live[slot][dest]=(uint16_t)(mosaic_channel_base(slot,dest)<<8);
                routes->mask|=(uint16_t)bit;
                routes->selected=(uint8_t)dest;
            } else if(k[2]<0) routes->mask&=(uint16_t)~bit;
            if(k[3]) l->grain_mix_side=(uint8_t)((l->grain_mix_side&~1u)|(k[3]>0));
        } else {
            if(k[2]) {
                unsigned seconds=(unsigned)mosaic_limit(*mosaic_morph_seconds(slot,dest)+k[2],2,120);
                mosaic_morph_resize(slot,dest,seconds);
            }
            uint8_t *curve=mosaic_morph_curve(slot,dest);
            *curve=(uint8_t)mosaic_limit(*curve+k[1],0,MORPH_CURVES-1);
            for(unsigned side=0;side<2;side++) {
                int value=(int)mosaic_morph_point(slot,side,dest)+k[side?3:0];
                mosaic_set_morph_point(slot,side,dest,(unsigned)mosaic_limit(value,0,mosaic_morph_max(dest)));
            }
        }
        plat_unlock(key);
        break;
    }
    default: {
        /* One more turn past the longest LEN is FULL. The first turn back leaves it. */
        uint8_t bit=(uint8_t)(1u<<mosaic.slot);
        int32_t turn_length=k[1];
        uint32_t key=plat_lock();
        if(mosaic.full_length&bit) {
            if(turn_length<0) mosaic.full_length&=(uint8_t)~bit;
            turn_length=0;
        } else if(turn_length>0 && l->length==800) mosaic.full_length|=bit;
        l->attack=(uint16_t)mosaic_limit(l->attack+k[0]*5,5,l->length-l->release);
        l->length=(uint16_t)mosaic_limit(l->length+turn_length*10,
            l->attack+l->release>80?l->attack+l->release:80,800);
        l->release=(uint16_t)mosaic_limit(l->release+k[2]*5,5,l->length-l->attack);
        plat_unlock(key);break;
    }
    }
}
/* A tap toggles a step. Holding its key puts PROB, REPEAT, GATE and RAND on the knobs,
 * for every step held at once. */
enum { STEP_TAP_MS=300 };
static RTD_UI int mosaic_step_keys(RadioLayer *layer,unsigned channel,uint32_t keys,uint32_t on,const int32_t *k)
{
    RadioMemory *m=radio_memory;
    uint32_t now=plat_ms();
    unsigned down=0,pressed=0;
    for(unsigned i=0;i<RADIO_STEPS;i++) {
        down|=(unsigned)(keys>>mosaic_white[i]&1u)<<i;
        pressed|=(unsigned)(on>>mosaic_white[i]&1u)<<i;
    }
    if(m->step_slot!=channel) {m->step_slot=(uint8_t)channel;m->step_held=0;}
    int tap=now-m->step_at<STEP_TAP_MS;
    if(!tap) m->step_keep|=m->step_held;
    unsigned released=m->step_held&~down&~m->step_keep;
    m->step_held&=(uint16_t)down;
    for(unsigned i=0;i<RADIO_STEPS;i++) {
        unsigned bit=1u<<i;
        if(released&bit && tap) layer->hits[i]=0;
        if(!(pressed&bit)) continue;
        m->step_keep&=(uint16_t)~bit;
        if(channel==RADIO_INPUT) {
            layer->hits[i]=layer->hits[i]?0u:9u;
            mosaic_row_touch(channel);
            continue;
        }
        if(!layer->hits[i]) {
            mosaic.step[channel][i]=(StepParam){0};
            layer->hits[i]=(uint8_t)(layer->slices && mosaic_hit?mosaic_hit:9u);
            m->step_keep|=(uint16_t)bit;
            mosaic_row_touch(channel);
        }
        m->step_held|=(uint16_t)bit;m->step_edit=(uint8_t)i;m->step_at=now;
    }
    if(!m->step_held) {
        if(m->step_show) ui_dirty=1;
        m->step_show=0;
        return 0;
    }
    if(!(m->step_held>>m->step_edit&1u)) m->step_edit=(uint8_t)__builtin_ctz(m->step_held);
    int turned=k[0] || k[1] || k[2] || k[3];
    if(!m->step_show && (turned || now-m->step_at>=STEP_TAP_MS)) {m->step_show=1;ui_dirty=1;}
    if(turned) {
        ui_dirty=1;
        m->step_keep|=m->step_held;
        uint32_t key=plat_lock();
        for(unsigned i=0;i<RADIO_STEPS;i++) if(m->step_held>>i&1u) {
            StepParam *p=&mosaic.step[channel][i];
            p->skip=(uint8_t)mosaic_limit(p->skip-k[0],0,STEP_SKIP_MAX);
            p->repeat=(uint8_t)mosaic_limit(p->repeat+k[1],0,STEP_REPEAT_MAX);
            p->gate=(uint8_t)mosaic_limit(p->gate+k[2],0,STEP_GATE_FULL);
            p->random=(uint8_t)mosaic_limit(p->random+k[3],0,STEP_RANDOM_MAX);
        }
        plat_unlock(key);
    }
    return 1;
}
static RTD_UI void mosaic_select_slot(int32_t step)
{
    unsigned slot;
    if(mosaic_channel_surface() || mosaic_grid_surface()) {
        uint8_t *focus=mosaic_grid_surface()?&radio_memory->sequence_radio_focus:&radio_memory->radio_focus;
        slot=mosaic_wrap((int)mosaic_surface_channel()+step,RADIO_SLOTS);
        *focus=slot==RADIO_INPUT;
        ui_dirty=1;
        if(slot==RADIO_INPUT) return;
    } else {
        radio_memory->radio_focus=0;
        slot=mosaic_wrap(mosaic.slot+step,RADIO_TRACKS);
    }
    if(slot!=mosaic.slot) {
        mosaic.slot=(uint8_t)slot;
        mosaic_hit=(uint8_t)mosaic_limit(mosaic_hit,0,mosaic.layer[slot].slices);
        mosaic_refresh_edit_slot();
    }
}
static RTD_UI void mosaic_stretch_set_quality(unsigned quality)
{
    if(quality==stretch_quality) return;
    stretch_quality=(uint8_t)quality;stretch_fft_ticks=stretch_read_ticks=0;
    if(quality==ST_AUTO) stretch_auto_reset();
    radio_dec_us=radio_dec_n=radio_dec_max=0;
    mosaic_stretch_probe_reset();
}
static RTD_UI void mosaic_clip_shift_update(int clip_shift)
{
    if(clip_shift && !mosaic_clip_shift) mosaic_auto_at_shift=mosaic.autoplay;
    if(!clip_shift && mosaic_clip_shift && mosaic_auto_at_shift!=mosaic.autoplay &&
       mosaic_preferences_save()) mosaic_notice("OPTIONS SAVE FAILED");
    mosaic_clip_shift=(uint8_t)clip_shift;
}
static RTD_UI int mosaic_home_knobs_visible(void)
{
    return radio_memory->home_knob_until && (int32_t)(radio_memory->home_knob_until-plat_ms())>0;
}

static RTD_UI void mosaic_home_knob_turn(int32_t *steps)
{
    if(!mosaic_home_knobs_visible()) memset(radio_memory->home_knob_steps,0,4);
    for(unsigned i=0;i<4;i++) {
        if(steps[i] && !radio_memory->home_knob_steps[i]) {
            radio_memory->home_knob_steps[i]=1;
            steps[i]+=steps[i]<0?1:-1;
        }
    }
    radio_memory->home_knob_until=plat_ms()+3000u;
}

static RTD_UI unsigned mosaic_scale_page(void)
{
    return mosaic_patpage==PAT_ARP?SCALE_ARP:mosaic_patpage==PAT_ORBIT?SCALE_ORBIT:
        mosaic_patpage==PAT_EUCLID?SCALE_EUCLID:mosaic_patpage==PAT_STEPS?SCALE_STEPS:SCALE_PAGES;
}

/* Subpages keep the SAVE_MENU USB state and never enter a REC menu. */
enum { SAVE_SAVE, SAVE_LOAD, SAVE_EDIT, SAVE_USB, SAVE_SCAN };   /* MIDI IN is last, with or without SCAN */
enum { EDIT_ROOT, EDIT_ACTION, EDIT_TARGET, EDIT_CONFIRM };
enum { CLEAR_SAMPLE, CLEAR_SEQUENCE, CLEAR_TRACK, RESET_SOUND, NEW_SCENE, EDIT_ACTIONS,
       REPLACE_SCENE=EDIT_ACTIONS };                         /* Only asks: it is not in the EDIT SCENE list */
static const char *const edit_actions[]={"CLEAR SAMPLE","CLEAR SEQUENCE","CLEAR TRACK","RESET SOUND","NEW SCENE","SAVE SCENE"};
static const char *const edit_rows[]={"STEPS 1","STEPS 2","STEPS 3","STEPS RADIO","ORBIT / ALL TRACKS"};
static const char *const edit_tracks[]={"TRACK 1","TRACK 2","TRACK 3"};

static unsigned mosaic_target_count(void)
{
    return radio_memory->edit_action==CLEAR_SEQUENCE?RADIO_TRACKS+2:RADIO_TRACKS;
}
static RTD_UI void mosaic_reset_track(unsigned slot)
{
    unsigned keep=~(1u<<slot);
    uint32_t key=plat_lock();
    mosaic_track_defaults(slot);
    mosaic_steps_defaults(slot);
    mosaic_set_engine(slot,TRACK_CLIP);
    mosaic.manual_gain&=keep;
    mosaic.fx_bypass&=keep;
    radio_memory->solo_mask&=keep;
    radio_memory->pattern_paused&=keep;
    radio_memory->morph_ready&=keep;
    morph_time[slot]=0;
    memset(morph_offsets[slot],0,sizeof morph_offsets[slot]);
    memset(&radio_voices[slot],0,sizeof radio_voices[slot]);
    radio_memory->arp[slot]=(MosaicArp){.rate=1,.gate=60};
    if(radio_memory->arp_key_slot==slot) radio_memory->arp_key_slot=RADIO_TRACKS;
    plat_unlock(key);
    if(slot==mosaic.slot) mosaic_refresh_edit_slot();
}
/* The take limits, CHOP and the sequence stay. */
static RTD_UI void mosaic_keep_sequence(RadioLayer *l,const RadioLayer *old)
{
    l->in=old->in;l->out=old->out;l->slices=old->slices;
    l->mode=old->mode;l->steps=old->steps;l->pulses=old->pulses;
    l->rotation=old->rotation;l->chance=old->chance;
    memcpy(l->hits,old->hits,sizeof l->hits);
}
/* Tracks, mixer and effects as in a new scene, with every take and sequence in place. */
static RTD_UI void mosaic_reset_sound(void)
{
    RadioScene old=mosaic;
    RadioMemory *m=radio_memory;
    for(unsigned i=0;i<RADIO_SLOTS;i++) mosaic_stretch_cancel(i);
    uint32_t key=plat_lock();
    mosaic_defaults();
    memcpy(mosaic.seq,old.seq,sizeof mosaic.seq);
    mosaic.live_favs=old.live_favs;mosaic.autoplay=old.autoplay;
    mosaic.bpm=old.bpm;mosaic.slot=old.slot;
    mosaic.full_length=old.full_length&(uint8_t)~15u;
    mosaic.orbit=old.orbit;
    memcpy(mosaic.scale,old.scale,sizeof mosaic.scale);
    memcpy(mosaic.step,old.step,sizeof mosaic.step);
    memcpy(mosaic.step_short,old.step_short,sizeof mosaic.step_short);
    mosaic.step_order=old.step_order;
    for(unsigned i=0;i<RADIO_SLOTS;i++) mosaic_keep_sequence(&mosaic.layer[i],&old.layer[i]);
    mosaic_keep_sequence(&mosaic.radio_fx.layer,&old.radio_fx.layer);
    memset(morph_time,0,sizeof morph_time);
    memset(morph_offsets,0,sizeof morph_offsets);
    memset(radio_voices,0,sizeof radio_voices);
    memset(m->radio_insert,0,sizeof m->radio_insert);
    m->morph_ready=m->solo_mask=m->plate_frozen=0;
    memset(stretch_ratios,1,sizeof stretch_ratios);
    plat_unlock(key);
    mosaic_dial_defaults(&m->dial);
    mosaic_grain_quality_set(GRAIN_FULL);
    mosaic_stretch_set_quality(ST_AUTO);
    mosaic_refresh_edit_slot();
}
static RTD_UI void mosaic_scene_notice(int rc,const char *done)
{
    mosaic_notice(rc?(volatile_take_bank?"RAM ONLY / USB EXPORT":"SCENE STORAGE ERROR"):done);
}
static RTD_UI void mosaic_scene_edit(uint32_t down,int turn)
{
    RadioMemory *m=radio_memory;
    unsigned page=m->edit_page;
    unsigned count=page==EDIT_ACTION?EDIT_ACTIONS:mosaic_target_count();
    if(!(down&(RB(HOME)|RB(SAVE)|RB(SEL)))) {
        if(turn) mosaic_bank_item=page==EDIT_CONFIRM?(turn>0):mosaic_wrap(mosaic_bank_item+turn,count);
        return;
    }
    if(!(down&(RB(HOME)|RB(SAVE)))) {
        if(page==EDIT_ACTION) {
            m->edit_action=mosaic_bank_item;
            if(m->edit_action>=RESET_SOUND) {
                m->edit_page=EDIT_CONFIRM;
                mosaic_bank_item=0;
            } else {
                mosaic_bank_item=mosaic.slot;
                m->edit_page=EDIT_TARGET;
            }
            return;
        }
        if(page==EDIT_TARGET) {
            m->edit_target=mosaic_bank_item;
            m->edit_page=EDIT_CONFIRM;
            mosaic_bank_item=0;
            return;
        }
        if(mosaic_bank_item) {
            unsigned target=m->edit_target;
            if(m->edit_action==REPLACE_SCENE) mosaic_scene_notice(mosaic_scene_save(),"SCENE SAVED");
            else if(m->edit_action==NEW_SCENE) {
                mosaic_reset_scene(NULL,0);
                mosaic_open(PG_HOME);
                mosaic_notice("NEW SCENE");
            } else if(m->edit_action==RESET_SOUND) {
                mosaic_reset_sound();
                mosaic_notice("SOUND RESET");
            } else if(m->edit_action==CLEAR_SEQUENCE) {
                uint32_t key=plat_lock();
                if(target>RADIO_INPUT) memset(mosaic.orbit.notes,0,sizeof mosaic.orbit.notes);
                else {
                    RadioLayer *layer=mosaic_fx_layer(target);
                    memset(layer->hits,0,sizeof layer->hits);
                    mosaic_steps_defaults(target);
                    if(target<RADIO_TRACKS) memset(mosaic.step[target],0,sizeof mosaic.step[target]);
                    if(target==RADIO_INPUT && layer->mode!=2) m->radio_gate_closed=0;
                }
                plat_unlock(key);
                mosaic_notice("SEQUENCE CLEARED");
            } else {
                mosaic_clear_sample(target);
                if(m->edit_action==CLEAR_TRACK) {
                    mosaic_reset_track(target);
                    mosaic_notice("TRACK CLEARED");
                } else mosaic_notice("SAMPLE CLEARED");
            }
            mosaic_bank=0;
            m->edit_page=EDIT_ROOT;
            return;
        }
    }
    if(m->edit_action==REPLACE_SCENE && page==EDIT_CONFIRM) {
        m->edit_page=EDIT_ROOT;
        mosaic_bank_item=SAVE_SAVE;
        return;
    }
    if(page==EDIT_CONFIRM && m->edit_action>=RESET_SOUND) page=EDIT_TARGET;
    m->edit_page=page-1;
    mosaic_bank_item=page==EDIT_CONFIRM?m->edit_target:page==EDIT_TARGET?m->edit_action:SAVE_EDIT;
}

static void mosaic_midi_off(unsigned key,unsigned only,int all);
static RTD_UI int mosaic_midi_split_toggle(void)
{
    uint32_t key=plat_lock();
    mosaic_midi_off(0,RADIO_TRACKS,1);               /* A held note would lose its release. */
    radio_memory->midi_split^=1u;
    plat_unlock(key);
    if(!rset_save()) return 0;
    radio_memory->midi_split^=1u;
    return -1;
}
static RTD_UI void mosaic_home_source(int algo)
{
    radio_memory->home_knob_until=0;
    unsigned current=0;
    while(current+1u<sizeof mosaic_home_sources && mosaic_home_sources[current]!=mosaic_source) current++;
    if(mosaic_source==SOURCE_DEMO) current=0;
    current=mosaic_wrap((int)current+algo,sizeof mosaic_home_sources);
    if(mosaic_home_sources[current]==SOURCE_USB && !mosaic_usb_host())
        current=mosaic_wrap((int)current+(algo<0?-1:1),sizeof mosaic_home_sources);
    mosaic_source=mosaic_home_sources[current];
    if(mosaic_source==SOURCE_FAVORITES) mosaic_fav_focus(0);
}
static RTD_UI void mosaic_home_play(void)
{
    radio_memory->home_resume=0;
    if((radio_want || radio_demo_on) && !radio_monitor) radio_monitor=1;
    else if(radio_want || radio_demo_on) {
        radio_demo_on=radio_want=ap_full_pending=0;radio_stop();mosaic_punch_reset();
    }
    else mosaic_tune(TUNE_RESUME);
}
#include "rtd_dial.c"
static RTD_UI int mosaic_controls(uint32_t now,uint32_t down,int32_t turn,int32_t algo,int32_t presets)
{
    RadioLayer *l;
    unsigned i,slot;
    uint32_t previous=mosaic_keys,keys=plat_keys(),on=keys&~previous;
    int32_t k[4];
    int shifted=(now&MOSAIC_SHIFT)!=0;
    int shift_edge=shifted!=mosaic_shift_down;
    mosaic_shift_down=(uint8_t)shifted;
    mosaic_keys=keys;
    if(radio_memory->live_scan) {
        if(down&RB(HOME)) {
            radio_net_stop();
            live_scan_finish("RADIO SCAN CANCELLED");
        }
        return 1;
    }
    int arp_here=ui_page==PG_PATTERN && mosaic_patpage==PAT_ARP;
    if((!arp_here || radio_recording) && radio_memory->arp_key_slot<RADIO_TRACKS)
        mosaic_arp_release_keys();
    if(radio_memory->usb_receiving) {
        if((int32_t)(plat_ms()-radio_memory->usb_until)>=0 || (down&RB(HOME))) {
            radio_memory->usb_receiving=0;
            mosaic_notice("USB TRANSFER CANCELLED");
        } else {
            radio_memory->chop.requested=0;
            radio_memory->punch.requested=PUNCH_OFF;
            return 1;
        }
    }
    mosaic_capture_event();
    if(!mosaic_page(ui_page) && !mosaic_bank) {
        if(ui_page==PG_PASS) {mosaic_clip_shift_update(0);return 0;}   /* its keys are its own: OCT- deletes, HOME goes back */
        if(down&RB(REC)) {mosaic_capture_button(now);return 1;}
        mosaic_clip_shift_update(0);
        if(down&RB(HOME)) {mosaic_open(PG_HOME);return 1;}
        if(down&RB(EDIT)) {mosaic_edit_open(1);return 1;}
        if(down&RB(GLO) && ui_page==PG_WIFI) {mosaic_open(PG_HOME);return 1;}
        return 0;
    }
    for(i=0;i<4;i++) k[i]=mosaic_limit(plat_enc(EN_K1+i),-128,128);
    turn=mosaic_limit(turn,-128,128);algo=mosaic_limit(algo,-128,128);presets=mosaic_limit(presets,-128,128);
    if((ui_page==PG_HOME || ui_page==PG_REGION || ui_page==PG_DIAL || ui_page==PG_FILTER ||
        (ui_page==PG_PATTERN && mosaic_patpage==PAT_MIX) ||
        (mosaic_sampler_page(ui_page) && !radio_recording && radio_want)) &&
       (down || shift_edge || turn || algo || presets || k[0] || k[1] || k[2] || k[3]))
        ui_dirty=1;
    if(!radio_recording) {
        int track_select=ui_page!=PG_HOME && ui_page!=PG_REGION && ui_page!=PG_DIAL;
#ifdef PLAT_HOST
        track_select|=mosaic_source==SOURCE_DEMO;
#endif
        if(presets && track_select && !mosaic_bank) mosaic_select_slot(presets);
    }
    mosaic_clip_shift_update(ui_page==PG_SYNTH && mosaic_shift_options(now));
    slot=mosaic.slot;l=&mosaic.layer[slot];
    if(radio_recording) {
        if(k[3]) radio_monitor=k[3]>0;
        if(down&RB(REC)) mosaic_capture_button(now);
        return 1;
    }
    if(!mosaic_bank && (down&RB(SAVE))) {
        if((now&RB(OCTUP)) && (ui_page==PG_HOME || ui_page==PG_REGION)) mosaic_favorite_toggle();
        else {
            mosaic_bank=SAVE_MENU;
            mosaic_bank_item=0;
            radio_memory->edit_page=EDIT_ROOT;
            mosaic_notice_until=plat_ms();
        }
        return 1;
    }
    if(mosaic_bank==SAVE_MENU && radio_memory->edit_page) {
        if(down || turn) {
            /* Only a fresh SEL edge may confirm. Ignore rotation while SEL is held. */
            mosaic_scene_edit(down,(now&RB(SEL))?0:turn);
            ui_dirty=1;
        }
        return 1;
    }
    if(mosaic_bank>=RESAMPLE_MENU) {
        int resample=mosaic_bank==RESAMPLE_MENU;
        if(mosaic_bank!=REPLACE_MENU && turn)
            mosaic_bank_item=(uint8_t)mosaic_wrap(mosaic_bank_item+turn,RADIO_TRACKS+resample);
        if(down&~(RB(SEL)|RB(REC))) {
            mosaic_bank=0;
            ui_dirty=1;
            down&=RB(EDIT)|RB(FX)|RB(GLO)|RB(SEQ)|RB(LFO)|RB(ENV)|RB(ARP);
            if(!down) return 1;
        } else {
            if(down) {
                if(resample && mosaic_bank_item==RADIO_TRACKS) {
                    if(down&RB(SEL)) radio_memory->resample_live^=1u;
                }
                else mosaic_capture_button(0);
            }
            return 1;
        }
    }
    if((down&RB(GLO)) && shifted) {ui_page_set(PG_WIFI);return 1;}
    if(mosaic_bank) {
        unsigned midi_item=SAVE_SCAN+live_scan_needed(),action_count=midi_item+1u;
        if(down || turn) ui_dirty=1;
        if(turn) mosaic_bank_item=(uint8_t)mosaic_wrap(mosaic_bank_item+turn,action_count);
        if((down&RB(SEL)) && mosaic_bank_item<action_count) {
            int rc=0;
            if(mosaic_bank_item==SAVE_SAVE) {
                if(plat_store_size(OBJ_SCENE)>0) {   /* There is room for one: ask before replacing it */
                    radio_memory->edit_action=REPLACE_SCENE;
                    radio_memory->edit_page=EDIT_CONFIRM;
                    mosaic_bank_item=0;
                    return 1;
                }
                rc=mosaic_scene_save();
            }
            else if(mosaic_bank_item==SAVE_LOAD) {
#ifdef PLAT_WEB
                if(plat_store_size(OBJ_SCENE)<0) {
                    mosaic_bank=0;
                    mosaic_load_browser_demo();
                    return 1;
                }
#endif
                uint8_t favorites=mosaic.live_favs;
                rc=mosaic_scene_load(0);
                mosaic.live_favs=favorites;
                if(!rc) mosaic_refresh_edit_slot();
            }
            else if(mosaic_bank_item==SAVE_USB) {
                mosaic_open(PG_SYNTH);mosaic_usb_view=1;mosaic_notice("USB AUDIO / PRESS REC");
                return 1;
            } else if(mosaic_bank_item==SAVE_EDIT) {
                radio_memory->edit_page=EDIT_ACTION;
                mosaic_bank_item=0;
                return 1;
            } else if(mosaic_bank_item==midi_item) {
                if(mosaic_midi_split_toggle()) mosaic_notice("SAVE FAILED");
                return 1;
            } else {
                mosaic_open(PG_HOME);
                live_scan_start();
                return 1;
            }
            mosaic_scene_notice(rc,mosaic_bank_item==SAVE_SAVE?"SCENE SAVED":"SCENE LOADED");
            mosaic_bank=0;
        }
        if(down&RB(HOME)) mosaic_bank=0;
        return 1;
    }
    if(down&RB(REC)) {
        if((now&RB(OCTUP)) && !shifted && ui_page==PG_PATTERN && mosaic_patpage==PAT_MIX) {
            radio_memory->resample_live^=1u;
            mosaic_notice(mosaic_resample_radio_label());
        } else mosaic_capture_button(now);
        return 1;
    }
    if(down&RB(HOME)) {
        /* HOME pages: the globe and DIAL. From elsewhere, back to the one in use. */
        int home=ui_page==PG_HOME || ui_page==PG_REGION;
        mosaic_open(home || (ui_page!=PG_DIAL && radio_memory->dial.on)?PG_DIAL:PG_HOME);
        return 1;
    }
    if(down&RB(EDIT)) {
        mosaic_edit_open(1);return 1;
    }
    if(down&RB(FX)) {
        if(ui_page==PG_FILTER) mosaic_fxpage=(mosaic_fxpage+1u)%FX_COUNT;
        else {mosaic_fxpage=FX_FILTER;mosaic_open(PG_FILTER);}
        return 1;
    }
    if(down&(RB(SEQ)|RB(GLO)|RB(LFO)|RB(ENV)|RB(ARP))) {
        if(down&RB(GLO)) {
            mosaic_mix_page=ui_page==PG_PATTERN && mosaic_patpage==PAT_MIX?
                (mosaic_mix_page+1u)%MIX_COUNT:MIX_LEVEL;
            mosaic_patpage=PAT_MIX;
        } else if(down&RB(LFO)) {
            if(ui_page==PG_PATTERN && mosaic_patpage==PAT_MORPH) {
                uint32_t key=plat_lock();
                mosaic_select_morph(mosaic_surface_channel(),1);
                plat_unlock(key);
            }
            mosaic_patpage=PAT_MORPH;
        }
        else if(down&RB(ENV)) mosaic_patpage=PAT_ENV;
        else if(down&RB(ARP)) mosaic_patpage=PAT_ARP;
        else if(ui_page==PG_PATTERN && mosaic_patpage==PAT_STEPS) mosaic_patpage=PAT_EUCLID;
        else if(ui_page==PG_PATTERN && mosaic_patpage==PAT_EUCLID && (down&RB(SEQ))) mosaic_patpage=PAT_ORBIT;
        else mosaic_patpage=PAT_STEPS;
        mosaic_open(PG_PATTERN);return 1;
    }
    if(ui_page==PG_PATTERN) {
        unsigned page=mosaic_scale_page();
        if(page<SCALE_PAGES && turn) {
            uint32_t lock=plat_lock();
            mosaic.scale[page]=(uint8_t)mosaic_wrap(mosaic.scale[page]+turn,SCALE_COUNT);
            if(page==SCALE_ARP) for(unsigned track=0;track<RADIO_TRACKS;track++) {
                radio_memory->arp[track].index=0;
                radio_memory->arp[track].wait=0;
            }
            plat_unlock(lock);
            ui_dirty=1;
        }
    }
    if(ui_page==PG_DIAL) {
        mosaic_dial_controls(k,turn,algo,down,keys,on);
        return 1;
    }
    if(turn && mosaic_select_page(turn)) turn=0;
    if(ui_page==PG_HOME || ui_page==PG_REGION) {
        if(algo) {
            mosaic_home_source(algo);
        }
        if(!shifted && mosaic_source!=SOURCE_DEMO && (k[0] || k[1] || k[2] || k[3]))
            mosaic_home_knob_turn(k);
        if(presets && (mosaic_source==SOURCE_LIVE || mosaic_source==SOURCE_WORLD)) mosaic_live_filter(mosaic_source,presets);
        if(mosaic_source==SOURCE_APOREE) {
            if(presets) ap_theme_filter=(uint8_t)mosaic_wrap(ap_theme_filter+presets,AP_THEME_COUNT);
            if(k[0]) ap_length_filter=(uint8_t)mosaic_wrap(ap_length_filter+k[0],AP_LENGTH_COUNT);
            if(k[1]) radio_memory->ap_region=(uint8_t)mosaic_wrap(radio_memory->ap_region+k[1],AP_REGION_COUNT);
            if(k[2]) radio_memory->ap_end=(uint8_t)mosaic_wrap(radio_memory->ap_end+k[2],AP_END_COUNT);
            if(k[3]) radio_memory->ap_fade=(uint8_t)mosaic_wrap(radio_memory->ap_fade+k[3],AP_FADE_COUNT);
            if((presets || k[0] || k[1]) && !mosaic_catalog_matches(mosaic_focus[SOURCE_APOREE])) {
                mosaic_aporee_focus(1);
                if(!mosaic_catalog_matches(mosaic_focus[SOURCE_APOREE])) mosaic_notice("NO SOUNDSCAPE MATCH");
            }
        } else if(mosaic_source!=SOURCE_DEMO) {
            if(k[0]) mosaic.input.level=(uint8_t)mosaic_limit(mosaic.input.level+k[0],0,100);
            if(k[1]) mosaic.input.pan=(int8_t)mosaic_limit(mosaic.input.pan+k[1],-100,100);
            if(k[2]) mosaic.fx_send[RADIO_INPUT]=(uint8_t)mosaic_limit(mosaic.fx_send[RADIO_INPUT]+k[2],0,100);
            if(k[3]) {
                radio_monitor=k[3]>0;
                mosaic_home_changed();
            }
        }
        if(turn) {
            if(mosaic_browse_source(mosaic_source)) mosaic_live_focus(mosaic_source,turn);
            else if(mosaic_source==SOURCE_APOREE) mosaic_aporee_focus(turn);
            else if(mosaic_source==SOURCE_DEMO)
                mosaic_focus[SOURCE_DEMO]=mosaic_wrap(mosaic_focus[SOURCE_DEMO]+turn,3u);
            else if(mosaic_source==SOURCE_FAVORITES) mosaic_fav_focus(turn);
        }
        if(down&RB(SEL)) mosaic_tune(mosaic_source==SOURCE_APOREE && shifted?TUNE_RANDOM:TUNE_SELECT);
        if(down&RB(PLAY)) {
            mosaic_home_play();
        }
        if(algo || turn || (presets && mosaic_browse_source(mosaic_source)) || (down&(RB(PLAY)|RB(SEL)))) {
            radio_memory->home_resume=0;
            if(mosaic_source!=SOURCE_DEMO) mosaic_home_changed();
        }
    } else if(ui_page==PG_SYNTH) {
        mosaic_edit_clip(l,k,mosaic_clip_shift,mosaic_fine_trim(now));
        if(down&RB(SEL)) {
            if(mosaic_clip_shift) mosaic.manual_gain^=1u<<slot;
            else mosaic.fx_bypass^=1u<<slot;
        }
        if(down&RB(PLAY)) mosaic_sampler_play(slot,RADIO_DIRECT);
        for(i=0;i<NKEYS;i++) if(on>>i&1u) mosaic_preview(slot,RADIO_DIRECT,(int)i-7,l->slices?i+1u:0u);
    } else if(ui_page==PG_STRETCH) {
        if(!shifted) {
            if(radio_voices[slot].kind!=RADIO_STRETCH) stretch_ratios[slot]=(uint8_t)mosaic_limit(stretch_ratios[slot]+k[0],0,2);
            if(k[1]) mosaic_stretch_set_quality(mosaic_limit(stretch_quality+k[1],ST_AUTO,ST_16K_ECO));
            mosaic.stretch_pitch[slot].notes=(int8_t)mosaic_limit(mosaic.stretch_pitch[slot].notes+k[2],-ST_NOTE_LIMIT,ST_NOTE_LIMIT);
            mosaic.stretch_pitch[slot].cents=(int16_t)mosaic_limit(mosaic.stretch_pitch[slot].cents+k[3],-ST_CENT_LIMIT,ST_CENT_LIMIT);
        }
        if(down&RB(PLAY)) mosaic_stretch_play(slot,shifted);
    } else if(ui_page==PG_GRAIN || ui_page==PG_FILTER) {
        if(ui_page==PG_FILTER) {
            mosaic_edit_fx(mosaic_fx_layer(mosaic_surface_channel()),k,mosaic_fx_shift(now));
            if(mosaic_fxpage==FX_PLATE && plate_pcm && (down&RB(SEL)))
                radio_memory->plate_frozen^=1u;
            if(mosaic_surface_channel()!=RADIO_INPUT && mosaic_fxpage==FX_FILTER &&
               radio_voices[slot].kind==RADIO_DIRECT && (down&RB(SEL)))
                mosaic.fx_bypass^=(uint8_t)(1u<<slot);
        }
        else if(shifted) {
            if(k[0]) {
                unsigned index=(unsigned)mosaic_limit((int)mosaic_scan_index(l)+k[0],0,(int)sizeof grain_rates-1);
                l->grain_scan=(uint8_t)((l->grain_scan&~(GRAIN_SCAN_MASK-1u))|((index+1u)<<1));
            }
            if(k[1]) {
                unsigned dry=(unsigned)mosaic_limit((int)(l->grain_mix_side>>1)-k[1],0,100);
                l->grain_mix_side=(uint8_t)(mosaic_morph_side(l)|(dry<<1));
            }
            if(k[2]) {
                unsigned interval=(unsigned)mosaic_limit((int)mosaic_grain_interval(l)+k[2],0,GRAIN_INTERVAL_MAX);
                l->grain_scan=(uint8_t)((l->grain_scan&GRAIN_SCAN_MASK)|(interval<<GRAIN_INTERVAL_BITS));
            }
            if(k[3]) {
                static const uint8_t qualities[]={GRAIN_ECO,GRAIN_AUTO,GRAIN_FULL};
                int position=grain_quality==GRAIN_ECO?0:grain_quality==GRAIN_AUTO?1:2;
                mosaic_grain_quality_set(qualities[mosaic_limit(position+k[3],0,2)]);
            }
        } else mosaic_edit_grain(l,k);
        if((down&RB(SEL)) && ui_page==PG_GRAIN) l->grain_scan^=1u;
        if(down&RB(PLAY)) {
            if(ui_page==PG_GRAIN) mosaic_sampler_play(slot,RADIO_CLOUD);
            else if(mosaic_surface_channel()!=RADIO_INPUT) mosaic_fx_play(slot);
        }
        for(i=0;i<NKEYS;i++) if(on>>i&1u) {
            if(ui_page==PG_FILTER) {if(mosaic_surface_channel()!=RADIO_INPUT) mosaic_fx_key(slot,i);}
            else {
                l->pitch=(int8_t)((int)i-7);
                mosaic_preview(slot,RADIO_CLOUD,0,0);
            }
        }
    } else if(mosaic_patpage==PAT_ARP) {
        mosaic_edit_arp(keys,on,previous,down,k);
    } else if(mosaic_patpage==PAT_ORBIT) {
        mosaic_edit_orbit(k,algo,shifted,down,on);
        if(down&RB(PLAY)) {
            if(shifted) mosaic_pattern_set(!radio_pattern);
            else mosaic_row_play(slot);
        }
    } else {
        unsigned channel=mosaic_surface_channel();
        RadioLayer *layer=mosaic_fx_layer(channel);
        if(mosaic_patpage==PAT_STEPS && mosaic_step_keys(layer,channel,keys,on,k)) memset(k,0,sizeof k);
        mosaic_edit_pattern(layer,k,turn,shifted);
        if(down&RB(PLAY)) {
            if(mosaic_patpage==PAT_MIX) mosaic_mix_play(channel);
            else if(mosaic_patpage!=PAT_MORPH) {
                if(shifted) mosaic_pattern_set(!radio_pattern);
                else mosaic_row_play(channel);
            }
        }
        if(down&RB(SEL)) {
            switch(mosaic_patpage) {
            case PAT_STEPS:mosaic_scene_demo();break;
            case PAT_EUCLID:
                mosaic_set_sequencer(channel,channel==RADIO_INPUT?(layer->mode==SEQ_EUCLID?SEQ_STEPS:SEQ_EUCLID):
                    mosaic_sequencer(channel)==SEQ_ORBIT?SEQ_EUCLID:(unsigned)(layer->mode+1)%SEQ_ORBIT);
                break;
            case PAT_MIX:
                if(shifted && radio_memory->solo_mask) radio_memory->solo_mask=0;
                else if(!shifted && mosaic_mix_page==MIX_FX)
                    mosaic.fx_bypass^=(uint8_t)(1u<<channel);
                else {
                    uint8_t *mute=channel==RADIO_INPUT?&mosaic.input.mute:&l->mute;
                    *mute^=1u;
                    radio_memory->solo_mask&=(uint8_t)~(1u<<channel);
                }
                break;
            case PAT_MORPH: {
                unsigned channel=mosaic_surface_channel();
                unsigned dest=mosaic_morph_selected(channel);
                unsigned side=mosaic_morph_side(mosaic_fx_layer(channel));
                uint32_t key=plat_lock();
                mosaic_set_morph_point(channel,side,dest,mosaic_channel_base(channel,dest));
                plat_unlock(key);
                mosaic_notice(side?"POINT B CAPTURED":"POINT A CAPTURED");
                break;
            }
            default:break;
            }
        }
        if(mosaic_patpage!=PAT_STEPS) {
            for(i=0;i<NKEYS;i++) if(on>>i&1u) {
                if(channel==RADIO_INPUT) continue;
                if(mosaic_patpage==PAT_MIX) mosaic_fx_key(slot,i);
                else {
                    l->pitch=(int8_t)((int)i-7);
                    mosaic_preview(slot,RADIO_CLOUD,0,0);
                }
            }
        }
    }
    return 1;
}
