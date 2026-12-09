/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

/* Transport and reserve counters always count 8 kHz intervals. At 16 kHz
 * each interval occupies two PCM words; at 4/8 kHz it occupies one. */
enum { ST_N=2048, ST_HOP=ST_N/2, ST_FFT=ST_N/2, ST_FIFO=3072, ST_RATE=8000, ST_PHASE_TURN=4096 };
enum { ST_LOAD, ST_FORWARD, ST_PHASE, ST_REORDER, ST_INVERSE, ST_OUTPUT, ST_DONE };
enum { ST_AUTO, ST_8K_RAM, ST_8K_XIP, ST_16K_PAIR, ST_16K_ALL, ST_16K_ECO };
enum { ST_RATE_4, ST_RATE_8, ST_RATE_16 };
enum { ST_LOOKAHEAD=ST_RATE*48u/1000u };
enum { ST_HIGH_HOP=ST_HOP/2u, ST_PAIR_HOP=3u*ST_HOP/4u, ST_ECO_HOP=7u*ST_HOP/8u };
enum { ST_FIFO_TAIL=640u, ST_FIFO_WORDS=ST_FIFO+ST_FIFO_TAIL };
static const uint16_t stretch_hops[]={ST_HOP,ST_HOP,1792,1920};
static const uint8_t stretch_analysis_intervals[]={1,2,2,3};
typedef struct { int16_t re, im; } StretchBin;
enum { ST_PITCH_UNITY=65536, ST_NOTE_LIMIT=24, ST_CENT_LIMIT=600 };
typedef struct {
    uint16_t magnitude[ST_HOP];
    int16_t overlap[ST_HOP], fifo[ST_FIFO];
    volatile uint32_t produced, consumed;
    uint32_t total, source_frames, rng, fraction;
    int32_t origin;
    uint32_t pitch_inverse;
    int16_t pitch_cents;
    uint8_t pitch_analysis;
    unsigned period, fade;
    volatile int32_t play_phase;
    unsigned play_first, play_frames, play_period, play_fade;
    uint32_t trim_at;
    int32_t trim_phase;
    unsigned pos, out_pos, cursor, span, reverse;
    unsigned hop, overlap_frames;
    uint16_t output_published;
    volatile unsigned playback_hop;
    volatile uint8_t playback_tracks, playback_shift, playback_high;
    uint8_t ratio, stage, ready, starved, loop, refresh, analysis_age, profile, fft_shift, quality, high;
    volatile uint8_t trim_pending;
    uint8_t trim_requested;
    volatile uint32_t underruns, underrun_frames;
} MosaicStretch;

/* Only one unread rate boundary is needed per lane. Old and new blocks share
 * the same ring without rewriting queued samples or resetting the transport. */
typedef struct {
    volatile uint32_t read_words;
    uint32_t write_words, boundary;
    int16_t *tail;
    volatile uint8_t read_rate, write_rate, pending;
} StretchFifo;

static unsigned stretch_fifo_advance(unsigned position,unsigned words)
{
    position+=words;
    return position>=ST_FIFO_WORDS?position-ST_FIFO_WORDS:position;
}

static int16_t *stretch_fifo_word(MosaicStretch *s,StretchFifo *queue,unsigned at)
{
    return at<ST_FIFO?&s->fifo[at]:&queue->tail[at-ST_FIFO];
}

static unsigned stretch_fifo_room(const StretchFifo *queue,unsigned rate)
{
    return (ST_FIFO_WORDS-(queue->write_words-queue->read_words))>>(rate==ST_RATE_16);
}

static unsigned stretch_rate_khz(unsigned rate)
{
    return 4u<<rate;
}

static const int16_t stretch_sine[257]={
    0,201,402,603,804,1005,1206,1407,1608,1809,2009,2210,
    2410,2611,2811,3012,3212,3412,3612,3811,4011,4210,4410,4609,
    4808,5007,5205,5404,5602,5800,5998,6195,6393,6590,6786,6983,
    7179,7375,7571,7767,7962,8157,8351,8545,8739,8933,9126,9319,
    9512,9704,9896,10087,10278,10469,10659,10849,11039,11228,11417,11605,
    11793,11980,12167,12353,12539,12725,12910,13094,13279,13462,13645,13828,
    14010,14191,14372,14553,14732,14912,15090,15269,15446,15623,15800,15976,
    16151,16325,16499,16673,16846,17018,17189,17360,17530,17700,17869,18037,
    18204,18371,18537,18703,18868,19032,19195,19357,19519,19680,19841,20000,
    20159,20317,20475,20631,20787,20942,21096,21250,21403,21554,21705,21856,
    22005,22154,22301,22448,22594,22739,22884,23027,23170,23311,23452,23592,
    23731,23870,24007,24143,24279,24413,24547,24680,24811,24942,25072,25201,
    25329,25456,25582,25708,25832,25955,26077,26198,26319,26438,26556,26674,
    26790,26905,27019,27133,27245,27356,27466,27575,27683,27790,27896,28001,
    28105,28208,28310,28411,28510,28609,28706,28803,28898,28992,29085,29177,
    29268,29358,29447,29534,29621,29706,29791,29874,29956,30037,30117,30195,
    30273,30349,30424,30498,30571,30643,30714,30783,30852,30919,30985,31050,
    31113,31176,31237,31297,31356,31414,31470,31526,31580,31633,31685,31736,
    31785,31833,31880,31926,31971,32014,32057,32098,32137,32176,32213,32250,
    32285,32318,32351,32382,32412,32441,32469,32495,32521,32545,32567,32589,
    32609,32628,32646,32663,32678,32692,32705,32717,32728,32737,32745,32752,
    32757,32761,32765,32766,32767,
};
static int16_t stretch_sine_ram[sizeof stretch_sine/sizeof *stretch_sine];

#ifdef PLAT_HOST
#define ST_INLINE static inline
#define ST_RAM
#else
#define ST_INLINE static inline __attribute__((always_inline))
#define ST_RAM __attribute__((section(".ram_text.stretch_fft"),noinline))
#endif

ST_INLINE int stretch_sin_table(const int16_t *table,unsigned phase)
{
    unsigned q=(phase>>10)&3u, i=phase&1023u;
    if(q&1u) i=1024u-i;
    int a=table[i>>2];
    if(i&3u) a+=((table[(i>>2)+1u]-a)*(int)(i&3u))>>2;
    return q&2u?-a:a;
}
static int stretch_sin(unsigned phase) {return stretch_sin_table(stretch_sine,phase);}

ST_INLINE int16_t stretch_saturate(int value)
{
    return (int16_t)(value>32767?32767:value< -32768?-32768:value);
}
static unsigned stretch_reversed_next(unsigned index,unsigned fft)
{
    unsigned bit=fft/2u;
    while(index&bit) {index^=bit;bit>>=1;}
    return index^bit;
}
static void stretch_window(MosaicStretch *s,unsigned frames,unsigned fade)
{
    s->source_frames=frames;
    s->fade=fade>(frames-1u)/2u?(frames-1u)/2u:fade;
    s->period=s->loop==3?2u*(frames-1u):frames-(s->loop?s->fade:0u);
}
static void stretch_play_window(MosaicStretch *s,unsigned first)
{
    s->play_first=first;s->play_frames=s->source_frames;
    s->play_fade=s->fade;s->play_period=s->period;
}
static void stretch_init(MosaicStretch *s,unsigned first,unsigned frames,unsigned ratio,unsigned loop,unsigned fade,uint32_t seed,unsigned quality)
{
    /* LOAD and the first inverse transform overwrite all bins before use. */
    memset(s->overlap,0,sizeof s->overlap);
    s->produced=s->consumed=s->origin=s->fraction=s->play_phase=0;
    s->pos=s->out_pos=s->cursor=s->span=s->reverse=s->output_published=0;
    s->hop=s->overlap_frames=ST_HOP;s->playback_hop=ST_HOP;
    s->playback_tracks=1;s->analysis_age=s->profile=s->fft_shift=s->playback_shift=0;
    s->high=s->playback_high=0;
    s->pitch_inverse=ST_PITCH_UNITY;s->pitch_cents=0;s->pitch_analysis=0;
    s->quality=(uint8_t)quality;
    s->stage=ST_LOAD;s->refresh=1;s->ready=s->starved=0;s->underruns=s->underrun_frames=0;
    s->total=frames*ratio;s->ratio=(uint8_t)ratio;s->rng=seed;
    s->loop=(uint8_t)loop;
    s->trim_pending=s->trim_requested=0;
    stretch_window(s,frames,fade);
    stretch_play_window(s,first);
}
static unsigned stretch_hop_size(unsigned profile,unsigned rate,unsigned quality)
{
    if(quality==ST_AUTO && rate==ST_RATE_4 && profile==2u) return stretch_hops[3];
    if(rate!=ST_RATE_16) return stretch_hops[profile];
    if(quality==ST_16K_ECO || (quality==ST_AUTO && profile>=2u)) return ST_ECO_HOP;
    return profile || quality==ST_16K_ALL?ST_PAIR_HOP:ST_HIGH_HOP;
}

static void stretch_begin_block(MosaicStretch *s,unsigned profile,unsigned quality,unsigned rate,int cents)
{
    unsigned shift=rate==ST_RATE_4, high=rate==ST_RATE_16;
    if(s->fft_shift!=shift || s->high!=high) {
        s->fft_shift=(uint8_t)shift;
        s->high=(uint8_t)high;
        s->stage=ST_LOAD;s->refresh=1;
    }
    if(s->pitch_cents!=cents) {
        s->pitch_cents=(int16_t)cents;
        s->pitch_inverse=(uint32_t)(ST_PITCH_UNITY*fm_exp2f(-(float)cents/1200.0f)+.5f);
    }
    s->pitch_analysis=s->pitch_inverse!=ST_PITCH_UNITY && s->refresh;
    s->profile=(uint8_t)profile;
    s->quality=(uint8_t)quality;
    s->hop=stretch_hop_size(profile,rate,quality);
}

ST_INLINE void stretch_butterflies(StretchBin *bins,const int16_t *sine,unsigned n,unsigned end,
                                   unsigned half,unsigned phase_step,int inverse)
{
    for(;n<end;n++) {
        unsigned j=n&(half-1u), a=2u*n-j, b=a+half;
        unsigned phase=j*phase_step;
        int wr=stretch_sin_table(sine,phase+1024u), wi=stretch_sin_table(sine,phase);
        int re=bins[b].re, im=bins[b].im;
        int tr=(wr*re+(inverse?-wi:wi)*im)>>15;
        int ti=(wr*im+(inverse?wi:-wi)*re)>>15;
        int ar=bins[a].re, ai=bins[a].im;
        if(inverse) {
            bins[a].re=stretch_saturate(ar+tr);bins[a].im=stretch_saturate(ai+ti);
            bins[b].re=stretch_saturate(ar-tr);bins[b].im=stretch_saturate(ai-ti);
        } else {
            bins[a].re=(int16_t)((ar+tr)>>1);bins[a].im=(int16_t)((ai+ti)>>1);
            bins[b].re=(int16_t)((ar-tr)>>1);bins[b].im=(int16_t)((ai-ti)>>1);
        }
    }
}

static ST_RAM void stretch_fft_ram(StretchBin *bins,const int16_t *sine,unsigned n,unsigned end,
                                  unsigned half,unsigned phase_step,int inverse)
{
    stretch_butterflies(bins,sine,n,end,half,phase_step,inverse);
}
#undef ST_INLINE
#undef ST_RAM

/* Keep an indirect call across the XIP and RAM address ranges. */
static void (*const volatile stretch_fft_in_ram)(StretchBin *,const int16_t *,unsigned,unsigned,
                                                unsigned,unsigned,int)=stretch_fft_ram;

static void stretch_fft_step(MosaicStretch *s,StretchBin *bins,unsigned fft)
{
    unsigned n=s->cursor, end=n+256u, limit=fft/2u;
    unsigned half=s->span/2u, phase_step=ST_PHASE_TURN/s->span;
    int inverse=s->stage==ST_INVERSE;
    if(end>limit) end=limit;
    if(s->quality==ST_8K_XIP)
        stretch_butterflies(bins,stretch_sine,n,end,half,phase_step,inverse);
    else
        stretch_fft_in_ram(bins,stretch_sine_ram,n,end,half,phase_step,inverse);
    s->cursor=end;
    if(end==limit) {
        s->cursor=0;s->span*=2u;
        if(s->span>fft) {s->stage++;s->reverse=0;}
    }
}
typedef int16_t (*StretchRead)(void *,unsigned,int,unsigned);

static unsigned stretch_window_index(unsigned phase,unsigned edge,unsigned fade,unsigned period,unsigned loop,unsigned high)
{
    if(loop==3) {
        unsigned index=phase>edge?period-phase:phase;
        unsigned distance=index<edge-index?index:edge-index;
        if(distance<fade) {
            unsigned t=(distance<<8)/fade;
            unsigned eased=(distance*t*(512u-t))>>16;
            index=index==distance?eased:edge-eased;
        }
        return index;
    }
    unsigned index=phase+(loop?fade:0u);
    return loop==2?edge+high-index:index;
}
static unsigned stretch_source_index_at(const MosaicStretch *s,unsigned phase,unsigned high)
{
    return stretch_window_index(phase,(s->source_frames-1u)<<high,s->fade<<high,s->period<<high,s->loop,high);
}
static unsigned stretch_intro_index(int phase,unsigned edge,unsigned fade,unsigned loop)
{
    unsigned offset=(unsigned)(phase+(int)fade);
    return loop==2?edge-offset:offset;
}

/* Find the transport phase that plays this source frame, including a handoff
 * inside the lead-in that subsequent loop passes overlap with the seam. */
static int stretch_phase_at(const MosaicStretch *s,unsigned index,int reverse)
{
    unsigned edge=s->source_frames-1u;
    if(index>edge) index=edge;
    if(s->loop==3) {
        unsigned lo=0,hi=edge;
        while(lo<hi) {
            unsigned mid=(lo+hi)/2u;
            if(stretch_source_index_at(s,mid,0)<index) lo=mid+1u;
            else hi=mid;
        }
        return (int)(reverse && lo?s->period-lo:lo);
    }
    unsigned travel=s->loop==2?edge-index:index;
    return (int)travel-(int)(s->loop?s->fade:0u);
}
static unsigned stretch_play_index(const MosaicStretch *s)
{
    int phase=s->play_phase;
    if(phase<0) phase-=s->ratio-1;
    phase/=s->ratio;
    if(phase<0) return stretch_intro_index(phase,s->play_frames-1u,s->play_fade,s->loop);
    if((unsigned)phase>=s->play_period) phase=(int)s->play_period-1;
    return stretch_window_index((unsigned)phase,s->play_frames-1u,s->play_fade,s->play_period,s->loop,0);
}

static int stretch_loop_sample(const MosaicStretch *s,StretchRead read,void *context,unsigned phase)
{
    unsigned high=s->high, fade=s->fade<<high, period=s->period<<high;
    unsigned index=stretch_source_index_at(s,phase,high);
    int sample=read(context,index,0,high);
    if(s->loop!=3 && phase>=period-fade) {
        unsigned seam=phase-(period-fade);
        unsigned partner=s->loop==2?(s->source_frames<<high)-1u-seam:seam;
        int mix=(int)((seam<<15)/fade);
        sample+=((read(context,partner,1,high)-sample)*mix)>>15;
    }
    return sample;
}

/* Convert between the even/odd packed transform and the positive bins of
 * the real transform. The forward butterflies divide by ST_FFT. */
static StretchBin stretch_real_bin(StretchBin a,StretchBin b,unsigned phase)
{
    int c=stretch_sin(phase+1024u), d=stretch_sin(phase);
    int or=(a.im+b.im)/2, oi=(b.re-a.re)/2;
    return (StretchBin){
        (int16_t)((((int)a.re+b.re)/2+((c*or+d*oi)>>15))/2),
        (int16_t)((((int)a.im-b.im)/2+((c*oi-d*or)>>15))/2)
    };
}

static unsigned stretch_magnitude(StretchBin a,StretchBin b,unsigned phase)
{
    StretchBin x=stretch_real_bin(a,b,phase);
    return (unsigned)fm_sqrtf((float)x.re*x.re+(float)x.im*x.im);
}

static inline StretchBin stretch_random_phase(MosaicStretch *s,int mag)
{
    unsigned phase=(s->rng=s->rng*1664525u+1013904223u)>>20;
    return (StretchBin){(int16_t)((mag*stretch_sin(phase+1024u))>>15),
                        (int16_t)((mag*stretch_sin(phase))>>15)};
}

static inline StretchBin stretch_random_bin(MosaicStretch *s,StretchBin a,StretchBin b,unsigned k,unsigned phase)
{
    if(s->refresh) s->magnitude[k]=(uint16_t)stretch_magnitude(a,b,phase);
    return stretch_random_phase(s,s->magnitude[k]);
}

static int stretch_pitched_magnitude(const MosaicStretch *s,unsigned k,unsigned fft)
{
    unsigned position=k*s->pitch_inverse;
    unsigned first=position>>16;
    if(first>=fft-1u) return first==fft-1u?s->magnitude[first]:0;
    int a=first?s->magnitude[first]:0, b=s->magnitude[first+1u];
    int value=a+(((b-a)*(int)(position&65535u))>>16);
    /* Preserve narrow peaks when several source bins fit in one output bin. */
    unsigned radius=s->pitch_inverse>>1;
    if(radius>ST_PITCH_UNITY) {
        unsigned lo=(position-radius+65535u)>>16, hi=(position+radius)>>16;
        for(unsigned j=lo;j<=hi && j<fft;j++)
            if(s->magnitude[j]>value) value=s->magnitude[j];
    }
    return value;
}

static StretchBin stretch_pack_bin(StretchBin a,StretchBin b,unsigned phase)
{
    int c=stretch_sin(phase+1024u), d=stretch_sin(phase);
    int dr=(a.re-b.re)/2, di=(a.im+b.im)/2;
    return (StretchBin){
        stretch_saturate((int)a.re+b.re-2*((c*di+d*dr)>>15)),
        stretch_saturate((int)a.im-b.im+2*((c*dr-d*di)>>15))
    };
}

static int stretch_read_next(const MosaicStretch *s,StretchRead read,void *context,int *position)
{
    int index=*position;
    *position=index+1;
    if(!s->loop) return (unsigned)index<(s->source_frames<<s->high)?read(context,(unsigned)index,0,s->high):0;
    if(index<0) {
        unsigned fade=s->fade<<s->high,edge=(s->source_frames<<s->high)-1u;
        if(index<-(int)fade) return 0;
        return read(context,stretch_intro_index(index,edge,fade,s->loop),0,s->high);
    }
    if((unsigned)*position==(s->period<<s->high)) *position=0;
    return stretch_loop_sample(s,read,context,(unsigned)index);
}

static int stretch_packed_sample(const StretchBin *bins,unsigned i)
{
    return i&1u?bins[i/2u].im:bins[i/2u].re;
}

static int stretch_pcm_at(const StretchBin *bins,unsigned i,unsigned shift)
{
    unsigned at=i>>shift;
    int value=stretch_packed_sample(bins,at);
    if(shift && (i&1u) && i<ST_N-1u)
        value=(value+stretch_packed_sample(bins,at+1u))/2;
    return value;
}

static unsigned stretch_block_frames(const MosaicStretch *s,unsigned hop)
{
    unsigned remaining=s->total-s->produced;
    return s->loop || remaining>=hop?hop:remaining;
}

static void stretch_publish_pcm(MosaicStretch *s,StretchFifo *queue,unsigned rate,unsigned frames)
{
    uint32_t key=plat_lock();
    if(rate!=queue->write_rate) {
        queue->boundary=s->produced;
        queue->write_rate=(uint8_t)rate;
        queue->pending=1;
    }
    queue->write_words+=frames*(1u+(rate==ST_RATE_16));
    RING_PUBLISH();
    s->produced+=frames;
    plat_unlock(key);
}

static void stretch_work(MosaicStretch *s,StretchBin *bins,StretchRead read,void *context,StretchFifo *queue,int publish_early)
{
    unsigned i=s->cursor, shift=s->fft_shift, fft=ST_FFT>>shift;
    switch(s->stage) {
    case ST_LOAD: {
        int position=s->origin*(1<<s->high)+(int)((2u*i)<<shift)-ST_HOP;
        unsigned period=s->period<<s->high;
        if(s->loop && ((position<0 && s->origin>=0) || position>=(int)period)) {
            position%=(int)period;
            if(position<0) position+=(int)period;
        }
        /* Return to the radio and input poll after at most 128 source samples. */
        for(unsigned n=0;n<(64u>>shift) && i<fft;n++,i++) {
            unsigned offset=(2u*i)<<shift;
            int even=stretch_read_next(s,read,context,&position);
            if(shift) even=(even+stretch_read_next(s,read,context,&position))/2;
            int odd=stretch_read_next(s,read,context,&position);
            if(shift) odd=(odd+stretch_read_next(s,read,context,&position))/2;
            bins[s->reverse]=(StretchBin){(int16_t)((even*stretch_sin_table(stretch_sine_ram,offset))>>15),
                                          (int16_t)((odd*stretch_sin_table(stretch_sine_ram,offset+(1u<<shift)))>>15)};
            s->reverse=stretch_reversed_next(s->reverse,fft);
        }
        if(i==fft) {s->stage=ST_FORWARD;s->span=2;i=0;}
        break;
    }
    case ST_FORWARD:
    case ST_INVERSE:
        stretch_fft_step(s,bins,fft);return;
    case ST_PHASE: {
        unsigned phase_stride=ST_PHASE_TURN/(2u*fft);
        if(s->pitch_analysis) {
            /* Separate the analysis pass from packing so any source bin is
             * available before a transposed output bin reads it. */
            if(!i) i=1;
            for(unsigned n=0;n<128u && i<fft;n++,i++)
                s->magnitude[i]=(uint16_t)stretch_magnitude(bins[i],bins[fft-i],i*phase_stride);
            if(i==fft) {s->pitch_analysis=0;i=0;}
            break;
        }
        if(!i) {bins[0]=(StretchBin){0,0};i=1;}
        for(unsigned n=0;n<128u && i<=fft/2u;n++,i++) {
            unsigned partner=fft-i;
            unsigned phase=i*phase_stride, partner_phase=partner*phase_stride;
            StretchBin x,y;
            if(s->pitch_inverse==ST_PITCH_UNITY) {
                StretchBin a={0,0}, b={0,0};
                if(s->refresh) {a=bins[i];b=bins[partner];}
                x=stretch_random_bin(s,a,b,i,phase);
                y=i==partner?x:stretch_random_bin(s,b,a,partner,partner_phase);
            } else {
                x=stretch_random_phase(s,stretch_pitched_magnitude(s,i,fft));
                y=i==partner?x:stretch_random_phase(s,stretch_pitched_magnitude(s,partner,fft));
            }
            bins[i]=stretch_pack_bin(x,y,phase);
            if(i!=partner) bins[partner]=stretch_pack_bin(y,x,partner_phase);
        }
        if(i>fft/2u) {s->stage=ST_REORDER;i=0;}
        break;
    }
    case ST_REORDER:
        for(unsigned n=0;n<256u && i<fft;n++,i++) {
            if(i<s->reverse) {
                StretchBin save=bins[i];bins[i]=bins[s->reverse];bins[s->reverse]=save;
            }
            s->reverse=stretch_reversed_next(s->reverse,fft);
        }
        if(i==fft) {s->stage=ST_INVERSE;s->span=2;i=0;}
        break;
    case ST_OUTPUT: {
        unsigned remaining_in_hop=s->total-(s->produced-s->output_published);
        unsigned frames=s->loop || remaining_in_hop>=s->hop?s->hop:remaining_in_hop;
        /* Free space counts committed words. Include the already-published
         * part of this hop when comparing it with the output cursor. */
        unsigned rate=s->high?ST_RATE_16:s->fft_shift?ST_RATE_4:ST_RATE_8;
        unsigned stride=1u+s->high;
        unsigned room=s->output_published+stretch_fifo_room(queue,rate);
        int16_t *odd_overlap=s->overlap+ST_HOP/2u;
        unsigned tail=(ST_N>>s->high)-s->hop;
        unsigned fade_step=ST_HOP/s->overlap_frames;
        /* On the first high block the old even overlap can still use the
         * entire array. Save the new odd overlap after that tail is read. */
        int defer_odd=s->high && s->overlap_frames>ST_HOP/2u;
        for(unsigned n=0;n<512u && i<frames && i<room;n++,i++) {
            unsigned remaining=remaining_in_hop-i;
            int pcm=stretch_pcm_at(bins,i<<s->high,shift);
            if(s->high) {
                int odd=stretch_packed_sample(bins,2u*i+1u);
                if(i<s->overlap_frames) {
                    unsigned phase=i*fade_step;
                    int previous=s->overlap[i];
                    if(s->playback_high) previous=odd_overlap[i];
                    else if(i+1u<s->overlap_frames) previous=(previous+s->overlap[i+1u])/2;
                    odd=((odd*stretch_sin(phase))>>15)+((previous*stretch_sin(phase+1024u))>>15);
                }
                if(i<tail && !defer_odd) odd_overlap[i]=(int16_t)stretch_packed_sample(bins,2u*(i+s->hop)+1u);
                if(!s->loop && remaining<128u) odd=(odd*(int)remaining)>>7;
                *stretch_fifo_word(s,queue,stretch_fifo_advance(s->out_pos,1u))=stretch_saturate(odd);
            }
            if(i<s->overlap_frames) {
                unsigned phase=i*fade_step;
                pcm=((pcm*stretch_sin(phase))>>15)+((s->overlap[i]*stretch_sin(phase+1024u))>>15);
            }
            if(i<tail) s->overlap[i]=(int16_t)stretch_pcm_at(bins,(i+s->hop)<<s->high,shift);
            if(!s->loop && remaining<128u) pcm=(pcm*(int)remaining)>>7;
            *stretch_fifo_word(s,queue,s->out_pos)=stretch_saturate(pcm);
            s->out_pos=stretch_fifo_advance(s->out_pos,stride);
        }
        if(i<frames) {
            /* At a steady low rate, the next slice can play as soon as it
             * has been written. Startup and rate boundaries stay atomic. */
            int early_rate=rate==ST_RATE_4 || (rate==ST_RATE_8 && publish_early==2);
            if(i>s->output_published && (s->output_published ||
               (publish_early && s->ready && early_rate && rate==queue->write_rate && !queue->pending))) {
                stretch_publish_pcm(s,queue,rate,i-s->output_published);
                s->output_published=(uint16_t)i;
            }
            break;
        }
        if(defer_odd) for(unsigned j=0;j<tail;j++)
            odd_overlap[j]=(int16_t)stretch_packed_sample(bins,2u*(j+s->hop)+1u);
        s->overlap_frames=tail;
        s->playback_hop=s->hop;
        s->playback_tracks=s->profile+1u;
        s->playback_shift=s->fft_shift;
        s->playback_high=s->high;
        stretch_publish_pcm(s,queue,rate,frames-s->output_published);
        s->output_published=0;
        s->origin+=(int)(s->hop/s->ratio);
        if(s->loop && s->origin>=(int)s->period) s->origin%=(int)s->period;
        /* A reused spectrum still gets fresh phases for every hop. */
        if(s->refresh) s->analysis_age=0;
        unsigned interval=s->high?2u:stretch_analysis_intervals[s->profile];
        if(s->quality==ST_16K_ECO || (s->quality==ST_AUTO && s->high && s->profile>=2u)) interval=3u;
        /* Under three-voice load the lowest AUTO rate can reuse the analysis
         * longer. Every hop still regenerates phase independently. */
        if(s->quality==ST_AUTO && s->fft_shift && s->profile==2u) interval=4u;
        s->refresh=++s->analysis_age>=interval;
        s->stage=!s->loop && s->produced>=s->total?ST_DONE:s->refresh?ST_LOAD:ST_PHASE;
        i=0;s->reverse=0;
        break;
    }
    default:return;
    }
    s->cursor=i;
}

static float stretch_sample(MosaicStretch *s,StretchFifo *queue,unsigned first)
{
    uint32_t available=s->produced-s->consumed;
    if(!s->ready) {
        unsigned hop=s->playback_hop;
        unsigned prefill=hop>ST_HOP?hop:2u*hop;
        if(available<prefill && (s->loop || s->produced<s->total)) return 0;
        s->ready=1;
    }
    if(available<2u && (s->loop || s->produced<s->total)) {
        if(!s->starved) s->underruns++;
        s->underrun_frames++;
        s->starved=1;
        return 0;
    }
    if(!available) return 0;
    s->starved=0;
    if(s->trim_pending && s->consumed==s->trim_at) {
        stretch_play_window(s,first);
        s->play_phase=s->trim_phase;
        s->trim_pending=0;
    }
    if(queue->pending && s->consumed==queue->boundary) {
        queue->read_rate=queue->write_rate;
        queue->pending=0;
    }
    unsigned high=queue->read_rate==ST_RATE_16, stride=1u+high;
    unsigned next=stretch_fifo_advance(s->pos,stride);
    int a=*stretch_fifo_word(s,queue,s->pos);
    int b=available>1u?*stretch_fifo_word(s,queue,next):0;
    unsigned fraction=s->fraction;
    if(high) {
        int odd=*stretch_fifo_word(s,queue,stretch_fifo_advance(s->pos,1u));
        if(fraction<32768u) b=odd;
        else a=odd;
        fraction=(fraction<<1)&65535u;
    }
    float value=(a+(b-a)*(float)fraction*(1.0f/65536.0f))*(1.0f/32768.0f);
    s->fraction+=(ST_RATE<<16)/44100u;
    if(s->fraction>=65536u) {
        s->fraction-=65536u;s->pos=next;queue->read_words+=stride;s->consumed++;
        int phase=s->play_phase+1;
        s->play_phase=s->loop && phase==(int)(s->play_period*s->ratio)?0:phase;
    }
    return value;
}
