/* DIAL: the radio as an instrument. The needle moves off the station: it narrows, sinks into
 * static and a whistle climbs, five octaves from the station to the edge of the dial. With no
 * signal (tuning, buffering) the dial is all static, and the next station swoops in. */
enum { DIAL_STEP=4, DIAL_KEY_BASE=8, DIAL_WHISTLE=60, DIAL_RATES=5 };
static const uint8_t dial_seconds[DIAL_RATES]={0,60,30,15,8};
typedef struct {
    float detune, target, arrive, signal;            /* needle, -1..1; 1 = no station yet; station gain */
    float mix, wander, wander_to, drawn;             /* drawn: the needle, one per frame */
    float last_l, last_r, low, hiss_low, hiss_dc, crackle, phase, step;
    uint32_t rng, wander_at, tuned_at, jumped_at;
    int8_t tune;
    uint8_t hiss, drift, rate, on, power, lock, key, tick;   /* key: 1 + the key held */
} RadioDial;

static void mosaic_dial_defaults(RadioDial *d)
{
    d->tune=0;d->hiss=50;d->drift=20;d->rate=d->lock=0;
}
static uint32_t mosaic_dial_rand(RadioDial *d)
{
    uint32_t x=d->rng?d->rng:0x5D1A1u;
    x^=x<<13;x^=x>>17;x^=x<<5;
    return d->rng=x;
}
/* Once a render: where the needle heads. */
static void mosaic_dial_block(RadioDial *d)
{
    if(!d->on && !d->mix) return;
    if(!d->wander_at--) {
        uint32_t r=mosaic_dial_rand(d);
        d->wander_at=70u+(r&255u);                   /* 0.4 to 1.9 s */
        d->wander_to=(float)((int)(r>>16&255u)-128)*(1.0f/128.0f);
    }
    d->wander+=(d->wander_to-d->wander)*.02f;
    float to=d->lock?0:(float)d->tune*.01f+d->wander*(float)d->drift*.005f;
    if(d->key) to=(float)(DIAL_KEY_BASE+d->key-1)*(1.0f/DIAL_WHISTLE);
    d->target=fm_clampf(to,-1,1);
}
/* One sample, before the capture tap. Returns 0 when the dial is out of the way. */
static inline int mosaic_dial(RadioDial *d,float *left,float *right,int *fresh)
{
    float open=d->on && d->power?1.0f:0.0f;
    if(d->mix!=open) d->mix=d->mix<open?fm_minf(1,d->mix+.001f):fm_maxf(0,d->mix-.001f);
    if(!d->mix) {d->arrive=*fresh?0:1;return 0;}
    float l=*left,r=*right;
    if(*fresh) {
        d->last_l=l;d->last_r=r;
        d->arrive-=d->arrive*.00003f;
        if(d->arrive<.002f) d->arrive=0;
    } else {
        l=d->last_l*=.998f;r=d->last_r*=.998f;
        d->arrive+=(1-d->arrive)*.0008f;
    }
    d->detune+=(d->target-d->detune)*.0015f;
    float away=fm_minf(1,fm_fabsf(d->detune)+d->arrive);
    if(!(d->tick++&15u)) {
        float q=away*3;q*=q;
        d->signal=(1-d->arrive)/(1+q*q);
        d->step=fm_exp2f(away*5)*(110.0f/44100.0f);
    }
    float narrow=fm_minf(1,away*4);
    d->low+=((l+r)*.5f-d->low)*(.6f-.5f*fm_minf(1,away*2));
    l+=(d->low*1.4f-l)*narrow;r+=(d->low*1.4f-r)*narrow;

    uint32_t rng=mosaic_dial_rand(d);
    float white=(float)(int32_t)rng*(1.0f/2147483648.0f);
    d->hiss_low+=(white-d->hiss_low)*.35f;
    d->hiss_dc+=(d->hiss_low-d->hiss_dc)*.02f;
    if((rng&0xFFFFu)<4u) d->crackle=white;
    d->crackle*=.97f;
    float hiss=(float)d->hiss*.01f,lost=1-d->signal;
    float noise=(d->hiss_low-d->hiss_dc)*(.08f+.92f*lost)*(.8f+.2f*d->wander)*.5f+d->crackle*(.1f+.4f*lost);
    d->phase+=d->step;
    if(d->phase>=1) d->phase-=1;
    float wave=d->phase*2-1;
    noise+=wave*(1-fm_fabsf(wave))*away*(1-away)*1.3f;
    noise*=hiss;
    *left+=(l*d->signal+noise-*left)*d->mix;
    *right+=(r*d->signal+noise-*right)*d->mix;
    *fresh=1;
    return 1;
}
