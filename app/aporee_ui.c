/* SPDX-License-Identifier: MPL-2.0 */
#include "aporee.h"
#include "fastmath.h"
#include "regions.h"
#include "field_fav.c"
static void ui_page_set(int pg);
static field_favs_t *ap_favs;
static int ap_fav_cursor;
static uint8_t ap_fav_status, ap_recalled;
static uint32_t ap_fav_until;
static void ap_fav_notice(unsigned status)
{
    ap_fav_status=(uint8_t)status;ap_fav_until=plat_ms()+3500u;
}
static void ap_fav_close(void) {free(ap_favs);ap_favs=0;}
static void ap_fav_load(void)
{
    int n=plat_store_size(OBJ_FAV);
    if(n<8 || n>(int)sizeof *ap_favs ||
       plat_store_load(OBJ_FAV,ap_favs,sizeof *ap_favs)!=n || !field_favs_valid(ap_favs,n))
        field_favs_clear(ap_favs);
}
static int ap_fav_open(void)
{
    if(!ap_favs) ap_favs=malloc(sizeof *ap_favs);
    if(!ap_favs) {ap_fav_notice(7);return 0;}
    ap_fav_load();ap_fav_cursor=0;return 1;
}
static uint16_t ap_active_region, ap_browse_country, ap_browse_pick;
static uint8_t ap_browse_level;
static int ap_browse_cursor, ap_browse_top;
static int ap_player_page(void) {return ap_active_region?PG_REGION:PG_HOME;}
static void ui_cell(int slot,uint32_t x,uint32_t y,const char *knob,const char *label,const char *value,int hi)
{
    (void)slot;
    cv_begin(112,44,hi?K_PANEL:K_BG);
    cv_text(6,2,&FONT_XS,label,K_DIM);
    cv_text(90,2,&FONT_XS,knob,K_LINE);
    cv_text(6,22,&FONT_S,value,K_TEXT); cv_blit(x,y);
}
static char play_url[512];
static uint8_t radio_want = 1, ap_pending = 1, ap_fetching, ap_info;
static uint8_t ap_full_pending;
static uint32_t ap_retry, ap_play_at;
static ap_track_t ap_now __attribute__((section(".pool")));
static float globe_lat, globe_lon, globe_zoom;
static uint8_t ap_globe_valid;
static int32_t ap_globe_lat, ap_globe_lon;
static uint8_t ap_globe_has_sound;
#ifdef PLAT_HOST
static unsigned ap_test_globe_draws;
#endif
/* Index zero is the upstream Aporee player. Station metadata stays in ROM. */
static const struct {
    const char *title, *place, *url;
    int32_t lat, lon;
    uint16_t kbps;
} live_stations[] = {
    {"WFMU", "Jersey City, US", "https://stream0.wfmu.org/freeform-128k", 407177, -740434, 128},
    {"Deutschlandfunk", "Cologne, DE", "https://st01.sslstream.dlf.de/dlf/01/128/mp3/stream.mp3?aggregator=web", 509375, 69604, 128},
    {"FIP", "Paris, FR", "https://icecast.radiofrance.fr/fip-midfi.mp3?id=openapi", 488566, 23522, 128},
    {"WFMU 32K", "Jersey City, US", "https://stream0.wfmu.org/freeform-32k.mp3", 407177, -740434, 32},
    {"Radio Paradise", "California, US", "https://stream.radioparadise.com/mp3-192", 393092, -1237995, 192},
};
enum { LIVE_COUNT = sizeof live_stations / sizeof live_stations[0] };
static unsigned live_station, live_focus;
_Static_assert(((1u<<LIVE_COUNT)-1u)<=LIVE_FAV_MASK,"live favorites mask");
static const char *mosaic_quality_live_url(unsigned station);
static int mosaic_quality_allowed(const char *url);
static void mosaic_quality_prepare(const char *url);
static void mosaic_quality_reject_aporee(void);
static void mosaic_quality_reject_pending(void);
static int mosaic_soundscape_loop(void);
static void mosaic_soundscape_end(void);


static void live_tune(unsigned station)
{
    unsigned i = station - 1u;
    const char *url=mosaic_quality_live_url(i);
    if(!url) return;
    if (!(sam_active && sam_usb)) sam_finish();
    radio_stop();
    ap_audio_ended = 0;
    live_station = live_focus = station;
    ap_info = ap_pending = ap_recalled = radio_unplayable = 0;
    memset(&ap_now, 0, sizeof ap_now);
    w_cpy(ap_now.title, live_stations[i].title, sizeof ap_now.title);
    w_cpy(ap_now.place, live_stations[i].place, sizeof ap_now.place);
    w_cpy(ap_now.url, url, sizeof ap_now.url);
    mosaic_quality_prepare(url);
    ap_now.lat = live_stations[i].lat;
    ap_now.lon = live_stations[i].lon;
    w_cpy(play_url, ap_now.url, sizeof play_url);
    radio_url = play_url;
    radio_want = 1;
    ap_play_at = plat_ms();
    if (wifi_st == WS_OFF) wifi_power(1);
}
static void live_step(int32_t delta)
{
    if (delta) {
        int next = ((int)live_focus - 1 + delta % LIVE_COUNT) % LIVE_COUNT;
        unsigned station = (unsigned)(next < 0 ? next + LIVE_COUNT : next) + 1u;
        live_focus = station;
        ui_dirty = 1;
    }
}
static int sel_valid(void) { return 1; }
static void ap_remember(void) { rset.playing = radio_want; rset_save(); }
static void ap_near_toggle(void)
{
    uint8_t was=rset.rsv;int32_t lat=rset.near_lat,lon=rset.near_lon;
    if(!was && (!play_url[0] || ap_pending || ap_fetching)) {ap_fav_notice(4);return;}
    rset.rsv=was?0:1;
    if(rset.rsv) {rset.near_lat=ap_now.lat;rset.near_lon=ap_now.lon;}
    if(plat_store_save(OBJ_RADIO,&rset,sizeof rset)) {
        rset.rsv=was;rset.near_lat=lat;rset.near_lon=lon;ap_fav_notice(5);
    }
}
static void ap_near_leave(void)
{
    if(rset.rsv) {rset.rsv=0;rset_save();}
}
static void ap_shuffle(void)
{
    mosaic_punch_reset();
    if(!(sam_active && sam_usb)) sam_finish();
    ap_recalled=0;
    live_station=0;
    ap_full_pending = 0;
    ap_pending = 1; ap_retry = plat_ms(); radio_want = 1;
    if (wifi_st == WS_OFF) wifi_power(1);
    radio_stop(); play_url[0] = 0;
}
static void sel_turn(int level, int32_t d)
{
    if (level != 3 || !d) return;
    if (live_focus) live_step(d);
}
static void radio_toggle(void)
{
    radio_want = !radio_want;
    if (!radio_want) {if(!(sam_active && sam_usb)) sam_finish();radio_stop();}
    else { if (wifi_st == WS_OFF) wifi_power(1); if (!play_url[0]) ap_pending = 1; }
    ap_remember();
}
static void radio_ui_restore(void) { radio_want = rset.playing; ap_pending = 1; }
static void radio_ui_service(void)
{
    uint32_t now = plat_ms();
    mosaic_quality_reject_pending();
    if (ap_audio_ended) {
        ap_audio_ended = 0;
        if(mosaic_soundscape_loop()) return;
        if (radio_want && !live_station && !ap_recalled) ap_shuffle();
        if (radio_want && live_station) ap_play_at = now + 15000u;
        else if(ap_recalled) radio_want=0;
    }
    if (ap_fetching && ap_state != AP_BUSY) {
        ap_fetching = 0;
        if (live_station) return; /* Discard an Aporee lookup left in flight. */
        if (ap_state == AP_DONE && !ap_pending && !ap_recalled) {
            if(!mosaic_quality_allowed(ap_track.url) && !radio_recording) {
                mosaic_quality_reject_aporee();
                return;
            }
            ap_now = ap_track;
            mosaic_quality_prepare(ap_now.url);
            w_cpy(play_url, ap_now.url, sizeof play_url);
            radio_url = play_url; radio_unplayable = 0;
            ap_play_at = now; /* static globe: audio can start fetching immediately */
        } else if (ap_state == AP_ERROR && !ap_recalled) { ap_pending = 1; ap_retry = now + 15000; }
    }
    if (radio_want && ap_pending && !ap_fetching && wifi_st == WS_CONNECTED && (int32_t)(now-ap_retry) >= 0) {
        if (radio_st != RS_OFF) radio_stop();
        if (!radio_net_running()) {
            int rc = ap_full_pending ? ap_start_full() :
                rset.rsv ? ap_start_near(rset.near_lat,rset.near_lon) : ap_start(ap_active_region);
            if (!rc) { ap_fetching = 1; ap_pending = ap_full_pending = 0; }
        }
    }
    if (radio_want && play_url[0] && !ap_fetching && !ap_pending && wifi_st == WS_CONNECTED &&
        !radio_net_running() && (int32_t)(now-ap_play_at) >= 0 &&
        (radio_st == RS_OFF || radio_st == RS_ERROR)) {
        radio_url = play_url; radio_play(!live_station && ap_recalled ? 4 : 0); ap_play_at = now + 15000;
    }
    if (!radio_want && radio_st != RS_OFF) radio_stop();
}
static void ap_fav_save(void)
{
    int result;
    /* While changing sounds the old credits remain visible, but no longer
     * describe the recording being requested. Do not bookmark them. */
    if(!play_url[0] || ap_fetching || ap_pending || strcmp(play_url,ap_now.url)) {ap_fav_notice(4);return;}
    if(!ap_fav_open()) return;
    result=field_favs_add(ap_favs,&ap_now);
    if(!result) result=plat_store_save(OBJ_FAV,ap_favs,8u+ap_favs->used)?-4:0;
    ap_fav_notice(result==0?1:result==-2?2:result==-1?3:result==-4?5:4);
    ap_fav_close();
}
static void ap_fav_play(void)
{
    if(!ap_favs || !ap_favs->count) return;
    radio_stop();ap_audio_ended=0;live_station=live_focus=0;
    field_favs_read(ap_favs,(unsigned)ap_fav_cursor,&ap_now);
    mosaic_quality_prepare(ap_now.url);
    w_cpy(play_url,ap_now.url,sizeof play_url);radio_url=play_url;
    ap_pending=0;ap_recalled=1;radio_want=1;ap_play_at=plat_ms();radio_unplayable=0;ap_info=0;
    /* An in-flight metadata request must relinquish its network task before
     * playback. ap_recalled prevents its result replacing this bookmark. */
    if(wifi_st==WS_OFF) wifi_power(1);
    ui_page_set(ap_player_page());
}
/* Coarse original outlines, latitude/longitude degrees. No map tiles or texture memory. */
static const int16_t ap_coasts[][2] = {
 {70,-165},{60,-140},{55,-130},{48,-124},{32,-117},{22,-105},{15,-92},{9,-79},{20,-87},{25,-81},{30,-81},{45,-65},{52,-55},{60,-65},{70,-85},{72,-120},{70,-165},{999,0},
 {10,-79},{8,-61},{-5,-35},{-23,-43},{-40,-64},{-55,-68},{-40,-74},{-15,-80},{10,-79},{999,0},
 {60,-45},{65,-52},{80,-65},{83,-35},{70,-20},{60,-45},{999,0},
 {36,-10},{44,-9},{50,-5},{58,5},{70,25},{70,60},{75,100},{65,180},{50,160},{40,140},{35,130},{22,120},{10,105},{2,103},{20,95},{8,77},{25,65},{12,44},{30,35},{36,20},{36,-10},{999,0},
 {36,-6},{32,-17},{15,-17},{5,-5},{5,10},{-5,12},{-25,15},{-35,20},{-25,33},{-10,40},{10,50},{12,44},{30,35},{32,20},{36,-6},{999,0},
 {-12,130},{-14,142},{-25,153},{-38,146},{-35,116},{-22,113},{-12,130},{999,0},
 {-34,173},{-41,176},{-47,167},{-40,172},{-34,173},{999,0},
 {50,-5},{59,-3},{58,-7},{50,-5},{999,0},{31,131},{36,138},{45,142},{40,140},{31,131}
};
static int ap_project(float lat, float lon, int *x, int *y)
{
    float a=lat*(FM_PI/180), d=(lon-globe_lon)*(FM_PI/180), b=globe_lat*(FM_PI/180);
    float z=fm_sinf(b)*fm_sinf(a)+fm_cosf(b)*fm_cosf(a)*fm_cosf(d);
    float r=44+10*globe_zoom;
    *x=56+(int)(r*fm_cosf(a)*fm_sinf(d));
    *y=80-(int)(r*(fm_cosf(b)*fm_sinf(a)-fm_sinf(b)*fm_cosf(a)*fm_cosf(d)));
    return z >= 0;
}
static void ap_globe(void)
{
    unsigned band, k; int x,y,px=0,py=0,visible=0;
    float target_lat=ap_now.lat*.0001f, target_lon=ap_now.lon*.0001f;
    uint8_t has_sound = play_url[0] != 0;
    if (ap_globe_valid && ap_globe_lat == ap_now.lat && ap_globe_lon == ap_now.lon &&
        ap_globe_has_sound == has_sound) return;
    ap_globe_valid = 1; ap_globe_lat = ap_now.lat; ap_globe_lon = ap_now.lon;
    ap_globe_has_sound = has_sound;
    globe_lat=target_lat; globe_lon=target_lon; globe_zoom=has_sound?1.f:0.f;
#ifdef PLAT_HOST
    ap_test_globe_draws++;
#endif
    for (band=0;band<4;band++) {
        cv_begin(112,40,K_BG);
        /* Local y is translated so clipping uses the existing 40-row buffer. */
        for (k=0;k<=120;k++) {
            float a=k*(FM_TWO_PI/120), r=44+10*globe_zoom;
            cv_pset(56+(int)(r*fm_cosf(a)),80+(int)(r*fm_sinf(a))-(int)band*40,K_LINE);
        }
        for (int lat=-60;lat<=60;lat+=30) {
            visible=0;
            for(int lon=-180;lon<=180;lon+=6) {
                int v=ap_project((float)lat,(float)lon,&x,&y);
                if(v&&visible) cv_line(px,py-(int)band*40,x,y-(int)band*40,K_LINE);
                px=x;py=y;visible=v;
            }
        }
        for (int lon=-180;lon<180;lon+=30) {
            visible=0;
            for(int lat=-90;lat<=90;lat+=6) {
                int v=ap_project((float)lat,(float)lon,&x,&y);
                if(v&&visible) cv_line(px,py-(int)band*40,x,y-(int)band*40,K_LINE);
                px=x;py=y;visible=v;
            }
        }
        visible=0;
        for(k=0;k<sizeof ap_coasts/sizeof ap_coasts[0];k++) {
            int v;
            if(ap_coasts[k][0]==999) { visible=0; continue; }
            v=ap_project((float)ap_coasts[k][0],(float)ap_coasts[k][1],&x,&y);
            if(v&&visible) cv_line(px,py-(int)band*40,x,y-(int)band*40,K_TEAL);
            px=x;py=y;visible=v;
        }
        if(play_url[0] && ap_project(target_lat,target_lon,&x,&y)) {
            cv_rect(x-2,y-2-(int)band*40,5,5,K_CORAL);
        }
        cv_blit(128,40+band*40);
    }
}
static void ap_left(unsigned row, const char *s, uint16_t color)
{
    char key[UI_KEY];
    int width=text_w(&FONT_XS,s), offset=0;
    if(width>112) {
        unsigned phase=(plat_ms()/60u)%(unsigned)(width+70);
        offset=phase<35?0:phase>=(unsigned)(width+35)?width-112:(int)phase-35;
        if(offset>width-112) offset=width-112;
    }
    snprintf(key,sizeof key,"%d/%x/%s",offset,color,s);
    if(w_eq(ui_key[row+1],key)) return;
    memcpy(ui_key[row+1],key,sizeof key);
    cv_begin(120,22,K_BG); cv_text(6-offset,3,&FONT_XS,s,color); cv_blit(0,40+row*22);
}
static void ap_coordinate(char *s, unsigned n, int32_t v, char plus, char minus)
{
    unsigned a=(unsigned)(v<0?-v:v);
    snprintf(s,n,"%u.%02u %c",a/10000,(a%10000)/100,v<0?minus:plus);
}
static void ui_home(void)
{
    char s[40];
    const char *status=!radio_want?"Stopped":wifi_st!=WS_CONNECTED?"Waiting for WiFi":
        ap_fetching?"Finding a sound...":ap_pending?ap_why[0]?ap_why:"Next sound...":radio_status_str();
    char buffering[32];
    if (radio_want && !ap_fetching && !ap_pending && radio_st == RS_BUFFERING) {
        uint32_t percent=(radio_wr-radio_rd)*100u/radio_buffer_target();
        snprintf(buffering,sizeof buffering,"Buffering %u%%",(unsigned)(percent>100?100:percent));
        status=buffering;
    }
    ui_title(0,"RADIO",wifi_st==WS_CONNECTED?"WiFi":"GLO WiFi");
    ap_left(0,live_focus?"ALGO / LIVE":"ALGO / SOUNDSCAPES",K_TEAL);
    ap_left(1,live_focus?live_stations[live_focus-1u].place:live_station?"World / random":ap_info?ap_now.artist:ap_now.place,K_TEXT);
    ap_left(2,live_focus?live_stations[live_focus-1u].title:live_station?"Radio Aporee":ap_now.title[0]?ap_now.title:"Radio Aporee",K_TEXT);
    if(ap_info) ap_left(3,ap_now.licence,K_DIM);
    else { ap_coordinate(s,sizeof s,ap_now.lat,'N','S'); ap_left(3,play_url[0]?s:"",K_DIM); }
    ap_coordinate(s,sizeof s,ap_now.lon,'E','W'); ap_left(4,ap_info?ap_now.id:play_url[0]?s:"",K_DIM);
    ap_left(5,status,K_CORAL);
    snprintf(s,sizeof s,"Index %u KB",(unsigned)(ap_bytes/1024));
    {
        static const char *const messages[]={"SEL details","Favorite saved","Already saved","Favorites full",
            "Wait for a sound","Save failed","Favorite removed","Not enough memory"};
        if((int32_t)(tempo_shown_until-plat_ms())>0) {
            snprintf(s,sizeof s,"%u BPM",(unsigned)tempo_bpm);ap_left(6,s,K_CORAL);
        } else ap_left(6,ap_fav_status && (int32_t)(ap_fav_until-plat_ms())>0?messages[ap_fav_status]:live_focus?"SELECT browse":ap_fetching?s:"SEL next recording",K_DIM);
    }
    ap_globe();
    ui_row(13,214,26,"REC capture",live_focus?"SEL tune":"SEL random",K_DIM,K_DIM,K_PANEL);
}
static void ap_regions_open(void)
{
    ap_browse_level=0;ap_browse_cursor=ap_browse_top=0;
}
static unsigned ap_browse_count(void)
{
    return !ap_browse_level?ap_country_total()+1u:ap_browse_level==1?ap_region_children(ap_browse_country)+1u:1u;
}
static uint16_t ap_browse_region(unsigned row)
{
    return !ap_browse_level?(row?ap_country_at(row-1u):0):
        ap_browse_level==1?(uint16_t)(ap_browse_country+row):ap_browse_pick;
}
static void ap_region_line(unsigned slot,unsigned y,const char *s,const char *right,int selected)
{
    char name[80],key[UI_KEY];unsigned n;
    snprintf(key,sizeof key,"%u/%d/%s/%s",y,selected,s,right);
    if(w_eq(ui_key[slot],key)) return;
    memcpy(ui_key[slot],key,sizeof key);
    w_cpy(name,s,sizeof name);n=(unsigned)strlen(name);
    while(n && text_w(&FONT_XS,name)>170) name[--n]=0;
    cv_begin(240,24,selected?K_PANEL:K_BG);
    cv_text(12,4,&FONT_XS,name,selected?K_CORAL:K_TEXT);
    cv_text(228-text_w(&FONT_XS,right),4,&FONT_XS,right,K_DIM);
    cv_blit(0,y);
}
static void ui_regions(void)
{
    unsigned n=ap_browse_count(),i;
    ui_title(0,"Regions",!ap_browse_level?"country":ap_browse_level==1?"state / area":"listen");
    ap_region_line(1,38,!ap_browse_level?"Worldwide":ap_region_name(ap_browse_level==1?ap_browse_country:ap_browse_pick),"",0);
    if(ap_browse_cursor<ap_browse_top) ap_browse_top=ap_browse_cursor;
    if(ap_browse_cursor>=ap_browse_top+6) ap_browse_top=ap_browse_cursor-5;
    for(i=0;i<6;i++) {
        unsigned row=(unsigned)ap_browse_top+i;
        const char *name="";char count[16]="";
        if(row<n) {
            uint16_t region=ap_browse_region(row);
            name=ap_browse_level==2?"Play random here":ap_browse_level==1&&!row?"Play whole country":ap_region_name(region);
            if(region) snprintf(count,sizeof count,"%u",ap_region_locations(region));
        }
        ap_region_line(2+i,64+i*24,name,count,row<n&&row==(unsigned)ap_browse_cursor);
    }
    ui_row(13,214,26,ap_browse_level==2?"SEL / PLAY listen":"SELECT move  SEL open","HOME up",K_DIM,K_DIM,K_PANEL);
}
static void ui_favorites(void)
{
    unsigned i;char count[20];
    snprintf(count,sizeof count,"%u saved",ap_favs?(unsigned)ap_favs->count:0u);
    ui_title(0,"Favorites",count);
    ap_region_line(1,38,ap_fav_status==5 && (int32_t)(ap_fav_until-plat_ms())>0?"Save failed":
        ap_favs && ap_favs->count?field_favs_string(ap_favs,(unsigned)ap_fav_cursor,2):"REC saves the current sound","",0);
    for(i=0;i<6;i++) {
        unsigned row=(unsigned)(ap_fav_cursor/6)*6+i;
        ap_region_line(2+i,64+i*24,ap_favs && row<ap_favs->count?
            field_favs_string(ap_favs,row,1):"","",ap_favs && row<ap_favs->count && row==(unsigned)ap_fav_cursor);
    }
    ui_row(13,214,26,"SEL play  REC remove","SEQ back",K_DIM,K_DIM,K_PANEL);
}
static void ap_fav_input(uint32_t down,int32_t turn)
{
    if(down&((1u<<B_SEQ)|(1u<<B_HOME))) {ui_page_set(ap_player_page());return;}
    if(!ap_favs || !ap_favs->count) return;
    ap_fav_cursor+=turn;
    if(ap_fav_cursor<0) ap_fav_cursor=0;
    if(ap_fav_cursor>=ap_favs->count) ap_fav_cursor=ap_favs->count-1;
    if(down&(1u<<B_REC)) {
        field_favs_delete(ap_favs,(unsigned)ap_fav_cursor);
        if(plat_store_save(OBJ_FAV,ap_favs,8u+ap_favs->used)) {ap_fav_load();ap_fav_notice(5);}
        else ap_fav_notice(6);
        if(ap_fav_cursor && ap_fav_cursor>=ap_favs->count) ap_fav_cursor--;
        ui_dirty=1;return;
    }
    if(down&((1u<<B_SEL)|(1u<<B_PLAY))) ap_fav_play();
}
static void ap_regions_play(void)
{
    ap_near_leave();
    ap_active_region=ap_browse_region((unsigned)ap_browse_cursor);
    ap_info=0;ap_shuffle();ui_page_set(ap_player_page());
}
static void ap_regions_input(uint32_t down,int32_t turn)
{
    int n=(int)ap_browse_count();
    if(turn) {
        ap_browse_cursor+=turn;
        if(ap_browse_cursor<0) ap_browse_cursor=0;
        if(ap_browse_cursor>=n) ap_browse_cursor=n-1;
    }
    if(down&(1u<<B_HOME)) {
        if(!ap_browse_level) ui_page_set(ap_player_page());
        else {ap_browse_level--;ap_browse_cursor=ap_browse_top=0;ui_dirty=1;}
        return;
    }
    if(down&(1u<<B_PLAY)) {ap_regions_play();return;}
    if(down&(1u<<B_SEL)) {
        if(ap_browse_level==2 || (!ap_browse_level&&!ap_browse_cursor)) {ap_regions_play();return;}
        if(!ap_browse_level) ap_browse_country=ap_browse_region((unsigned)ap_browse_cursor);
        else ap_browse_pick=ap_browse_region((unsigned)ap_browse_cursor);
        ap_browse_level++;ap_browse_cursor=ap_browse_top=0;ui_dirty=1;
    }
}
static void ui_help(void)
{
    ui_title(0,"Controls","MASTER volume");
    ui_row(1,38,21,"OCT- / OCT+","random sound",K_TEXT,K_TEAL,K_BG);
    ui_row(2,59,21,"PLAY","play / stop",K_TEXT,K_DIM,K_BG);
    ui_row(3,80,21,"GLO","WiFi setup",K_TEXT,K_DIM,K_BG);
    ui_row(4,101,21,"SEL","credits / details",K_TEXT,K_DIM,K_BG);
    ui_row(5,122,21,"EDIT","Near / 50 km",K_TEXT,K_DIM,K_BG);
    ui_row(6,143,21,"REC / SEQ","save / favorites",K_TEXT,K_DIM,K_BG);
    ui_row(7,164,21,"ARP / ENV","sample editor",K_TEXT,K_DIM,K_BG);
    ui_row(8,185,21,"SAVE","browse regions",K_TEXT,K_DIM,K_BG);
    ui_row(13,214,26,"Release HOME","",K_DIM,K_DIM,K_PANEL);
}
static void radio_ui_dump(void)
{
    wire_line(ap_now.place); wire_line(ap_now.title); wire_line(ap_now.artist); wire_line(ap_now.licence);
    wire_line(ap_why);
}
