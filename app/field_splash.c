/* SPDX-License-Identifier: MPL-2.0 */
/* Included by app.c, which provides the LCD canvas and fonts. */
#include "radio_build_version.h"

enum {
    INTRO_FRAME_MS = 38,
    INTRO_REVEAL = 12,
    INTRO_RELEASE = 65,
    INTRO_FRAMES = 109,
    INTRO_CORNER_TOP = 20,
    INTRO_CORNER_BOTTOM = 184,
    INTRO_CENTER_Y = (INTRO_CORNER_TOP + INTRO_CORNER_BOTTOM) / 2
};

static void intro_globe_prepare(unsigned frame);
static void intro_globe_draw(int top,uint16_t coast,uint16_t rim);

static const uint16_t intro_luma[] = {
    RGB(38,38,38), RGB(70,70,70), RGB(120,120,120), RGB(177,177,177), RGB(240,240,240)
};
static const uint16_t intro_coral[] = {
    RGB(48,25,23), RGB(85,42,36), RGB(135,62,49), RGB(224,88,64), RGB(255,170,131)
};

/* Pairs of base-16 coordinates on a 3 px grid. Spaces lift the pen.
 * The preview uses these same strokes and sampling rules at LCD resolution. */
static const char *const intro_paths[] = {
    "0B006082846606 468B",   /* R */
    "0B022060828B 0787",     /* A */
    "0B006082896B0B",        /* D */
    "404B",                  /* I */
    "206082896B2B090220",    /* O */
    "0080 404B",             /* T */
    "0B008B80",              /* N */
    "80000B8B 0565"           /* E */
};

static int intro_coord(char digit)
{
    return 3 * (digit <= '9' ? digit - '0' : digit - 'A' + 10);
}

static int intro_beam(unsigned frame)
{
    if (frame < INTRO_REVEAL) return 12 + (int)frame * 19;
    if (frame < INTRO_RELEASE) return -32;
    return 225 - ((int)frame - INTRO_RELEASE) * 10;
}

static void intro_point(int x, int y, int top, unsigned frame, unsigned seed, int halo)
{
    int from_beam = x - intro_beam(frame) - (y - 100) / 12;
    unsigned light = halo ? (seed % 11u == 0u ? 2u : 1u) : 4u;
    const uint16_t *colors = intro_luma;
    if (frame < INTRO_REVEAL) {
        if (from_beam > 5) return;
        if (from_beam >= -9) colors = intro_coral;
    } else if (frame >= INTRO_RELEASE) {
        int age = from_beam / 10 - (int)(seed % 4u);
        if (age > 0) {
            int depth = 1 + (int)(seed / 7u % 3u);
            if (age >= 13) return;
            x += age * depth + age * age / 16;
            y += age * ((int)(seed / 5u % 7u) - 3) / 2;
            y += (y - 103) * age * depth / 80 - age * age / 28;
            light = light * (unsigned)(13 - age) / 13u;
            if (halo || seed % 5u == 0u) colors = intro_coral;
        } else if (from_beam >= -7 && from_beam <= 12) {
            colors = intro_coral;
        }
    }
    if(!halo && light>=3u) cv_rect(x,y-top,2,2,colors[light]);
    else cv_pset(x,y-top,colors[light]);
}

static void intro_title(int top, unsigned frame)
{
    static const uint8_t words[][5] = {{0,1,2,3,4}, {5,4}, {2,0,4,6,7}};
    static const uint8_t lengths[] = {5,2,5};
    int line, letter;

    for (line = 0; line < 3; line++) {
        for (letter = 0; letter < lengths[line]; letter++) {
            int left = 126 - 18 * lengths[line] + letter * 36;
            int word_y = INTRO_CENTER_Y - 62 + line * 45;
            const char *path = intro_paths[words[line][letter]];
            if (word_y + 84 < top || word_y - 60 >= top + CV_HOME_ROWS) continue;
            for (; path[2]; path += 2) {
                int x, y, dx, dy, width, height, samples, i;
                if (path[2] == ' ') {
                    path++;
                    continue;
                }
                x = left + intro_coord(path[0]);
                y = word_y + intro_coord(path[1]);
                dx = left + intro_coord(path[2]) - x;
                dy = word_y + intro_coord(path[3]) - y;
                width = dx < 0 ? -dx : dx;
                height = dy < 0 ? -dy : dy;
                samples = (width > height ? width : height) / 2 + 1;
                for (i = 0; i < samples; i++) {
                    int px = x + dx * i / samples, py = y + dy * i / samples;
                    unsigned seed = ((unsigned)(px + 1) * 73u ^ (unsigned)(py + 1) * 151u) % 997u;
                    int offset = 2 + (int)(seed % 3u);
                    int side = seed & 1u ? offset : -offset;
                    intro_point(px + (height > width ? side : 0),
                                py + (height <= width ? side : 0), top, frame, seed ^ 431u, 1);
                    intro_point(px, py, top, frame, seed, 0);
                }
            }
        }
    }
}

static void intro_reticle(int top, unsigned frame)
{
    int i, x, y;
    int beam = intro_beam(frame);
    unsigned level = frame < INTRO_FRAMES - 5u ? 1u : 0u;
    if (frame >= INTRO_FRAMES - 1u) return;
    for (i = 0; i < 45; i++) {
        x = 13 + (i * 131 + 13) % 214;
        y = 16 + (i * 71 + 7) % 173;
        cv_pset(x, y - top, intro_luma[i % 13 == 0 ? 1 : 0]);
    }
    for (i = 0; i < 4; i++) {
        int dx = i & 1 ? -1 : 1;
        int dy = i & 2 ? -1 : 1;
        x = i & 1 ? 221 : 18;
        y = i & 2 ? INTRO_CORNER_BOTTOM : INTRO_CORNER_TOP;
        cv_line(x, y - top, x + dx * 8, y - top, intro_luma[level]);
        cv_line(x, y - top, x, y + dy * 8 - top, intro_luma[level]);
    }

    for (y = 24; y <= 180; y += 3) {
        x = beam + (y - 100) / 12;
        if (x < 18 || x > 221) continue;
        cv_pset(x, y - top, intro_coral[y == 24 || y == 180 ? 4 : 1]);
        if (y != 24 && y != 180) cv_pset(x + 3, y - top, intro_coral[0]);
    }
}

static void intro_frame(unsigned frame, int footer)
{
    static const char version[] = "V" RADIO_TO_DRONE_VERSION;
    static const char credit[] = "by Matias Brunacci";
    int glow=frame>=INTRO_FRAMES-4u?0:frame<INTRO_REVEAL || frame>=INTRO_FRAMES-13u?1:2;
    if(glow) intro_globe_prepare(frame);

    /* Keep all strips inside the canvas area reserved ahead of globe geometry. */
    for(int top=0;top<(footer?240:210);top+=CV_HOME_ROWS) {
        cv_begin(240,CV_HOME_ROWS,C_BLACK);
        if(top==210) {
            cv_line(18,3,221,3,intro_luma[0]);
            cv_text((240-text_w(&FONT_S,credit))/2,9,&FONT_S,credit,intro_luma[4]);
        } else {
            if(glow) intro_globe_draw(top,glow==2?RGB(49,49,49):RGB(24,24,24),RGB(32,32,32));
            intro_reticle(top,frame);
            if(frame<INTRO_FRAMES) intro_title(top,frame);
            if(top==180 && frame>=INTRO_REVEAL && frame<INTRO_FRAMES-4u) {
                unsigned light=frame<INTRO_REVEAL+8u?1u+(frame-INTRO_REVEAL)/2u:
                    frame>INTRO_FRAMES-13u?1u+(INTRO_FRAMES-4u-frame)/3u:4u;
                cv_text((240-text_w(&FONT_XS,version))/2,12,&FONT_XS,version,intro_luma[light]);
            }
        }
        cv_blit(0,(unsigned)top);
    }
}

void app_splash(void)
{
#ifdef PLAT_HOST
    intro_frame(INTRO_RELEASE-8u, 1);
#else
    intro_frame(0, 1);
#endif
}

#ifndef PLAT_HOST
static void app_splash_animate(void)
{
    app_splash();
    uint32_t start = fm1_ms;
    unsigned previous = 0;
    unsigned frame;
    while ((frame = (fm1_ms - start) / INTRO_FRAME_MS) < INTRO_FRAMES) {
        fm1_wdt_feed();
        plat_yield();
        if (frame != previous) {
            intro_frame(frame, 0);
            previous = frame;
        }
        fm1_delay_ms(1);
    }
    intro_frame(INTRO_FRAMES, 0);
    lcd_sync();
}
#endif
