/* SPDX-License-Identifier: MPL-2.0 */
/* Optional, read-only pixel mirror. One small heap object owns packet scratch,
 * a low-priority USB queue and resumable rectangle hashes. No framebuffer. */
typedef struct {uint8_t x,y,w,h,row;uint32_t hash;} screen_rect_t;
enum { SCREEN_WIRE=864, SCREEN_BODY=112,   /* A message is packed in place: 8 to 7 bits never catches up from here. */
       SCREEN_MSG=740, SCREEN_FULL=360 };  /* Past SCREEN_FULL bytes a message takes no more rows. */
typedef struct {
    uint8_t ring[PLAT_SCREEN_RING],wire[SCREEN_WIRE];
    screen_rect_t rect[16];         /* narrow boxes the viewer already has */
    uint8_t known[240][3];          /* full-width rows it has: their hash, 0 when unknown */
    uint16_t cache[64];
    uint32_t heard,redraw,drops,frames;
    int link;
    uint16_t fill_x,fill_y,fill_w,fill_h,fill_color;
    uint8_t fill,next,dirty,seq,snapshot,compact;
    uint32_t captured_at;
} field_screen_t;
typedef char field_screen_fits[(sizeof(field_screen_t)<=4096u)?1:-1];
#define SCREEN_RESERVE 4096u
static field_screen_t *screen, *screen_reserve;
static uint32_t screen_clock(void)
{
    return screen && screen->snapshot?screen->captured_at:plat_ms();
}
static unsigned screen_pack(uint8_t *m,unsigned cmd,unsigned n,uint8_t *wire)
{
    unsigned i,o=1,bits=0,sum=0;uint32_t acc=0;
    m[0]=0;m[1]=0x59;m[2]=(uint8_t)cmd;m[3]=(uint8_t)n;m[4]=(uint8_t)(n>>8);m[5]=0;
    for(i=0;i<n;i++) sum+=m[6+i];
    m[6+n]=(uint8_t)~sum;wire[0]=0xF0;
    for(i=0;i<n+7u;i++) {
        acc|=(uint32_t)m[i]<<bits;bits+=8;
        while(bits>=7) {wire[o++]=(uint8_t)(acc&127u);acc>>=7;bits-=7;}
    }
    if(bits) wire[o++]=(uint8_t)acc;
    wire[o++]=0xF7;return o;
}
static void screen_hello(unsigned error)
{
    uint8_t m[12],w[20];
    m[6]=1;m[7]=screen!=0;m[8]=239;m[9]=239;m[10]=(uint8_t)error;
    (void)plat_screen_reply(w,screen_pack(m,0x50,5,w));
}
static void screen_redraw(void)
{
    unsigned i;
    for(i=0;i<UI_ROWS;i++) ui_key[i][0]=0;
    ap_globe_valid=0;
    if(ui_page==PG_HOME || ui_page==PG_REGION) ui_dirty=1;   /* HOME draws on its own state, not on the rows */
}
static void screen_stop(void)
{
    if(screen) plat_screen_detach();
    screen=0;
}
static void screen_forget(void)
{
    memset(screen->rect,0,sizeof screen->rect);
    memset(screen->known,0,sizeof screen->known);
}
static void screen_command(unsigned op)
{
    unsigned snapshot=op==3u, compact=op==4u;   /* 4: like 2, for the viewers that decode message 0x55 */
    int link=plat_screen_link();
    if(!op) {screen_stop();screen_hello(0);return;}
    if(link<0) return;
    if(screen && link!=screen->link) screen_stop();
    if(!screen) {
        if(!screen_reserve) {screen_hello(1);return;}
        screen=screen_reserve;
        memset(screen,0,sizeof *screen);screen->link=link;plat_screen_attach(screen->ring);op=2;
    }
    screen->heard=plat_ms();
    if(op>=2u && op<=4u) {
        screen->compact=(uint8_t)compact;screen->snapshot=(uint8_t)snapshot;screen->captured_at=plat_ms();
        screen_forget();
        screen->fill=1;screen->fill_x=screen->fill_y=0;screen->fill_w=screen->fill_h=240;
        screen->fill_color=K_BG;screen->dirty=1;screen->redraw=plat_ms()-100u;
    }
    screen_hello(0);
}
static int screen_send(unsigned cmd,unsigned n)
{
    unsigned bytes=screen_pack(screen->wire+SCREEN_BODY,cmd,n,screen->wire);
    if(plat_screen_send(screen->wire,bytes)) {screen->dirty=1;screen->drops++;return 0;}
    screen->frames++;screen->seq++;return 1;
}
static int screen_fill_pending(void)
{
    uint8_t *m;
    if(!screen->fill) return 1;
    m=screen->wire+SCREEN_BODY+6;m[0]=(uint8_t)screen->fill_x;m[1]=(uint8_t)screen->fill_y;
    m[2]=(uint8_t)screen->fill_w;m[3]=(uint8_t)screen->fill_h;m[4]=screen->seq;
    m[5]=(uint8_t)(screen->fill_color>>8);m[6]=(uint8_t)screen->fill_color;
    if(!screen_send(0x52,7)) return 0;
    screen->fill=0;return 1;
}
void app_screen_fill(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t color)
{
    if(!screen || !w || !h) return;
    screen_forget();
    screen->fill_x=(uint16_t)x;screen->fill_y=(uint16_t)y;screen->fill_w=(uint16_t)w;
    screen->fill_h=(uint16_t)h;screen->fill_color=color;screen->fill=screen->dirty=1;
    (void)screen_fill_pending();
}
static uint32_t screen_hash(const uint16_t *px,unsigned n)
{
    uint32_t hash=2166136261u;
    while(n--) hash=(hash^*px++)*16777619u;
    return hash;
}
/* One row of pixels coded at m[at]: the new end, or 0 if it does not fit.
 * Message 0x51, for every viewer, only takes 11nnnnnn hi lo: n+1 pixels of a colour.
 * Message 0x55, for the viewers that ask with 4, starts from black and an empty cache:
 *   0nnnnnnn        n+1 more pixels of the last colour
 *   10iiiiii        one pixel of cache[i], now the last colour
 *   110nnnnn        the pixels of the row above: n+1 if n<24, else 30*(n-23)
 *   111nnnnn hi lo  n+1 pixels of a new colour, kept in cache[(colour*40503)>>10&63] */
static unsigned screen_row(uint8_t *m,unsigned at,const uint16_t *p,unsigned w,const uint16_t *above,uint32_t *color)
{
    unsigned col=0,max=screen->compact?32u:64u;
    while(col<w) {
        uint16_t c=p[col];unsigned run=1,same=0,slot=((uint32_t)(uint16_t)(c>>8|c<<8)*40503u)>>10&63u;
        while(col+run<w && p[col+run]==c) run++;
        if(at+3u>SCREEN_MSG-7u) return 0;
        if(screen->compact) {
            int last=c==*color,cached=screen->cache[slot]==c;
            if(above) while(col+same<w && p[col+same]==above[col+same]) same++;
            if(same && (same>=run || (!last && !cached))) {
                run=same>=30u?same/30u*30u:same>24u?24u:same;
                m[at++]=(uint8_t)(0xC0u+(same>=30u?23u+run/30u:run-1u));
                col+=run;continue;
            }
            *color=c;screen->cache[slot]=c;
            if(last) {if(run>128u) run=128u;m[at++]=(uint8_t)(run-1u);col+=run;continue;}
            if(cached) {m[at++]=(uint8_t)(0x80u|slot);col++;continue;}
        }
        if(run>max) run=max;
        m[at++]=(uint8_t)(256u-max+run-1u);m[at++]=(uint8_t)c;m[at++]=(uint8_t)(c>>8);
        col+=run;
    }
    return at;
}
/* A full-width row the viewer has: its hash matches (a snapshot takes each row once). */
static int screen_known(unsigned y,const uint16_t *px,uint8_t *key)
{
    uint32_t hash=screen->snapshot?1u:screen_hash(px,240);
    if(!(hash&0xFFFFFFu)) hash=1;
    key[0]=(uint8_t)hash;key[1]=(uint8_t)(hash>>8);key[2]=(uint8_t)(hash>>16);
    return !memcmp(screen->known[y],key,3);
}
void app_screen_blit(uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint16_t *px)
{
    unsigned i,slot=16,row=0,full=w==240u;screen_rect_t *r=0;
    if(!screen || !w || !h || x+w>240 || y+h>240 || !screen_fill_pending()) return;
    if(!full) {
        uint32_t hash=screen->snapshot?0:screen_hash(px,w*h);
        for(i=0;i<16;i++) if(screen->rect[i].w==w && screen->rect[i].h==h &&
            screen->rect[i].x==x && screen->rect[i].y==y) {slot=i;break;}
        if(slot==16) {slot=screen->next++%16u;memset(&screen->rect[slot],0,sizeof screen->rect[slot]);}
        r=&screen->rect[slot];
        if(r->hash!=hash || r->w!=w) {
            r->x=(uint8_t)x;r->y=(uint8_t)y;r->w=(uint8_t)w;r->h=(uint8_t)h;r->row=0;r->hash=hash;
        }
        row=r->row;
    }
    while(row<h) {
        uint8_t *m=screen->wire+SCREEN_BODY+6,key[32][3];unsigned at=5,rows=0;uint32_t color=0;
        memset(screen->cache,0,sizeof screen->cache);
        while(row+rows<h && rows<32u && at<SCREEN_FULL) {
            unsigned end;
            if(full && screen_known(y+row+rows,px+(row+rows)*w,key[rows])) break;
            if(!(end=screen_row(m,at,px+(row+rows)*w,w,rows?px+(row+rows-1u)*w:0,&color))) break;
            at=end;rows++;
        }
        if(!rows) {row++;continue;}                  /* the viewer has it (a first row always fits) */
        m[0]=(uint8_t)x;m[1]=(uint8_t)(y+row);m[2]=(uint8_t)w;m[3]=(uint8_t)rows;m[4]=screen->seq;
        if(!screen_send(screen->compact?0x55u:0x51u,at)) return;
        if(full) {
            memcpy(screen->known[y+row],key,rows*3u);
            for(i=0;i<16;i++) if(screen->rect[i].y<y+row+rows && y+row<(unsigned)screen->rect[i].y+screen->rect[i].h)
                memset(&screen->rect[i],0,sizeof screen->rect[i]);
        } else memset(screen->known[y+row],0,rows*3u);
        row+=rows;
        if(r) r->row=(uint8_t)row;
    }
}
static void screen_step(void)
{
    if(!screen) return;
    if(plat_screen_link()!=screen->link || plat_ms()-screen->heard>6000u) {screen_stop();return;}
    (void)plat_screen_room();
    if(!screen_fill_pending()) return;
    if(screen->dirty && plat_ms()-screen->redraw>=(screen->compact?50u:100u) && plat_screen_room()>=1024u) {
        screen->dirty=0;screen->redraw=plat_ms();screen_redraw();
    }
}
