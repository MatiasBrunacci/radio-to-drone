/* SPDX-License-Identifier: MPL-2.0
 * Dattorro tank adapted from AMB-1 app/dsp/amb.c at
 * 9157f7687812ac7128564d96264036e701131587.
 * Copyright (C) 2026 Charles Vestal
 *
 * Radio to Drone runs the tank at 7.35 kHz with companded delay lines.
 * The layout, cross-feedback, stereo taps and modulation are from AMB-1.
 * Freeze adapts its input fade and near-unity feedback to the compact tank.
 */
enum { PLATE_DIV=6, PLATE_PRE=221, PLATE_RATE=44100/PLATE_DIV };
#define PLATE_TAP(n) (((n)*PLATE_RATE+14880)/29761)
enum { PLATE_EXCURSION=PLATE_TAP(16), PLATE_LONGEST=PLATE_TAP(4453) };
enum { PLATE_TAIL=8*PLATE_RATE, PLATE_FADE=PLATE_RATE/5 };
enum { PLATE_DECAY=0, PLATE_DAMP=5, PLATE_PRE_MS=10, PLATE_SETTING_MAX=30, PLATE_SETTING_MASK=31 };
enum { PLATE_CONFIGURED=1u<<15, PLATE_DEFAULT_DECAY=24, PLATE_DEFAULT_DAMP=15, PLATE_DEFAULT_PRE=30,
       PLATE_DEFAULT_CONFIG=PLATE_CONFIGURED|(PLATE_DEFAULT_PRE<<PLATE_PRE_MS)|
                            (PLATE_DEFAULT_DAMP<<PLATE_DAMP)|PLATE_DEFAULT_DECAY,
       PLATE_PRE_FADE=PLATE_RATE/50 };

static inline unsigned plate_setting(uint16_t config,unsigned shift)
{
    /* Scenes before PLATE controls left these bytes zero. */
    return ((config?config:PLATE_DEFAULT_CONFIG)>>shift)&PLATE_SETTING_MASK;
}

static int plate_config_valid(uint16_t config)
{
    return !config || ((config&PLATE_CONFIGURED) &&
        plate_setting(config,PLATE_DECAY)<=PLATE_SETTING_MAX &&
        plate_setting(config,PLATE_DAMP)<=PLATE_SETTING_MAX &&
        plate_setting(config,PLATE_PRE_MS)<=PLATE_SETTING_MAX);
}

enum {
    PLATE_PREDELAY, PLATE_DIFFUSER_1, PLATE_DIFFUSER_2, PLATE_DIFFUSER_3, PLATE_DIFFUSER_4,
    PLATE_MOD_L, PLATE_DELAY_L, PLATE_ALLPASS_L, PLATE_FEEDBACK_L,
    PLATE_MOD_R, PLATE_DELAY_R, PLATE_ALLPASS_R, PLATE_FEEDBACK_R, PLATE_LINES
};
enum {
    PLATE_AT_PREDELAY=0,
    PLATE_AT_DIFFUSER_1=PLATE_AT_PREDELAY+PLATE_PRE,
    PLATE_AT_DIFFUSER_2=PLATE_AT_DIFFUSER_1+PLATE_TAP(142),
    PLATE_AT_DIFFUSER_3=PLATE_AT_DIFFUSER_2+PLATE_TAP(107),
    PLATE_AT_DIFFUSER_4=PLATE_AT_DIFFUSER_3+PLATE_TAP(379),
    PLATE_AT_MOD_L=PLATE_AT_DIFFUSER_4+PLATE_TAP(277),
    PLATE_AT_DELAY_L=PLATE_AT_MOD_L+PLATE_TAP(672)+PLATE_EXCURSION+2,
    PLATE_AT_ALLPASS_L=PLATE_AT_DELAY_L+PLATE_TAP(4453),
    PLATE_AT_FEEDBACK_L=PLATE_AT_ALLPASS_L+PLATE_TAP(1800),
    PLATE_AT_MOD_R=PLATE_AT_FEEDBACK_L+PLATE_TAP(3720),
    PLATE_AT_DELAY_R=PLATE_AT_MOD_R+PLATE_TAP(908)+PLATE_EXCURSION+2,
    PLATE_AT_ALLPASS_R=PLATE_AT_DELAY_R+PLATE_TAP(4217),
    PLATE_AT_FEEDBACK_R=PLATE_AT_ALLPASS_R+PLATE_TAP(2656),
    PLATE_BYTES=PLATE_AT_FEEDBACK_R+PLATE_TAP(3163)
};
static const uint16_t plate_offsets[PLATE_LINES+1]={
    PLATE_AT_PREDELAY,PLATE_AT_DIFFUSER_1,PLATE_AT_DIFFUSER_2,PLATE_AT_DIFFUSER_3,PLATE_AT_DIFFUSER_4,
    PLATE_AT_MOD_L,PLATE_AT_DELAY_L,PLATE_AT_ALLPASS_L,PLATE_AT_FEEDBACK_L,
    PLATE_AT_MOD_R,PLATE_AT_DELAY_R,PLATE_AT_ALLPASS_R,PLATE_AT_FEEDBACK_R,PLATE_BYTES
};

typedef struct {
    uint8_t level, tone, mod_depth, delay_send;
} PlateShift;
static const PlateShift plate_shift_defaults={100,100,100,0};

static int plate_shift_valid(const PlateShift *s)
{
    return s->level<=100 && s->tone<=100 && s->mod_depth<=100 && s->delay_send<=100;
}

enum { PLATE_TAP_LOOKUP=1u, PLATE_CACHE_RETURN=2u };
static uint8_t plate_optimization=PLATE_TAP_LOOKUP|PLATE_CACHE_RETURN, plate_profile_enabled;
static uint32_t plate_tank_ticks, plate_return_ticks, plate_profile_samples;

typedef struct {
    uint16_t head[PLATE_LINES], pending, valid, quiet, config;
    uint8_t phase, pre_delay, pre_next, pre_goal, pre_fade;
    float sum, bandwidth, damp_l, damp_r, lfo_s, lfo_c;
    float from_l, from_r, to_l, to_r, peak_l, peak_r;
    float delta_l, delta_r, mix_gain;
    float decay, damp, decay_goal, damp_goal, input_gain;
    float return_gain, input_tone, mod_depth;
    float return_goal, tone_goal, mod_goal;
} MosaicPlate;

static void plate_reset(MosaicPlate *plate)
{
    memset(plate,0,sizeof *plate);
    plate->lfo_c=1;
}

/* Signed logarithmic PCM. The first 16 levels are linear, with a
 * small dead band at zero. Round the larger steps to avoid shortening the tail. */
static inline int8_t plate_encode(float sample)
{
    unsigned linear=(unsigned)(fm_minf(fm_fabsf(sample),.9375f)*262144.0f);
    unsigned value=linear, shift=0;
    if(value>=4096u) {value>>=8;shift+=8;}
    if(value>=256u) {value>>=4;shift+=4;}
    if(value>=64u) {value>>=2;shift+=2;}
    if(value>=32u) {value>>=1;shift++;}
    if(value>=16u) {value>>=1;shift++;}
    if(shift) {
        value=(linear+(1u<<(shift-1u)))>>shift;
        if(value==16u) {value=8u;shift++;}
        value+=shift*8u;
    }
    return (int8_t)(sample<0?-(int)value:(int)value);
}

/* Every logarithmic code maps to an exact binary fraction. The read-only
 * table leaves the compressed delay lines and their quantization intact. */
#define PLATE_MAG(n) ((n)<16u?(n):(8u+((n)&7u))<<((((n)>>3)-1u)&31u))
#define PLATE_PCM(n) ((float)((n)<128u?(int)PLATE_MAG(n):-(int)PLATE_MAG(256u-(n)))*(1.0f/262144.0f))
#define PLATE_PCM_ROW(n) PLATE_PCM(n), PLATE_PCM((n)+1u), PLATE_PCM((n)+2u), PLATE_PCM((n)+3u), \
                         PLATE_PCM((n)+4u), PLATE_PCM((n)+5u), PLATE_PCM((n)+6u), PLATE_PCM((n)+7u)
static const float plate_decoded_pcm[256]={
    PLATE_PCM_ROW(0u), PLATE_PCM_ROW(8u), PLATE_PCM_ROW(16u), PLATE_PCM_ROW(24u),
    PLATE_PCM_ROW(32u), PLATE_PCM_ROW(40u), PLATE_PCM_ROW(48u), PLATE_PCM_ROW(56u),
    PLATE_PCM_ROW(64u), PLATE_PCM_ROW(72u), PLATE_PCM_ROW(80u), PLATE_PCM_ROW(88u),
    PLATE_PCM_ROW(96u), PLATE_PCM_ROW(104u), PLATE_PCM_ROW(112u), PLATE_PCM_ROW(120u),
    PLATE_PCM_ROW(128u), PLATE_PCM_ROW(136u), PLATE_PCM_ROW(144u), PLATE_PCM_ROW(152u),
    PLATE_PCM_ROW(160u), PLATE_PCM_ROW(168u), PLATE_PCM_ROW(176u), PLATE_PCM_ROW(184u),
    PLATE_PCM_ROW(192u), PLATE_PCM_ROW(200u), PLATE_PCM_ROW(208u), PLATE_PCM_ROW(216u),
    PLATE_PCM_ROW(224u), PLATE_PCM_ROW(232u), PLATE_PCM_ROW(240u), PLATE_PCM_ROW(248u)
};
#undef PLATE_PCM_ROW
#undef PLATE_PCM
#undef PLATE_MAG

static inline float plate_decode(int8_t sample)
{
    unsigned code=(unsigned)(sample<0?-(int)sample:sample);
    unsigned magnitude=code<16u?code:(8u+(code&7u))<<((code>>3)-1u);
    return (float)magnitude*(sample<0?(-1.0f/262144.0f):(1.0f/262144.0f));
}

static inline unsigned plate_length(unsigned line)
{
    return plate_offsets[line+1]-plate_offsets[line];
}

static inline float plate_tap(const MosaicPlate *plate,const int8_t *pcm,unsigned line,int lag,int fast)
{
    /* All lines advance once per tick. Ignore old memory after a reset
     * until this tail has written enough samples to cover the tap. */
    if(lag>plate->valid) return 0;
    int index=(int)plate->head[line]-lag;
    if(index<0) index+=plate_length(line);
    int8_t sample=pcm[plate_offsets[line]+(unsigned)index];
    return fast?plate_decoded_pcm[(uint8_t)sample]:plate_decode(sample);
}

static inline void plate_push(MosaicPlate *plate,int8_t *pcm,unsigned line,float value)
{
    int8_t sample=plate_encode(value);
    pcm[plate_offsets[line]+plate->head[line]]=sample;
    if(++plate->head[line]==plate_length(line)) plate->head[line]=0;
    if(sample) plate->pending=PLATE_LONGEST+1u;
}

static inline float plate_allpass(MosaicPlate *plate,int8_t *pcm,unsigned line,int lag,float x,float gain,int fast)
{
    float tap=plate_tap(plate,pcm,line,lag,fast), value=x-gain*tap;
    plate_push(plate,pcm,line,value);
    return tap+gain*value;
}

static inline float plate_mod_allpass(MosaicPlate *plate,int8_t *pcm,unsigned line,float delay,float x,int fast)
{
    int lag=(int)delay;
    float tap=0,next=0;
    if(fast) {
        if(lag<=plate->valid) {
            int index=(int)plate->head[line]-lag;
            unsigned length=plate_length(line), offset=plate_offsets[line];
            if(index<0) index+=(int)length;
            tap=plate_decoded_pcm[(uint8_t)pcm[offset+(unsigned)index]];
            if(lag<plate->valid)
                next=plate_decoded_pcm[(uint8_t)pcm[offset+(index?(unsigned)index-1u:length-1u)]];
        }
    } else {
        tap=plate_tap(plate,pcm,line,lag,0);
        next=plate_tap(plate,pcm,line,lag+1,0);
    }
    tap+=(next-tap)*(delay-(float)lag);
    float value=x+.7f*tap;
    plate_push(plate,pcm,line,value);
    return tap-.7f*value;
}

static void plate_configure(MosaicPlate *plate,uint16_t config)
{
    int decay=(int)plate_setting(config,PLATE_DECAY);
    int damp=(int)plate_setting(config,PLATE_DAMP);
    plate->config=config;
    plate->decay_goal=.90f+(decay-PLATE_DEFAULT_DECAY)*.01f;
    plate->damp_goal=.45f-(damp-PLATE_DEFAULT_DAMP)*.025f;
    plate->pre_goal=(uint8_t)(plate_setting(config,PLATE_PRE_MS)*PLATE_RATE/1000u);
}

static void plate_configure_shift(MosaicPlate *plate,const PlateShift *shift)
{
    plate->return_goal=shift->level*(1.0f/100.0f);
    plate->tone_goal=.6f-(100-shift->tone)*.0055f;
    plate->mod_goal=PLATE_EXCURSION*(shift->mod_depth*(1.0f/100.0f));
}

static float plate_pre_delay(MosaicPlate *plate,const int8_t *pcm,float input,int fast)
{
    if(plate->pre_next==plate->pre_delay) plate->pre_next=plate->pre_goal;
    float x=plate->pre_delay?plate_tap(plate,pcm,PLATE_PREDELAY,plate->pre_delay,fast):input;
    if(plate->pre_next!=plate->pre_delay) {
        float next=plate->pre_next?plate_tap(plate,pcm,PLATE_PREDELAY,plate->pre_next,fast):input;
        x+=(next-x)*(plate->pre_fade*(1.0f/PLATE_PRE_FADE));
        if(++plate->pre_fade==PLATE_PRE_FADE) {
            plate->pre_delay=plate->pre_next;
            plate->pre_fade=0;
        }
    }
    return x;
}

static void plate_step(MosaicPlate *plate,int8_t *pcm,float input,uint16_t config,int freeze,int fast)
{
    if(config!=plate->config) plate_configure(plate,config);
    plate->decay+=((freeze?.9995f:plate->decay_goal)-plate->decay)*.008f;
    plate->damp+=((freeze?1.0f:plate->damp_goal)-plate->damp)*.008f;
    plate->input_gain+=((freeze?0.0f:1.0f)-plate->input_gain)*.008f;
    if(plate->input_gain<.001f) plate->input_gain=0;
    input*=plate->input_gain;
    plate->return_gain+=(plate->return_goal-plate->return_gain)*.008f;
    plate->input_tone+=(plate->tone_goal-plate->input_tone)*.008f;
    plate->mod_depth+=(plate->mod_goal-plate->mod_depth)*.008f;
    float decay=plate->decay;
    float fb_l=plate_tap(plate,pcm,PLATE_FEEDBACK_R,PLATE_TAP(3163),fast);
    float fb_r=plate_tap(plate,pcm,PLATE_FEEDBACK_L,PLATE_TAP(3720),fast);
    float x=plate_pre_delay(plate,pcm,input,fast);
    plate_push(plate,pcm,PLATE_PREDELAY,input);
    plate->bandwidth+=plate->input_tone*(x-plate->bandwidth);
    x=plate_allpass(plate,pcm,PLATE_DIFFUSER_1,PLATE_TAP(142),plate->bandwidth,.75f,fast);
    x=plate_allpass(plate,pcm,PLATE_DIFFUSER_2,PLATE_TAP(107),x,.75f,fast);
    x=plate_allpass(plate,pcm,PLATE_DIFFUSER_3,PLATE_TAP(379),x,.625f,fast);
    x=plate_allpass(plate,pcm,PLATE_DIFFUSER_4,PLATE_TAP(277),x,.625f,fast);

    plate->lfo_s+=.0006f*plate->lfo_c;
    plate->lfo_c-=.0006f*plate->lfo_s;
    float a=plate_mod_allpass(plate,pcm,PLATE_MOD_L,PLATE_TAP(672)+plate->mod_depth*plate->lfo_s,x+decay*fb_l,fast);
    float b=plate_tap(plate,pcm,PLATE_DELAY_L,PLATE_TAP(4453)-1,fast);
    plate_push(plate,pcm,PLATE_DELAY_L,a);
    plate->damp_l+=plate->damp*(b-plate->damp_l);
    b=plate_allpass(plate,pcm,PLATE_ALLPASS_L,PLATE_TAP(1800),plate->damp_l*decay,.5f,fast);
    plate_push(plate,pcm,PLATE_FEEDBACK_L,b);

    a=plate_mod_allpass(plate,pcm,PLATE_MOD_R,PLATE_TAP(908)+plate->mod_depth*plate->lfo_c,x+decay*fb_r,fast);
    b=plate_tap(plate,pcm,PLATE_DELAY_R,PLATE_TAP(4217)-1,fast);
    plate_push(plate,pcm,PLATE_DELAY_R,a);
    plate->damp_r+=plate->damp*(b-plate->damp_r);
    b=plate_allpass(plate,pcm,PLATE_ALLPASS_R,PLATE_TAP(2656),plate->damp_r*decay,.5f,fast);
    plate_push(plate,pcm,PLATE_FEEDBACK_R,b);

    if(plate->valid<PLATE_LONGEST) plate->valid++;
    plate->from_l=plate->to_l;
    plate->from_r=plate->to_r;
    plate->to_l=.6f*(plate_tap(plate,pcm,PLATE_DELAY_R,PLATE_TAP(266),fast)
        +plate_tap(plate,pcm,PLATE_DELAY_R,PLATE_TAP(2974),fast)
        -plate_tap(plate,pcm,PLATE_ALLPASS_R,PLATE_TAP(1913),fast)
        +plate_tap(plate,pcm,PLATE_FEEDBACK_R,PLATE_TAP(1996),fast)
        -plate_tap(plate,pcm,PLATE_DELAY_L,PLATE_TAP(1990),fast)
        -plate_tap(plate,pcm,PLATE_ALLPASS_L,PLATE_TAP(187),fast)
        -plate_tap(plate,pcm,PLATE_FEEDBACK_L,PLATE_TAP(1066),fast));
    plate->to_r=.6f*(plate_tap(plate,pcm,PLATE_DELAY_L,PLATE_TAP(353),fast)
        +plate_tap(plate,pcm,PLATE_DELAY_L,PLATE_TAP(3627),fast)
        -plate_tap(plate,pcm,PLATE_ALLPASS_L,PLATE_TAP(1228),fast)
        +plate_tap(plate,pcm,PLATE_FEEDBACK_L,PLATE_TAP(2673),fast)
        -plate_tap(plate,pcm,PLATE_DELAY_R,PLATE_TAP(2111),fast)
        -plate_tap(plate,pcm,PLATE_ALLPASS_R,PLATE_TAP(335),fast)
        -plate_tap(plate,pcm,PLATE_FEEDBACK_R,PLATE_TAP(121),fast));
    plate->delta_l=plate->to_l-plate->from_l;
    plate->delta_r=plate->to_r-plate->from_r;
    plate->mix_gain=.25f*plate->return_gain;
    plate->peak_l=fm_maxf(fm_fabsf(plate->to_l)*plate->return_gain,plate->peak_l*.999f);
#ifdef PLAT_HOST
    plate->peak_r=fm_maxf(fm_fabsf(plate->to_r)*plate->return_gain,plate->peak_r*.999f);
#endif
    plate->pending--;
}

static void plate_mix(MosaicPlate *plate,int8_t *pcm,float input,uint16_t config,
                      const PlateShift *shift,int freeze,float *l,float *r)
{
    if(!pcm || (!plate->pending && (input==0 || freeze))) return;
    if(!plate->pending) {
        plate_configure(plate,config);
        plate_configure_shift(plate,shift);
        plate->input_gain=1;
        plate->return_gain=plate->return_goal;
        plate->mix_gain=.25f*plate->return_gain;
        plate->input_tone=plate->tone_goal;
        plate->mod_depth=plate->mod_goal;
        plate->decay=plate->decay_goal;
        plate->damp=plate->damp_goal;
        plate->pre_delay=plate->pre_next=plate->pre_goal;
        plate->pending=PLATE_LONGEST+1u;
    }
    if(input!=0 || freeze) plate->quiet=0;
    /* Average six input frames, with extra internal gain for quiet takes. */
    plate->sum+=input*(4.0f/PLATE_DIV);
    unsigned mode=plate_optimization;
    int cache=mode&PLATE_CACHE_RETURN;
    int sample=plate_profile_enabled && plate->phase==PLATE_DIV-1u && !(plate->head[PLATE_DELAY_L]&15u);
    uint32_t started=sample?plat_ticks24():0;
    float fraction=(float)plate->phase*(1.0f/PLATE_DIV);
    float gain=cache?plate->mix_gain:.25f*plate->return_gain;
    if(plate->quiet>=PLATE_TAIL-PLATE_FADE) {
        /* Fade and retire quantized feedback after the source goes silent. */
        gain*=((float)(PLATE_TAIL-plate->quiet)-fraction)*(1.0f/PLATE_FADE);
    }
    float dl=cache?plate->delta_l:plate->to_l-plate->from_l;
    float dr=cache?plate->delta_r:plate->to_r-plate->from_r;
    *l+=(plate->from_l+dl*fraction)*gain;
    *r+=(plate->from_r+dr*fraction)*gain;
    if(++plate->phase==PLATE_DIV) {
        uint32_t tank_start=sample?plat_ticks24():0;
        plate_step(plate,pcm,plate->sum,config,freeze,mode&PLATE_TAP_LOOKUP);
        if(sample) {
            plate_tank_ticks+=plat_ticks24()-tank_start;
            plate_return_ticks+=tank_start-started;
            plate_profile_samples++;
        }
        plate->phase=0;
        plate->sum=0;
        if(++plate->quiet==PLATE_TAIL || !plate->pending) plate_reset(plate);
    }
}
#undef PLATE_TAP
