/* SPDX-License-Identifier: MIT
 * Echo adapted from ECHOFIELD FM-1 app/dsp/engine.c,
 * revision 005c76dad3ad19ce49c11f5e5d708f17d2d9565e.
 * MIT License
 *
 * Copyright (c) 2026 Philip Bos
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
enum {
    EF_ECHO_COMB=2, EF_ECHO_COMB_MIN_TENTHS=10,
    EF_ECHO_DIV=14, EF_ECHO_RATE=44100/EF_ECHO_DIV, EF_ECHO_LEN=3000,
    EF_ECHO_BYTES=2*EF_ECHO_LEN, EF_ECHO_MIN_MS=60, EF_ECHO_MAX_MS=900,
    EF_ECHO_TAIL=16*EF_ECHO_RATE, EF_ECHO_FADE=EF_ECHO_RATE/5
};

typedef struct {
    uint8_t time, feedback;
    int8_t tone;
    uint8_t ping, sync, width, level;
} EchoSettings;

typedef struct {
    uint16_t head, valid, pending, quiet, bpm;
    uint8_t phase, time, sync;
    float input_l, input_r, time_goal, dly_time_smooth, dly_lp[2];
    float previous_l, previous_r, wet_l, wet_r;
#ifdef PLAT_HOST
    float peak_l, peak_r;
#endif
    float feedback, damping, width, level, cross;
} EchoFieldDelay;

/* ECHOFIELD's cubic soft clip inside the feedback loop. */
static inline float ef_echo_softclip(float x)
{
    x=fm_clampf(x,-1.5f,1.5f);
    return x-.148148148f*x*x*x;
}

/* ECHOFIELD's nearest note value, using the scene clock on Radio to Drone. */
static unsigned ef_echo_time_ms(unsigned knob,unsigned bpm,int sync)
{
    if(sync==EF_ECHO_COMB) return (knob+EF_ECHO_COMB_MIN_TENTHS+5u)/10u;
    unsigned ms=EF_ECHO_MIN_MS+knob*(EF_ECHO_MAX_MS-EF_ECHO_MIN_MS)/100u;
    if(!sync) return ms;
    static const float beats[]={.25f,1.f/3,.5f,2.f/3,.75f,1.f,1.5f,2.f};
    float beat=60000.f/(float)bpm, best=(float)ms, error=1e9f;
    for(unsigned i=0;i<sizeof beats/sizeof *beats;i++) {
        float t=beat*beats[i];
        if(t<EF_ECHO_MIN_MS || t>EF_ECHO_MAX_MS) continue;
        float e=t>ms?t/ms:ms/t;
        if(e<error) {error=e;best=t;}
    }
    return (unsigned)(best+.5f);
}

static inline float ef_echo_read(const int8_t *line,unsigned head,unsigned available,unsigned lag)
{
    if(lag>available) return 0;
    unsigned i=head+EF_ECHO_LEN-lag;
    if(i>=EF_ECHO_LEN) i-=EF_ECHO_LEN;
    return plate_decode(line[i]);
}

static void ef_echo_step(EchoFieldDelay *fx,int8_t *pcm,const EchoSettings *settings)
{
    static const float damping[]={.16f,.29f,.45f,.76f,.83f,.90f,.96f};
    /* Keep ECHOFIELD's time glide and feedback loop, scaled to 3.15 kHz.
     * Two companded lines share the project's existing 6,000 byte reserve. */
    fx->dly_time_smooth+=(fx->time_goal-fx->dly_time_smooth)*.0056f;
    float dsamp=fm_clampf(fx->dly_time_smooth,1.f,EF_ECHO_LEN-4.f);
    unsigned lag=(unsigned)dsamp;
    float frac=dsamp-(float)lag;
    float el=ef_echo_read(pcm,fx->head,fx->valid,lag);
    float er=ef_echo_read(pcm+EF_ECHO_LEN,fx->head,fx->valid,lag);
    el+=(ef_echo_read(pcm,fx->head,fx->valid,lag+1u)-el)*frac;
    er+=(ef_echo_read(pcm+EF_ECHO_LEN,fx->head,fx->valid,lag+1u)-er)*frac;

    fx->feedback+=((float)settings->feedback*.0098f-fx->feedback)*.016f;
    fx->damping+=(damping[settings->tone+3]-fx->damping)*.016f;
    fx->cross+=((float)settings->ping-fx->cross)*.016f;
    fx->dly_lp[0]+=fx->damping*(el-fx->dly_lp[0]);
    fx->dly_lp[1]+=fx->damping*(er-fx->dly_lp[1]);
    float fbl=ef_echo_softclip(fx->dly_lp[0]*fx->feedback);
    float fbr=ef_echo_softclip(fx->dly_lp[1]*fx->feedback);
    float wl0=fx->input_l+fbl, wr0=fx->input_r+fbr;
    /* At full cross this is ECHOFIELD's ping-pong: mono input on L,
     * with each filtered feedback path returning to the other channel. */
    float ping_l=(fx->input_l+fx->input_r)*.5f+fbr, ping_r=fbl;
    int8_t wl=plate_encode(wl0+(ping_l-wl0)*fx->cross);
    int8_t wr=plate_encode(wr0+(ping_r-wr0)*fx->cross);
    pcm[fx->head]=wl;
    pcm[EF_ECHO_LEN+fx->head]=wr;
    if(++fx->head==EF_ECHO_LEN) fx->head=0;
    if(fx->valid<EF_ECHO_LEN) fx->valid++;
    if(wl || wr) fx->pending=EF_ECHO_LEN+1u;

    fx->width+=((float)settings->width*.01f-fx->width)*.016f;
    fx->level+=((float)settings->level*.01f-fx->level)*.016f;
    float mid=(el+er)*.5f, side=(el-er)*.5f*fx->width;
    fx->previous_l=fx->wet_l;
    fx->previous_r=fx->wet_r;
    fx->wet_l=(mid+side)*fx->level;
    fx->wet_r=(mid-side)*fx->level;
#ifdef PLAT_HOST
    fx->peak_l=fm_maxf(fm_fabsf(fx->wet_l),fx->peak_l*.998f);

    fx->peak_r=fm_maxf(fm_fabsf(fx->wet_r),fx->peak_r*.998f);
#endif
    fx->pending--;
}

static void ef_echo_configure(EchoFieldDelay *fx,const EchoSettings *settings,unsigned bpm)
{
    if(fx->time==settings->time && fx->sync==settings->sync && fx->bpm==bpm) return;
    fx->time=settings->time;
    fx->sync=settings->sync;
    fx->bpm=(uint16_t)bpm;
    /* Keep fractional taps for short resonances on the same stereo lines. */
    fx->time_goal=fx->sync==EF_ECHO_COMB?
        (fx->time+EF_ECHO_COMB_MIN_TENTHS)*(EF_ECHO_RATE*.0001f):
        ef_echo_time_ms(fx->time,bpm,fx->sync)*(EF_ECHO_RATE*.001f);
}

static float ef_echo_mix(EchoFieldDelay *fx,int8_t *pcm,const EchoSettings *settings,
                        float in_l,float in_r,float *left,float *right,unsigned plate_send)
{
    if(!pcm || (!fx->pending && in_l==0 && in_r==0)) return 0;
    if(!fx->pending) {
        fx->head=fx->valid=fx->quiet=0;
        fx->dly_lp[0]=fx->dly_lp[1]=0;
        fx->previous_l=fx->previous_r=fx->wet_l=fx->wet_r=0;
#ifdef PLAT_HOST
        fx->peak_l=fx->peak_r=0;
#endif
        fx->cross=settings->ping;
        fx->feedback=(float)settings->feedback*.0098f;
        fx->damping=.76f;
        fx->width=(float)settings->width*.01f;
        fx->level=(float)settings->level*.01f;
        fx->dly_time_smooth=fx->time_goal;
        fx->pending=EF_ECHO_LEN+1u;
    }
    if(in_l!=0 || in_r!=0) fx->quiet=0;
    fx->input_l+=in_l*(1.f/EF_ECHO_DIV);
    fx->input_r+=in_r*(1.f/EF_ECHO_DIV);
    float frac=fx->phase*(1.f/EF_ECHO_DIV), gain=1;
    if(fx->quiet>=EF_ECHO_TAIL-EF_ECHO_FADE)
        gain=(EF_ECHO_TAIL-fx->quiet-frac)*(1.f/EF_ECHO_FADE);
    float wet_l=(fx->previous_l+(fx->wet_l-fx->previous_l)*frac)*gain;
    float wet_r=(fx->previous_r+(fx->wet_r-fx->previous_r)*frac)*gain;
    *left+=wet_l;
    *right+=wet_r;
    if(++fx->phase==EF_ECHO_DIV) {
        ef_echo_step(fx,pcm,settings);
        fx->phase=0;
        fx->input_l=fx->input_r=0;
        if(++fx->quiet==EF_ECHO_TAIL || !fx->pending) {
            fx->pending=0;
#ifdef PLAT_HOST
            fx->peak_l=fx->peak_r=0;
#endif
        }
    }
    /* Take the routed signal from the audible delay return, before dry summing. */
    return plate_send?(wet_l+wet_r)*(plate_send*.005f):0.0f;
}
