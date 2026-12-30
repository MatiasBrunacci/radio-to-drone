/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* Radio on fm1-base: the app's unity build (compiled into fm1-base's, after the platform: gfx.c in scope). The
 * pages (Home, the browser, WiFi, the networks around, a password typed on the keys, held HOME's help), the main
 * loop's work (input, the scan, the lights, the stream), Radio's own commands over USB, and the glue to the player
 * (radio.c), the places (rg.c) and the network side (net/radio_net.c, built apart against lwIP). */

/* ---- the platform as the radio's code knows it (fm1-radio's own platform before fm1-base) */
/* the WiFi states: fm1-base's, in the same order (WIFI_OFF .. WIFI_FAILED) */
enum { WS_OFF, WS_STARTING, WS_IDLE, WS_JOINING, WS_DHCP, WS_CONNECTED, WS_FAILED };
#define wifi_st ((uint8_t)plat_wifi_state())
#define wifi_rssi plat_wifi_rssi()
#define wifi_power(on) plat_wifi_on(on)
#define shim_log(s) plat_log(s)
#ifndef RING_PUBLISH
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#endif
extern void *malloc(unsigned long n);
extern void free(void *p);
#ifndef PLAT_HOST
extern int snprintf(char *buf, unsigned long sz, const char *f, ...);   /* (fm1-base's WiFi glue: ble/wifi) */
#endif

static int w_eq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
static void w_cpy(char *d, const char *s, unsigned max)
{
    unsigned i;
    for (i = 0; i + 1u < max && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}
/* what the screen shows of an SSID: the font is ASCII, so U+2019 (the iPhone's apostrophe) becomes ' */
static void ssid_show(char *d, const char *s, unsigned max)
{
    unsigned n = 0;
    while (*s && n + 1u < max) {
        if ((uint8_t)s[0] == 0xE2 && (uint8_t)s[1] == 0x80 && ((uint8_t)s[2] == 0x98 || (uint8_t)s[2] == 0x99)) {
            d[n++] = '\'';
            s += 3;
        } else {
            d[n++] = (uint8_t)*s >= 32 && (uint8_t)*s < 127 ? *s : '?';
            s++;
        }
    }
    d[n] = 0;
}
static const char *wifi_status_str(void)
{
    static const char *const S[] = {"OFF", "STARTING", "ON", "JOINING", "GETTING IP", "CONNECTED", "FAILED"};
    return wifi_st < 7u ? S[wifi_st] : "?";
}

#include "synth.c"
#include "sampler.c"
#include "sample_store.c"
#include "rtd_audio.c"
#include "field_index_cache.c"

/* ---- the station of the last session (OBJ_RADIO), and the synth's settings (saved before them: older saves
 * end at st_title, and load with the synth at its defaults) */
#define RSET_MAGIC 0x41505231u                    /* "RAD1" */
static struct {
    uint32_t magic;
    uint8_t playing, rsv;
    uint16_t country;
    char place[32], st_id[12], st_title[32];
    synth_set_t syn;
    int32_t near_lat,near_lon;
} rset;
static void rset_load(void)
{
    int n = plat_store_load(OBJ_RADIO, &rset, sizeof rset);
    int old = (int)((char *)&rset.syn - (char *)&rset);
    if (n < old || rset.magic != RSET_MAGIC) {
        memset(&rset, 0, sizeof rset);
        rset.magic = RSET_MAGIC;
        rset.playing = 1;
        n = 0;
    }
    if (n < (int)((char *)&rset.syn-(char *)&rset)+(int)sizeof rset.syn)
        rset.syn = SYN_DEFAULT;
    if(n < (int)sizeof rset || rset.near_lat < -900000 || rset.near_lat > 900000 ||
       rset.near_lon < -1800000 || rset.near_lon > 1800000) rset.rsv=0;
    if(radio_memory) radio_memory->midi_split=rset.rsv>>1&1u;   /* bit 1: earlier versions clear it */
    rset.rsv &= 1u;
    syn = rset.syn;

}
static int rset_save(void)
{
    uint8_t rsv=rset.rsv;
    if(radio_memory && radio_memory->midi_split) rset.rsv|=2u;
    int rc=plat_store_save(OBJ_RADIO, &rset, sizeof rset);
    rset.rsv=rsv;
    return rc;
}

/* ---- the networks around: fm1-base's scan, copied when a scan's results arrive */
#define SCAN_N 12
typedef struct { char ssid[33]; int8_t rssi; uint8_t secured, saved, channel; } scan_t;
static scan_t scan_list[SCAN_N];
static int scan_n = -1;                           /* -1: none yet */
static uint32_t scans_seen;
static void scan_refresh(void)
{
    if (plat_wifi_scans() == scans_seen)
        return;
    scans_seen = plat_wifi_scans();
    for (scan_n = 0; scan_n < SCAN_N; scan_n++) {
        scan_t *s = &scan_list[scan_n];
        int rssi, sec;
        if (!plat_wifi_found(scan_n, s->ssid, &rssi, &sec))
            break;
        s->rssi = (int8_t)rssi;
        s->secured = (uint8_t)sec;
        s->channel = (uint8_t)plat_wifi_found_channel(scan_n);
        s->saved = (uint8_t)plat_wifi_kept(s->ssid);
    }
}
/* a join asked while WiFi was still starting: made once it is on */
static char join_ssid[33], join_pass[64];
static uint8_t join_due, join_pass_given;
static void wifi_join_to(const char *ssid, const char *pass)
{
    w_cpy(join_ssid, ssid, sizeof join_ssid);
    w_cpy(join_pass, pass ? pass : "", sizeof join_pass);
    join_pass_given = pass != 0;
    join_due = 1;
    if (wifi_st == WS_OFF)
        wifi_power(1);
}
/* a network around: joined when its password is kept or it is open; -1 = it needs a password */
static int wifi_join_ssid(const char *ssid, int secured)
{
    if (secured && !plat_wifi_kept(ssid))
        return -1;
    wifi_join_to(ssid, 0);
    return 0;
}

/* ---- Radio's own commands over USB: F0 7D 57 <cmd> [data] F7 (tools/radio_ctl.py); the networks are fm1-base's
 * (F0 7D 4C 57: fm1_remote.py wifi ...). Answers: lines F0 7D 57 10 <text> F7, then F0 7D 57 11 F7.
 *   0x10 dump   0x40 n play (0 the stream, 1 fetched and dropped, 2 the built-in MP3)   0x41 stop   0x45 play/stop
 *   0x43 <url as nibbles> the stream's url (none: read it back)   0x46 level step: as a knob (0..3 K1..K4)
 *   0x47 n hold FX n (1..16; 0 let go)   0x48 bpm-40: the tempo   0x53 the places table */
static void wire_send(uint8_t code, const char *s)
{
    uint8_t m[100];
    uint32_t n = 0;
    m[n++] = 0xF0; m[n++] = 0x7D; m[n++] = 0x57; m[n++] = code;
    while (s && *s && n < sizeof m - 2u)
        m[n++] = (uint8_t)*s++ & 0x7Fu;
    m[n++] = 0xF7;
    plat_sysex_send(m, n);
}
static void wire_line(const char *s) { wire_send(0x10, s); }
static void wire_end(void) { wire_send(0x11, 0); }
static volatile uint8_t wire_cmd, wire_arg, wire_arg2;


static volatile uint8_t url_restart;
static uint32_t main_loops;

#include "radio.c"

/* tap tempo (FX on Home): the last taps, the tempo they make, when the screen stops showing it */
static uint32_t tap_t[4], tap_n, tempo_bpm = 120, tempo_t0, tempo_shown_until;
static void tempo_set(uint32_t beat_ms, uint32_t t0)
{
    if (beat_ms < 250u)
        beat_ms = 250u;                           /* 240 BPM */
    if (beat_ms > 1500u)
        beat_ms = 1500u;                          /* 40 BPM */
    fx_beat = beat_ms * 441u / 10u;
    tempo_bpm = (60000u + beat_ms / 2u) / beat_ms;
    tempo_t0 = t0;
    tempo_shown_until = plat_ms() + 2000u;
}
static void tempo_tap(uint32_t now)
{
    uint32_t n;
    if (tap_n && now - tap_t[(tap_n - 1u) % 4u] > 2000u)
        tap_n = 0;                                /* a pause: a new count */
    tap_t[tap_n % 4u] = now;
    tap_n++;
    n = tap_n < 4u ? tap_n : 4u;
    if (n >= 2u) {                                /* the mean of the last intervals */
        uint32_t first = tap_t[(tap_n - n) % 4u];
        tempo_set((now - first) / (n - 1u), now);
    } else {
        tempo_t0 = now;
        tempo_shown_until = now + 2000u;
    }
}

/* Wi-Fi shares the Radio to Drone palette. */
#define K_BG RGB(0,0,0)
#define K_PANEL RGB(14,14,14)
#define K_LINE RGB(42,42,42)
#define K_DIM RGB(120,120,120)
#define K_TEXT RGB(240,240,240)
#define K_CORAL RGB(224,88,64)
#define K_TEAL K_TEXT
enum { UI_BATTERY_LEFT=226 };

static void ui_battery(int level)
{
    uint16_t color=level==0?K_CORAL:K_DIM;
    cv_rect(UI_BATTERY_LEFT+2,1,5,1,color);
    cv_rect(UI_BATTERY_LEFT,2,9,14,color);
    cv_rect(UI_BATTERY_LEFT+1,3,7,12,K_BG);
    if(level==4) {
        /* USB power does not report a battery level. */
        cv_line(UI_BATTERY_LEFT+5,4,UI_BATTERY_LEFT+3,9,K_TEXT);
        cv_line(UI_BATTERY_LEFT+3,9,UI_BATTERY_LEFT+6,9,K_TEXT);
        cv_line(UI_BATTERY_LEFT+6,9,UI_BATTERY_LEFT+4,13,K_TEXT);
    } else for(int i=0;i<3;i++)
        cv_rect(UI_BATTERY_LEFT+2,12-i*4,5,2,i<level?K_TEXT:K_LINE);
}

#include "field_splash.c"

enum { PG_HOME, PG_BROWSE, PG_WIFI, PG_NETS, PG_PASS, PG_HELP, PG_SYNTH, PG_FAV, PG_REGION, PG_FILTER=10, PG_GRAIN, PG_PATTERN, PG_STRETCH };
static uint8_t ui_page, ui_dirty = 1;
static int ui_sel, ui_top;
static uint32_t ui_scan_t;                        /* the scan asked for (ms), 0 = none waiting */
static char ui_msg[40];
#define UI_ROWS 14
#define UI_KEY 72                         /* a row's summary, to skip drawing it unchanged (72: the pool is full) */
static char ui_key[UI_ROWS][UI_KEY] __attribute__((section(".pool")));

static void ui_hint_text(const char *left,const char *right,int y);

/* The system pages draw a whole screen in one pass, longer than Stretch's reserve: its turns between rows. */
static void ui_stretch_turn(void)
{
    const uint32_t started = plat_ticks24();
    while (radio_memory && mosaic_stretch_reserve_below(ST_RATE * 160u / 1000u) &&
           plat_ticks24() - started < 3000u * PLAT_TICKS_PER_US && mosaic_stretch_service())
        ;
}

/* For wifi.c, while a join holds the main loop: the radio is stopped then, so Stretch can take more of it. */
void app_wait_turn(void)
{
    const uint32_t started = plat_ticks24();
    while (radio_memory && mosaic_stretch_reserve_below(ST_RATE * 160u / 1000u) &&
           plat_ticks24() - started < 6000u * PLAT_TICKS_PER_US && mosaic_stretch_service())
        ;
}

static void ui_row(int slot, uint32_t y, uint32_t h, const char *l, const char *r, uint16_t lc, uint16_t rc,
                   uint16_t bg)
{
    char key[UI_KEY];
    int footer=y==226;
    const felucca_font_t *font=&FONT_S;
    int x=8;
    snprintf(key, sizeof key, "%u%s|%s|%x%x%x", (unsigned)y, l, r, lc, rc, bg);
    if (slot < UI_ROWS) {
        if (w_eq(ui_key[slot], key))
            return;
        memcpy(ui_key[slot], key, sizeof key);
    }
    ui_stretch_turn();
    cv_begin(240, h, bg);
    if(footer) {
        cv_rect(0,0,240,1,K_LINE);
        ui_hint_text(l,r,((int)h-FONT_T.h)/2);
        cv_blit(0,y);
        return;
    }
    int rw=text_w(font,r);
    char label[48];
    w_cpy(label,l,sizeof label);
    unsigned n=(unsigned)strlen(label);
    while(n && text_w(font,label)>240-2*x-rw-(rw?7:0)) label[--n]=0;
    int center=((int)h-(int)font->h)/2;
    cv_text(x,center,font,label,lc);
    cv_text(240-x-rw,center,font,r,rc);
    cv_blit(0,y);
}

static void ui_title(int slot, const char *t, const char *hint)
{
    char key[UI_KEY];
    int battery=plat_battery();
    snprintf(key,sizeof key,"T%d%s|%s",battery,t,hint);
    if(w_eq(ui_key[slot],key)) return;
    memcpy(ui_key[slot],key,sizeof key);

    int width=text_w(&FONT_S,t)+12;
    cv_begin(240,18,K_BG);
    cv_rect(0,0,width,17,K_TEXT);
    cv_rect(0,17,240,1,K_LINE);
    cv_text(6,0,&FONT_S,t,K_BG);
    cv_text(201-text_w(&FONT_S,hint),0,&FONT_S,hint,K_CORAL);
    ui_battery(battery);
    cv_blit(0,0);
}

static void ui_status(void)
{
    char ssid[33], v[24];
    uint16_t wc = wifi_st == WS_CONNECTED ? K_TEAL : wifi_st == WS_FAILED ? K_CORAL : K_TEXT;
    uint32_t ip = plat_wifi_ip();
    ui_title(0, "WI-FI", "2.4 GHz ONLY");
    ui_row(1, 36, 28, "WI-FI", wifi_status_str(), K_DIM, wc, K_BG);
    ssid_show(ssid, plat_wifi_ssid()[0] ? plat_wifi_ssid() : "-", sizeof ssid);
    if (wifi_st == WS_OFF)
        ssid[0] = 0;
    ui_row(2, 64, 28, "NETWORK", ssid, K_DIM, K_TEXT, K_BG);
    v[0] = 0;
    if (ip)
        snprintf(v, sizeof v, "%u.%u.%u.%u", (unsigned)(ip & 255u), (unsigned)(ip >> 8 & 255u),
                 (unsigned)(ip >> 16 & 255u), (unsigned)(ip >> 24));
    ui_row(3, 92, 28, "ADDRESS", wifi_st == WS_FAILED ? plat_wifi_why() : v, K_DIM,
           wifi_st == WS_FAILED ? K_CORAL : K_TEXT, K_BG);
    v[0] = 0;
    if (wifi_st == WS_CONNECTED)
        snprintf(v, sizeof v, "%d dBm", wifi_rssi);
    ui_row(4, 120, 28, "SIGNAL", v, K_DIM, K_TEXT, K_BG);
    {
        char nm[40];
        uint16_t rc = radio_st == RS_PLAYING ? K_TEAL : radio_st == RS_ERROR ? K_CORAL : K_TEXT;
        if (radio_st == RS_PLAYING && radio_net_name[0])
            ssid_show(nm, radio_net_name, 22);
        else if (radio_st == RS_ERROR)
            w_cpy(nm, radio_why, sizeof nm);
        else
            w_cpy(nm, radio_status_str(), sizeof nm);
        ui_row(5, 148, 28, "STREAM", nm, K_DIM, rc, K_BG);
    }
    ui_row(13, 226, 14, wifi_st == WS_OFF ? "PLAY:WI-FI ON|SEL:NETWORKS" : "PLAY:WI-FI OFF|SEL:NETWORKS",
           "HOME:EXIT", K_DIM, K_DIM, K_BG);
}

static void ui_nets(void)
{
    int i;
    ui_title(0, "NETWORKS", "2.4 GHz ONLY");
    if (scan_n < 0) {
        ui_row(1, 34, 24, "OTHER...", "", K_DIM, K_CORAL, K_PANEL);   /* (a hidden network: no need to wait) */
        ui_row(2, 58, 24, ui_scan_t ? "SCANNING..." : "", "", K_DIM, K_DIM, K_BG);
        for (i = 2; i < 7; i++)
            ui_row(1 + i, 34 + 24u * (uint32_t)i, 24, "", "", K_DIM, K_DIM, K_BG);
    } else {
        if (ui_sel > scan_n)
            ui_sel = scan_n;
        if (ui_sel < ui_top)
            ui_top = ui_sel;
        if (ui_sel >= ui_top + 7)
            ui_top = ui_sel - 6;
        for (i = 0; i < 7; i++) {
            int k = ui_top + i;
            char l[40], r[24], ss[33];
            uint16_t bg = K_BG, fg = K_TEXT;
            l[0] = r[0] = 0;
            if (k < scan_n) {
                scan_t *s = &scan_list[k];
                ssid_show(ss, s->ssid, 17);
                w_cpy(l, ss, sizeof l);
                snprintf(r, sizeof r, "%s  %s", s->saved ? "SAVED" : s->secured ? "LOCK" : "OPEN",
                         s->rssi >= -60 ? "STRONG" : s->rssi >= -75 ? "FAIR" : "WEAK");
                if (w_eq(s->ssid, plat_wifi_ssid()) && wifi_st == WS_CONNECTED)
                    fg = K_TEAL;
                if (k == ui_sel) {
                    bg = K_PANEL;
                    fg = K_CORAL;
                }
            } else if (k == scan_n) {             /* a hidden network: its name typed */
                snprintf(l, sizeof l, "OTHER...");
                fg = K_DIM;
                if (k == ui_sel) {
                    bg = K_PANEL;
                    fg = K_CORAL;
                }
            }
            ui_row(1 + i, 34 + 24u * (uint32_t)i, 24, l, r, fg, k == ui_sel ? K_CORAL : K_DIM, bg);
        }
    }
    ui_row(12, 206, 16, scan_n==0 && !ui_msg[0] ? "NO NETWORKS FOUND" : ui_msg, "", K_CORAL, K_DIM, K_BG);
    ui_row(13,226,14,scan_n<0 || ui_sel>=scan_n?"PLAY:ADD NET":"PLAY:JOIN|SAVE:PASS",
           "SEL:SCAN|HOME:EXIT",K_DIM,K_DIM,K_BG);
}

#include "aporee_ui.c"
#include "field_screen.c"

static void ui_page_set(int pg);

/* ARP edits the same temporary sample played by the main keyboard. */
#include "rtd_panel.c"
#include "rtd_hud.c"
#include "rtd_password.c"
#include "rtd_midi.c"
#include "rtd_usb.c"

static void ui_draw(void)
{
    if (mosaic_page(ui_page)) {
        if(radio_memory && sam_data) mosaic_draw();
        else ui_title(0,"RADIO","MEMORY ERROR");
        ui_dirty=0;
        return;
    }
    if (ui_dirty) {
        int i;
        ui_dirty=0;
        ui_stretch_turn();
        lcd_fill(0,0,240,240,K_BG);
        for(i=0;i<UI_ROWS;i++) ui_key[i][0]=0;
    }
    switch(ui_page) {
    case PG_NETS: ui_nets(); break;
    case PG_PASS: ui_pass(); break;
    default: ui_status(); break;
    }
}

static void ui_page_set(int pg)
{
    ui_page=(uint8_t)pg;
    ui_dirty=1;
    ui_msg[0]=0;
}

static void ui_scan(void)
{
    scan_n = -1;
    scans_seen = plat_wifi_scans();               /* the next scan's results */
    ui_msg[0] = 0;
    if (wifi_st == WS_OFF)
        wifi_power(1);                            /* the scan asks for the radio */
    ui_scan_t = plat_ms() ? plat_ms() : 1;
}

/* ---- Radio's commands over USB */
static void wire_dump(void)
{
    char b[96];
    snprintf(b, sizeof b, "up %u ms  wifi %s  loops %u", (unsigned)plat_ms(), wifi_status_str(), (unsigned)main_loops);
    wire_line(b);
    radio_ui_dump();
#ifndef PLAT_HOST
    {
        extern void shim_os_dump(void);
        shim_os_dump();                           /* each task, what it waits for, its deepest stack: into the log */
    }
    {
        extern uint32_t shim_heap_used, shim_heap_peak;
        extern const uint32_t shim_heap_size;
        snprintf(b, sizeof b, "heap %u used, %u peak, of %u", (unsigned)shim_heap_used, (unsigned)shim_heap_peak,
                 (unsigned)shim_heap_size);
        wire_line(b);
    }
#endif
    snprintf(b, sizeof b, "radio %s  net %d  buf %u/%u  pcm %u  fr %u  %uHz %ukbps", radio_status_str(),
             radio_net_state, (unsigned)(radio_wr - radio_rd), (unsigned)radio_ring_size, (unsigned)(pcm_w - pcm_r),
             (unsigned)radio_frames, (unsigned)radio_hz, (unsigned)radio_kbps);
    wire_line(b);
    snprintf(b, sizeof b, "  under %u  rebuf %u  reconn %u  %s%s", (unsigned)radio_underruns,
             (unsigned)radio_rebuffers, (unsigned)radio_reconnects,
             dec_kind == 1 ? "MP3 " : "", radio_why[0] ? radio_why : radio_net_why);
    wire_line(b);
    {   /* rates since the last dump: what came in, what was decoded, how often the main loop went round */
        static uint32_t t_last, wr_last, fr_last, loops_last;
        uint32_t dt = plat_ms() - t_last ? plat_ms() - t_last : 1u, spf;
        spf = 1152u;   /* samples a frame */
        snprintf(b, sizeof b, "  mode %u  in %u kbit/s  decoded %u fr/s (need %u, %u us, %u max)  loop %u/s", radio_mode,
                 (unsigned)((radio_wr - wr_last) * 8u / dt), (unsigned)((radio_frames - fr_last) * 1000u / dt),
                 (unsigned)(radio_hz / spf), radio_dec_n ? (unsigned)(radio_dec_us / radio_dec_n) : 0u,
                 (unsigned)radio_dec_max, (unsigned)((main_loops - loops_last) * 1000u / dt));
        wire_line(b);
        radio_dec_us = radio_dec_n = radio_dec_max = 0;
        t_last = plat_ms();
        wr_last = radio_wr;
        fr_last = radio_frames;
        loops_last = main_loops;
    }
}

int app_sysex(const uint8_t *p, uint32_t n)
{
    uint32_t i;
    if(n>=4u && p[0]==0x7Du && p[1]==0x57u && p[2]==0x60u) {screen_command(p[3]);return 1;}
    if (n < 3u || p[0] != 0x7Du || p[1] != 0x57u)
        return 0;
    if(p[2]==0x65u) return mosaic_usb_command(p+3,n-3u);
    switch (p[2]) {
    case 0x10:
        wire_dump();
        break;
    case 0x43:
        if (n <= 3u) {                            /* none: read it back */
            wire_line(radio_url);
        } else {                                  /* the stream's url, as nibbles */
            uint32_t k = 0;
            for (i = 3; i + 1u < n && k + 1u < sizeof radio_url_buf; i += 2)
                radio_url_buf[k++] = (char)((p[i] & 15u) << 4 | (p[i + 1] & 15u));
            radio_url_buf[k] = 0;
            /* as the station's own link (the tuning plays play_url): it plays until the next tune */
            w_cpy(play_url, k ? radio_url_buf : RADIO_URL, sizeof play_url);
            radio_url = play_url;
            mosaic_quality_prepare(play_url);
            radio_want = 1;
            url_restart = 1;                      /* the main loop restarts the stream on it */
        }
        break;
    case 0x54:                                    /* the places fetched again */
        wire_cmd = 0x54;
        break;
    case 0x53: radio_ui_dump(); break;
    default:                                      /* the main loop's */
        wire_arg = n > 3u ? p[3] : 0;
        wire_arg2 = n > 4u ? p[4] : 0;
        wire_cmd = p[2];
        break;
    }
    wire_end();
    return 1;
}

static void wire_actions(void)
{
    uint8_t cmd = wire_cmd;
    wire_cmd = 0;
    switch (cmd) {
    case 0x40: radio_play(wire_arg); break;
    case 0x41: radio_stop(); break;
    case 0x45: radio_toggle(); break;
    case 0x46:                                    /* as a knob: level 0..3 (K1..K4), a signed step */
        sel_turn(wire_arg & 3u, (int8_t)(wire_arg2 & 0x40u ? wire_arg2 | 0x80u : wire_arg2));
        break;
    case 0x47: break; /* retired held-key FX command */
    case 0x48: tempo_set(60000u / (wire_arg ? wire_arg + 40u : 120u), plat_ms()); break;
    case 0x54: ap_shuffle(); break;
    default: break;
    }
}

/* ---- the contract */
void app_init(void)
{
    /* Reserve the large stream buffers before WiFi's task allocations fragment the heap. */
    if(!radio_memory) radio_memory=malloc(sizeof *radio_memory+sizeof *morph_runtime+sizeof *radio_scene);
    if(radio_memory) morph_runtime=(MorphRuntime *)(radio_memory+1);
    if(morph_runtime) radio_scene=(RadioScene *)(morph_runtime+1);
    (void)radio_alloc();
    (void)plat_usb_audio_init();
    screen_stop();
    screen_reserve=net_buf?(void *)(net_buf+NET_RING):0;
    sam_init(sample_bank);
    (void)sam_restore();
    if(radio_memory) mosaic_init();
    field_output_gain=1;
    rset_load();
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    mosaic_midi_poll(n);
    radio_render(lr, n, master_q12);
}
void app_panic(void) { radio_st = RS_OFF;screen_stop(); }
void app_say(const char *a, const char *b)
{
    snprintf(ui_msg, sizeof ui_msg, "%s %s", a ? a : "", b ? b : "");
    ui_dirty = 1;
}

void app_ui_init(void)
{
    ap_fav_close();
    ui_page=PG_HOME;
    if(radio_memory) mosaic_stage_init();
    if (plat_wifi_saved(0,0)) wifi_power(1);
    ui_dirty=1;
}

static uint32_t btn_prev;

static void input(void)
{
    uint32_t now = plat_buttons(), down = now & ~btn_prev;
    int32_t turn = plat_enc(EN_SELECT);
    int32_t algo = plat_enc(EN_ALGO);
    int32_t presets = plat_enc(EN_PRESET);
    btn_prev=now;
    if(radio_memory && mosaic_controls(now,down,turn,algo,presets)) return;
    if(!radio_memory && (down&(1u<<B_GLO))) ui_page_set(PG_WIFI);
    if(ui_page==PG_WIFI) {
        if (down & (1u << B_PLAY))
            wifi_power(wifi_st == WS_OFF);
        if (down & (1u << B_SEL)) {
            ui_page_set(PG_NETS);
            ui_scan();
        }
        if (down & (1u << B_HOME))
            ui_page_set(ap_player_page());
    } else if (ui_page == PG_NETS) {
        if (turn && scan_n >= 0) {
            ui_sel += turn;
            if (ui_sel < 0)
                ui_sel = 0;
            if (ui_sel > scan_n)
                ui_sel = scan_n;              /* (the last row: Other...) */
        }
        if (down & (1u << B_SEL))
            ui_scan();
        if (down & (1u << B_HOME))
            ui_page_set(PG_WIFI);
        if ((down & (1u << B_PLAY | 1u << B_SAVE)) && (scan_n < 0 || ui_sel >= scan_n)) {
            pw_open("");                          /* Other...: a hidden network's name, then its password */
        } else if ((down & (1u << B_PLAY)) && scan_n > 0) {
            scan_t *s = &scan_list[ui_sel];
            if (wifi_join_ssid(s->ssid, s->secured) == 0)
                ui_page_set(PG_WIFI);
            else
                pw_open(s->ssid);
        } else if ((down & (1u << B_SAVE)) && scan_n > 0) {
            pw_open(scan_list[ui_sel].ssid);
        }
    } else if (ui_page == PG_PASS) {
        pw_input(now, down, turn);
    }
}
void app_input_only(void)
{
    input();
    mosaic_stretch_service();
}

#ifdef PLAT_HOST
int app_host_cmd(const char *cmd,const char *a,const char *b,const char *c,const char *d)
{
    (void)a;(void)b;(void)c;(void)d;
    if(!strcmp(cmd,"capture_filter")) {
        const uint8_t request[]={USB_CAPTURE_FILTER,(uint8_t)atoi(a)};
        mosaic_usb_command(request,sizeof request);
        return 1;
    }
    if(!strcmp(cmd,"stretch_usb_mode")) {
        const uint8_t request[]={USB_STRETCH_CONTROL,(uint8_t)atoi(a)};
        mosaic_usb_command(request,sizeof request);
        return 1;
    }
    if(!strcmp(cmd,"catalog_fixture")) {
        if(!mosaic_usb_catalog_fixture(a,atoi(b))) printf("catalog fixture failed\n");
        return 1;
    }

    if(!strcmp(cmd,"radio_eof")) { radio_stop();ap_audio_ended=1;return 1; }
    if(!strcmp(cmd,"demo_source")) {
        mosaic_source=SOURCE_DEMO;
        ui_dirty=1;
        return 1;
    }
    if(!strcmp(cmd,"home_cache")) {
        const uint8_t request[]={USB_GLOBE_CACHE,(uint8_t)atoi(a)};
        mosaic_usb_command(request,sizeof request);
        return 1;
    }
    if(!strcmp(cmd,"home_draw")) {
        const uint8_t request[]={USB_HOME_DRAW,(uint8_t)atoi(a)};
        mosaic_usb_command(request,sizeof request);
        return 1;
    }
    if(!strcmp(cmd,"stretch_tune")) {
        const uint8_t request[]={USB_STRETCH_TUNE,(uint8_t)atoi(a)};
        mosaic_usb_command(request,sizeof request);
        return 1;
    }
    if(!strcmp(cmd,"plate_impulse")) {
        plate_probe_input=.75f;
        return 1;
    }
    if(!strcmp(cmd,"restart_demo_at_capture")) {
        restart_demo_at_capture=1;
        return 1;
    }
    if(!strcmp(cmd,"morph_select_pan")) {
        mosaic.morph_routes[mosaic.slot].selected=MORPH_PAN;
        return 1;
    }
    if(!strcmp(cmd,"stretch_auto_low_once")) {
        MosaicStretch *lane=mosaic_stretch_for(mosaic.slot);
        if(lane) {
            uint32_t produced=lane->produced;
            lane->produced=lane->consumed+ST_AUTO_LOW-1u;
            stretch_auto.poll_at=plat_ms();
            stretch_auto_poll();
            lane->produced=produced;
        }
        return 1;
    }
    if(!strcmp(cmd,"stretch_auto_step")) {
        const uint8_t request[]={USB_STRETCH_AUTO,(uint8_t)atoi(a)};
        mosaic_usb_command(request,sizeof request);
        return 1;
    }
    if(!strcmp(cmd,"stretch_auto_drop")) {
        MosaicStretch *lane=mosaic_stretch_for(mosaic.slot);
        if(lane) lane->underruns++;
        return 1;
    }
    if(!strcmp(cmd,"stretch_usb_draw") || !strcmp(cmd,"stretch_usb_lead")) {
        const uint8_t request[]={cmd[12]=='d'?USB_STRETCH_DRAW:USB_STRETCH_LOOKAHEAD,(uint8_t)atoi(a)};
        mosaic_usb_command(request,sizeof request);
        return 1;
    }
    if(!strcmp(cmd,"usb_host")) {int on=atoi(a)!=0;if(on && host_usb_off) host_usb_link++;host_usb_off=!on;return 1;}
    if(!strcmp(cmd,"usb_audio")) {host_usb_audio=atoi(a)!=0;return 1;}
    if(!strcmp(cmd,"splash")) {
        if(*a) intro_host(atoi(a));
        else app_splash();
        return 1;
    }
    if(!strcmp(cmd,"screen_mem")) {host_screen_available=(uint32_t)atoi(a);return 1;}
    if(!strcmp(cmd,"screen")) {
        if(!strcmp(a,"on")) {char path[512];snprintf(path,sizeof path,"%s/%s",plat_host_dir,b);host_screen_file(path);screen_command(2);}
        else if(!strcmp(a,"compact")) {char path[512];snprintf(path,sizeof path,"%s/%s",plat_host_dir,b);host_screen_file(path);screen_command(4);}
        else if(!strcmp(a,"snapshot")) {char path[512];snprintf(path,sizeof path,"%s/%s",plat_host_dir,b);host_screen_file(path);screen_command(3);}
        else if(!strcmp(a,"off")) {screen_command(0);host_screen_file(0);}
        else if(!strcmp(a,"refresh")) screen_command(2);
        else if(!strcmp(a,"ping")) screen_command(1);
        return 1;
    }
    return 0;
}
int app_expect(const char *what, int *got)       /* the host simulator's checks (the .host scripts in tests) */
{
    int i, n = 0;
    if(!strcmp(what,"usb_bank_roundtrip")) *got=mosaic_usb_self_test();
    else if(!strcmp(what,"radio_auto")) *got=0;
    else if(!strcmp(what,"radio_auto_cap")) *got=RADIO_MAX_KBPS;
    else if(!strcmp(what,"radio_auto_observed")) *got=radio_memory->quality.observed;
    else if(!strcmp(what,"radio_catalog_item")) *got=radio_memory->quality.catalog_item;
    else if(!strcmp(what,"radio_catalog_seen")) *got=(int)mosaic_catalog_seen_count();
    else if(!strcmp(what,"radio_catalog_lookup")) *got=ap_fetching;
    else if(!strcmp(what,"radio_length_filter")) *got=ap_length_filter;
    else if(!strcmp(what,"radio_theme_filter")) *got=ap_theme_filter;
    else if(!strcmp(what,"radio_region_filter")) *got=radio_memory->ap_region;
    else if(!strcmp(what,"radio_end_mode")) *got=radio_memory->ap_end;
    else if(!strcmp(what,"radio_loop_fade")) *got=35<<radio_memory->ap_fade;
    else if(!strcmp(what,"radio_length_match")) {
        unsigned item=radio_memory->quality.catalog_item;
        *got=item && mosaic_catalog_matches(item-1u);
    }
    else if(!strcmp(what,"radio_source")) *got=(int)mosaic_source;
    else if(!strcmp(what,"radio_focus")) *got=(int)mosaic_focus[mosaic_source];
    else if(!strcmp(what,"live_genre")) *got=radio_memory->live_genre;
    else if(!strcmp(what,"world_country")) *got=radio_memory->live_country;
    else if(!strcmp(what,"live_count")) *got=(int)live_count();
    else if(!strcmp(what,"play_led")) *got=(lit_btn&RB(PLAY))!=0;
    else if(!strcmp(what,"rec_led")) *got=(lit_btn&RB(REC))!=0;
    else if(!strcmp(what,"save_led")) *got=(lit_btn&RB(SAVE))!=0;
    else if(!strncmp(what,"lit:",4) || !strncmp(what,"dim:",4)) {       /* exactly these buttons, in panel order */
        static const char *const names[NB]={"FX","SEL","ENV","LFO","EDIT","GLO","HOME","SAVE","ARP","SEQ","PLAY","REC","OCT-","OCT+"};
        char now[80]="";
        for(unsigned b=0;b<NB;b++) if((*what=='l'?lit_btn:dim_btn)>>b&1u) {
            if(*now) strcat(now,",");
            strcat(now,names[b]);
        }
        *got=!strcmp(what+4,now);
        if(!*got) printf("  now %.4s%s\n",what,now);
    }
    else if(!strcmp(what,"home_knobs")) *got=mosaic_home_knobs_visible();
    else if(!strcmp(what,"transport_glow")) *got=(dim_btn&(RB(PLAY)|RB(REC)))!=0;
    else if(!strcmp(what,"slot")) *got=mosaic.slot;
    else if(!strcmp(what,"capture")) *got=radio_recording;
    else if(!strcmp(what,"take_frames")) *got=(int)takes[mosaic.slot].frames;
    else if(!strcmp(what,"monitor")) *got=radio_monitor;
    else if(!strcmp(what,"radio_level")) *got=mosaic.input.level;
    else if(!strcmp(what,"radio_pan")) *got=mosaic.input.pan;
    else if(!strcmp(what,"radio_mute")) *got=mosaic.input.mute;
    else if(!strcmp(what,"radio_gain")) *got=(int)(monitor_amp*1000+.5f);
    else if(!strcmp(what,"radio_balance")) *got=(int)(monitor_pan*100+.5f);
    else if(!strcmp(what,"clip_mute")) *got=mosaic.layer[mosaic.slot].mute;
    else if(!strcmp(what,"radio_audible")) *got=radio_memory->monitor_power>.00001f;
    else if(!strcmp(what,"play_kind")) *got=radio_voices[mosaic.slot].kind;
    else if(!strcmp(what,"preview_frame")) *got=(int)(radio_voices[mosaic.slot].phase>>16);
    else if(!strcmp(what,"preview_reverse")) *got=radio_voices[mosaic.slot].reverse;
    else if(!strcmp(what,"stretch_mode")) *got=ui_page==PG_STRETCH;
    else if(!strcmp(what,"stretch_frames")) *got=mosaic_stretch_for(mosaic.slot)?(int)mosaic_stretch_for(mosaic.slot)->consumed:0;
    else if(!strcmp(what,"stretch_total")) *got=mosaic_stretch_for(mosaic.slot)?(int)mosaic_stretch_for(mosaic.slot)->total:0;
    else if(!strcmp(what,"stretch_hop")) *got=mosaic_stretch_for(mosaic.slot)?(int)mosaic_stretch_for(mosaic.slot)->playback_hop:0;
    else if(!strcmp(what,"stretch_fft")) *got=mosaic_stretch_for(mosaic.slot)?ST_FFT>>mosaic_stretch_for(mosaic.slot)->playback_shift:0;
    else if(!strcmp(what,"stretch_khz")) {
        const MosaicStretch *s=mosaic_stretch_for(mosaic.slot);
        *got=s?(int)stretch_rate_khz(stretch_queues[mosaic.slot].read_rate):0;
    }
    else if(!strcmp(what,"home_projections")) *got=(int)globe_cache_builds;
    else if(!strcmp(what,"home_cache_hits")) *got=(int)globe_cache_hits;
    else if(!strcmp(what,"home_draw_state")) *got=(int)home_drawn_state;
    else if(!strcmp(what,"home_coastlines")) *got=(int)globe_cache_segments;
    else if(!strcmp(what,"home_dots")) {
        *got=0;
        for(unsigned i=0;i<LAND_GRID*LAND_ROW_BYTES;i++) *got+=__builtin_popcount(globe_dots[i]);
    }
    else if(!strcmp(what,"stretch_tune_state")) *got=stretch_auto.tune;
    else if(!strcmp(what,"play_first")) *got=(int)mosaic_transport(mosaic.slot).first;
    else if(!strcmp(what,"play_last")) *got=(int)mosaic_transport(mosaic.slot).last;
    else if(!strcmp(what,"play_head")) *got=(int)mosaic_transport(mosaic.slot).head;
    else if(!strcmp(what,"sampler_shift")) *got=mosaic_shift_options(plat_buttons());
    else if(!strcmp(what,"clip_slices")) *got=mosaic.layer[mosaic.slot].slices;
    else if(!strcmp(what,"clip_fade")) *got=mosaic.layer[mosaic.slot].fade;
    else if(!strcmp(what,"clip_gain")) *got=mosaic_clip_db(mosaic.layer[mosaic.slot].clip_trim);
    else if(!strcmp(what,"auto_gain_curve")) *got=mosaic_auto_gain_test();
    else if(!strcmp(what,"auto_gain")) *got=!(mosaic.manual_gain&(1u<<mosaic.slot));
    else if(!strcmp(what,"morph_fine_a")) *got=mosaic.fine_morph[mosaic.slot].point[0];
    else if(!strcmp(what,"morph_fine_b")) *got=mosaic.fine_morph[mosaic.slot].point[1];
    else if(!strcmp(what,"stretch_notes")) *got=mosaic.stretch_pitch[mosaic.slot].notes;
    else if(!strcmp(what,"stretch_cents")) *got=mosaic.stretch_pitch[mosaic.slot].cents;
    else if(!strcmp(what,"stretch_pitch_live")) *got=mosaic_stretch_for(mosaic.slot)?mosaic_stretch_for(mosaic.slot)->pitch_cents:0;
    else if(!strcmp(what,"sampler_ratio")) *got=8<<stretch_ratios[mosaic.slot];
    else if(!strcmp(what,"sampler_quality")) *got=stretch_quality;
    else if(!strcmp(what,"sampler_usb")) *got=radio_usb;
    else if(!strcmp(what,"wifi_results")) *got=ui_page==PG_NETS ? scan_n : -2;
    else if(!strcmp(what,"wifi_page")) *got=ui_page==PG_WIFI;
    else if(!strcmp(what,"password_length")) *got=ui_page==PG_PASS ? pw_len : -1;
    else if(!strcmp(what,"password_hash") || !strcmp(what,"join_hash")) {
        unsigned hash=0;
        for(const char *p=what[0]=='p' ? pw_buf : join_pass;*p;p++) hash=hash*31u+(uint8_t)*p;
        *got=(int)(hash&0x7fffffffu);
    }
    else if(!strcmp(what,"grain_interval")) *got=(int)mosaic_grain_interval(&mosaic.layer[mosaic.slot]);
    else if(!strcmp(what,"grain_quality")) *got=grain_quality;
    else if(!strcmp(what,"grain_eco")) *got=grain_eco;
    else if(!strcmp(what,"grain_starts")) *got=(int)radio_voices[mosaic.slot].grain.starts;
    else if(!strcmp(what,"echo_tone")) *got=mosaic.echo.tone;
    else if(!strcmp(what,"echo_time")) *got=(int)mosaic_echo_ms();
    else if(!strcmp(what,"echo_tap")) *got=(int)radio_memory->echo.dly_time_smooth;
    else if(!strcmp(what,"echo_return")) *got=(int)(4096.0f*radio_memory->echo.peak_l);
    else if(!strcmp(what,"echo_right")) *got=(int)(4096.0f*radio_memory->echo.peak_r);
    else if(!strcmp(what,"echo_send")) *got=(int)mosaic_echo_send(&mosaic.layer[mosaic.slot]);
    else if(!strcmp(what,"echo_ping")) *got=mosaic.echo.ping;
    else if(!strcmp(what,"echo_sync")) *got=mosaic.echo.sync;
    else if(!strcmp(what,"echo_width")) *got=mosaic.echo.width;
    else if(!strcmp(what,"echo_level")) *got=mosaic.echo.level;
    else if(!strcmp(what,"plate_available")) *got=plate_pcm!=0;
    else if(!strcmp(what,"plate_active")) *got=radio_memory->plate.pending!=0;
    else if(!strcmp(what,"plate_send")) *got=mosaic.layer[mosaic.slot].room;
    else if(!strcmp(what,"plate_decay")) *got=(int)plate_setting(mosaic.plate_config,PLATE_DECAY);
    else if(!strcmp(what,"plate_damp")) *got=(int)plate_setting(mosaic.plate_config,PLATE_DAMP);
    else if(!strcmp(what,"plate_pre")) *got=(int)plate_setting(mosaic.plate_config,PLATE_PRE_MS);
    else if(!strcmp(what,"plate_pre_samples")) *got=radio_memory->plate.pre_delay;
    else if(!strcmp(what,"plate_return")) *got=(int)(4096.0f*radio_memory->plate.peak_l);
    else if(!strcmp(what,"plate_shift")) *got=mosaic_fx_shift(plat_buttons());
    else if(!strcmp(what,"plate_level")) *got=mosaic.plate_shift.level;
    else if(!strcmp(what,"plate_tone")) *got=mosaic.plate_shift.tone;
    else if(!strcmp(what,"plate_mod")) *got=mosaic.plate_shift.mod_depth;
    else if(!strcmp(what,"plate_delay_send")) *got=mosaic.plate_shift.delay_send;
    else if(!strcmp(what,"plate_live_level")) *got=(int)(radio_memory->plate.return_gain*100+.5f);
    else if(!strcmp(what,"plate_live_tone")) *got=(int)(radio_memory->plate.input_tone*100+.5f);
    else if(!strcmp(what,"plate_live_mod")) *got=(int)(radio_memory->plate.mod_depth*100+.5f)/PLATE_EXCURSION;
    else if(!strcmp(what,"morph_phase")) *got=(int)mosaic_morph_phase(mosaic.slot,mosaic_morph_selected(mosaic.slot));
    else if(!strcmp(what,"morph_seconds")) *got=*mosaic_morph_seconds(mosaic.slot,mosaic_morph_selected(mosaic.slot));
    else if(!strcmp(what,"morph_side")) *got=(int)mosaic_morph_side(&mosaic.layer[mosaic.slot]);
    else if(!strcmp(what,"morph_destination")) *got=mosaic.morph_routes[mosaic.slot].selected;
    else if(!strcmp(what,"morph_pan_seconds")) *got=mosaic.morph_timing[mosaic.slot].seconds[MORPH_PAN];
    else if(!strcmp(what,"morph_reverb_seconds")) *got=mosaic.morph_timing[mosaic.slot].seconds[MORPH_REVERB];
    else if(!strcmp(what,"morph_pan_curve")) *got=mosaic.morph_timing[mosaic.slot].curve[MORPH_PAN];
    else if(!strcmp(what,"morph_visible")) *got=(int)mosaic_morph_available(mosaic.slot);
    else if(!strcmp(what,"fx_channel")) *got=(int)mosaic_surface_channel();
    else if(!strcmp(what,"radio_filter")) *got=mosaic.radio_fx.layer.filter;
    else if(!strcmp(what,"radio_morph_mask")) *got=mosaic.radio_fx.routes.mask;
    else if(!strcmp(what,"morph_mask")) *got=mosaic.morph_routes[mosaic.slot].mask;
    else if(!strcmp(what,"morph_pan_a")) *got=mosaic_morph_point(mosaic.slot,0,MORPH_PAN);
    else if(!strcmp(what,"morph_pan_b")) *got=mosaic_morph_point(mosaic.slot,1,MORPH_PAN);
    else if(!strcmp(what,"arp_notes")) *got=(int)__builtin_popcount(radio_memory->arp[mosaic.slot].notes);
    else if(!strcmp(what,"arp_index")) *got=radio_memory->arp[mosaic.slot].index;
    else if(!strcmp(what,"arp_scale")) *got=mosaic.scale[SCALE_ARP];
    else if(!strcmp(what,"orbit_scale")) *got=mosaic.scale[SCALE_ORBIT];
    else if(!strcmp(what,"euclid_scale")) *got=mosaic.scale[SCALE_EUCLID];
    else if(!strcmp(what,"seq_stride")) *got=(int)radio_voices[mosaic.slot].dry_stride;
    else if(!strcmp(what,"grain_stride")) *got=(int)radio_voices[mosaic.slot].grain_stride;
    else if(!strcmp(what,"voice_velocity")) *got=(int)(radio_voices[mosaic.slot].velocity*100+.5f);
    else if(!strcmp(what,"sync_bpm")) *got=radio_memory->sync.bpm;
    else if(!strcmp(what,"seq_steps")) *got=(int)pattern_step;
    else if(!strcmp(what,"dial")) *got=radio_memory->dial.on;
    else if(!strcmp(what,"dial_tune")) *got=radio_memory->dial.tune;
    else if(!strcmp(what,"dial_needle")) *got=(int)(radio_memory->dial.detune*100+(radio_memory->dial.detune<0?-.5f:.5f));
    else if(!strcmp(what,"dial_signal")) *got=(int)(radio_memory->dial.signal*100);
    else if(!strcmp(what,"dial_lock")) *got=radio_memory->dial.lock;
    else if(!strcmp(what,"dial_mix")) *got=(int)(radio_memory->dial.mix*100);
    else if(!strcmp(what,"dial_page")) *got=ui_page==PG_DIAL;
    else if(!strcmp(what,"tuned_item")) *got=(int)mosaic_tuned_item;
    else if(!strcmp(what,"bpm")) *got=mosaic.bpm;
    else if(!strcmp(what,"echo_bus")) *got=memcmp(&mosaic.echo,&echo_defaults,sizeof echo_defaults)!=0;
    else if(!strcmp(what,"midi_split")) *got=radio_memory->midi_split;
    else if(!strncmp(what,"base_",5)) *got=(int)mosaic_channel_base(mosaic.slot,(unsigned)atoi(what+5));
    else if(!strncmp(what,"now_",4)) *got=(int)mosaic_morph(mosaic.slot,(unsigned)atoi(what+4));
    else if(!strcmp(what,"track_res")) *got=mosaic.layer[mosaic.slot].res;
    else if(!strcmp(what,"track_filter")) *got=mosaic.layer[mosaic.slot].filter;
    else if(!strcmp(what,"voice_start")) *got=(int)radio_voices[mosaic.slot].first;
    else if(!strcmp(what,"arp_stride")) *got=(int)radio_voices[mosaic.slot].stride;
    else if(!strcmp(what,"solo_mask")) *got=radio_memory->solo_mask;
    else if(!strcmp(what,"seq_channel")) *got=(int)mosaic_surface_channel();
    else if(!strcmp(what,"seq_gate_gain")) *got=(int)(radio_memory->radio_gate_gain*100+.5f);
    else if(!strcmp(what,"seq_radio_mode")) *got=mosaic.radio_fx.layer.mode;
    else if(!strcmp(what,"seq_radio_hits")) {
        *got=0;
        for(unsigned i=0;i<RADIO_STEPS;i++) if(mosaic.radio_fx.layer.hits[i]) *got|=1u<<i;
    }
    else if(!strcmp(what,"chop_held")) *got=radio_memory->chop.held;
    else if(!strcmp(what,"chop_period")) *got=(int)radio_memory->chop.period;
    else if(!strcmp(what,"chop_gain")) *got=(int)(radio_memory->chop.gain*100+.5f);
    else if(!strcmp(what,"chop_same_take")) {
        const RadioClip *a=&takes[0],*b=&takes[1];
        *got=a->data && b->data && a->frames && a->frames==b->frames && a->rate==b->rate &&
             !memcmp(a->data,b->data,((a->frames+63u)/64u)*SAM_BLOCK);
    }
    else if(!strcmp(what,"punch_source")) *got=radio_memory->punch.source;
    else if(!strcmp(what,"punch_length")) *got=(int)radio_memory->punch.length;
    else if(!strcmp(what,"punch_mix")) *got=(int)(radio_memory->punch.mix*100+.5f);
    else if(!strcmp(what,"punch_speed")) *got=(int)(radio_memory->punch.speed*(100*PUNCH_DIV)+.5f);
    else if(!strcmp(what,"plate_freeze")) *got=radio_memory->plate_frozen;
    else if(!strcmp(what,"plate_input_gain")) *got=(int)(radio_memory->plate.input_gain*100+.5f);
    else if(!strcmp(what,"assigned_engine")) *got=(int)mosaic_slot_engine(mosaic.slot);
    else if(!strcmp(what,"mix_page")) *got=mosaic_mix_page;
    else if(!strcmp(what,"mix_fx_bypass")) *got=mosaic.fx_bypass;
    else if(!strcmp(what,"track_fx_send")) *got=mosaic.fx_send[mosaic.slot];
    else if(!strcmp(what,"radio_fx_send")) *got=mosaic.fx_send[RADIO_INPUT];
    else if(!strcmp(what,"track_fx_live")) *got=(int)(radio_voices[mosaic.slot].fx_send*100+.5f);
    else if(!strcmp(what,"radio_fx_live")) *got=(int)(radio_memory->monitor_fx*100+.5f);
    else if(!strcmp(what,"radio_delay_send")) *got=mosaic.radio_sends.delay;
    else if(!strcmp(what,"radio_reverb_send")) *got=mosaic.radio_sends.reverb;
    else if(!strcmp(what,"radio_delay_live")) *got=(int)(radio_memory->radio_delay*radio_memory->monitor_fx*monitor_amp*2/.0075f+.5f);
    else if(!strcmp(what,"radio_reverb_live")) *got=(int)(radio_memory->radio_reverb*radio_memory->monitor_fx*monitor_amp*2/.0060f+.5f);
    else if(!strcmp(what,"stretch_auto_limit")) *got=stretch_auto.limit;
    else if(!strcmp(what,"stretch_auto_retry")) *got=stretch_auto.retry_shift;
    else if(!strcmp(what,"stretch_auto_step")) *got=stretch_auto.step;
    else if(!strcmp(what,"stretch_auto_down")) *got=(int)stretch_auto.downgrades;
    else if(!strcmp(what,"stretch_auto_up")) *got=(int)stretch_auto.upgrades;
    else if(!strcmp(what,"stretch_auto_rates")) {
        *got=0;
        for(unsigned slot=0;slot<RADIO_TRACKS;slot++)
            *got=*got*100+(int)stretch_rate_khz(stretch_auto_rate(slot,stretch_auto.step));
    }
    else if(!strcmp(what,"stretch_quality")) *got=mosaic_stretch_for(mosaic.slot)?mosaic_stretch_for(mosaic.slot)->quality:-1;
    else if(!strcmp(what,"stretch_profile")) *got=mosaic_stretch_for(mosaic.slot)?(int)mosaic_stretch_for(mosaic.slot)->playback_tracks:0;
    else if(!strcmp(what,"stretch_underruns")) *got=(int)(mosaic_stretch_for(mosaic.slot)?mosaic_stretch_for(mosaic.slot)->underruns:stretch_last_underruns[mosaic.slot]);
    else if(!strcmp(what,"stretch_source")) *got=mosaic_stretch_for(mosaic.slot)?(int)stretch_play_index(mosaic_stretch_for(mosaic.slot)):-1;
    else if(!strcmp(what,"stretch_probe_blocks")) *got=(int)stretch_probes[mosaic.slot].blocks;
    else if(!strcmp(what,"stretch_probe_lead")) *got=(int)stretch_probes[mosaic.slot].min_start;
    else if(!strcmp(what,"stretch_probe_late")) *got=(int)stretch_probes[mosaic.slot].late_blocks;
    else if(!strcmp(what,"stretch_draw")) *got=stretch_between_strips;
    else if(!strcmp(what,"stretch_lead")) *got=stretch_lookahead;
    else if(!strcmp(what,"resample")) *got=radio_resampling;
    else if(!strcmp(what,"resample_take")) *got=!strcmp(takes[mosaic.slot].name,"RESAMPLE");
    else if(!strcmp(what,"take_has_signal")) {
        RadioCache cache={.block=UINT16_MAX};
        const RadioClip *clip=&takes[mosaic.slot];
        unsigned i=0;
        while(i<clip->frames && mosaic_sample(clip,&cache,i)==0) i++;
        *got=i<clip->frames;
    }
    else if(!strcmp(what,"fx_page")) *got=ui_page==PG_FILTER?(int)mosaic_fxpage:-1;
    else if(!strcmp(what,"edit_page")) *got=ui_page==PG_SYNTH?0:ui_page==PG_GRAIN?1:ui_page==PG_STRETCH?2:-1;
    else if(!strcmp(what,"pattern_page")) *got=(int)mosaic_patpage;
    else if(!strcmp(what,"pattern")) *got=radio_pattern;
    else if(!strcmp(what,"short_rec_rollback")) *got=mosaic_short_rec_test();
    else if(!strncmp(what,"orbit_",6)) return mosaic_orbit_expect(what,got);
    else if(!strcmp(what,"active_voices")) {
        for(i=0;i<RADIO_SLOTS;i++) n+=radio_voices[i].kind!=0;
        *got=n;
    }
    else if(!strcmp(what,"loop_mode")) *got=mosaic.layer[mosaic.slot].loop;
    else if(!strcmp(what,"autoplay")) *got=mosaic.autoplay;
    else if(!strcmp(what,"favorites")) *got=(int)mosaic_fav_count;
    else if(!strcmp(what,"grain_play")) *got=radio_voices[mosaic.slot].kind==RADIO_CLOUD;
    else if(!strcmp(what,"grain_hold")) *got=mosaic.layer[mosaic.slot].grain_scan&1u;
    else if(!strcmp(what,"grain_scan")) *got=grain_rates[mosaic_scan_index(&mosaic.layer[mosaic.slot])];
    else if(!strcmp(what,"grain_wet")) *got=mosaic_grain_wet(&mosaic.layer[mosaic.slot]);
    else if(!strcmp(what,"grain_pitch")) *got=mosaic.layer[mosaic.slot].pitch;
    else if (!strcmp(what,"live_station")) *got=(int)live_station;
    else if (!strcmp(what,"live_focus")) *got=(int)live_focus;
    else if (!strcmp(what,"tempo_bpm")) *got=(int)tempo_bpm;
    else if (!strcmp(what,"screen_on")) *got=screen!=0;
    else if (!strcmp(what,"sam_muted")) *got=!radio_monitor;
    else if (!strcmp(what,"sam_layer")) *got=sam_layer;
    else if (!strcmp(what,"sam_dubbing")) *got=sam_dubbing;
    else if (!strcmp(what,"sam_dub_pos")) *got=(int)sam_dub_pos;
    else if (!strcmp(what,"sam_quality")) *got=sam_quality;
    else if (!strcmp(what,"sam_rate")) *got=(int)sam_rate();
    else if (!strcmp(what,"sam_usb")) *got=sam_usb;
    else if (!strcmp(what,"sam_usb_ready")) *got=sam_usb_ready;
    else if (!strcmp(what,"sam_live_mix")) *got=sam_live_mix;
    else if (!strcmp(what,"sam_slices")) *got=sam_slices;
    else if (!strcmp(what,"fil_on")) *got=fil_seen && fil_on;
    else if (!strcmp(what,"fil_type")) *got=fil_type;
    else if (!strcmp(what,"fil_depth")) *got=fil_depth;
    else if (!strcmp(what,"fil_rate")) *got=fil_rate;
    else if (!strcmp(what,"fil_sync")) *got=fil_sync;
    else if (!strcmp(what,"screen_bytes")) *got=sizeof(field_screen_t);
    else if (!strcmp(what,"screen_drops")) *got=screen?(int)screen->drops:0;
    else if (!strcmp(what, "page"))
        *got = ui_page;
    else if (!strcmp(what, "ap_lat"))
        *got = ap_now.lat;
    else if (!strcmp(what, "ap_favorites"))
        *got = ap_favs ? ap_favs->count : -1;
    else if (!strcmp(what, "ap_fav_status"))
        *got = ap_fav_status;
    else if (!strcmp(what, "ap_fav_cursor"))
        *got = ap_fav_cursor;
    else if (!strcmp(what, "ap_sound"))
        *got = atoi(ap_now.id);
    else if (!strcmp(what, "ap_url_matches"))
        *got = !strcmp(play_url,ap_now.url);
    else if (!strcmp(what, "ap_near"))
        *got = rset.rsv;
    else if (!strcmp(what, "ap_near_lat"))
        *got = rset.near_lat;
    else if (!strcmp(what, "ap_want"))
        *got = radio_want;
    else if (!strcmp(what, "ap_completed"))
        *got = ap_test_completed;
    else if (!strcmp(what, "ap_frames"))
        *got = ap_test_frames;
    else if (!strcmp(what, "ap_globe_draws"))
        *got = ap_test_globe_draws;
    else if (!strcmp(what, "ap_refills"))
        *got = radio_rebuffers;
    else if (!strcmp(what, "ap_playing"))
        *got = radio_st == RS_PLAYING;
    else if (!strcmp(what, "ap_ring"))
        *got = NET_RING;
    else if (!strcmp(what, "scene_takes")) {
        *got=0;
        for(unsigned i=0;i<RADIO_SLOTS;i++) if(takes[i].frames) *got|=1u<<i;
    } else if (!strcmp(what, "scene_rows")) {
        *got=0;
        for(unsigned i=0;i<RADIO_STEPS;i++) {
            for(unsigned j=0;j<=RADIO_INPUT;j++) if(mosaic_fx_layer(j)->hits[i]) *got|=1u<<j;
            if(mosaic.orbit.notes[i]) *got|=16;
        }
    } else if (!strcmp(what, "scene_level")) *got=mosaic.layer[mosaic.slot].level;
    else if (!strcmp(what, "scene_receiving")) *got=mosaic_receiving();
    else if (!strcmp(what, "radio_scan"))
        *got = radio_memory->live_scan;
    else if (!strcmp(what, "save_option"))
        *got = mosaic_bank?(int)mosaic_bank_item:-1;
    else if (!strcmp(what, "resample_option"))
        *got = mosaic_bank==RESAMPLE_MENU?(int)mosaic_bank_item:-1;
    else if (!strcmp(what, "radio_replace_option"))
        *got = mosaic_bank==RADIO_REPLACE_MENU?(int)mosaic_bank_item:-1;
    else if (!strcmp(what, "resample_live"))
        *got = radio_memory->resample_live;
    else if (!strcmp(what, "ap_pcm"))
        *got = PCM_FRAMES;
    else if (!strcmp(what, "ap_region"))
        *got = ap_active_region;
    else if (!strcmp(what, "ap_browse_level"))
        *got = ap_browse_level;
    else if (!strcmp(what,"sam_active")) *got=sam_active;
    else if (!strcmp(what,"sam_state")) *got=sam_state;
    else if (!strcmp(what,"sam_len")) *got=(int)sam_len;
    else if (!strcmp(what,"sam_voice")) *got=sam_voice;
    else if (!strcmp(what,"sam_loop")) *got=sam_loop;
    else if (!strcmp(what,"sam_pitch")) *got=sam_pitch;
    else if (!strcmp(what,"sam_oct")) *got=sam_oct;
    else if (!strcmp(what,"sam_slice")) *got=sam_slice;
    else if (!strcmp(what, "syn_wave"))
        *got = syn.wave;
    else if (!strcmp(what, "syn_cutoff"))
        *got = syn.cutoff;
    else if (!strcmp(what, "syn_attack"))
        *got = syn.attack;
    else if (!strcmp(what, "syn_release"))
        *got = syn.release;
    else if (!strcmp(what, "syn_level"))
        *got = syn.level;
    else if (!strcmp(what, "syn_octave"))
        *got = syn.octave;
    else if (!strcmp(what, "syn_voices")) {
        for (i = 0; i < SYN_VOICES; i++)
            n += syv[i].on;
        *got = n;
    } else
        return 0;
    return 1;
}
#endif

/* light what does something here: the page's buttons, and the keys while they type */
static void lights(void)
{
    uint32_t lb=RB(HOME),lk=0,glow=0;            /* glow: PLAY and REC at rest, where they act */
    unsigned i;
    if(radio_memory && (radio_memory->live_scan || radio_memory->usb_receiving)) {
        /* only HOME answers: it cancels */
    } else if(radio_memory && mosaic_bank) {
        lb=RB(HOME)|RB(SEL);
        if(mosaic_bank>=RESAMPLE_MENU && !(plat_ms()&512u)) lb|=RB(REC);
    } else if(radio_memory && mosaic_page(ui_page)) {
        if(radio_recording) lb=RB(REC);
        else {
            uint32_t acts=mosaic_page_buttons();
            lb=acts&~(RB(PLAY)|RB(REC));
            glow=acts&RB(REC);
            if(acts&RB(PLAY)) *(mosaic_play_led()?&lb:&glow)|=LED_PLAY_GREEN;
            if(ui_page==PG_PATTERN && mosaic_patpage==PAT_STEPS) {
                for(i=0;i<RADIO_STEPS;i++) if(mosaic_fx_layer(mosaic_surface_channel())->hits[i]) lk|=1u<<mosaic_white[i];
                if(mosaic_steps_running(mosaic_surface_channel())) lk|=1u<<mosaic_white[radio_memory->step_tick[mosaic_surface_channel()]];
            } else if(ui_page==PG_PATTERN && mosaic_patpage==PAT_ORBIT && !mosaic_bank) {
                unsigned cursor=radio_memory->orbit_cursor;
                unsigned note=mosaic.orbit.notes[cursor];
                if(note) lk=1u<<(note-1u);
                else lk=((1u<<NKEYS)-1u)&~mosaic_keys;
            } else if((ui_page==PG_SYNTH || ui_page==PG_GRAIN || ui_page==PG_FILTER) && takes[mosaic.slot].frames)
                lk=((1u<<NKEYS)-1u)&~mosaic_keys;
        }
    } else {
        lb=RB(SEL)|RB(HOME);
        glow=LED_PLAY_GREEN;
        if(ui_page==PG_PASS) lb|=RB(OCTDN);
        if(ui_page==PG_NETS && scan_n>0 && ui_sel<scan_n) lb|=RB(SAVE);
    }
    plat_lights(lb,lk,glow,0,1);
}

void app_frame(void)
{
    static uint32_t last_draw;
    input();
    wire_actions();
    scan_refresh();
    if (join_due && wifi_st >= WS_IDLE && wifi_st != WS_STARTING) {   /* a join asked while WiFi started */
        join_due = 0;
        plat_wifi_join(join_ssid, join_pass_given ? join_pass : 0);
    }
    /* the scan: asked once the radio is up; done when a scan's results arrive */
    if (ui_scan_t) {
        static uint8_t asked;
        if (wifi_st >= WS_IDLE && !asked) {
            asked = 1;
            plat_wifi_scan();
        }
        if (scan_n >= 0) {
            ui_scan_t = 0;
            asked = 0;
        } else if (plat_ms() - ui_scan_t > 20000u) {
            ui_scan_t = 0;
            asked = 0;
            scan_n = 0;
            snprintf(ui_msg, sizeof ui_msg, "No answer: SEL to scan again");
        }
    }
    lights();
    int redraw=hud_draw_due(plat_ms()-last_draw);
    hud_home_title_tick(redraw);
    if(redraw) {
        last_draw=plat_ms();
        ui_draw();
    }
}

/* every pass of the main loop: the stream decoded, the tuning */
#ifdef PLAT_HOST
static void host_net_poll(void);
#endif
void app_loop(void)
{
    main_loops++;
    screen_step();
#ifdef PLAT_HOST
    host_net_poll();
#endif
    if (url_restart) {                            /* a new url over USB: the stream again, from it */
        url_restart = 0;
        if (radio_st != RS_OFF)
            radio_stop();                         /* radio_ui_service starts it again (the station is unchanged) */
    }
    if(radio_memory) mosaic_capture_event();
    mosaic_home_service();
    mosaic_dial_service();
    if(!radio_memory || !live_scan_service()) radio_ui_service();
    if (wifi_st != WS_CONNECTED && radio_mode != 2 && radio_st != RS_OFF && radio_st != RS_ERROR)
        radio_stop();                             /* the network went: so does the stream */
    radio_poll();
    if(radio_memory) mosaic_midi_service();
    if(mosaic_stretch_service()) radio_stretch_catch_up();
    /* A TLS handshake is never idle: at one Stretch slice a pass its tracks ran dry. Until the
     * new station sounds, they take the turns they need before the network's next one. A loop opens its
     * file again while it still plays: then too, with decoded audio in reserve or nothing left to decode. */
    if (radio_want && (radio_st != RS_PLAYING || radio_net_state == RN_CONNECTING)) {
        const uint32_t started = plat_ticks24();
        while ((radio_st != RS_PLAYING || pcm_w - pcm_r >= 3u * 1152u || radio_wr == radio_rd) &&
               mosaic_stretch_reserve_below(ST_RATE * 160u / 1000u) &&
               plat_ticks24() - started < 6000u * PLAT_TICKS_PER_US && mosaic_stretch_service())
            ;
    }
}

#ifdef PLAT_HOST
/* Host UI fixture, explicitly simulated. Device uses net/aporee_net.c. */
#include "regions.c"
volatile int radio_net_state, radio_net_aac;
volatile uint32_t radio_rd, radio_wr, radio_loop_at, radio_file_size;
char radio_net_why[32], radio_net_name[48];
volatile int ap_state, ap_indexing;
volatile uint32_t ap_bytes;
char ap_why[32];
ap_track_t ap_track;
static unsigned host_pick;
static uint32_t host_metadata_at;
static FILE *host_stream;
static int host_loop;
static uint8_t *host_ring;
static uint32_t host_ring_size, host_stream_t0, host_stream_tick;
static uint32_t host_window_tick, host_window_used;
static void host_net_poll(void)
{
    uint32_t now=plat_ms(),room,n,at,elapsed;
    const char *stall;
    if(ap_state==AP_BUSY && (int32_t)(now-host_metadata_at)>=0) ap_state=AP_DONE;
    if(!host_stream || now==host_stream_tick) return;
    host_stream_tick=now;elapsed=now-host_stream_t0;
    stall=getenv("APOREE_TEST_STALL");
    if(stall && elapsed>=5000u && elapsed<5000u+(uint32_t)atoi(stall)) return;
    room=host_ring_size-(radio_wr-radio_rd);at=radio_wr%host_ring_size;
    n=host_ring_size-at;if(n>room)n=room;if(n>48u)n=48u;
    { /* Optional window/RTT model: regression for a bandwidth-delay cap. This
       * does not simulate lwIP, retransmits, or actual WiFi/TLS performance. */
        const char *window=getenv("APOREE_TEST_WINDOW"), *rtt=getenv("APOREE_TEST_RTT");
        if(window && rtt) {
            uint32_t bytes=(uint32_t)atoi(window), ms=(uint32_t)atoi(rtt);
            if(ms && now-host_window_tick>=ms) {host_window_tick=now;host_window_used=0;}
            if(host_window_used>=bytes) return;
            if(n>bytes-host_window_used)n=bytes-host_window_used;
        }
    }
    if(n) {
        unsigned got=(unsigned)fread(host_ring+at,1,n,host_stream);
        radio_wr+=got;
        host_window_used+=got;
        if(!got) {
            if(host_loop) {
                if(radio_loop_at) return;
                radio_loop_at=radio_wr;
                rewind(host_stream);
                fseek(host_stream,(long)radio_loop_skip(),SEEK_SET);
            } else {fclose(host_stream);host_stream=0;radio_net_state=RN_ENDED;}
        }
    }
}
int ap_start(uint16_t region) {
    (void)region;
    memset(&ap_track,0,sizeof ap_track);
    snprintf(ap_track.url,sizeof ap_track.url,"https://aporee.org/maps/files/host-fixture-%u.mp3",host_pick+1);
    snprintf(ap_track.id,sizeof ap_track.id,"%u",host_pick+1);
    snprintf(ap_track.title,sizeof ap_track.title,"SIMULATED recording %u",host_pick+1);
    w_cpy(ap_track.place,host_pick++%2?"Tokyo, Japan":"Berlin, Germany",sizeof ap_track.place);
    ap_track.lat=host_pick%2?525200:356800; ap_track.lon=host_pick%2?134050:1396900;
    w_cpy(ap_track.artist,"Host test fixture",sizeof ap_track.artist);
    w_cpy(ap_track.licence,"SIMULATED",sizeof ap_track.licence);
    {
        const char *delay=getenv("APOREE_TEST_METADATA_DELAY");
        host_metadata_at=plat_ms()+(delay?(unsigned)atoi(delay):0u);
        ap_state=delay?AP_BUSY:AP_DONE;
    }
    return 0;
}
int ap_start_full(void) {return ap_start(0);}
int ap_start_near(int32_t lat,int32_t lon)
{
    int rc=ap_start(0);
    ap_track.lat=lat+100;ap_track.lon=lon+100;
    return rc;
}
int radio_net_start(const char *u,uint8_t *b,uint32_t n,int retry) {
    host_loop=retry==2;
    radio_loop_at=radio_file_size=0;
    const char *fixture=getenv("APOREE_TEST_MP3");
    const char *stream=getenv(u==live_scan_url?"APOREE_TEST_CATALOG":"APOREE_TEST_STREAM");
    if(u==live_scan_url && !stream) stream="live-catalog.bin";
    if(stream) {
        host_stream=fopen(stream,"rb");
        if(host_stream) {
            fseek(host_stream,0,SEEK_END);
            radio_file_size=(uint32_t)ftell(host_stream);
            rewind(host_stream);
            host_ring=b;host_ring_size=n;radio_rd=radio_wr=0;
            host_stream_t0=host_stream_tick=host_window_tick=plat_ms();host_window_used=0;radio_net_state=RN_STREAMING;return 0;
        }
    }
    if(fixture) {
        FILE *f=fopen(fixture,"rb");
        if(f) {
            radio_rd=0;radio_wr=(uint32_t)fread(b,1,n,f);fclose(f);
            radio_net_state=RN_ENDED;return 0;
        }
    }
    radio_net_state=RN_ERROR;
    w_cpy(radio_net_why,"host: no audio network",sizeof radio_net_why);return 0;
}
void radio_net_stop(void) {if(host_stream)fclose(host_stream);host_stream=0;}
int radio_net_running(void) {return host_stream != 0;}
int radio_net_tls(void) {return 0;}
#endif
