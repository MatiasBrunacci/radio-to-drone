/* SPDX-License-Identifier: MPL-2.0 */
#include "rtd_globe.h"
#include "rtd_globe_rim.h"

#define HUD_BLACK RGB(0,0,0)
#define HUD_PANEL RGB(14,14,14)
#define HUD_GRID RGB(42,42,42)
#define HUD_DIM RGB(120,120,120)
#define HUD_WHITE RGB(240,240,240)
#define HUD_RED RGB(224,88,64)
#define HUD_FOCUS RGB(40,20,16)
#define HUD_DARK_RED RGB(152,56,40)

typedef struct {int origin, x;} Hud;
static __attribute__((noinline)) void hud_line(Hud h,int x,int y,int a,int b,uint16_t color) {cv_line(x-h.x,y-h.origin,a-h.x,b-h.origin,color);}
static __attribute__((noinline)) void hud_rect(Hud h,int x,int y,int w,int height,uint16_t color) {cv_rect(x-h.x,y-h.origin,w,height,color);}
static __attribute__((noinline)) void hud_pixel(Hud h,int x,int y,uint16_t color) {cv_pset(x,y-h.origin,color);}
static __attribute__((noinline)) int hud_fit_text(char *out,unsigned size,const felucca_font_t *font,const char *value,int width)
{
    w_cpy(out,value,size);
    unsigned n=(unsigned)strlen(out);
    int used=text_w(font,out);
    while(n && used>width) {
        out[--n]=0;
        used=text_w(font,out);
    }
    return used;
}
static __attribute__((noinline)) void hud_text(Hud h,int x,int y,const felucca_font_t *font,const char *value,int width,uint16_t color)
{
    char short_text[66];
    if(y+font->h<=h.origin || y>=h.origin+(int)cv_h) return;
    hud_fit_text(short_text,sizeof short_text,font,value,width);
    cv_text(x,y-h.origin,font,short_text,color);
}
static RTD_UI void hud_frame(Hud h,int x,int y,int w,int height,int corner,uint16_t c)
{
    int right=x+w-1,bottom=y+height-1;
    if(y>=h.origin+(int)cv_h || bottom<h.origin) return;
    hud_line(h,x+corner,y,right-corner,y,c);
    hud_line(h,right-corner,y,right,y+corner,c);
    hud_line(h,right,y+corner,right,bottom-corner,c);
    hud_line(h,right,bottom-corner,right-corner,bottom,c);
    hud_line(h,right-corner,bottom,x+corner,bottom,c);
    hud_line(h,x+corner,bottom,x,bottom-corner,c);
    hud_line(h,x,bottom-corner,x,y+corner,c);
    hud_line(h,x,y+corner,x+corner,y,c);
}
static int8_t home_drawn_battery;

static RTD_UI void hud_head(Hud h,const char *title,unsigned page,unsigned count)
{
    if(h.origin) return;
    unsigned columns=count>8u?(count+1u)/2u:count;
    int width=text_w(&FONT_S,title)+12;
    int battery=plat_battery();
    int hint_edge=UI_BATTERY_LEFT-6;
    int y=(17-FONT_S.h)/2;
    hud_rect(h,0,0,240,18,HUD_BLACK);
    hud_line(h,0,17,239,17,HUD_GRID);
    hud_rect(h,0,0,width,17,HUD_WHITE);
    hud_text(h,6,y,&FONT_S,title,width-12,HUD_BLACK);
    ui_battery(battery);
    int right=hint_edge-(int)columns*6;
    for(unsigned i=0;i<count;i++) {
        int dot=right+2+(int)(i%columns)*6;
        int dot_y=count>8u?3+(int)(i/columns)*7:7;
        if(i==page) hud_rect(h,dot,dot_y,4,4,HUD_WHITE);
        else hud_frame(h,dot,dot_y,4,4,0,HUD_DIM);
    }

    if(ui_page==PG_HOME || ui_page==PG_REGION) {
        const char *net=wifi_st==WS_OFF?"WI-FI OFF":"WI-FI ON";
        home_drawn_battery=(int8_t)battery;
        hud_text(h,right-4-text_w(&FONT_T,net),(17-FONT_T.h)/2,&FONT_T,net,70,HUD_DIM);
        return;
    }

    char tag[24];
    unsigned slot=mosaic.slot;
    int playing=mosaic_track_playing(slot);
    int highlighted=radio_recording || playing;
    if(mosaic_surface_channel()==RADIO_INPUT) {
        int muted=mosaic_radio_muted();
        highlighted=mosaic_receiving() && !muted;
        snprintf(tag,sizeof tag,"RADIO / %s",muted?"MUTE":highlighted?"LIVE":"OFF");
    } else {
        const char *state=radio_recording?"REC":playing?"PLAY":takes[slot].frames?"STOP":"READY";
        snprintf(tag,sizeof tag,"TRACK %u / %s",slot+1u,state);
    }

    int left=width+5;
    const felucca_font_t *tag_font=text_w(&FONT_S,tag)<=right-left?&FONT_S:&FONT_T;
    int tag_width=text_w(tag_font,tag);
    int x=mosaic_limit((240-tag_width)/2,left,right-tag_width);
    hud_text(h,x,(17-tag_font->h)/2,tag_font,tag,right-x,highlighted?HUD_RED:HUD_WHITE);
}
/* Separate actions with | and mark the end of the button label with :. */
static RTD_UI void ui_hint_text(const char *left,const char *right,int y)
{
    const char *groups[]={left,right};
    unsigned count=0,column=0;
    for(unsigned i=0;i<2;i++) {
        const char *p=groups[i];
        if(*p) count++;
        for(;*p;p++) count+=*p=='|';
    }
    if(!count) return;
    unsigned cell=240u/count;
    for(unsigned i=0;i<2;i++) {
        const char *p=groups[i];
        while(*p) {
            char item[28];
            unsigned len=0,keys=0;
            while(*p && *p!='|') {
                char c=*p++;
                if(c==':') { keys=len;c=' '; }
                if(len<sizeof item-1u) item[len++]=c;
            }
            if(*p) p++;
            item[len]=0;
            int width=text_w(&FONT_T,item);
            while(width>(int)cell-4) {
                item[--len]=0;
                width=text_w(&FONT_T,item);
            }
            int x=(int)(column++*cell)+((int)cell-width)/2;
            cv_text(x,y,&FONT_T,item,HUD_DIM);
            if(keys) {
                item[keys]=0;
                cv_text(x,y,&FONT_T,item,HUD_WHITE);
            }
        }
    }
}

static RTD_UI void hud_footer(Hud h,const char *left,const char *right)
{
    if(h.origin+(int)cv_h<=226) return;
    hud_rect(h,0,226,240,14,HUD_BLACK);
    hud_line(h,0,226,239,226,HUD_GRID);
    int y=226+(14-FONT_T.h)/2;
    if((int32_t)(mosaic_notice_until-plat_ms())>0) {
        int width=text_w(&FONT_T,mosaic_notice_text);
        hud_text(h,(240-width)/2,y,&FONT_T,mosaic_notice_text,240,HUD_RED);
        return;
    }
    if(radio_memory->live_scan) {left="SCANNING RADIOS";right="HOME:CANCEL";}
    else if(mosaic_bank==REPLACE_MENU) {left="REC/SEL:REPLACE";right="HOME:CANCEL";}
    else if(mosaic_bank==RADIO_REPLACE_MENU || mosaic_bank==RESAMPLE_MENU) {
        left=mosaic_bank_item==RADIO_TRACKS?"SEL:TOGGLE RADIO":"SELECT:TRACK|REC/SEL:START";
        right="HOME:CANCEL";
    }
    else if(mosaic_bank) {left="SELECT:ITEM|SEL:OK";right="HOME:BACK";}
    else if(radio_recording) {left="REC:STOP";right="K4:MON";}
    ui_hint_text(left,right,y-h.origin);
}
enum { HUD_KNOB_LEFT=7, HUD_KNOB_STRIDE=58, HUD_KNOB_WIDTH=53, HUD_KNOB_TOP=187, HUD_KNOB_SCALE=219 };

static RTD_UI int hud_column(Hud h,unsigned i,const char *label,const char *value,int adjustable)
{
    char key[3]={'K',(char)('1'+i),0};
    int x=HUD_KNOB_LEFT+(int)i*HUD_KNOB_STRIDE;
    if(h.origin>=226 || h.origin+(int)cv_h<=HUD_KNOB_TOP) return 0;
    hud_line(h,x,HUD_KNOB_TOP,x+HUD_KNOB_WIDTH-1,HUD_KNOB_TOP,HUD_GRID);
    int label_width=HUD_KNOB_WIDTH;
    if(adjustable) {
        int key_width=text_w(&FONT_T,"K1");
        hud_text(h,x+HUD_KNOB_WIDTH-key_width,189,&FONT_T,key,key_width,HUD_RED);
        label_width-=key_width+3;
    }
    hud_text(h,x,189,&FONT_T,label,label_width,HUD_DIM);
    const felucca_font_t *font=text_w(&FONT_S,value)<=HUD_KNOB_WIDTH?&FONT_S:&FONT_T;
    int margin=HUD_KNOB_WIDTH-text_w(font,value);
    hud_text(h,x+(margin>0?margin/2:0),203,font,value,HUD_KNOB_WIDTH,!strcmp(value,"-")?HUD_DIM:HUD_WHITE);
    return x;
}

static __attribute__((noinline)) void hud_choice(Hud h,unsigned i,const char *label,const char *value)
{
    hud_column(h,i,label,value,1);
}

static RTD_UI void hud_route_choice(Hud h,unsigned i,const char *label,const char *value)
{
    int x=hud_column(h,i,"",value,0);
    if(!x) return;
    char key[3]={'K',(char)('1'+i),0};
    int key_width=text_w(&FONT_T,key);
    hud_text(h,x,189,&FONT_T,key,key_width,HUD_RED);
    hud_text(h,x+key_width+4,189,&FONT_T,label,HUD_KNOB_WIDTH-key_width-4,HUD_DIM);
}

static RTD_UI void hud_scale(Hud h,int x,int value,int min,int max)
{
    if(!x || min>=max) return;
    int position=mosaic_limit((value-min)*(HUD_KNOB_WIDTH-1)/(max-min),0,HUD_KNOB_WIDTH-1);
    int bipolar=min<0 && max>0;
    int zero=bipolar?-min*(HUD_KNOB_WIDTH-1)/(max-min):0;
    int left=position<zero?position:zero, right=position>zero?position:zero;
    hud_rect(h,x,HUD_KNOB_SCALE,HUD_KNOB_WIDTH,2,HUD_GRID);
    if(right>left) hud_rect(h,x+left,HUD_KNOB_SCALE,right-left+1,2,HUD_WHITE);
    if(bipolar) hud_rect(h,x+zero,HUD_KNOB_SCALE-1,1,4,HUD_DIM);
}

static __attribute__((noinline)) void hud_number(Hud h,unsigned i,const char *label,int value,const char *suffix,int min,int max)
{
    if(h.origin>=226 || h.origin+(int)cv_h<=HUD_KNOB_TOP) return;
    char display[16];
    snprintf(display,sizeof display,min<0 && max>0 && value>0?"+%d%s":"%d%s",value,suffix);
    hud_scale(h,hud_column(h,i,label,display,1),value,min,max);
}

static RTD_UI void hud_none(Hud h,unsigned i)
{
    hud_choice(h,i,"","-");
}
static RTD_UI void hud_time(char *value,unsigned size,unsigned samples,unsigned rate)
{
    unsigned centis=samples*100u/rate;
    snprintf(value,size,"%u.%02u S",centis/100u,centis%100u);
}

/* Coastline segments are projected only when the globe center moves. HOME
 * keeps those segments in the unused tail of the shared strip canvas. */
enum { GLOBE_X=120,GLOBE_Y=123,GLOBE_R=80,HOME_ROWS=CV_HOME_ROWS };
enum { COAST_SEGMENT_BYTES=4, LAND_GRID=GLOBE_R, LAND_ROW_BYTES=LAND_GRID/8 };
_Static_assert(LAND_GRID%8==0,"HOME land mask byte alignment");
_Static_assert(CV_MAX*sizeof *cv_px>=CV_HOME_PIXELS*sizeof *cv_px+GLOBE_VERTICES*COAST_SEGMENT_BYTES+
               2*LAND_GRID*LAND_ROW_BYTES+sizeof(uint32_t),"HOME coastlines, land and source masks exceed the LCD canvas");
static uint8_t *const globe_coast=(uint8_t *)&cv_px[CV_HOME_PIXELS];
static uint8_t *const globe_land=(uint8_t *)&cv_px[CV_HOME_PIXELS]+GLOBE_VERTICES*COAST_SEGMENT_BYTES;
/* Same grid as the land: one bit per source, then the key they were built for. */
static uint8_t *const globe_dots=(uint8_t *)&cv_px[CV_HOME_PIXELS]+GLOBE_VERTICES*COAST_SEGMENT_BYTES+LAND_GRID*LAND_ROW_BYTES;
static uint8_t globe_cache_enabled=1;
static int32_t globe_cache_lat,globe_cache_lon;
static unsigned globe_cache_segments;
static uint32_t globe_cache_hits,globe_cache_builds;

enum { HOME_DRAW_FULL, HOME_DRAW_SLOW, HOME_DRAW_PAUSED };
static uint8_t home_draw_mode=HOME_DRAW_SLOW;
static uint32_t home_drawn_state;

static RTD_UI int hud_wifi_prompt(void)
{
    unsigned state=wifi_st;
    if(mosaic_source==SOURCE_USB) return 0;
    return state==WS_FAILED || (state<=WS_IDLE && !plat_wifi_saved(0,0));
}

static RTD_UI unsigned hud_aporee_left(void)
{
    if((mosaic_source!=SOURCE_APOREE && mosaic_source!=SOURCE_FAVORITES && mosaic_source!=SOURCE_WORLD) || live_station ||
       !radio_want || !mosaic_is_selected() || !radio_hz || !radio_kbps)
        return UINT16_MAX;
    uint32_t played=pcm_r-radio_memory->loop_pcm_start;
    if((int32_t)played<0) played=0;               /* the next pass starts inside the overlap */
    uint32_t span=radio_memory->loop_pcm_span;
    if(span) return played<span?(span-played)/radio_hz:0;
    unsigned item=radio_memory->quality.catalog_item;
    if(item) radio_memory->loop_estimate=aporee_catalog[item-1u].duration;
    if(!radio_memory->loop_estimate) {
        if(!radio_file_size) return UINT16_MAX;
        radio_memory->loop_estimate=radio_file_size/(125u*radio_kbps);
    }
    unsigned total=radio_memory->loop_estimate, elapsed=played/radio_hz;
    return total>elapsed?total-elapsed:0;
}

static RTD_UI uint32_t hud_home_state(void)
{
    uint32_t state=(unsigned)radio_st;
    if(radio_monitor) state|=1u<<3;
    if(radio_demo_on) state|=1u<<4;
    if(radio_want) state|=1u<<5;
    if(radio_recording) state|=1u<<6;
    if((int32_t)(mosaic_notice_until-plat_ms())>0) state|=1u<<7;
    if(hud_wifi_prompt()) state|=1u<<8;
    if(wifi_st!=WS_OFF) state|=1u<<10;
    if(wifi_st==WS_CONNECTED) state|=1u<<9;
    if(mosaic_radio_muted()) state|=1u<<14;
    if(mosaic_home_knobs_visible()) state|=1u<<15;
    if(mosaic_source==SOURCE_USB) state|=((uint32_t)sam_usb_ready|(uint32_t)mosaic_usb_host()<<1)<<16;
    else if(mosaic_source==SOURCE_MICS && mic_clock_epoch)
        state|=(((plat_ms()-mic_clock_ms)/1000u)&65535u)<<16;
    else if(ap_fetching && ap_indexing)
        state|=(1u<<11) | ((uint32_t)ap_indexing<<12) | ((ap_bytes/1024u)<<16);
    else state|=(hud_aporee_left()&UINT16_MAX)<<16;
    return state;
}

static uint8_t sampler_draw_reserve=1;

static RTD_UI int hud_draw_due(uint32_t elapsed)
{
    if(cv_pixel_limit==MIX_REC_PIXELS) return ui_dirty;
    if(radio_memory && radio_memory->mix_redraw_until) {
        if(ui_page==PG_SYNTH && (int32_t)(radio_memory->mix_redraw_until-plat_ms())>0 &&
           (mosaic_stretch_low_reserve() || (radio_want &&
            (radio_st!=RS_PLAYING || pcm_w-pcm_r<3u*1152u))))
            return 0;
        radio_memory->mix_redraw_until=0;
    }
    if(radio_memory && radio_recording && radio_resampling && mosaic_sampler_page(ui_page))
        return (ui_dirty || elapsed>=250u) && !mosaic_stretch_low_reserve() &&
            (radio_st!=RS_PLAYING || pcm_w-pcm_r>=3u*1152u);
    /* The dial changes station under any page. With Stretch playing, frames give way to its reserve. */
    if(radio_memory && radio_memory->dial.on && ui_page!=PG_HOME && mosaic_stretch_reserve_below(UINT32_MAX))
        return elapsed>=(ui_dirty?100u:250u) &&
            (elapsed>=1000u || !mosaic_stretch_reserve_below(ST_RATE*160u/1000u));
    /* On any page a frame can wait briefly for a track about to run dry. */
    if(elapsed<300u && mosaic_stretch_low_reserve()) return 0;
    if(ui_page==PG_FILTER || (ui_page==PG_PATTERN && radio_memory && mosaic_patpage==PAT_MIX))
        return ui_dirty || elapsed>=(plat_cpu_pct()>=64u?250u:100u);
    if(mosaic_sampler_page(ui_page) && radio_memory && !radio_recording && radio_want &&
       plat_cpu_pct()>=64u) {
        if(ui_dirty) return 1;
        if(elapsed<250u) return 0;
        if(!sampler_draw_reserve || elapsed>=600u || radio_mode!=0) return 1;
        int radio_low=radio_st==RS_BUFFERING ||
            (radio_st==RS_PLAYING && radio_net_state==RN_STREAMING &&
             (radio_wr-radio_rd<radio_buffer_target()*3u/4u || pcm_w-pcm_r<3u*1152u));
        return !radio_low && !mosaic_stretch_low_reserve();
    }
    if(ui_page!=PG_HOME && ui_page!=PG_REGION) return elapsed>=100u;
    if(ui_dirty) return 1;
    if(!radio_memory || home_draw_mode==HOME_DRAW_PAUSED) return 0;
    if(home_draw_mode==HOME_DRAW_FULL) return elapsed>=(ui_page==PG_HOME?76u:100u);
    return elapsed>=200u &&
        (home_drawn_state!=hud_home_state() || home_drawn_battery!=plat_battery());
}

typedef struct {
    int32_t center_lat,center_lon;
    int32_t sin_lat,cos_lat,sin_lon,cos_lon;
    unsigned segments;
    int active,selected,target_x,target_y;
    RadioStation focus;
} GlobeFrame;

typedef struct { int x,y,depth; } GlobePoint;

static GlobePoint hud_project(const GlobeFrame *g,int x,int y,int z)
{
    int forward=(z*g->cos_lon+x*g->sin_lon)/16384;
    int east=(x*g->cos_lon-z*g->sin_lon)/16384;
    return (GlobePoint){
        GLOBE_X+east*GLOBE_R/124,
        GLOBE_Y-(g->cos_lat*y-g->sin_lat*forward)*GLOBE_R/(16384*124),
        (g->sin_lat*y+g->cos_lat*forward)/16384
    };
}

static RTD_UI float hud_rad(int32_t coord) {return (float)coord*(FM_PI/1800000.0f);}

static RTD_UI GlobePoint hud_place(const GlobeFrame *g,int32_t lat,int32_t lon)
{
    float a=hud_rad(lat),b=hud_rad(lon),c=fm_cosf(a);
    return hud_project(g,(int)(124*c*fm_sinf(b)),(int)(124*fm_sinf(a)),(int)(124*c*fm_cosf(b)));
}

static RTD_UI void hud_globe_prepare(GlobeFrame *g)
{
    mosaic_station(mosaic_source,mosaic_focus[mosaic_source],&g->focus);
    if(g->focus.center) {
        globe_center_lat=g->focus.lat;
        globe_center_lon=g->focus.lon;
    }
    int32_t lat=g->center_lat=globe_center_lat,lon=g->center_lon=globe_center_lon;
    g->sin_lat=(int32_t)(fm_sinf(hud_rad(lat))*16384);
    g->cos_lat=(int32_t)(fm_cosf(hud_rad(lat))*16384);
    g->sin_lon=(int32_t)(fm_sinf(hud_rad(lon))*16384);
    g->cos_lon=(int32_t)(fm_cosf(hud_rad(lon))*16384);
    g->active=mosaic_receiving() && !mosaic_radio_muted() && mosaic_tune_lat!=INT32_MIN;
    g->selected=mosaic_is_selected();
    g->target_x=GLOBE_X;g->target_y=GLOBE_Y;
    if(g->active && !g->selected) {
        GlobePoint target=hud_place(g,mosaic_tune_lat,mosaic_tune_lon);
        int x=target.x-GLOBE_X,y=target.y-GLOBE_Y;
        if(target.depth<0) {
            /* Keep the bearing when the tuned source is behind the globe. */
            int ax=x<0?-x:x,ay=y<0?-y:y;
            int length=(ax>ay?ax+ay/2:ay+ax/2);
            if(!length) {y=-1;length=1;}
            x=x*(GLOBE_R-12)/length;
            y=y*(GLOBE_R-12)/length;
        }
        g->target_x=GLOBE_X+x;g->target_y=GLOBE_Y+y;
    }
}

/* Clip the short projected chord to the front of the sphere. */
static GlobePoint hud_horizon(GlobePoint back,GlobePoint front)
{
    int depth=front.depth-back.depth;
    return (GlobePoint){
        front.x+(back.x-front.x)*front.depth/depth,
        front.y+(back.y-front.y)*front.depth/depth,0
    };
}

static RTD_UI int hud_land_texel(int x,int y,int z)
{
    int ax=x<0?-x:x,ay=y<0?-y:y,az=z<0?-z:z;
    unsigned face;
    int major,u,v;
    if(ax>=ay && ax>=az) {
        face=x<0;major=ax;u=y;v=z;
    } else if(ay>=az) {
        face=2u+(y<0);major=ay;u=x;v=z;
    } else {
        face=4u+(z<0);major=az;u=x;v=y;
    }
    unsigned col=(unsigned)((u+major)*(GLOBE_CUBE_SIDE/2)/major);
    unsigned row=(unsigned)((v+major)*(GLOBE_CUBE_SIDE/2)/major);
    if(col==GLOBE_CUBE_SIDE) col--;
    if(row==GLOBE_CUBE_SIDE) row--;
    unsigned word=globe_land_rows[globe_land_cube[face][row]][col/16u];
    return (globe_land_words[word]>>(col%16u))&1u;
}

static RTD_UI void hud_globe_land(const GlobeFrame *g)
{
    memset(globe_land,0,LAND_GRID*LAND_ROW_BYTES);
    for(unsigned row=0;row<LAND_GRID;row++) {
        int north=GLOBE_R-1-(int)row*2;
        int depth=GLOBE_R;
        uint8_t *mask=globe_land+row*LAND_ROW_BYTES;
        /* Both halves use the same depth. Walk outwards so the integer
         * square root only needs the difference from the previous one. */
        for(int east=1;east<GLOBE_R;east+=2) {
            int remain=GLOBE_R*GLOBE_R-north*north-east*east;
            if(remain<0) break;
            while(depth*depth>remain) depth--;
            int y=(g->cos_lat*north+g->sin_lat*depth)/128;
            int forward=(g->cos_lat*depth-g->sin_lat*north)/128;
            int center_x=g->sin_lon*forward,center_z=g->cos_lon*forward;
            int dx=g->cos_lon*east*128,dz=g->sin_lon*east*128;
            unsigned right=(unsigned)(GLOBE_R+east)/2u,left=LAND_GRID-right-1u;
            if(hud_land_texel((center_x+dx)/16384,y,(center_z-dz)/16384))
                mask[right/8u]|=(uint8_t)(1u<<(right%8u));
            if(hud_land_texel((center_x-dx)/16384,y,(center_z+dz)/16384))
                mask[left/8u]|=(uint8_t)(1u<<(left%8u));
        }
        if((row&7u)==7u && stretch_between_strips) mosaic_stretch_service();
    }
}

static RTD_UI void hud_mask_fill(Hud h,const uint8_t *cells,uint16_t color)
{
    int top=GLOBE_Y-GLOBE_R;
    unsigned first=(unsigned)(h.origin>top?(h.origin-top)/2:0);
    for(unsigned row=first;row<LAND_GRID;row++) {
        int y=top+(int)row*2;
        if(y>=h.origin+(int)cv_h) break;
        const uint8_t *mask=cells+row*LAND_ROW_BYTES;
        unsigned col=0;
        while(col<LAND_GRID) {
            /* Ocean spans usually cover several complete mask bytes. */
            if(!(col%8u) && !mask[col/8u]) {col+=8u;continue;}
            if(!(mask[col/8u]&(1u<<(col%8u)))) {col++;continue;}
            unsigned start=col++;
            while(col<LAND_GRID && (mask[col/8u]&(1u<<(col%8u)))) col++;
            hud_rect(h,GLOBE_X-GLOBE_R+(int)start*2,y,(int)(col-start)*2,2,color);
        }
    }
}

/* What the dots depend on, besides the globe center. */
static RTD_UI uint32_t hud_dots_key(void)
{
    const LiveCatalog *catalog=live_catalog();
    return mosaic_source|(uint32_t)radio_memory->live_genre<<3|(uint32_t)ap_theme_filter<<8|
        (uint32_t)ap_length_filter<<12|(uint32_t)radio_memory->ap_region<<14|(uint32_t)mosaic_fav_count<<17|
        (uint32_t)radio_memory->quality.next<<22|(catalog?catalog->generation:0u)<<26;
}

static RTD_UI void hud_dot(const GlobeFrame *g,int32_t lat,int32_t lon)
{
    GlobePoint p=hud_place(g,lat,lon);
    unsigned col=(unsigned)(p.x-(GLOBE_X-GLOBE_R))/2u,row=(unsigned)(p.y-(GLOBE_Y-GLOBE_R))/2u;
    if(p.depth>0 && col<LAND_GRID && row<LAND_GRID)
        globe_dots[row*LAND_ROW_BYTES+col/8u]|=(uint8_t)(1u<<(col%8u));
}

/* Mark the sources SELECT can reach. WORLD marks every country, not only the chosen one.
 * Stations without a position of their own share their country's, as the cursor does. */
static RTD_UI void hud_globe_dots(const GlobeFrame *g)
{
    uint32_t key=hud_dots_key(),built;
    memcpy(&built,globe_dots+LAND_GRID*LAND_ROW_BYTES,sizeof built);
    if(globe_cache_enabled && cv_home_geometry_valid && built==key &&
       globe_cache_lat==g->center_lat && globe_cache_lon==g->center_lon) return;
    memset(globe_dots,0,LAND_GRID*LAND_ROW_BYTES);
    memcpy(globe_dots+LAND_GRID*LAND_ROW_BYTES,&key,sizeof key);
    unsigned source=mosaic_source;
    if(source==SOURCE_FAVORITES) {
        for(unsigned i=0;i<LIVE_COUNT;i++)
            if(mosaic.live_favs&(1u<<i)) hud_dot(g,live_stations[i].lat,live_stations[i].lon);
        if(mosaic_fav_count && ap_fav_open()) for(unsigned i=0;i<ap_favs->count;i++) {
            int32_t at[2];
            memcpy(at,ap_favs->data+field_favs_at(ap_favs,i),sizeof at);
            if(at[0] || at[1]) hud_dot(g,at[0],at[1]);
        }
        ap_fav_close();
        return;
    }
    unsigned item=mosaic_browse_first(source),limit=mosaic_browse_limit(source);
    if(source==SOURCE_APOREE) limit=APOREE_CATALOG_COUNT;
    if(source==SOURCE_USB) limit=0;
    if(source==SOURCE_DEMO) limit=sizeof mosaic_coords/sizeof *mosaic_coords;
    for(;item<limit;item++) {
        if(source==SOURCE_APOREE?!mosaic_catalog_matches(item):
           (source==SOURCE_LIVE || source==SOURCE_MICS) && !mosaic_browse_match(item,source,0)) continue;
        RadioStation s;
        mosaic_station(source,item,&s);
        hud_dot(g,s.lat,s.lon);
        if((item&15u)==15u && stretch_between_strips) mosaic_stretch_service();
    }
}

static RTD_UI void hud_globe_project(GlobeFrame *g)
{
    hud_globe_dots(g);
    if(globe_cache_enabled && cv_home_geometry_valid &&
       globe_cache_lat==g->center_lat && globe_cache_lon==g->center_lon) {
        g->segments=globe_cache_segments;
        globe_cache_hits++;
        return;
    }
    unsigned index=0;
    const uint8_t *vertex=globe_vertices;
    g->segments=0;
    for(unsigned path=0;path<sizeof globe_paths;path++) {
        int x=(int8_t)*vertex++,y=(int8_t)*vertex++,z=(int8_t)*vertex++;
        GlobePoint first=hud_project(g,x,y,z), prev=first;
        for(unsigned i=1;i<=globe_paths[path];i++) {
            GlobePoint next=first;
            if(i<globe_paths[path]) {
                unsigned delta=vertex[0]|(unsigned)vertex[1]<<8;
                vertex+=2;
                if(delta==65535u) {
                    x=(int8_t)*vertex++;y=(int8_t)*vertex++;z=(int8_t)*vertex++;
                } else {
                    x+=(int)(delta&31u)-16;
                    y+=(int)(delta>>5&31u)-16;
                    z+=(int)(delta>>10)-16;
                }
                next=hud_project(g,x,y,z);
            }
            if(prev.depth>=0 || next.depth>=0) {
                GlobePoint a=prev,b=next;
                if(a.depth<0) a=hud_horizon(a,b);
                if(b.depth<0) b=hud_horizon(b,a);
                if((a.x!=b.x || a.y!=b.y) && (a.y<193 || b.y<193)) {
                    uint8_t *line=globe_coast+COAST_SEGMENT_BYTES*g->segments++;
                    line[0]=(uint8_t)a.x;line[1]=(uint8_t)a.y;
                    line[2]=(uint8_t)b.x;line[3]=(uint8_t)b.y;
                }
            }
            prev=next;
            if(((index+i)&127u)==0 && stretch_between_strips) mosaic_stretch_service();
        }
        index+=globe_paths[path];
    }
    hud_globe_land(g);
    globe_cache_lat=g->center_lat;globe_cache_lon=g->center_lon;
    globe_cache_segments=g->segments;globe_cache_builds++;
    cv_home_geometry_valid=1;
}

static RTD_UI void hud_globe_line(Hud h,int x,int y,int a,int b,uint16_t color)
{
    int bottom=h.origin+(int)cv_h;
    if((y<h.origin && b<h.origin) || (y>=bottom && b>=bottom)) return;
    hud_line(h,x,y,a,b,color);
}

static RTD_UI void hud_globe_target(Hud h,int x,int y,int active)
{
    if(!active) {
        hud_frame(h,x-4,y-4,9,9,1,HUD_DIM);
        hud_line(h,x-8,y,x+8,y,HUD_WHITE);
        hud_line(h,x,y-8,x,y+8,HUD_WHITE);
        return;
    }
    hud_frame(h,x-14,y-14,29,29,5,HUD_RED);
    hud_frame(h,x-7,y-7,15,15,4,HUD_DARK_RED);
    hud_rect(h,x-1,y-1,3,3,HUD_WHITE);
    hud_rect(h,x-20,y-1,8,2,HUD_RED);
    hud_rect(h,x+13,y-1,8,2,HUD_RED);
    hud_rect(h,x-1,y-20,2,8,HUD_RED);
    hud_rect(h,x-1,y+13,2,8,HUD_RED);
}

static RTD_UI void hud_globe(Hud h,const GlobeFrame *g)
{
    hud_mask_fill(h,globe_land,RGB(8,8,8));
    for(unsigned i=0;i<g->segments;i++) {
        const uint8_t *line=globe_coast+COAST_SEGMENT_BYTES*i;
        hud_globe_line(h,line[0],line[1],line[2],line[3],HUD_DIM);
    }
    for(unsigned i=0;i<96;i++) {
        const uint8_t *a=globe_rim[i],*b=globe_rim[i+1u];
        hud_globe_line(h,a[0],a[1],b[0],b[1],HUD_GRID);
        if(i%4u==0) {
            const uint8_t *tick=globe_ticks[i/4u];
            hud_globe_line(h,tick[0],tick[1],tick[2],tick[3],HUD_DIM);
        }
    }
    hud_mask_fill(h,globe_dots,HUD_WHITE);
    if(g->focus.center && (!g->active || !g->selected)) hud_globe_target(h,GLOBE_X,GLOBE_Y,0);
    if(g->active && mosaic_source!=SOURCE_USB) hud_globe_target(h,g->target_x,g->target_y,1);
}
static RTD_UI void hud_home_title_tick(int redraw)
{
    if(!radio_memory || !radio_memory->home_title ||
       (ui_page!=PG_HOME && ui_page!=PG_REGION)) return;
    unsigned end=radio_memory->home_title_overflow;
    uint32_t now=plat_ms();
    if(!end || home_draw_mode==HOME_DRAW_PAUSED || (int32_t)(now-radio_memory->home_title_next)<0) return;
    unsigned offset=radio_memory->home_title_offset;
    offset=offset==end?0u:(offset+2u<end?offset+2u:end);
    radio_memory->home_title_offset=(uint16_t)offset;
    radio_memory->home_title_next=now+(!offset?800u:offset==end?480u:80u);
    if(redraw) return;
    cv_begin(radio_memory->home_title_width,FONT_S.h,HUD_BLACK);
    cv_text(-(int)offset,0,&FONT_S,radio_memory->home_title,HUD_WHITE);
    cv_blit(8,19);
}

static __attribute__((noinline)) void hud_station_name(Hud h,const char *title,int name_width)
{
    if(h.origin>=19+FONT_S.h) return;
    if(radio_memory->home_title!=title || radio_memory->home_title_width!=name_width) {
        int overflow=text_w(&FONT_S,title)-name_width;
        radio_memory->home_title_offset=0;
        radio_memory->home_title_next=plat_ms()+800u;
        radio_memory->home_title=title;
        radio_memory->home_title_width=(uint16_t)name_width;
        radio_memory->home_title_overflow=(uint16_t)(overflow>0?overflow:0);
    }
    cv_text(8-radio_memory->home_title_offset,19-h.origin,&FONT_S,title,HUD_WHITE);
    if(radio_memory->home_title_overflow) {
        hud_rect(h,0,19,8,FONT_S.h,HUD_BLACK);
        hud_rect(h,8+name_width,19,232-name_width,FONT_S.h,HUD_BLACK);
    }
}

/* Station details run over the globe: clear it behind them. */
static RTD_UI void hud_detail(Hud h,int y,const char *value,int width)
{
    int used=text_w(&FONT_T,value);
    if(used>width) used=width;
    if(used>0) hud_rect(h,0,y,8+used+3,FONT_T.h,HUD_BLACK);
    hud_text(h,8,y,&FONT_T,value,width,HUD_DIM);
}

/* The USB trident, over the globe while USB IN is the source. */
static RTD_UI void hud_usb_logo(Hud h)
{
    for(int y=-5;y<=5;y++) {
        int w=5;
        while(w*w+y*y>29) w--;
        hud_rect(h,GLOBE_X-10-w,GLOBE_Y-3+y,2*w+1,1,HUD_WHITE);
        hud_rect(h,GLOBE_X-w,GLOBE_Y+20+y,2*w+1,1,HUD_WHITE);
    }
    for(int y=0;y<11;y++) {
        int w=(y+1)*6/11;
        hud_rect(h,GLOBE_X-w,GLOBE_Y-25+y,2*w+1,1,HUD_WHITE);
    }
    hud_rect(h,GLOBE_X-2,GLOBE_Y-14,5,31,HUD_WHITE);
    hud_rect(h,GLOBE_X+6,GLOBE_Y-13,9,9,HUD_WHITE);
    hud_rect(h,GLOBE_X-12,GLOBE_Y+1,5,4,HUD_WHITE);
    hud_rect(h,GLOBE_X+8,GLOBE_Y-4,5,3,HUD_WHITE);
    for(int i=0;i<5;i++) {
        hud_line(h,GLOBE_X-12+(i>2?i-2:0),GLOBE_Y+4+i,GLOBE_X,GLOBE_Y+10+i,HUD_WHITE);
        hud_line(h,GLOBE_X+12-(i>2?i-2:0),GLOBE_Y-2+i,GLOBE_X,GLOBE_Y+4+i,HUD_WHITE);
    }
}

static RTD_UI void hud_radio(Hud h,const GlobeFrame *g)
{
    enum { STATION_TOP=18, COORDS_Y=48, LICENCE_Y=63, STATION_END=78 };
    int shifted=(plat_buttons()&MOSAIC_SHIFT)!=0;
    int knobs=shifted || mosaic_home_knobs_visible();
    int algo_top=knobs?153:194;
    int bottom=h.origin+(int)cv_h;
    if(h.origin<226 && bottom>STATION_TOP) {
        hud_globe(h,g);
        if(mosaic_source==SOURCE_USB) hud_usb_logo(h);
    }
    hud_head(h,"RADIO",0,2);
    int unavailable=mosaic_source==SOURCE_APOREE && radio_memory->quality.unavailable;
    if(h.origin<STATION_END && bottom>STATION_TOP) {
        char status[48], fitted[48], quality[20], coords[28];
        int receiving=mosaic_receiving(), audible=receiving && !mosaic_radio_muted();
        const RadioStation *station=&g->focus;
        unsigned kbps=station->kbps;
        if(mosaic_is_selected() && receiving && radio_kbps) kbps=radio_kbps;
        if(kbps) snprintf(quality,sizeof quality,"%u KBPS",kbps);
        else w_cpy(quality,mosaic_source==SOURCE_USB?"44.1 KHZ":"-- KBPS",sizeof quality);
        int quality_width=text_w(&FONT_T,quality);
        unsigned left=hud_aporee_left();
        int mic=mosaic_source==SOURCE_MICS;
        int timed=mic || left!=UINT16_MAX;
        char time[24];
        int time_width=0;
        if(timed) {
            if(mic) {
                if(!mic_clock_text(time,sizeof time,mosaic_focus[SOURCE_MICS]-live_count()))
                    w_cpy(time,"TUNE TO SYNC",sizeof time);
            } else snprintf(time,sizeof time,"%u:%02u",left/60u,left%60u);
            time_width=text_w(mic?&FONT_T:&FONT_S,time);
        }
        int name_width=216-(time_width>quality_width?time_width:quality_width);
        hud_station_name(h,unavailable?"NO SOUNDSCAPE READY":station->name,name_width);
        hud_text(h,232-quality_width,timed?35:22,&FONT_T,quality,quality_width,HUD_DIM);
        if(timed) hud_text(h,232-time_width,19,mic?&FONT_T:&FONT_S,time,time_width,HUD_WHITE);
        if(time_width>quality_width) quality_width=time_width;
        const char *state="OFF";
        if(unavailable || (mosaic_is_selected() && radio_st==RS_ERROR)) state="OFFLINE";
        else if(mosaic_is_selected() && (radio_want || radio_demo_on)) {
            if(receiving) state=!audible?"MON OFF":radio_usb_live && !sam_usb_ready?"NO SIGNAL":"ON";
            else if(radio_st==RS_BUFFERING) state="BUFFERING";
            else state="CONNECTING";
        } else if(receiving && mosaic_source==SOURCE_FAVORITES && !mosaic_fav_count) {
            state=audible?"ON AIR":"MON OFF";
        } else if(receiving) {
            snprintf(status,sizeof status,"%s %.30s",audible?"ON:":"MON OFF:",mosaic_on_air());
            state=status;
        }
        int width=hud_fit_text(fitted,sizeof fitted,&FONT_T,state,100);
        const char *place=unavailable?"APOREE":station->place;
        int available=218-(timed?quality_width:width);
        int show_coords=station->located && !unavailable;
        if(show_coords) {
            unsigned lat=(unsigned)(station->lat<0?-station->lat:station->lat)/100u;
            unsigned lon=(unsigned)(station->lon<0?-station->lon:station->lon)/100u;
            snprintf(coords,sizeof coords,"%u.%02u%c %u.%02u%c",lat/100u,lat%100u,station->lat<0?'S':'N',
                lon/100u,lon%100u,station->lon<0?'W':'E');
            hud_detail(h,COORDS_Y,coords,timed?218-width:200);
        }
        hud_detail(h,35,place,available);
        if(station->licence)
            hud_detail(h,show_coords?LICENCE_Y:COORDS_Y,station->licence,114);
        hud_text(h,232-width,timed?48:35,&FONT_T,fitted,width,audible?HUD_RED:HUD_DIM);
        if(mosaic_source==SOURCE_WORLD) {
            unsigned item=mosaic_focus[SOURCE_WORLD];
            if(item<mosaic_browse_limit(SOURCE_WORLD)) {
                const char *kind=item<live_count()?"LIVE RADIO":
                    item<live_count()+LIVE_MIC_COUNT?"LIVE MIC":"SOUNDSCAPE";
                hud_text(h,232-text_w(&FONT_T,kind),timed?LICENCE_Y:COORDS_Y,&FONT_T,kind,100,HUD_DIM);
            }
        }
    }
    if(bottom>algo_top) {
        const char *algo=mosaic_sources[mosaic_source];
        int width=text_w(&FONT_S,algo);
        hud_text(h,232-text_w(&FONT_S,"ALGO"),algo_top,&FONT_S,"ALGO",100,HUD_DIM);
        hud_text(h,232-width,algo_top+15,&FONT_S,algo,width,HUD_WHITE);
        const char *label=0,*value=0;
        if(mosaic_source==SOURCE_APOREE) {
            static const char *const themes[AP_THEME_COUNT]={"ALL","WEATHER","BIRDS","WATER","URBAN","MACHINES","HOLLOW","SUBMERGED","IMPACT"};
            label="THEME";value=themes[ap_theme_filter];
        } else if(mosaic_source==SOURCE_WORLD) {
            label="COUNTRY";value=mosaic_world_country(radio_memory->live_country);
        } else if(mosaic_source==SOURCE_LIVE) {
            label="GENRE";value=live_genres[radio_memory->live_genre];
        }
        if(label) {
            hud_text(h,8,algo_top,&FONT_S,label,200,HUD_DIM);
            hud_text(h,8,algo_top+15,&FONT_S,value,216-width,HUD_WHITE);
        }
        if(knobs) {
            hud_rect(h,0,HUD_KNOB_TOP,240,226-HUD_KNOB_TOP,HUD_BLACK);
            static const char *const lengths[AP_LENGTH_COUNT]={"ALL","< 2 MIN","2-5 MIN","5+ MIN"};
            if(mosaic_source==SOURCE_APOREE) {
                static const char *const regions[AP_REGION_COUNT]={"ALL","EUROPE","ASIA","AFRICA","N AMER","S AMER","OCEANIA","ANTARC"};
                static const char *const ends[AP_END_COUNT]={"LOOP","NEXT","STOP"};
                static const char *const fades[AP_FADE_COUNT]={"35 MS","70 MS","140 MS"};
                hud_choice(h,0,"LENGTH",lengths[ap_length_filter]);
                hud_choice(h,1,"REGION",regions[radio_memory->ap_region]);
                hud_choice(h,2,"END",ends[radio_memory->ap_end]);
                hud_choice(h,3,"FADE",fades[radio_memory->ap_fade]);
            } else if(mosaic_source!=SOURCE_DEMO) {
                hud_number(h,0,"LEVEL",mosaic.input.level,"%",0,100);
                hud_number(h,1,"PAN",mosaic.input.pan,"",-100,100);
                hud_number(h,2,"SEND",mosaic.fx_send[RADIO_INPUT],"%",0,100);
                hud_choice(h,3,"MON",radio_monitor?"ON":"OFF");
            } else for(unsigned i=0;i<4;i++) hud_none(h,i);
        }
        if(bottom>226) {
            const char *favorite=mosaic_shift_hint();
            const char *action=unavailable?"SEL:RETRY":mosaic_source==SOURCE_APOREE?
                "SELECT:FILE|SEL:TUNE":mosaic_source==SOURCE_USB?"SEL:LISTEN":"SELECT:STATION|SEL:TUNE";
            const char *hint=mosaic_receiving() && !(plat_buttons()&RB(OCTUP))?"REC:CAPTURE":
                *favorite?favorite:"OCT- GLO:WI-FI";
            if(shifted) hud_footer(h,mosaic_source==SOURCE_APOREE?"SEL:RANDOM":"OCT- GLO:WI-FI","REC:USB CAPTURE");
            else hud_footer(h,action,hint);
        }
    }
}

#define WAVE_W 216u
#define WAVE_STRIDE 3u
static unsigned hud_wave_start, hud_trim_span;
static RTD_UI void hud_wave_prepare(unsigned slot)
{
    RadioClip recording={0};
    const RadioClip *clip=&takes[slot];
    uint32_t span,frames,serial;
    RadioCache cache;
    if(radio_recording) {
        recording.frames=sam_len&~63u;recording.data=sam_data;
        clip=&recording;
    }
    frames=clip->frames;
    serial=radio_recording?UINT32_MAX:clip->serial;
    const RadioLayer *layer=&mosaic.layer[slot];
    unsigned start=radio_recording?0:mosaic_bound(frames,layer->in);
    unsigned last=radio_recording?frames:mosaic_bound(frames,layer->out);
    hud_trim_span=last-start;
    if(mosaic_fine_trim(plat_buttons())) {
        unsigned center=mosaic_trim_out?last:start;
        int width=mosaic_limit((int)hud_trim_span/2,1,1+(int)frames/16);
        start=(unsigned)mosaic_limit((int)center-width/2,0,(int)frames-width);
        last=start+(unsigned)width;
    }
    span=radio_recording?sam_capture_frames:last-start;
    if(slot!=wave_slot || serial!=wave_serial || span!=wave_span ||
       start!=hud_wave_start || (radio_recording && wave_read>last+WAVE_STRIDE)) {
        memset(wave_low,0,sizeof wave_low);memset(wave_high,0,sizeof wave_high);
        wave_read=start;wave_slot=slot;wave_span=span;wave_serial=serial;hud_wave_start=start;
    }
    /* Bound resampling work on knob turns. Recording still appends decoded peaks. */
    unsigned stride=radio_recording?WAVE_STRIDE:1u+span/(WAVE_W*3u);
    cache.block=UINT16_MAX;
    while(wave_read<last) {
        unsigned col=(unsigned)((wave_read-start)*WAVE_W/span);
        int sample=mosaic_sample(clip,&cache,wave_read)/256;
        unsigned end=span<WAVE_W?(wave_read-start+1u)*WAVE_W/span:col+1u;
        for(;col<end;col++) {
            if(sample>wave_high[col]) wave_high[col]=(int8_t)sample;
            if(sample<wave_low[col]) wave_low[col]=(int8_t)sample;
        }
        wave_read+=stride;
    }
}
static __attribute__((noinline)) int hud_wave_x(unsigned frame)
{
    unsigned offset=(unsigned)mosaic_limit((int)frame-(int)hud_wave_start,0,(int)wave_span);
    return 12+(int)(offset*215u/wave_span);
}
static RTD_UI int hud_grain_x(unsigned slot)
{
    const RadioVoice *v=&radio_voices[slot];
    unsigned phase=(unsigned)mosaic_limit((v->kind==RADIO_CLOUD?(int)v->grain_anchor:0)+
        ((int)mosaic_morph(slot,0)-GRAIN_CENTER_DEFAULT)*516,0,65535);
    return 12+(int)(phase*215u/65535u);
}
static RTD_UI void hud_wave(Hud h,unsigned slot,int top,int bottom,int grain)
{
    const RadioLayer *l=&mosaic.layer[slot];
    const RadioVoice *v=&radio_voices[slot];
    const RadioClip *clip=&takes[slot];
    int center=(top+bottom)/2, scale=(bottom-top)/2-6, x,cursor;
    int display_peak=128;
    unsigned i;
    if(h.origin>bottom+5 || h.origin+(int)cv_h<top-5) return;
    hud_frame(h,7,top-5,226,bottom-top+11,5,HUD_DIM);
    hud_line(h,9,center,230,center,HUD_GRID);
    if(clip->frames || radio_recording) {
        if(grain) {
            int pos=hud_grain_x(slot);
            int spread=4+(int)l->spread/4;
            hud_rect(h,pos-spread>12?pos-spread:12,top,
                mosaic_limit(pos+spread,12,228)-mosaic_limit(pos-spread,12,228),bottom-top+1,HUD_GRID);
        }
        if(!radio_recording) {
            display_peak=32; /* Up to 4x visual zoom for quiet clips. */
            for(i=0;i<WAVE_W;i++) {
                if(wave_high[i]>display_peak) display_peak=wave_high[i];
                if(-wave_low[i]>display_peak) display_peak=-wave_low[i];
            }
        }
        for(i=0;i<WAVE_W;i++) {
            int lo=center-wave_high[i]*scale/display_peak,hi=center-wave_low[i]*scale/display_peak;
            hud_rect(h,12+(int)i,lo,1,hi-lo+1,HUD_WHITE);
        }
        if(!radio_recording) {
            unsigned first=mosaic_bound(clip->frames,l->in), last=mosaic_bound(clip->frames,l->out);
            for(i=1;ui_page==PG_SYNTH && i<l->slices;i++) {
                x=hud_wave_x(first+(last-first)*i/l->slices);
                hud_line(h,x,top,x,bottom,HUD_DIM);
            }
            if(wave_span==hud_trim_span) {
                hud_line(h,12,top,12,bottom,HUD_RED);
                hud_line(h,227,top,227,bottom,HUD_RED);
            } else {
                x=hud_wave_x(mosaic_trim_out?last:first);
                hud_line(h,x,top,x,bottom,HUD_RED);
            }
        }
        MosaicTransport transport=mosaic_transport(slot);
        if(radio_recording || (transport.kind && transport.last<=clip->frames)) {
            cursor=radio_recording?12+(int)sam_len*215/(int)sam_capture_frames:hud_wave_x(transport.head);
            hud_line(h,cursor,top,cursor,bottom,grain?HUD_RED:HUD_WHITE);
        }
        if(grain && mosaic_grain_wet(l) && v->kind==RADIO_CLOUD) for(i=0;i<FM1_GRAIN_VOICES;i++) {
            const Fm1GrainVoice *gv=&v->grain.voices[i];
            if(gv->frames) {
                int p=hud_wave_x(v->first+(gv->position>>16));
                hud_rect(h,p,top+5+(int)i*4,2,3,HUD_RED);
            }
        }
    } else hud_text(h,91,center-7,&FONT_T,"NO WAVEFORM",74,HUD_DIM);
}
static RTD_UI void hud_edit(Hud h,int shifted)
{
    static const char *const enabled[]={"OFF","ON"};
    static const char *const fades[]={"OFF","5 MS","10 MS","20 MS","40 MS","80 MS"};
    const RadioClip *clip=&takes[mosaic.slot];
    const RadioLayer *l=&mosaic.layer[mosaic.slot];
    if(shifted) {
        char value[12];
        if(l->slices) snprintf(value,sizeof value,"%u",(unsigned)l->slices);
        else w_cpy(value,"OFF",sizeof value);
        hud_choice(h,0,"SLICES",value);
        hud_choice(h,1,"AUTO",enabled[mosaic.autoplay]);
        hud_choice(h,2,"FADE",fades[l->fade]);
        hud_number(h,3,"GAIN",mosaic_clip_db(l->clip_trim)," DB",-12,18);
    } else {
        if(!radio_recording && clip->frames) {
            char in[14],out[14];
            unsigned rate=mosaic_rate(clip);
            hud_time(in,sizeof in,mosaic_bound(clip->frames,l->in),rate);
            hud_time(out,sizeof out,mosaic_bound(clip->frames,l->out),rate);
            hud_scale(h,hud_column(h,0,"IN",in,1),l->in,0,l->out);
            hud_scale(h,hud_column(h,1,"OUT",out,1),l->out,l->in,127);
        } else {
            hud_choice(h,0,"IN","-");
            hud_choice(h,1,"OUT","-");
        }
        hud_choice(h,2,"LOOP",mosaic_loops[l->loop]);
        if(mosaic_fine_trim(plat_buttons()))
            hud_number(h,3,"TUNE",mosaic.stretch_pitch[mosaic.slot].tune," CT",-CLIP_TUNE_LIMIT,CLIP_TUNE_LIMIT);
        else hud_choice(h,3,"MON",radio_monitor?"ON":"OFF");
    }
    int fine=mosaic_fine_trim_available();
    hud_footer(h,shifted?(mosaic.manual_gain&(1u<<mosaic.slot)?"SEL:AUTO GAIN OFF":"SEL:AUTO GAIN ON"):"SELECT:PAGE|SEL:DRY/FX",
        shifted?"REC:USB":fine?"OCT+:TRIM/TUNE":"OCT-:EDIT");
}

static RTD_UI float hud_response_height(float power)
{
    unsigned exponent=0;
    if(power<=0) return 0;
    while(power<0.5f && exponent<18u) {power*=2;exponent++;}
    return fm_clampf((18.0f-(float)exponent+power)*6.5f,0,112);
}
/* Sample Morph once so all LCD strips show the same filter curve. */
typedef struct { uint8_t y[FFT_BINS],mark; } HudFilter;
static RTD_UI void hud_filter_prepare(HudFilter *curve,unsigned slot)
{
    const RadioLayer *l=mosaic_fx_layer(slot);
    unsigned cut=mosaic_morph_live(slot,MORPH_CUT),cutoff=(unsigned)mosaic_hz(cut);
    curve->mark=l->filter?13+cut*192/127:0;
    for(unsigned b=0;b<FFT_BINS;b++) {
        int response=65;
        unsigned hz=fft_hz[b];
        float ratio=(float)hz/(float)cutoff;
        if(l->filter) {
            float square=ratio*ratio, q=.8f+l->res*.035f;
            float a=(1-square)*(1-square)+square/(q*q), n=l->filter==1?1:l->filter==2?square*square:square;
            float power=n/(a+.0001f);
            response=158-(int)hud_response_height(power*.012f);
        }
        curve->y[b]=(uint8_t)response;
    }
}
static RTD_UI void hud_filter_graph(Hud h,const HudFilter *curve)
{
    unsigned b;
    int previous=100;
    if(h.origin>=183 || h.origin+(int)cv_h<=34) return;
    hud_frame(h,7,35,226,131,4,HUD_DIM);
    for(b=0;b<4;b++) hud_line(h,13,48+(int)b*35,226,48+(int)b*35,HUD_GRID);
    for(b=0;b<FFT_BINS;b++) {
        int x=13+(int)b*212/(FFT_BINS-1),response=curve->y[b];
        if(!(b%5u)) {
            static const char *const ticks[]={"80","220","604","1.6K","4.5K","12K"};
            hud_line(h,x,42,x,159,HUD_GRID);
            hud_text(h,x>207?207:x,168,&FONT_T,ticks[b/5u],29,HUD_DIM);
        }
        if(b) hud_line(h,13+(int)(b-1u)*212/(FFT_BINS-1),previous,x,response,HUD_WHITE);
        previous=response;
    }
    if(curve->mark) hud_line(h,curve->mark,42,curve->mark,159,HUD_RED);
}
static RTD_UI void hud_echo_graph(Hud h)
{
    if(h.origin>=180 || h.origin+(int)cv_h<=40) return;
    const int origin=18,span=204,center=112;
    int comb=mosaic.echo.sync==EF_ECHO_COMB;
    unsigned dt=comb?mosaic.echo.time+EF_ECHO_COMB_MIN_TENTHS:mosaic_echo_ms();
    unsigned range=comb?400u:3000u,send=mosaic_channel_base(mosaic_surface_channel(),MORPH_DELAY),feedback=mosaic.echo.feedback;
    int tone=mosaic.echo.tone;
    hud_frame(h,7,40,226,138,5,HUD_DIM);
    hud_line(h,origin,center,origin+span,center,HUD_GRID);
    for(int second=0;second<=3;second++) {
        int x=origin+second*span/3;
        hud_line(h,x,66,x,163,HUD_GRID);
    }
    hud_text(h,origin,48,&FONT_T,"0",20,HUD_DIM);
    hud_text(h,comb?186:202,48,&FONT_T,comb?"40 MS":"3 S",41,HUD_DIM);
    int height=7+(int)send*2/5;
    hud_line(h,origin,center-height,origin,center+height,HUD_DIM);
    uint16_t color=send?HUD_WHITE:HUD_DIM;
    for(unsigned i=1;i<=12u && i*dt<=range && height;i++) {
        int x=origin+(int)(i*dt*span/range);
        int width=1+(ECHO_TONE_MAX-tone)/2;
        uint16_t edge=i==1 && send?HUD_RED:color;
        int top=center-height,bottom=center+height;
        if(mosaic.echo.ping && mosaic.echo.width) {
            if(i&1u) bottom=center;
            else top=center;
        }
        hud_line(h,x,top,x,bottom,edge);
        if(top!=center) hud_line(h,x-width,top,x+width,top,edge);
        if(bottom!=center) hud_line(h,x-width,bottom,x+width,bottom,edge);
        height=height*(int)feedback/100;
    }
}

static RTD_UI void hud_plate_graph(Hud h,unsigned send,int decay,int damp,int pre)
{
    if(h.origin>=180 || h.origin+(int)cv_h<=40) return;
    const int zero=25,center=112;
    const int onset=zero+pre*2,span=54+decay*14/5;
    const int height=16+(int)send/4;
    hud_frame(h,7,40,226,138,5,HUD_DIM);
    hud_line(h,zero,center,219,center,HUD_GRID);
    hud_text(h,15,46,&FONT_T,"PRE",32,HUD_DIM);
    int label_width=text_w(&FONT_T,"TAIL SHAPE");
    hud_text(h,225-label_width,46,&FONT_T,"TAIL SHAPE",label_width,HUD_DIM);
    hud_line(h,zero,63,onset,63,HUD_DIM);
    hud_line(h,zero,60,zero,66,HUD_DIM);
    hud_line(h,onset,60,onset,66,HUD_RED);
    hud_line(h,onset,70,onset,152,HUD_DARK_RED);
    /* A sketch of the settings above two measured stereo return meters.
     * The outer envelope follows decay. The fine texture recedes with damping. */
    for(int n=0;n<=32;n++) {
        int x=onset+2+n*span/32;
        int left=32-n;
        int envelope=(height*left*left+512)/1024;
        hud_pixel(h,x,center-envelope,HUD_DIM);
        if(envelope) hud_pixel(h,x,center+envelope,HUD_DIM);
        if(envelope>=3) {
            int texture=(envelope*(50-damp))/50;
            int up=(3+n*5%7)*texture/10;
            int down=(3+n*3%7)*texture/10;
            uint16_t color=send?HUD_WHITE:HUD_DIM;
            hud_pixel(h,x,center-up,color);
            hud_pixel(h,x,center+down,color);
            if(n<8) hud_pixel(h,x,center+down+1,HUD_DIM);
        }
    }
}

static RTD_UI void hud_grain(Hud h,int shifted)
{
    unsigned slot=mosaic.slot;
    const RadioLayer *l=&mosaic.layer[slot];
    static const char *const rates[]={"1/16X","1/8X","1/4X","1/2X","1X","2X","4X"};
    if(shifted) {
        unsigned wet=mosaic_grain_wet(l),scan=mosaic_scan_index(l),spacing=mosaic_grain_interval(l);
        unsigned density=4u+mosaic_morph(slot,2)*76u/127u;
        unsigned milliseconds=(1000u<<spacing)/density;
        char multiplier[10],interval[14];
        snprintf(multiplier,sizeof multiplier,"%uX",1u<<spacing);
        if(milliseconds<1000u) snprintf(interval,sizeof interval,"%u MS",milliseconds);
        else hud_time(interval,sizeof interval,milliseconds,1000);
        hud_choice(h,0,"SCAN",rates[scan]);
        hud_number(h,1,"WET",wet,"%",0,100);
        hud_choice(h,2,"INTVL",multiplier);
        const char *quality=grain_quality==GRAIN_AUTO?(grain_eco?"AUTO 22K":"AUTO 44K"):
            grain_quality==GRAIN_ECO?"22K":"44K";
        hud_choice(h,3,"QUAL",quality);
        hud_text(h,8,177,&FONT_T,"GRAIN INTERVAL",105,HUD_DIM);
        hud_text(h,110,177,&FONT_T,interval,70,HUD_WHITE);
    } else {
        hud_number(h,0,"OFFSET",((int)l->position-GRAIN_CENTER_DEFAULT)*100/127,"%",-25,74);
        hud_number(h,1,"SIZE",10+l->size*230/127," MS",10,240);
        hud_number(h,2,"DENSITY",4+l->density*76/127,"/S",4,80);
        hud_number(h,3,"SPREAD",l->spread*100/127,"%",0,100);
    }
    hud_footer(h,shifted?"SELECT:PAGE":"SELECT:PAGE|OCT-:SCAN/WET","SEL:FREEZE");
}
static const char *const hud_stretch_rates[]={"4 KHZ","8 KHZ","16 KHZ"};
static RTD_UI void hud_stretch(Hud h,int shifted)
{
    static const char *const qualities[]={"AUTO","8K RAM","8K XIP","16K PAIR","16K ALL","16K ECO"};
    unsigned slot=mosaic.slot;
    if(shifted) {
        const MosaicStretch *stretch=mosaic_stretch_for(slot);
        unsigned underruns=stretch && radio_voices[slot].kind==RADIO_STRETCH?stretch->underruns:stretch_last_underruns[slot];
        const char *const labels[]={"DROPS","REBUF","FFT US","CPU"};
        unsigned values[]={underruns,(unsigned)radio_rebuffers,stretch_fft_ticks/(16u*PLAT_TICKS_PER_US),
                           plat_cpu_pct()};
        char value[22];
        for(unsigned i=0;i<4;i++) {
            snprintf(value,sizeof value,"%u%s",values[i],i==3?"%":"");
            hud_column(h,i,labels[i],value,0);
        }
    } else {
        hud_number(h,0,"RATIO",8<<stretch_ratios[slot],"X",8,32);
        hud_choice(h,1,"QUAL",qualities[stretch_quality]);
        hud_number(h,2,"PITCH",mosaic.stretch_pitch[slot].notes," ST",-ST_NOTE_LIMIT,ST_NOTE_LIMIT);
        hud_number(h,3,"FINE",mosaic.stretch_pitch[slot].cents," CT",-ST_CENT_LIMIT,ST_CENT_LIMIT);
    }
    const char *play=stretch_test_mask?"OCT- PLAY:STOP TEST":shifted?"PLAY:TEST":
        radio_voices[slot].kind==RADIO_STRETCH?"PLAY:STOP":"PLAY:START";
    hud_footer(h,play,shifted || stretch_test_mask?"SELECT:PAGE":"SELECT:PAGE|OCT-:DIAG");
}
static RTD_UI void hud_mini_wave(Hud h,const RadioClip *clip,const RadioLayer *layer)
{
    RadioCache cache;
    cache.block=UINT16_MAX;
    unsigned first=layer->in*216u/127u, last=layer->out*216u/127u;
    hud_rect(h,12+(int)first,45,(int)(last-first),12,HUD_PANEL);
    for(unsigned x=0;x<WAVE_W;x+=3) {
        int sample=mosaic_sample(clip,&cache,x*clip->frames/WAVE_W);
        int height=sample<0?-sample:sample;
        height=1+(height>>13);
        hud_rect(h,12+(int)x,51-height,2,height*2,x>=first && x<last?HUD_WHITE:HUD_DIM);
    }
    int left=(int)(hud_wave_start*WAVE_W/clip->frames);
    int width=1+(int)(wave_span*WAVE_W/clip->frames);
    hud_frame(h,12+left,44,width,14,0,HUD_RED);
}
static RTD_UI void hud_sampler(Hud h)
{
    unsigned slot=mosaic.slot;
    const RadioClip *clip=&takes[slot];
    const RadioLayer *l=&mosaic.layer[slot];
    const RadioVoice *v=&radio_voices[slot];
    unsigned page=ui_page==PG_SYNTH?0u:ui_page==PG_GRAIN?1u:2u;
    int shifted=mosaic_shift_options(plat_buttons());
    static const char *const names[]={"CLIP","GRAIN","STRETCH"};
    static const char *const engines[]={"","CLIP","GRAIN"};
    char text[24];
    hud_head(h,names[page],page,3);
    if(h.origin==0) {
        unsigned rate=radio_recording?16000u>>sam_rate_shift:mosaic_rate(clip);
        hud_text(h,8,24,&FONT_S,radio_recording?mosaic_capture_name:clip->frames?clip->name:
            mosaic_usb_view?"USB AUDIO":"NO CLIP",155,radio_recording?HUD_RED:HUD_WHITE);
        if(clip->frames || radio_recording) {
            hud_time(text,sizeof text,radio_recording?sam_len:hud_trim_span,rate);
            hud_text(h,232-text_w(&FONT_S,text),24,&FONT_S,text,68,HUD_DIM);
        }
    }
    const int summary_y=167;
    int zoom=page==0u && wave_span!=hud_trim_span && !radio_recording;
    if(zoom && h.origin==40) hud_mini_wave(h,clip,l);
    hud_wave(h,slot,zoom?65:51,summary_y-11,page==1u);
    if(h.origin<summary_y+FONT_T.h && h.origin+(int)cv_h>summary_y) {
        const char *left=mosaic_loops[l->loop],*right="";
        char secondary[40];
        uint16_t color=HUD_DIM;
        if(radio_recording) {
            unsigned width=sam_capture_frames?sam_len*224u/sam_capture_frames:0;
            hud_rect(h,8,summary_y+3,224,3,HUD_GRID);
            hud_rect(h,8,summary_y+3,(int)(width>224u?224u:width),3,HUD_RED);
        } else {
            if(v->kind==RADIO_STRETCH || v->kind==RADIO_DIRECT || v->kind==RADIO_CLOUD) {
                const char *engine=v->kind==RADIO_STRETCH?names[2]:engines[v->kind];
                snprintf(text,sizeof text,"%s / %s",engine,mosaic_loops[v->loop]);
                left=text;
            }
            if(page==0u) right=mosaic.fx_bypass&(1u<<slot)?"DRY":"FX";
            else if(page==1u) {
                snprintf(secondary,sizeof secondary,"%s  %s%d ST",!mosaic_grain_wet(l)?"DRY":   /* The device has no %+d */
                    l->grain_scan&1u?"FREEZE":"SCAN",l->pitch>0?"+":"",(int)l->pitch);
                right=secondary;
            }
            else {
                const MosaicStretch *s=v->kind==RADIO_STRETCH?mosaic_stretch_for(slot):0;
                if(s) {
                    right=!s->ready?"PREPARING":s->starved?"BUFFERING":hud_stretch_rates[stretch_queues[slot].read_rate];
                    if(s->starved) color=HUD_RED;
                }
            }
            int left_width=134;
            int right_y=summary_y;
            if(page==2u && shifted) {
                snprintf(secondary,sizeof secondary,"RD %u US   MP3 %u US",
                    (unsigned)(stretch_read_ticks/(16u*PLAT_TICKS_PER_US)),
                    (unsigned)(radio_dec_n?radio_dec_us/radio_dec_n:0u));
                int width=text_w(&FONT_T,secondary);
                hud_text(h,232-width,summary_y,&FONT_T,secondary,width,HUD_DIM);
                left_width=mosaic_limit(218-width,0,left_width);
                right_y=summary_y+8;
            }
            hud_text(h,8,summary_y,&FONT_T,left,left_width,HUD_DIM);
            int width=text_w(&FONT_T,right);
            hud_text(h,width<=85?232-width:147,right_y,&FONT_T,right,85,color);
        }
    }
    if(page==0u) hud_edit(h,shifted);
    else if(page==1u) hud_grain(h,shifted);
    else hud_stretch(h,shifted);
}
static RTD_UI void hud_fx(Hud h,const HudFilter *curve)
{
    unsigned slot=mosaic_surface_channel();
    const RadioLayer *l=mosaic_fx_layer(slot);
    const RadioClip *clip=&takes[slot];
    int shifted=mosaic_fx_shift(plat_buttons());
    hud_head(h,mosaic_fx[mosaic_fxpage],mosaic_fxpage,FX_COUNT);
    hud_text(h,8,20,&FONT_S,slot==RADIO_INPUT?"INPUT":clip->frames?clip->name:"NO CLIP",152,HUD_WHITE);
    if(mosaic_fxpage==FX_FILTER) {
        hud_filter_graph(h,curve);
        hud_choice(h,0,"MODE",mosaic_filters[l->filter]);
        hud_number(h,1,"CUTOFF",(int)mosaic_hz(l->cutoff)," HZ",80,7500);
        hud_number(h,2,"RES",(l->res*100+63)/127,"%",0,100);
        hud_none(h,3);
    } else if(mosaic_fxpage==FX_ECHO) {
        const EchoSettings *echo=&mosaic.echo;
        hud_echo_graph(h);
        if(shifted) {
            hud_choice(h,0,"MODE",echo->ping?"PING PONG":"STEREO");
            hud_choice(h,1,"SYNC",echo->sync==EF_ECHO_COMB?"COMB":echo->sync?"CLOCK":"FREE");
            hud_number(h,2,"WIDTH",echo->width,"%",0,100);
            hud_number(h,3,"RETURN",echo->level,"%",0,100);
        } else {
            hud_number(h,0,"SEND",(int)mosaic_channel_base(slot,MORPH_DELAY),"%",0,100);
            if(echo->sync==EF_ECHO_COMB) {
                unsigned t=echo->time+EF_ECHO_COMB_MIN_TENTHS;
                char ms[12];
                snprintf(ms,sizeof ms,"%u.%u MS",t/10u,t%10u);
                hud_scale(h,hud_column(h,1,"COMB",ms,1),echo->time,0,100);
            } else hud_number(h,1,"TIME",(int)mosaic_echo_ms()," MS",EF_ECHO_MIN_MS,EF_ECHO_MAX_MS);
            hud_number(h,2,"FB",echo->feedback,"%",0,90);
            hud_number(h,3,"TONE",echo->tone,"",ECHO_TONE_MIN,ECHO_TONE_MAX);
        }
    } else if(mosaic_fxpage==FX_PLATE) {
        const uint16_t config=mosaic.plate_config;
        int decay=(int)plate_setting(config,PLATE_DECAY);
        int damp=(int)plate_setting(config,PLATE_DAMP);
        int pre=(int)plate_setting(config,PLATE_PRE_MS);
        unsigned send=mosaic_channel_base(slot,MORPH_REVERB);
        hud_plate_graph(h,send,decay,damp,pre);
        if(shifted) {
            const PlateShift *shift=&mosaic.plate_shift;
            hud_number(h,0,"RETURN",shift->level,"%",0,100);
            hud_number(h,1,"TONE",shift->tone,"%",0,100);
            hud_number(h,2,"MOD",shift->mod_depth,"%",0,100);
            hud_number(h,3,"DLY>REV",shift->delay_send,"%",0,100);
        } else {
            hud_number(h,0,"SEND",send,"%",0,100);
            hud_number(h,1,"DECAY",(decay*100+15)/PLATE_SETTING_MAX,"%",0,100);
            hud_number(h,2,"DAMP",(damp*100+15)/PLATE_SETTING_MAX,"%",0,100);
            hud_number(h,3,"PRE DLY",pre," MS",0,PLATE_SETTING_MAX);
        }
        if(!plate_pcm) hud_text(h,12,52,&FONT_T,"REVERB UNAVAILABLE",160,HUD_RED);
        else if(radio_memory->plate_frozen) hud_text(h,181,22,&FONT_T,"FROZEN",52,HUD_RED);
    }
    int playing=radio_voices[slot].kind==RADIO_DIRECT || radio_voices[slot].kind==RADIO_CLOUD ||
        radio_voices[slot].kind==RADIO_STRETCH;
    const char *hint=slot==RADIO_INPUT?"":playing?"PLAY:STOP":"PLAY:START";
    const char *shift=mosaic_shift_hint();
    const char *right=*shift?shift:"SELECT:PAGE";
    if(mosaic_fxpage==FX_PLATE && plate_pcm)
        hint=radio_memory->plate_frozen?"SEL:THAW":"SEL:FREEZE";
    else if(mosaic_fxpage==FX_FILTER && slot!=RADIO_INPUT && radio_voices[slot].kind==RADIO_DIRECT)
        right="SEL:DRY/FX|SELECT:PAGE";
    hud_footer(h,hint,right);
}
static RTD_UI void hud_steps(Hud h)
{
    enum { LEFT=27, TOP=56, STEP_STRIDE=12, GROUP_GAP=5, ROW_STRIDE=33, CELL_HEIGHT=19 };
    static const char *const labels[]={"1","2","3","RAD"};
    unsigned selected=mosaic_surface_channel();
    for(unsigned group=0;group<RADIO_STEPS/4u;group++) {
        int x=LEFT+(int)group*(4*STEP_STRIDE+GROUP_GAP);
        char number[4];
        snprintf(number,sizeof number,"%u",group*4u+1u);
        hud_text(h,x,40,&FONT_T,number,24,HUD_DIM);
        if(group) hud_line(h,x-4,TOP-2,x-4,TOP+RADIO_INPUT*ROW_STRIDE+CELL_HEIGHT-1,HUD_GRID);
    }
    for(unsigned slot=0;slot<=RADIO_INPUT;slot++) {
        const RadioLayer *layer=mosaic_fx_layer(slot);
        int y=TOP+(int)slot*ROW_STRIDE;
        int label_y=y+(CELL_HEIGHT-FONT_T.h)/2;
        int width=text_w(&FONT_T,labels[slot]);
        int focus=slot==selected,here=mosaic_sequencer(slot)==SEQ_STEPS;
        unsigned length=mosaic_step_length(slot);
        if(focus) {
            hud_rect(h,2,y-4,236,CELL_HEIGHT+8,HUD_FOCUS);
            hud_rect(h,2,y-4,23,CELL_HEIGHT+8,HUD_RED);
        }
        hud_text(h,14-width/2,label_y,&FONT_T,labels[slot],20,focus?HUD_BLACK:HUD_DIM);
        for(unsigned step=0;step<RADIO_STEPS;step++) {
            int x=LEFT+(int)step*STEP_STRIDE+(int)(step/4u)*GROUP_GAP;
            uint8_t hit=layer->hits[step];
            uint16_t color=hit?(focus?HUD_RED:HUD_WHITE):focus?HUD_DIM:HUD_GRID;
            if(step>=length) {                       /* Past the row's STEPS: a mark, no cell */
                hud_rect(h,x+4,y+(CELL_HEIGHT-2)/2,2,2,hit || focus?HUD_DIM:HUD_GRID);
                continue;
            }
            int held=focus && radio_memory->step_show && (radio_memory->step_held>>step&1u);
            hud_frame(h,x,y,10,CELL_HEIGHT,0,held?HUD_WHITE:color);
            if(hit && slot!=RADIO_INPUT && mosaic_step_edited(&mosaic.step[slot][step])) hud_rect(h,x+2,y+CELL_HEIGHT-4,6,2,color);
            if(hit) {
                if(slot!=RADIO_INPUT && takes[slot].frames && layer->slices && hit<9) {
                    char number[2]={(char)('0'+hit),0};
                    hud_text(h,x+2,label_y,&FONT_T,number,7,color);
                } else {                             /* Hollow while the track is on another sequencer */
                    hud_rect(h,x+2,y+(CELL_HEIGHT-6)/2,6,6,color);
                    if(!here) hud_rect(h,x+3,y+(CELL_HEIGHT-6)/2+1,4,4,focus?HUD_FOCUS:HUD_BLACK);
                }
            }
            if(mosaic_steps_running(slot) && pattern_step && radio_memory->step_tick[slot]==step) hud_rect(h,x,y-3,10,1,HUD_WHITE);
        }
    }
}
static RTD_UI void hud_euclid(Hud h)
{
    enum { CENTER_X=120, CENTER_Y=103 };
    unsigned selected=mosaic_surface_channel();
    if(h.origin<176 && h.origin+(int)cv_h>27) {
        for(unsigned slot=0;slot<=RADIO_INPUT;slot++) {
            const RadioLayer *layer=mosaic_fx_layer(slot);
            int center=CENTER_X, radius=18+(int)slot*17;
            int focus=slot==selected,here=mosaic_sequencer(slot)==SEQ_EUCLID;
            /* Red is only for the track in view: a thick ring with larger pulses. */
            for(int r=radius-focus;r<=radius+focus;r++) for(unsigned i=0;i<32;i++) {
                float a=(float)i*FM_TWO_PI/32;
                float b=(float)(i+1u)*FM_TWO_PI/32;
                hud_line(h,center+(int)(fm_cosf(a)*r),CENTER_Y+(int)(fm_sinf(a)*r),
                    center+(int)(fm_cosf(b)*r),CENTER_Y+(int)(fm_sinf(b)*r),focus?HUD_RED:HUD_GRID);
            }
            for(unsigned i=0;i<layer->steps;i++) {
                float angle=(float)i*FM_TWO_PI/layer->steps-FM_PI*.5f;
                int x=center+(int)(fm_cosf(angle)*radius),y=CENTER_Y+(int)(fm_sinf(angle)*radius);
                int size=focus?3:2;
                /* A pulse is solid when it plays and hollow while the track is on another sequencer. */
                if(!mosaic_euclid_pulse(layer,i)) hud_rect(h,x-1,y-1,focus?3:2,focus?3:2,focus?HUD_BLACK:HUD_DIM);
                else {
                    hud_rect(h,x-size,y-size,2*size+1,2*size+1,HUD_WHITE);
                    if(!here) hud_rect(h,x-size+1,y-size+1,2*size-1,2*size-1,HUD_BLACK);
                }
                if(here && mosaic_channel_running(slot) && pattern_step &&
                    (pattern_step-1u)%layer->steps==i)
                    hud_frame(h,x-size-2,y-size-2,2*size+5,2*size+5,0,HUD_WHITE);
            }
        }
    }
    static const char *const labels[]={"TRK 1","TRK 2","TRK 3","RADIO"};
    for(unsigned slot=0;slot<=RADIO_INPUT;slot++) {
        const RadioLayer *layer=mosaic_fx_layer(slot);
        int y=(slot&1u)?130:45;
        int right=slot>=2;
        const char *mode=slot==RADIO_INPUT?(layer->mode==2?"GATE":"STEPS"):mosaic_sequencers[mosaic_sequencer(slot)];
        int label_x=right?232-text_w(&FONT_S,labels[slot]):8;
        int mode_x=right?232-text_w(&FONT_T,mode):8;
        int focus=slot==selected;
        if(focus) hud_rect(h,label_x-4,y-1,text_w(&FONT_S,labels[slot])+8,FONT_S.h+2,HUD_RED);
        hud_text(h,label_x,y,&FONT_S,labels[slot],50,focus?HUD_BLACK:HUD_WHITE);
        hud_text(h,mode_x,y+17,&FONT_T,mode,50,mosaic_sequencer(slot)==SEQ_EUCLID?HUD_WHITE:HUD_DIM);
    }
}
static const char *hud_orbit(Hud h,int shifted)
{
    enum { ROLL_TOP=42, ROLL_BOTTOM=138, ROLL_LEFT=19, STEP_STRIDE=13, TRACK_TOP=144 };
    static const char *const rates[]={"1/2 X","2/3 X","1 X","4/3 X","2 X"};
    static const char *const directions[]={"FWD","REV","BOUNCE","PARTICLE"};
    const OrbitPhrase *phrase=&mosaic.orbit;
    const OrbitHead *head=&phrase->head[mosaic.slot];
    unsigned cursor=radio_memory->orbit_cursor%phrase->length;
    char step[32];
    unsigned note=phrase->notes[cursor];
    if(note) snprintf(step,sizeof step,"STEP %u/%u   %s%d ST",cursor+1u,phrase->length,note>8u?"+":"",(int)note-8);
    else snprintf(step,sizeof step,"STEP %u/%u   REST",cursor+1u,phrase->length);
    hud_text(h,8,21,&FONT_S,step,152,HUD_WHITE);
    const int pitch_height=(ROLL_BOTTOM-ROLL_TOP)/NKEYS;
    const int pitch_bottom=ROLL_BOTTOM-2;
    for(unsigned key=0;key<NKEYS;key++) {
        unsigned pitch=(key+5u)%12u;
        int black=(0x54au>>pitch)&1u;
        int y=pitch_bottom-((int)key+1)*pitch_height;
        hud_rect(h,4,y,black?8:13,pitch_height-1,note==key+1u?HUD_RED:black?HUD_GRID:HUD_WHITE);
        if(!black) hud_pixel(h,17,y,HUD_DIM);
        if(!pitch) hud_line(h,ROLL_LEFT,y+pitch_height,ROLL_LEFT+RADIO_STEPS*STEP_STRIDE-2,y+pitch_height,HUD_GRID);
    }
    for(unsigned i=0;i<RADIO_STEPS;i++) {
        int x=ROLL_LEFT+(int)i*STEP_STRIDE;
        uint16_t color=i==cursor?HUD_RED:HUD_GRID;
        hud_frame(h,x,ROLL_TOP,STEP_STRIDE-1,ROLL_BOTTOM-ROLL_TOP,0,color);
        if(i<phrase->length && phrase->notes[i]) {
            int y=pitch_bottom-(int)phrase->notes[i]*pitch_height;
            hud_rect(h,x+2,y,STEP_STRIDE-5,pitch_height,i==cursor?HUD_RED:HUD_WHITE);
        }
    }
    for(unsigned slot=0;slot<RADIO_TRACKS;slot++) {
        int y=TRACK_TOP+(int)slot*14;
        const OrbitMotion *motion=&radio_memory->orbit_motion[slot];
        unsigned played=motion->played;
        int enabled=phrase->head[slot].enabled;
        uint16_t color=slot==mosaic.slot?HUD_RED:HUD_WHITE;
        char number[2]={(char)('1'+slot),0};
        if(slot==mosaic.slot) hud_rect(h,4,y-1,13,12,HUD_RED);
        hud_text(h,8,y-2,&FONT_T,number,9,slot==mosaic.slot?HUD_BLACK:enabled?HUD_WHITE:HUD_DIM);
        if(mosaic_sequencer(slot)!=SEQ_ORBIT) {      /* PLAY brings it here */
            hud_text(h,ROLL_LEFT+4,y-2,&FONT_T,mosaic_sequencers[mosaic_sequencer(slot)],60,HUD_DIM);
            continue;
        }
        hud_rect(h,ROLL_LEFT,y+3,(int)phrase->length*STEP_STRIDE-1,1,slot==mosaic.slot?HUD_RED:HUD_GRID);
        if(mosaic_channel_running(slot) && enabled && played<phrase->length)
            hud_rect(h,ROLL_LEFT+1+(int)played*STEP_STRIDE,y+1,10,5,color);
    }
    if(shifted) {
        hud_number(h,0,"LEN",phrase->length,"",1,RADIO_STEPS);
        hud_number(h,1,radio_memory->sync.bpm?"MIDI":"BPM",mosaic_tempo(),"",40,240);
        hud_number(h,2,"SWING",phrase->swing,"%",0,ORBIT_MAX_SWING);
        hud_number(h,3,"OFFSET",head->start%phrase->length,"",0,RADIO_STEPS-1);
        return "SELECT:SCALE";
    }
    hud_choice(h,0,"RATE",rates[head->rate]);
    hud_choice(h,1,"DIR",directions[head->direction]);
    hud_number(h,2,"TRANS",head->transpose," ST",-ORBIT_TRANSPOSE,ORBIT_TRANSPOSE);
    hud_choice(h,3,"HEAD",head->enabled?"ON":"OFF");
    return "SELECT:SCALE|ALGO:STEP";
}
static const char *const hud_mix_pages[]={"LEVEL","PAN","FX SEND"};

static RTD_UI void hud_mix(Hud h,int shifted)
{
    static const float limits[]={.0012f,.0025f,.005f,.009f,.016f,.028f,.05f,.089f,.158f,.281f,.5f,.89f};
    int show_fx=!shifted && mosaic_mix_page==MIX_FX;
    for(unsigned i=0;i<=RADIO_INPUT;i++) {
        int input=i==RADIO_INPUT;
        int x=HUD_KNOB_LEFT+(int)i*HUD_KNOB_STRIDE;
        char title[8];
        const char *name, *state;
        float power;
        int muted, level, pan;
        int solo=(radio_memory->solo_mask&(1u<<i))!=0;
        int excluded=mosaic_solo_excludes(i);
        if(input) {
            muted=mosaic.input.mute;
            state=muted?"MUTED":radio_demo_on && radio_monitor?"ON":
                mosaic_receiving() && radio_monitor?"LIVE":radio_want?"WAIT":"OFF";
            memcpy(title,"RADIO",sizeof "RADIO");
            name=mosaic_receiving()?mosaic_on_air():"";
            power=radio_memory->monitor_power;
            level=mosaic.input.level;
            pan=mosaic.input.pan;
        } else {
            const RadioLayer *l=&mosaic.layer[i];
            muted=l->mute;
            state=muted?"MUTED":!takes[i].frames?"EMPTY":
                mosaic_track_playing(i)?"PLAY":"STOP";
            memcpy(title,"TRK 1",sizeof "TRK 1");
            title[4]=(char)('1'+i);
            name=takes[i].frames?takes[i].name:"";
            power=radio_memory->clip_power[i];
            level=l->level;
            pan=l->pan;
        }
        if(solo) state="SOLO";
        else if(excluded && !muted) state="SILENT";
        int bypass=show_fx && (mosaic.fx_bypass&(1u<<i));
        if(show_fx) state=bypass?"FX OFF":"FX ON";
        uint16_t color=i==mosaic_surface_channel()?HUD_RED:HUD_WHITE;
        hud_frame(h,x,41,HUD_KNOB_WIDTH,137,3,i==mosaic_surface_channel()?HUD_DARK_RED:HUD_GRID);
        hud_text(h,x+5,45,&FONT_T,title,42,color);
        hud_text(h,x+5,59,&FONT_T,name,42,HUD_WHITE);
        if(h.origin<160 && h.origin+(int)cv_h>78)
        for(unsigned j=0;j<sizeof limits/sizeof *limits;j++) {
            int y=154-(int)j*7;
            uint16_t fill=HUD_GRID;
            if(!muted && !excluded && power>=limits[j]*limits[j]) fill=j>=10?HUD_RED:HUD_WHITE;
            hud_rect(h,x+15,y,23,4,fill);
        }
        hud_text(h,x+5,161,&FONT_T,state,40,muted || solo || bypass?HUD_RED:HUD_DIM);
        if(h.origin+(int)cv_h<=HUD_KNOB_TOP || h.origin>=226) continue;
        if(shifted) hud_choice(h,i,"MIX",solo?"SOLO":muted?"MUTED":"NORMAL");
        else if(mosaic_mix_page==MIX_PAN) hud_number(h,i,"PAN",pan,"",-100,100);
        else if(mosaic_mix_page==MIX_FX) hud_number(h,i,input?"RAD FX":"SEND",mosaic.fx_send[i],"%",0,100);
        else hud_number(h,i,"LEVEL",level,"%",0,100);
    }
}
static RTD_UI void hud_envelope(Hud h,const RadioLayer *l)
{
    int a=12+l->attack*215/800,b=12+(l->length-l->release)*215/800,end=12+l->length*215/800;
    unsigned i;
    hud_frame(h,7,42,226,136,4,HUD_DIM);
    for(i=0;i<=4;i++) hud_line(h,12+(int)i*53,49,12+(int)i*53,169,HUD_GRID);
    hud_line(h,12,164,a,57,HUD_WHITE);hud_line(h,a,57,b,57,HUD_WHITE);hud_line(h,b,57,end,164,HUD_WHITE);
    hud_rect(h,a-2,55,4,4,HUD_RED);hud_rect(h,b-2,55,4,4,HUD_RED);
    hud_line(h,12,164,228,164,HUD_DIM);
}
static const char *const hud_morph_destinations[]={
    "POSITION","SIZE","DENSITY","SPREAD","CUTOFF","PAN","LEVEL","DELAY","REVERB","FINE"
};

static const char *const hud_morph_curves[]={"LINEAR","SMOOTH"};

static RTD_UI void hud_morph(Hud h,const RadioLayer *l,unsigned dest,int assigned)
{
    enum { LEFT=21, SPAN=198, TOP=58, BOTTOM=165 };
    int bottom=BOTTOM, center=(TOP+BOTTOM)/2;
    unsigned slot=mosaic_surface_channel();
    int a=mosaic_morph_point(slot,0,dest), b=mosaic_morph_point(slot,1,dest);
    int max=(int)mosaic_morph_max(dest);
    int ya=bottom-a*(bottom-TOP)/max, yb=bottom-b*(bottom-TOP)/max;
    unsigned curve=*mosaic_morph_curve(slot,dest);
    uint16_t color=assigned?HUD_WHITE:HUD_DIM;
    hud_text(h,10,23,&FONT_T,"DEST",33,HUD_DIM);
    hud_text(h,48,20,&FONT_S,hud_morph_destinations[dest],118,HUD_WHITE);
    const char *status=assigned?mosaic_morphs[l->morph]:"UNASSIGNED";
    int status_width=text_w(&FONT_T,status);
    hud_text(h,231-status_width,23,&FONT_T,status,status_width,assigned?HUD_RED:HUD_DIM);
    hud_frame(h,9,43,222,bottom-30,5,HUD_GRID);
    hud_line(h,LEFT+SPAN/2,51,LEFT+SPAN/2,bottom+7,HUD_GRID);
    hud_line(h,LEFT,center,LEFT+SPAN,center,HUD_GRID);
    int prev=ya;
    for(unsigned i=1;i<=16;i++) {
        int y=ya+(yb-ya)*(int)mosaic_morph_shape(i*255u/16u,curve)/255;
        hud_line(h,LEFT+(int)((i-1)*SPAN/16u),prev,LEFT+(int)(i*SPAN/16u),y,color);
        prev=y;
    }
    hud_text(h,15,46,&FONT_T,"A",14,HUD_DIM);
    hud_text(h,215,46,&FONT_T,"B",12,HUD_DIM);
    if(!assigned || !l->morph || !(slot==RADIO_INPUT?mosaic_receiving():radio_voices[slot].kind)) return;
    unsigned phase=l->morph==2?mosaic_morph_phase(slot,dest):mosaic_morph_side(l)*256u;
    if(l->morph==2) {
        unsigned length=154u / *mosaic_morph_seconds(slot,dest);
        for(unsigned i=length;i;i--) {
            unsigned tail=(phase+512u-i)&511u;
            int x=LEFT+(int)(mosaic_morph_weight(tail)*SPAN/255u);
            int y=ya+(yb-ya)*(int)mosaic_morph_amount(slot,dest,tail)/255;
            hud_rect(h,x,y-1,2,3,HUD_DARK_RED);
        }
    }
    int x=LEFT+(int)(mosaic_morph_weight(phase)*SPAN/255u);
    int y=ya+(yb-ya)*(int)mosaic_morph_amount(slot,dest,phase)/255;
    hud_rect(h,x-3,y-3,7,7,HUD_RED);
}
static const char *const hud_scales[SCALE_COUNT]={"CHROMATIC","MAJOR","MINOR","MAJ PENT","MIN PENT","DORIAN"};
static const char *const hud_arp_notes[]={"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};

static RTD_UI void hud_arp_chord(char *label,unsigned size,uint32_t keys)
{
    static const struct { uint16_t mask; const char *suffix; } chords[]={
        {0x001,""},{0x081,"5"},
        {0x091,""},{0x089,"m"},{0x049,"dim"},{0x111,"aug"},{0x085,"sus2"},{0x0A1,"sus4"},
        {0x491,"7"},{0x891,"maj7"},{0x489,"m7"},{0x889,"mMaj7"},{0x449,"m7b5"},{0x249,"dim7"},
        {0x291,"6"},{0x289,"m6"},{0x095,"add9"},{0x08D,"madd9"}
    };
    unsigned scale=mosaic.scale[SCALE_ARP];
    unsigned bass=(unsigned)(mosaic_scale_note(__builtin_ctz(keys)-7,scale)+12)%12u;
    unsigned pitches=0;
    for(;keys;keys&=keys-1u)
        pitches|=1u<<((unsigned)(mosaic_scale_note(__builtin_ctz(keys)-7,scale)+12)%12u);
    for(unsigned i=0;i<12u;i++) {
        unsigned root=(bass+i)%12u;
        unsigned intervals=((pitches|(pitches<<12))>>root)&0xfffu;
        for(unsigned j=0;j<sizeof chords/sizeof *chords;j++) if(chords[j].mask==intervals) {
            snprintf(label,size,"%s%s",hud_arp_notes[root],chords[j].suffix);
            return;
        }
    }
    unsigned at=0;
    for(unsigned i=0;i<12u;i++) {
        unsigned pitch=(bass+i)%12u;
        if(pitches&(1u<<pitch))
            at+=(unsigned)snprintf(label+at,size-at,"%s%s",at?" ":"",hud_arp_notes[pitch]);
    }
}

static RTD_UI void hud_arp(Hud h)
{
    const MosaicArp *arp=&radio_memory->arp[mosaic.slot];
    static const char *const rates[]={"1/8","1/16","1/32"};
    static const char *const orders[]={"FWD","REV","PING-PONG"};
    hud_text(h,8,23,&FONT_S,takes[mosaic.slot].frames?takes[mosaic.slot].name:"NO CLIP",140,HUD_WHITE);
    uint32_t lock=plat_lock();
    uint32_t notes=arp->notes;
    unsigned sounding=radio_voices[mosaic.slot].kind==RADIO_ARP?arp->sounding:NKEYS;
    plat_unlock(lock);
    if(notes && h.origin==40) {
        char label[40];
        hud_arp_chord(label,sizeof label,notes);
        const felucca_font_t *font=text_w(&FONT_B,label)<=216?&FONT_B:&FONT_T;
        int width=text_w(font,label);
        hud_text(h,(240-width)/2,52,font,label,width,HUD_WHITE);
    }
    if(sounding<NKEYS) {
        char label[16];
        unsigned pitch=(unsigned)(mosaic_scale_note((int)sounding-7,mosaic.scale[SCALE_ARP])+12);
        snprintf(label,sizeof label,"NOTE %s%u",hud_arp_notes[pitch%12u],3u+pitch/12u);
        int width=text_w(&FONT_S,label);
        hud_text(h,(240-width)/2,152,&FONT_S,label,width,HUD_RED);
    }
    enum { KEY_LEFT=8, KEY_WIDTH=14, KEY_TOP=81, KEY_HEIGHT=61 };
    for(unsigned pass=0;pass<2;pass++) {
        int x=KEY_LEFT;
        for(unsigned note=0;note<NKEYS;note++) {
            int black=(0x54au>>((note+5u)%12u))&1u;
            uint16_t color=note==sounding?HUD_RED:notes&(1u<<note)?HUD_DARK_RED:black?HUD_GRID:HUD_WHITE;
            if(black && pass==1) {
                hud_rect(h,x-5,KEY_TOP,9,38,HUD_BLACK);
                hud_rect(h,x-4,KEY_TOP,7,37,color);
            } else if(!black) {
                if(!pass) hud_rect(h,x,KEY_TOP,KEY_WIDTH-1,KEY_HEIGHT,color);
                x+=KEY_WIDTH;
            }
        }
    }
    hud_choice(h,0,"RATE",rates[arp->rate]);
    hud_choice(h,1,"ORDER",orders[arp->order]);
    hud_number(h,2,"GATE",arp->gate,"%",10,100);
    hud_choice(h,3,"HOLD",arp->hold?"ON":"OFF");
}

static RTD_UI void hud_dial(Hud h)
{
    enum { MID=120, REACH=106, TOP=64, BASE=172 };
    RadioDial *d=&radio_memory->dial;
    int bottom=h.origin+(int)cv_h;
    if(!h.origin) d->drawn=!d->power?d->target:d->detune+(d->detune<0?-d->arrive:d->arrive);
    hud_head(h,"DIAL",1,2);
    if(h.origin<56 && bottom>18) {
        const char *state=d->lock?"LOCK":!d->power?"OFF":mosaic_receiving()?"ON AIR":"SEEKING";
        int width=text_w(&FONT_T,state),tuned=d->power && !radio_demo_on;
        hud_text(h,8,21,&FONT_S,d->power?mosaic_on_air():"PLAY TO START",224,HUD_WHITE);
        if(tuned) hud_text(h,8,40,&FONT_T,ap_now.place,210-width,HUD_DIM);
        hud_text(h,232-width,40,&FONT_T,state,width,d->lock || !d->power?HUD_DIM:HUD_RED);
    }
    if(h.origin<183 && bottom>56) {
        hud_frame(h,7,57,226,122,4,HUD_DIM);
        hud_text(h,18,61,&FONT_T,mosaic_sources[mosaic_source],90,HUD_DIM);
        for(int x=-10;x<=10;x++) {
            int at=MID+x*REACH/10;
            hud_line(h,at,x%5?BASE:BASE-5,at,BASE+3,x%5?HUD_GRID:HUD_DIM);
        }
        /* Static: more dots the further the needle is from the station. */
        uint32_t rng=(plat_ms()/90u+1u)*2654435761u;
        unsigned dots=d->power?(unsigned)((float)d->hiss*(.2f+1.8f*(1-d->signal))):0;
        while(dots--) {
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            int x=(int)(rng%213u),spread=(int)(rng>>9&63u)-(int)(rng>>16&63u);
            hud_pixel(h,14+x,118+spread*3/4,HUD_DIM);
        }
        int previous=BASE-6;
        for(int x=0;x<=2*REACH;x+=4) {
            float q=(float)(x-REACH)*(3.0f/REACH);
            q*=q;
            int y=BASE-6-(int)(92.0f/(1+q*q));
            if(x) hud_line(h,MID-REACH+x-4,previous,MID-REACH+x,y,HUD_WHITE);
            previous=y;
        }
        int x=MID+(int)(fm_clampf(d->drawn,-1,1)*REACH);
        hud_rect(h,x-1,TOP,2,BASE-TOP+4,HUD_RED);
    }
    static const char *const rates[DIAL_RATES]={"OFF","60 S","30 S","15 S","8 S"};
    hud_number(h,0,"TUNE",d->tune,"",-100,100);
    hud_number(h,1,"STATIC",d->hiss,"%",0,100);
    hud_number(h,2,"DRIFT",d->drift,"%",0,100);
    hud_choice(h,3,"AUTO",rates[d->rate]);
    hud_footer(h,"SELECT:NEW|SEL:LOCK","KEYS:TUNE");
}
static RTD_UI void hud_pattern(Hud h)
{
    unsigned channel=mosaic_surface_channel();
    const RadioLayer *l=mosaic_fx_layer(channel);
    unsigned page=0,count=1;
    const char *footer;
    int mix_shift=(plat_buttons()&MOSAIC_SHIFT)!=0;
    switch(mosaic_patpage) {
    case PAT_STEPS: case PAT_EUCLID: case PAT_ORBIT:
        page=mosaic_patpage==PAT_ORBIT?2u:mosaic_patpage;
        count=3;break;
    case PAT_MIX:
        page=mosaic_mix_page;count=MIX_COUNT;break;
    case PAT_MORPH: {
        unsigned available=mosaic_morph_available(channel);
        unsigned selected=mosaic_morph_selected(channel);
        count=0;
        for(unsigned i=0;i<MORPH_DEST_COUNT;i++) if(available&(1u<<i)) {
            if(i<selected) page++;
            count++;
        }
        break;
    }
    default:break;
    }
    hud_head(h,mosaic_patterns[mosaic_patpage],page,count);
    if(mosaic_patpage!=PAT_MORPH && mosaic_patpage!=PAT_ENV && mosaic_patpage!=PAT_EUCLID && mosaic_patpage!=PAT_ARP) {
        char title[10]="";
        if(mosaic_patpage==PAT_STEPS && radio_memory->step_show) snprintf(title,sizeof title,"STEP %u",radio_memory->step_edit+1u);
        if(mosaic_patpage!=PAT_ORBIT)
            hud_text(h,8,21,&FONT_S,mosaic_patpage==PAT_MIX?
                (mix_shift?"MUTE / SOLO":hud_mix_pages[mosaic_mix_page]):title,127,HUD_WHITE);
        int running=mosaic_patpage==PAT_STEPS?mosaic_channel_running(channel):radio_pattern;
        const char *status=!running?"STOPPED":mosaic_patpage==PAT_STEPS && !mosaic_row_running(channel)?
            mosaic_sequencers[mosaic_sequencer(channel)]:"RUNNING";
        if(mosaic_patpage!=PAT_ORBIT) hud_text(h,mosaic_patpage!=PAT_STEPS?171:title[0]?16+text_w(&FONT_S,title):8,22,&FONT_T,status,60,running?HUD_RED:HUD_DIM);
    }
    unsigned scale_page=mosaic_scale_page();
    if(scale_page<SCALE_PAGES) {
        const char *scale=hud_scales[mosaic.scale[scale_page]];
        int width=text_w(&FONT_T,scale);
        hud_text(h,232-width,22,&FONT_T,scale,width,HUD_WHITE);
    }
    switch(mosaic_patpage) {
    case PAT_STEPS:
        hud_steps(h);
        if(radio_memory->step_show) {
            static const char *const gates[]={"LEN","25%","50%","75%","1 STEP","2 STEPS","3 STEPS","4 STEPS",
                "6 STEPS","8 STEPS","12 STEPS","16 STEPS","FULL"};
            const StepParam *p=&mosaic.step[mosaic.slot][radio_memory->step_edit];
            hud_number(h,0,"PROB",100-10*p->skip,"%",10,100);
            hud_number(h,1,"REPEAT",p->repeat+1,"X",1,STEP_REPEAT_MAX+1);
            hud_choice(h,2,"GATE",gates[p->gate]);
            hud_number(h,3,"RAND",10*p->random,"%",0,100);
            footer="SELECT:SCALE";break;
        }
        hud_number(h,0,radio_memory->sync.bpm?"MIDI":"BPM",mosaic_tempo(),"",40,240);
        if(channel==RADIO_INPUT) hud_column(h,1,"RADIO","GATE",0);
        else if(l->slices) {                             /* The slice that new steps play */
            char slice[4]="ALL";
            if(mosaic_hit) snprintf(slice,sizeof slice,"%u",mosaic_hit);
            hud_choice(h,1,"SLICE",slice);
        }
        static const char *const orders[STEP_ORDERS]={"FWD","REV","BOUNCE","RANDOM"};
        hud_number(h,2,"STEPS",(int)mosaic_step_length(channel),"",1,RADIO_STEPS);
        hud_choice(h,3,"ORDER",orders[mosaic_step_order(channel)]);
        footer=mix_shift?"":channel==RADIO_INPUT?"PRESET:LAYER|KEYS:STEPS":"SELECT:SCALE|HOLD KEY:EDIT";break;
    case PAT_EUCLID:
        hud_euclid(h);
        hud_number(h,0,"LEN",l->steps,"",1,16);
        hud_number(h,1,"PULSES",l->pulses,"",0,l->steps);
        hud_number(h,2,"ROT",l->rotation,"",0,l->steps>1?l->steps-1:1);
        hud_number(h,3,"CHANCE",l->chance,"%",0,100);footer=mix_shift?"":"SEL:MODE|SELECT:SCALE";break;
    case PAT_ARP:
        hud_arp(h);footer="PRESET:TRACK|SELECT:SCALE|SEL:CLEAR";break;
    case PAT_ORBIT:
        footer=hud_orbit(h,mix_shift);break;
    case PAT_MIX:
        if(mix_shift) {
            hud_mix(h,1);
            footer=radio_memory->solo_mask?"SEL:CLEAR SOLO":"K1-K4:MUTE/SOLO";
        } else {
            hud_mix(h,0);
            footer=mosaic_mix_page==MIX_FX?"SEL:FX ON/OFF|OCT-:MUTE":"SELECT:PAGE|OCT+ REC:RADIO";
        }
        break;
    case PAT_MORPH: {
        const RadioLayer *layer=mosaic_fx_layer(channel);
        const MorphRoutes *routes=mosaic_fx_routes(channel);
        unsigned dest=mosaic_morph_selected(channel), assigned=(routes->mask>>dest)&1u;
        int a=mosaic_morph_point(channel,0,dest), b=mosaic_morph_point(channel,1,dest);
        hud_morph(h,layer,dest,assigned);
        footer=mix_shift?"SELECT:DEST":"SELECT:DEST|OCT-:ROUTE";
        if(mix_shift) {
            hud_route_choice(h,1,"MODE",mosaic_morphs[layer->morph]);
            hud_route_choice(h,2,"ROUTE",assigned?"ON":"OFF");
            hud_route_choice(h,3,"HOLD",mosaic_morph_side(layer)?"B":"A");
        } else {
            if(dest==MORPH_FINE) {
                hud_number(h,0,"A",a-ST_CENT_LIMIT," CT",-ST_CENT_LIMIT,ST_CENT_LIMIT);
                hud_number(h,3,"B",b-ST_CENT_LIMIT," CT",-ST_CENT_LIMIT,ST_CENT_LIMIT);
            } else if(dest==MORPH_PAN) {
                hud_number(h,0,"A",a-100,"",-100,100);
                hud_number(h,3,"B",b-100,"",-100,100);
            } else if(dest==MORPH_CUT) {
                hud_number(h,0,"A",(int)mosaic_hz(a)," HZ",80,7500);
                hud_number(h,3,"B",(int)mosaic_hz(b)," HZ",80,7500);
            } else {
                hud_number(h,0,"A",a,dest>MORPH_PAN?"%":"",0,(int)mosaic_morph_max(dest));
                hud_number(h,3,"B",b,dest>MORPH_PAN?"%":"",0,(int)mosaic_morph_max(dest));
            }
            hud_choice(h,1,"CURVE",hud_morph_curves[*mosaic_morph_curve(channel,dest)]);
            hud_number(h,2,"TIME",*mosaic_morph_seconds(channel,dest)," S",2,120);
        }
        break;
    }
    default:
        hud_envelope(h,l);
        hud_number(h,0,"ATK",l->attack," MS",5,795);
        if(mosaic.full_length>>mosaic.slot&1u) hud_choice(h,1,"LEN","FULL");
        else hud_number(h,1,"LEN",l->length," MS",80,800);
        hud_number(h,2,"REL",l->release," MS",5,795);
        hud_none(h,3);footer="PRESET:TRACK";
        break;
    }
    const char *transport=mix_shift?(radio_pattern?"PLAY:STOP ALL":"PLAY:START ALL"):
        mosaic_row_running(channel)?"PLAY:STOP":"PLAY:START";
    if(mosaic_patpage==PAT_MIX) transport=channel==RADIO_INPUT && (radio_want || radio_demo_on)?
        "PLAY:MONITOR":mosaic_play_led()?"PLAY:STOP":"PLAY:START";
    else if(mosaic_patpage==PAT_ARP) transport="";
    else if(mosaic_patpage==PAT_MORPH) transport=mosaic_morph_side(l)?"SEL:SET B":"SEL:SET A";
    hud_footer(h,footer,transport);
}
static RTD_UI void hud_overlay(Hud h)
{
    int wifi_prompt=!mosaic_bank && (ui_page==PG_HOME || ui_page==PG_REGION) && hud_wifi_prompt();
    if(!mosaic_bank && !wifi_prompt) return;

    int resample=mosaic_bank==RESAMPLE_MENU;
    int radio_replace=mosaic_bank==RADIO_REPLACE_MENU;
    int replace=mosaic_bank==REPLACE_MENU;
    int x=replace?22:wifi_prompt?25:35, y=replace?76:wifi_prompt?78:resample?47:59;
    int width=240-2*x, height=replace?83:wifi_prompt?84:resample?137:119;
    /* Lists of SAVE: a thin line opens each group in the mask. */
    unsigned midi_item=SAVE_SCAN+live_scan_needed(),count=0,groups=0;
    if(mosaic_bank==SAVE_MENU && radio_memory->edit_page<EDIT_TARGET) {
        int root=radio_memory->edit_page==EDIT_ROOT;
        count=root?midi_item+1u:EDIT_ACTIONS;
        groups=root?1u<<SAVE_USB|1u<<midi_item:1u<<RESET_SOUND;
        height=14+(int)count*20+(root?14:7);
        y=114-height/2;
    }
    hud_rect(h,x,y,width,height,HUD_PANEL);
    hud_frame(h,x,y,width,height,5,HUD_DIM);
    if(replace) {
        const char *name=takes[mosaic_bank_item].name;
        char fitted[44];
        hud_fit_text(fitted,sizeof fitted,&FONT_S,name,width-32);
        if(strcmp(fitted,name)) w_cpy(fitted+strlen(fitted),"...",4);
        hud_text(h,38,88,&FONT_S,"REC TO REPLACE",width-32,HUD_WHITE);
        hud_line(h,38,111,201,111,HUD_RED);
        hud_text(h,38,123,&FONT_S,fitted,width-24,HUD_DIM);
    } else if(wifi_prompt) {
        hud_text(h,38,91,&FONT_B,"RADIO REQUIRES WI-FI",164,HUD_WHITE);
        hud_text(h,38,117,&FONT_T,"HOLD OCT- AND PRESS GLO",164,HUD_WHITE);
        hud_text(h,38,135,&FONT_T,"THEN SEL FOR NETWORKS",164,HUD_DIM);
    } else if(mosaic_bank==SAVE_MENU) {
        static const char *const actions[]={"SAVE SCENE","LOAD SCENE","EDIT SCENE","IMPORT USB AUDIO","SCAN RADIOS"};
        static const char *const midi[]={"MIDI IN: ANY CH","MIDI IN: CH 1-4"};
        static const char *const confirm[]={"CANCEL","CONFIRM"};
        unsigned page=radio_memory->edit_page,target=radio_memory->edit_target;
        const char *const *items=actions;
        int row=count?y+7:68;
        if(page==EDIT_ACTION) items=edit_actions;
        if(page==EDIT_TARGET) {
            items=radio_memory->edit_action==CLEAR_SEQUENCE?edit_rows:edit_tracks;
            count=mosaic_target_count();
        }
        if(page==EDIT_TARGET && count==RADIO_TRACKS) {
            hud_text(h,51,70,&FONT_T,edit_actions[radio_memory->edit_action],140,HUD_WHITE);
            row=90;
        }
        if(page==EDIT_CONFIRM) {
            hud_text(h,51,68,&FONT_S,edit_actions[radio_memory->edit_action],140,HUD_WHITE);
            if(radio_memory->edit_action==REPLACE_SCENE) {
                hud_text(h,51,88,&FONT_T,"REPLACE SAVED SCENE",140,HUD_WHITE);
                hud_text(h,51,106,&FONT_T,"ONLY ONE IS KEPT",140,HUD_DIM);
            } else if(radio_memory->edit_action==NEW_SCENE) {
                hud_text(h,51,88,&FONT_T,"LOSE UNSAVED EDITS",140,HUD_WHITE);
                hud_text(h,51,106,&FONT_T,"ALL TAKES / MIX RESET",140,HUD_DIM);
            } else if(radio_memory->edit_action==RESET_SOUND) {
                hud_text(h,51,88,&FONT_T,"TRACKS / MIX / FX",140,HUD_WHITE);
                hud_text(h,51,106,&FONT_T,"KEEP TAKES + STEPS",140,HUD_DIM);
            } else if(radio_memory->edit_action==CLEAR_SEQUENCE) {
                hud_text(h,51,88,&FONT_T,edit_rows[target],140,HUD_WHITE);
                hud_text(h,51,106,&FONT_T,target>RADIO_INPUT?"CLEAR SHARED NOTES":"KEEP SOUND",140,HUD_DIM);
            } else {
                hud_text(h,51,88,&FONT_T,edit_tracks[target],140,HUD_WHITE);
                hud_text(h,51,100,&FONT_T,takes[target].name,140,HUD_DIM);
                hud_text(h,51,112,&FONT_T,radio_memory->edit_action==CLEAR_TRACK?"SAMPLE + STEPS + FX":"KEEP SEQUENCE",140,HUD_DIM);
            }
            items=confirm;count=2;row=126;
        }
        for(unsigned i=0;i<count;i++,row+=20) {
            int selected=i==mosaic_bank_item;
            if(groups>>i&1u) {hud_line(h,43,row+3,196,row+3,HUD_GRID);row+=7;}
            if(selected) hud_rect(h,43,row,154,20,HUD_DARK_RED);
            const char *item=!page && i==midi_item?midi[radio_memory->midi_split]:items[i];
            hud_text(h,51,row+2,&FONT_S,item,140,selected?HUD_WHITE:HUD_DIM);
        }
    } else {
        hud_text(h,51,resample?54:66,&FONT_T,resample?"RESAMPLE TO":"RECORD RADIO TO",140,HUD_WHITE);
        for(unsigned i=0;i<(radio_replace?RADIO_TRACKS:4u);i++) {
            char track[]="REPLACE TRACK 1";
            track[14]=(char)('1'+i);
            int row=(resample?72:radio_replace?84:69)+(int)i*25;
            int selected=i==mosaic_bank_item;
            const char *label=i<RADIO_TRACKS?track:mosaic_resample_radio_label();
            if(selected) hud_rect(h,43,row,154,23,HUD_DARK_RED);
            hud_text(h,51,row+4,resample && i==RADIO_TRACKS?&FONT_T:&FONT_S,label,140,
                selected?HUD_WHITE:HUD_DIM);
        }
    }
}
static RTD_UI void mosaic_draw(void)
{
    if(cv_pixel_limit==MIX_REC_PIXELS) {
        draw_text_box(192,7,38,&FONT_T,"REC",HUD_RED,1);
        return;
    }
    uint32_t started=plat_ticks24();
    unsigned y,slot=mosaic_surface_channel();
    union { GlobeFrame globe; HudFilter filter; } frame;
    int home=ui_page==PG_HOME || ui_page==PG_REGION;
    unsigned rows=home?HOME_ROWS:40u;
    if(home) {
        lcd_sync();
        hud_globe_prepare(&frame.globe);
        hud_globe_project(&frame.globe);
        home_drawn_state=hud_home_state();
    }
    if(ui_page==PG_FILTER && mosaic_fxpage==FX_FILTER) hud_filter_prepare(&frame.filter,slot);
    if(mosaic_sampler_page(ui_page)) hud_wave_prepare(slot);
    for(y=0;y<240u;y+=rows) {
        Hud h={(int)y,0};
        cv_begin(240,rows,HUD_BLACK);
        if(home) hud_radio(h,&frame.globe);
        else if(ui_page==PG_DIAL) hud_dial(h);
        else if(mosaic_sampler_page(ui_page)) hud_sampler(h);
        else if(ui_page==PG_FILTER) hud_fx(h,&frame.filter);
        else hud_pattern(h);
        hud_overlay(h);
        cv_blit(0,y);
        if(y+rows<240u && stretch_between_strips)
            for(unsigned i=0;i<2u;i++)
                if(!mosaic_stretch_service()) break;
    }
    hud_draw_ticks+=plat_ticks24()-started;
    hud_draw_calls++;
}

#include "rtd_intro.c"
