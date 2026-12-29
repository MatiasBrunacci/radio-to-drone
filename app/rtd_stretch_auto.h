/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

/* Slots descend from 16 to 8 kHz in reverse priority, then from 8 to 4.
 * An empty slot is skipped without changing the order of the live slots. */
enum {
    ST_AUTO_STEPS=2*RADIO_TRACKS, ST_AUTO_RADIO_TOP=2, ST_AUTO_POLL_MS=20u, ST_AUTO_SETTLE_MS=400u,
    ST_AUTO_RECOVER_MS=12000u, ST_AUTO_REDUCED_LOAD_MS=4000u,
    ST_AUTO_TRIAL_MS=6000u, ST_AUTO_ROLLBACK_MS=900u,
    ST_AUTO_RETRY_MS=30000u, ST_AUTO_RETRY_MAX_SHIFT=3u,
    ST_AUTO_TUNE_WINDOW_MS=1800u, ST_AUTO_TUNE_RECOVER_MS=1200u,
    ST_AUTO_LOW=ST_RATE*45u/1000u, ST_AUTO_HEALTHY=ST_RATE*65u/1000u
};
enum { ST_TUNE_IDLE, ST_TUNE_ARMED, ST_TUNE_DROP, ST_TUNE_RECOVER };
static uint8_t stretch_tune_recovery_enabled=1;
static int stretch_radio_running(void);
static struct {
    uint32_t poll_at, change_at, raise_at, trial_at, tune_until, retry_at;
    unsigned drops[RADIO_TRACKS];
    unsigned downgrades, upgrades;
    uint8_t step, active, low_polls, forced, trying, drop_pending, limit, rolling_back;
    uint8_t tune, tune_step, retry_shift;
} stretch_auto;

static unsigned stretch_auto_rate(unsigned slot,unsigned step)
{
    unsigned lower=RADIO_TRACKS-slot;
    return step<lower?ST_RATE_16:step<lower+RADIO_TRACKS?ST_RATE_8:ST_RATE_4;
}

static int stretch_auto_due(uint32_t now,uint32_t at)
{
    return (int32_t)(now-at)>=0;
}

static void stretch_auto_clear_limit(void)
{
    stretch_auto.limit=0;
    stretch_auto.retry_shift=0;
}

static void stretch_auto_defer(unsigned step,uint32_t now)
{
    if(stretch_auto.limit!=step) stretch_auto.retry_shift=0;
    else if(stretch_auto.retry_shift<ST_AUTO_RETRY_MAX_SHIFT) stretch_auto.retry_shift++;
    stretch_auto.limit=(uint8_t)step;
    stretch_auto.retry_at=now+(ST_AUTO_RETRY_MS<<stretch_auto.retry_shift);
}

static void stretch_auto_station_select(uint32_t now)
{
    if(stretch_tune_recovery_enabled && stretch_auto.active && !stretch_auto.forced &&
       !stretch_auto.trying && !stretch_auto.rolling_back && !stretch_auto.drop_pending &&
       !stretch_auto.low_polls && stretch_auto.tune<=ST_TUNE_ARMED) {
        stretch_auto.tune=ST_TUNE_ARMED;
        stretch_auto.tune_until=now+ST_AUTO_TUNE_WINDOW_MS;
        stretch_auto.tune_step=stretch_auto.step;
    }
}

static void stretch_auto_reset(void)
{
    uint32_t now=plat_ms();
    memset(&stretch_auto,0,sizeof stretch_auto);
    stretch_auto.poll_at=now;
    stretch_auto.change_at=now;
    stretch_auto.raise_at=now+ST_AUTO_RECOVER_MS;
    for(unsigned i=0;i<RADIO_TRACKS;i++) {
        const MosaicStretch *s=mosaic_stretch_for(i);
        if(s) stretch_auto.drops[i]=s->underruns;
    }
}

static unsigned stretch_auto_next(unsigned step,unsigned mask,int direction)
{
    for(int target=(int)step+direction;target>=0 && target<=ST_AUTO_STEPS;target+=direction)
        for(unsigned i=0;i<RADIO_TRACKS;i++)
            if((mask&(1u<<i)) && stretch_auto_rate(i,step)!=stretch_auto_rate(i,(unsigned)target))
                return (unsigned)target;
    return step;
}

static void stretch_auto_poll(void)
{
    uint32_t now=plat_ms();
    if(stretch_auto.forced || !stretch_auto_due(now,stretch_auto.poll_at)) return;
    stretch_auto.poll_at=now+ST_AUTO_POLL_MS;
    unsigned active=0, pressure=0, healthy=1;
    for(unsigned i=0;i<RADIO_TRACKS;i++) {
        if(radio_voices[i].kind!=RADIO_STRETCH) continue;
        const MosaicStretch *s=mosaic_stretch_for(i);
        if(!s) continue;
        unsigned bit=1u<<i;
        active|=bit;
        uint32_t reserve=s->produced-s->consumed;
        if((stretch_auto.active&bit) && stretch_auto.drops[i]<s->underruns) pressure|=2u;
        stretch_auto.drops[i]=s->underruns;
        if(s->ready && reserve<ST_AUTO_LOW) pressure|=1u;
        if(!s->ready || reserve<ST_AUTO_HEALTHY || stretch_queues[i].pending) healthy=0;
    }
    if(!active) {
        if(stretch_auto.active) stretch_auto_reset();
        return;
    }
    if(stretch_auto.active!=active) {
        if((stretch_auto.active&active)==active)
            stretch_auto.raise_at=now+ST_AUTO_REDUCED_LOAD_MS;
        stretch_auto_clear_limit();
        stretch_auto.trying=0;
        stretch_auto.tune=ST_TUNE_IDLE;
    }
    stretch_auto.active=(uint8_t)active;
    /* Three tracks over the radio or USB IN run dry above this step: one at 16 kHz, two at 8. */
    unsigned top=active==(1u<<RADIO_TRACKS)-1u && stretch_radio_running()?ST_AUTO_RADIO_TOP:0u;
    if(stretch_auto.step<top) {
        stretch_auto.step=(uint8_t)top;
        stretch_auto.trying=stretch_auto.low_polls=0;
        stretch_auto.tune=ST_TUNE_IDLE;
        stretch_auto.change_at=now+ST_AUTO_SETTLE_MS;
        stretch_auto.raise_at=now+ST_AUTO_RECOVER_MS;
    }
    /* Let the previously stable blocks refill after a failed promotion.
     * Underruns from the trial can still arrive while its blocks play out. */
    if(stretch_auto.rolling_back) {
        if(!stretch_auto_due(now,stretch_auto.change_at)) return;
        stretch_auto.rolling_back=0;
    }
    stretch_auto.low_polls=pressure?(stretch_auto.low_polls<3u?stretch_auto.low_polls+1u:3u):0u;
    if(stretch_auto.trying && healthy && !pressure && !stretch_auto.drop_pending &&
       stretch_auto_due(now,stretch_auto.trial_at)) {
        stretch_auto.trying=0;
        if(stretch_auto.step<stretch_auto.limit) stretch_auto_clear_limit();
    }
    int tune_ended=stretch_auto_due(now,stretch_auto.tune_until);
    if(stretch_auto.tune==ST_TUNE_ARMED && tune_ended)
        stretch_auto.tune=ST_TUNE_IDLE;
    if(pressure&2u) {
        stretch_auto.drop_pending=1;
        if(stretch_auto.tune==ST_TUNE_ARMED) stretch_auto.tune=ST_TUNE_DROP;
        else if(tune_ended)
            stretch_auto.tune=ST_TUNE_IDLE;
    }
    if(pressure || stretch_auto.drop_pending) {
        int delay_raise=stretch_auto.drop_pending || stretch_auto.tune==ST_TUNE_RECOVER;
        if((stretch_auto.drop_pending || stretch_auto.low_polls>=2u) && stretch_auto_due(now,stretch_auto.change_at)) {
            unsigned lower=stretch_auto_next(stretch_auto.step,active,1);
            if(lower!=stretch_auto.step) {
                /* An individual retune can starve several blocks as the new
                 * stream connects. Multiple downgrades in that burst may recover. */
                if(stretch_auto.trying || tune_ended) stretch_auto.tune=ST_TUNE_IDLE;
                else if(stretch_auto.tune==ST_TUNE_DROP) stretch_auto.tune=ST_TUNE_RECOVER;
                stretch_auto.step=(uint8_t)lower;
                stretch_auto.downgrades++;
                delay_raise=1;
                stretch_auto.change_at=now+ST_AUTO_SETTLE_MS;
                if(stretch_auto.trying) {
                    /* Retain the stable rate while the failed probe cools off.
                     * Repeated failures at the same step increase the delay. */
                    stretch_auto_defer(lower,now);
                    stretch_auto.rolling_back=1;
                    stretch_auto.change_at=now+ST_AUTO_ROLLBACK_MS;
                }
                stretch_auto.trying=0;
                stretch_auto.low_polls=0;
            } else if(stretch_auto.tune==ST_TUNE_DROP) stretch_auto.tune=ST_TUNE_IDLE;
            stretch_auto.drop_pending=0;
        }
        /* A low reserve gates this poll. Only a drop or a downgrade restarts
         * the normal recovery delay, so brief dips cannot prevent a probe. */
        if(delay_raise)
            stretch_auto.raise_at=now+(stretch_auto.tune==ST_TUNE_RECOVER?
                                       ST_AUTO_TUNE_RECOVER_MS:ST_AUTO_RECOVER_MS);
    } else if(!healthy && stretch_auto.tune==ST_TUNE_RECOVER) {
        /* Count the fast recovery delay only once every active FIFO is healthy. */
        stretch_auto.raise_at=now+ST_AUTO_TUNE_RECOVER_MS;
    } else if(healthy && stretch_auto_due(now,stretch_auto.raise_at) &&
              (stretch_auto.tune!=ST_TUNE_RECOVER || tune_ended)) {
        unsigned higher=stretch_auto_next(stretch_auto.step,active,-1);
        if(higher!=stretch_auto.step && higher>=top) {
            if(higher<stretch_auto.limit && !stretch_auto_due(now,stretch_auto.retry_at)) return;
            stretch_auto.step=(uint8_t)higher;
            stretch_auto.upgrades++;
            stretch_auto.trying=1;
            if(stretch_auto.tune==ST_TUNE_RECOVER && higher>stretch_auto.tune_step) {
                stretch_auto.trial_at=stretch_auto.raise_at=now+ST_AUTO_TUNE_RECOVER_MS;
                return;
            }
            stretch_auto.trial_at=now+ST_AUTO_TRIAL_MS;
        }
        stretch_auto.tune=ST_TUNE_IDLE;
        stretch_auto.raise_at=now+ST_AUTO_RECOVER_MS;
    }
}
