/* SPDX-License-Identifier: MPL-2.0 */
/* Included by app.c, which provides the LCD canvas and fonts.
 * The notice covers the engine start. The logo that follows is in rtd_intro.c. */
#include "radio_build_version.h"

#ifdef PLAT_HOST
static void intro_host(int ms);
#endif

static uint16_t intro_shade(uint16_t color,unsigned gain)
{
    unsigned green=(color>>5&63u)*gain>>5;
    if(gain<32u) green&=62u;            /* as coarse as red and blue: a grey fades without a green cast */
    return (uint16_t)((((color>>11)*gain>>5)<<11) | (green<<5) | ((color&31u)*gain>>5));
}

static void intro_notice(unsigned gain)
{
    static const char *const lines[]={"Your recordings,","your responsibility.",0,"Respect copyright and licenses."};
    for(unsigned top=0;top<240;top+=CV_HOME_ROWS) {
        unsigned i=top/CV_HOME_ROWS-2u;
        cv_begin(240,CV_HOME_ROWS,C_BLACK);
        if(i<4u) {
            if(lines[i]) cv_text((240-text_w(&FONT_S,lines[i]))/2,7,&FONT_S,lines[i],
                intro_shade(i==3u?RGB(255,170,131):RGB(240,240,240),gain));
            else cv_line(100,14,139,14,intro_shade(RGB(70,70,70),gain));
        }
        cv_blit(0,top);
    }
}

void app_splash(void)
{
#ifdef PLAT_HOST
    intro_host(1800);
#else
    intro_notice(32);
#endif
}
