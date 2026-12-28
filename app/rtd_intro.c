/* SPDX-License-Identifier: MPL-2.0 */
/* The boot logo. Its globe is the one HOME is about to show, already centred on
 * the source of the restored scene and drawn to the right of the name. A line
 * leaves TO, hits the source and rings; then the globe slides into its place in
 * HOME, whose last frame here is pixel for pixel the first one of the page. */
#include "rtd_logo.h"

enum {                      /* ms from the first letter */
    INTRO_GLOBE=350,
    INTRO_CREDIT=600,
    INTRO_BEAM=1050,
    INTRO_HIT=1300,
    INTRO_CALM=1950,
    INTRO_SLIDE=2550,
    INTRO_HOME=3350,
    INTRO_END=3700
};
enum { INTRO_TITLE_X=7, INTRO_LINE_X=60, INTRO_GLOBE_SHIFT=84, INTRO_RING=8 };

/* 0 to 256 along a stretch of the animation, at rest on both ends */
static RTD_UI int intro_ramp(int ms,int start,int length)
{
    int p=mosaic_limit((ms-start)*256/length,0,256);
    return p*p*(768-2*p)>>16;
}

static RTD_UI void intro_circle(int cx,int cy,int r,uint16_t color)
{
    int x=r,y=0,err=1-r;
    while(x>=y) {
        for(unsigned i=0;i<8u;i++) {
            int a=i&4u?y:x,b=i&4u?x:y;
            cv_pset(cx+(i&1u?-a:a),cy+(i&2u?-b:b),color);
        }
        y++;
        if(err<0) err+=2*y+1;
        else {x--;err+=2*(y-x)+1;}
    }
}

/* The line from TO to the source, and what the hit sets off. */
static RTD_UI void intro_beam(int ms,int top,int target)
{
    int y=GLOBE_Y-top,hit=ms-INTRO_HIT;
    if(ms<=INTRO_BEAM) return;
    int left=INTRO_LINE_X+(target-INTRO_LINE_X)*intro_ramp(ms,INTRO_SLIDE,450)/256;
    int right=target-INTRO_RING;
    if(hit<0) right=left+(right-left)*(ms-INTRO_BEAM)/(INTRO_HIT-INTRO_BEAM);
    float level=hit<0?0:12.0f*(float)(256-intro_ramp(ms,INTRO_CALM,INTRO_SLIDE-INTRO_CALM))/256.0f;
    float phase=(float)ms*.024f;
    int before=0;
    if(y>-20 && y<(int)cv_h+20) for(int x=left;x<=right;x++) {
        int edge=x-left<right-x?x-left:right-x,wave=0;
        if(edge>24) edge=24;
        if(level>0 && right-x<hit) {     /* the shake travels back from the source */
            float fx=(float)x;
            wave=(int)(level*(float)edge/24.0f*(.55f+.45f*fm_sinf(fx*.11f+phase*.4f))*
                (.65f*fm_sinf(fx*.61f+phase)+.35f*fm_sinf(fx*1.27f-phase*1.7f)));
        }
        cv_line(x>left?x-1:x,y+before,x,y+wave,HUD_RED);
        before=wave;
    }
    if(hit<0) return;
    for(int age=hit;age>hit-900;age-=300)
        if(age>=0 && age<900)
            intro_circle(target,y,INTRO_RING+age*64/900,intro_shade(HUD_RED,(unsigned)(900-age)*24u/900u));
    intro_circle(target,y,INTRO_RING,HUD_RED);
    cv_rect(target-2,y-1,5,3,HUD_RED);
    cv_rect(target-1,y-2,3,5,HUD_RED);
}

static RTD_UI void intro_strip(int ms,int top,const GlobeFrame *g)
{
    static const char *const words[]={"\1\2\3\4\5","\6\5","\3\1\5\7\10"};
    int shift=INTRO_GLOBE_SHIFT*(256-intro_ramp(ms,INTRO_SLIDE,INTRO_HOME-INTRO_SLIDE))/256;
    int gone=256-intro_ramp(ms,INTRO_SLIDE,350);
    unsigned seen=(unsigned)intro_ramp(ms,INTRO_GLOBE,500)/8u;
    if(seen && top<210) {
        hud_globe((Hud){top,-shift},g);
        if(seen<32u) for(unsigned i=0;i<cv_w*cv_h;i++)
            if(cv_px[i]) cv_px[i]=swap16(intro_shade(swap16(cv_px[i]),seen));
    }
    for(int i=0;i<3;i++) {
        unsigned gain=(unsigned)(intro_ramp(ms,i*120,220)*gone)>>11;
        if(gain) cv_text(INTRO_TITLE_X,GLOBE_Y+(i-1)*38-FONT_LOGO.h/2-top,&FONT_LOGO,words[i],
            intro_shade(HUD_WHITE,gain));
    }
    unsigned credit=(unsigned)(intro_ramp(ms,INTRO_CREDIT,300)*gone)>>11;
    if(credit) {
        cv_text(INTRO_TITLE_X+2,204-top,&FONT_T,"BY MATIAS BRUNACCI",intro_shade(HUD_WHITE,credit));
        cv_text(INTRO_TITLE_X+2,218-top,&FONT_T,"V" RADIO_TO_DRONE_VERSION,intro_shade(HUD_DIM,credit));
    }
    intro_beam(ms,top,GLOBE_X+shift);
}

/* HOME comes up around the globe. Both pictures of each half strip share the
 * canvas ahead of the globe geometry. */
static RTD_UI void intro_home(int ms,int top,const GlobeFrame *g,const GlobeFrame *home)
{
    enum { HALF=CV_HOME_ROWS/2, PIXELS=HALF*CV_HOME_WIDTH };
    unsigned gain=(unsigned)intro_ramp(ms,INTRO_HOME,INTRO_END-INTRO_HOME)/8u;
    for(int half=0;half<CV_HOME_ROWS;half+=HALF) {
        for(unsigned pass=0;pass<2u;pass++) {
            cv_begin(CV_HOME_WIDTH,HALF,HUD_BLACK);
            cv_h=CV_HOME_ROWS;cv_oy=-half;      /* laid out as the whole strip, clipped to this half */
            if(!pass) {
                intro_strip(ms,top,g);
                memcpy(cv_px+PIXELS,cv_px,PIXELS*sizeof *cv_px);
            } else {
                hud_radio((Hud){top,0},home);
                hud_overlay((Hud){top,0});
            }
        }
        cv_h=HALF;
        for(unsigned i=0;i<PIXELS;i++) if(cv_px[i]!=cv_px[PIXELS+i])
            cv_px[i]=swap16((uint16_t)(intro_shade(swap16(cv_px[i]),gain)+
                intro_shade(swap16(cv_px[PIXELS+i]),32u-gain)));
        cv_blit(0,(unsigned)(top+half));
    }
}

static RTD_UI void intro_frame(int ms,int full,const GlobeFrame *home)
{
    GlobeFrame g=*home;
    g.focus.center=0;g.active=0;        /* the logo marks the source itself */
    if(ms>INTRO_HOME) full=1;
    for(int top=full?0:CV_HOME_ROWS;top<(full?240:210);top+=CV_HOME_ROWS) {
        if(ms>INTRO_HOME) {intro_home(ms,top,&g,home);continue;}
        cv_begin(CV_HOME_WIDTH,CV_HOME_ROWS,HUD_BLACK);
        intro_strip(ms,top,&g);
        cv_blit(0,(unsigned)top);
    }
}

static RTD_UI void intro_globe(GlobeFrame *home)
{
    lcd_sync();
    hud_globe_prepare(home);
    hud_globe_project(home);
}

#ifdef PLAT_HOST
static void intro_host(int ms)
{
    GlobeFrame home;
    if(ms<0) {intro_notice(32);return;}
    if(!radio_memory || !sam_data) return;
    intro_globe(&home);
    intro_frame(ms,1,&home);
}
#else
static void app_splash_animate(void)
{
    enum { NOTICE_END=2400, NOTICE_FADE=200, FRAME_MS=16 };
    /* The notice is up 0.48 s after the start, and this clock counts from there.
     * No variable: a new one in .noinit moves the failed-boot counter, and going
     * back to an earlier version without a power cycle ends in update mode. */
    while(plat_ticks24()<NOTICE_END*24000u) {
        plat_yield();
        fm1_delay_ms(1);
        fm1_wdt_feed();
    }
    if(!radio_memory || !sam_data) return;          /* the page shows the memory error */
    uint32_t start=fm1_ms;
    for(int ms=0;ms<NOTICE_FADE;ms=(int)(fm1_ms-start)) {
        intro_notice((unsigned)(NOTICE_FADE-ms)*32u/NOTICE_FADE);
        lcd_sync();
        plat_yield();
        fm1_wdt_feed();
    }
    GlobeFrame home;
    uint8_t run_stretch=stretch_between_strips;
    stretch_between_strips=0;
    intro_globe(&home);
    /* The clock leads: a slow transfer drops frames and keeps the pace. */
    start=fm1_ms;
    int footer=1;
    for(int ms=0;;) {
        intro_frame(ms,footer,&home);
        lcd_sync();
        if(ms==INTRO_END) break;
        int last=ms;
        do {
            plat_yield();
            fm1_wdt_feed();
            ms=(int)(fm1_ms-start);
        } while(ms-last<FRAME_MS);
        if(ms>INTRO_END) ms=INTRO_END;
        /* The credits' strip is sent while it changes. */
        footer=(last<INTRO_CREDIT+300 && ms>INTRO_CREDIT) || (last<INTRO_SLIDE+350 && ms>INTRO_SLIDE);
    }
    stretch_between_strips=run_stretch;
}
#endif
