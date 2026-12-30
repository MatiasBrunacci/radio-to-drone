/* SPDX-License-Identifier: MPL-2.0 */
#include <stddef.h>
#include "grain.h"
#include "aporee.h"

/* The fourth storage slot remains available for legacy banks and scenes. */
enum { RADIO_SLOTS=4, RADIO_TRACKS=3, RADIO_INPUT=RADIO_TRACKS };
enum { RADIO_STEPS=16, RADIO_TAKE=32000, RADIO_VOLATILE_TAKE=16000, RADIO_TRIM_FADE=192 };
#define MIX_TAKE_BYTES (RADIO_TAKE / 64u * SAM_BLOCK)
#define VOLATILE_TAKE_BYTES (RADIO_VOLATILE_TAKE / 64u * SAM_BLOCK)
#define VOLATILE_BANK_BYTES (RADIO_SLOTS * VOLATILE_TAKE_BYTES)
static uint8_t *volatile_take_bank;
/* The hardware linker puts this buffer after the code that runs from RAM. */
#ifndef PLAT_HOST
__attribute__((section(".mix_take_ram"), aligned(4)))
#endif
static uint8_t mix_take_spare[MIX_TAKE_BYTES];
enum { RADIO_DIRECT=1, RADIO_CLOUD, RADIO_PULSE, RADIO_LOOP_CLOUD, RADIO_EUCLID, RADIO_STRETCH, RADIO_ORBIT, RADIO_ARP };
enum { TRACK_CLIP, TRACK_GRAIN, TRACK_STRETCH };
static int mosaic_sequenced_cloud(unsigned kind)
{
    return kind==RADIO_LOOP_CLOUD || kind==RADIO_EUCLID || kind==RADIO_ORBIT;
}
#include "rtd_stretch.h"
enum { STRETCH_ENGINES=RADIO_TRACKS };
static int16_t *stretch_fifo_tail;
static StretchFifo stretch_queues[RADIO_SLOTS];
static MosaicStretch *stretch_buffer;
static StretchBin *stretch_bins;
static MosaicStretch *stretch_rendering;
static uint8_t stretch_capacity, stretch_test_slot=RADIO_SLOTS, stretch_test_mask;
static volatile uint8_t stretch_active_tracks;
static uint8_t stretch_owner[STRETCH_ENGINES]={RADIO_SLOTS,RADIO_SLOTS,RADIO_SLOTS};
static uint8_t stretch_ratios[RADIO_SLOTS];
static unsigned stretch_last_underruns[RADIO_SLOTS];
static uint8_t stretch_quality;
static uint8_t stretch_between_strips=1;
static uint8_t stretch_lookahead=1;
static uint8_t stretch_use_fifo_space=1, stretch_publish_early=2, stretch_batch_fft=3;
static uint32_t stretch_fft_batches;
static int stretch_fft_can_batch(void);
static uint8_t stretch_radio_priority=1;
static uint32_t stretch_radio_slices;
static uint8_t radio_deadline_scheduler;
static uint32_t radio_network_turns, radio_stretch_turns;
static volatile uint8_t mosaic_grain_limit=FM1_GRAIN_VOICES;
enum { GRAIN_AUTO, GRAIN_FULL, GRAIN_ECO };
static uint8_t grain_quality=GRAIN_FULL, grain_eco;
static uint32_t grain_auto_poll_at, grain_auto_since;
static uint8_t grain_auto_pressure;

static void mosaic_grain_quality_set(unsigned quality)
{
    grain_quality=(uint8_t)quality;
    grain_eco=quality==GRAIN_ECO;
    grain_auto_pressure=0;
    grain_auto_since=plat_ms();
    grain_auto_poll_at=grain_auto_since;
}

static uint8_t radio_resampling;
static int16_t clip_adpcm_steps[sizeof sam_steps/sizeof *sam_steps];
static int8_t clip_adpcm_adjust[sizeof sam_adjust];
/* Running means scaled by 16 for fractional timer-tick precision. */
static uint32_t stretch_fft_ticks, stretch_read_ticks;
/* Monotonic counters for short USB profiling windows. */
static uint32_t grain_blocks_decoded, grain_blocks_reused;
static uint32_t stretch_work_ticks, hud_draw_ticks, hud_draw_calls;
static uint32_t stretch_stage_ticks[ST_DONE], stretch_stage_gaps[ST_DONE], stretch_stage_last;
typedef struct {
    uint32_t blocks, longest, work_at_longest, late_blocks;
    unsigned min_start, start_at_longest;
} StretchProbe;
static StretchProbe stretch_probes[RADIO_SLOTS];
static uint32_t stretch_probe_begin, stretch_probe_work;
static unsigned stretch_probe_slot=RADIO_SLOTS, stretch_probe_lead;

static void mosaic_stretch_probe_reset(void)
{
    memset(stretch_probes,0,sizeof stretch_probes);
    stretch_probe_slot=RADIO_SLOTS;
}

static MosaicStretch *mosaic_stretch_for(unsigned slot)
{
    for(unsigned i=0;i<stretch_capacity;i++)
        if(stretch_owner[i]==slot) return &stretch_buffer[i];
    return 0;
}
#define DEMO_SERIAL 0xFFFFFFF0u
#define SCENE_MAGIC 0x31445246u
#define TAKE_MAGIC 0x314B5452u
#define TAKE_BANK 0x5000u
#define DELAY_DIV 27u
enum { ECHO_VALUE_MASK=127, ECHO_TONE_MIN=-3, ECHO_TONE_MAX=3 };
#include "rtd_chop.h"
#include "rtd_punch.h"
#include "rtd_dial.h"
#include "rtd_plate.h"
#include "rtd_ef_echo.h"
static int8_t *plate_pcm;
#ifdef PLAT_HOST
static float plate_probe_input;
static int restart_demo_at_capture;
#endif
#define FFT_BINS 26u
#define GRAIN_CENTER_DEFAULT 32

typedef struct {
    uint8_t in, out, loop, fade, slices, position, size, density, spread, grain_scan;
    int8_t pitch, pan;
    uint8_t mode, level, mute, steps, pulses, rotation, chance;
    uint8_t filter, cutoff, res, echo, delay, feedback, room;
    uint8_t morph, seconds, grain_mix_side, a[5], b[5], clip_trim;
    uint16_t attack, length, release;
    uint8_t hits[RADIO_STEPS];
} RadioLayer;

typedef struct {
    uint8_t level;
    int8_t pan;
    uint8_t mute;
} RadioInputMix;
static const RadioInputMix radio_input_defaults={100,0,0};

typedef struct {
    uint8_t delay, reverb;
} RadioBusSends;


enum { MORPH_POS, MORPH_SIZE, MORPH_DENS, MORPH_SPR, MORPH_CUT, MORPH_PAN,
       MORPH_LEVEL, MORPH_DELAY, MORPH_REVERB, MORPH_COUNT,
       MORPH_FINE=MORPH_COUNT, MORPH_DEST_COUNT,
       MORPH_LEGACY_MASK=(1u<<MORPH_PAN)-1u, MORPH_MASK=(1u<<MORPH_COUNT)-1u, MORPH_FINE_MASK=1u<<MORPH_FINE };

typedef struct {
    uint16_t mask;
    uint8_t extra[2][MORPH_COUNT-MORPH_PAN], selected, reserved;
} MorphRoutes;

enum { MORPH_LINEAR, MORPH_SMOOTH, MORPH_CURVES };
typedef struct { uint8_t seconds[MORPH_COUNT], curve[MORPH_COUNT]; } MorphTiming;
typedef struct {
    uint32_t offsets[RADIO_SLOTS][MORPH_DEST_COUNT];
    uint16_t live[RADIO_SLOTS][MORPH_COUNT];
} MorphRuntime;
static MorphRuntime *morph_runtime;
#define morph_offsets (morph_runtime->offsets)
#define morph_live (morph_runtime->live)

typedef struct {
    RadioLayer layer;
    uint8_t retired_effects[6];
    uint8_t legacy_mod[4];
    MorphRoutes routes;
    MorphTiming timing;
} RadioFxSettings;

/* What a STEPS key edits while it is held. All zero is a plain hit. */
typedef struct { uint8_t skip:4, repeat:4, gate:4, random:4; } StepParam;
_Static_assert(sizeof(StepParam)==2,"step scene layout");
enum { STEP_SKIP_MAX=9, STEP_REPEAT_MAX=7, STEP_GATE_FULL=12, STEP_RANDOM_MAX=10 };
static const uint8_t step_gates[STEP_GATE_FULL]={0,1,2,3,4,8,12,16,24,32,48,64};   /* Quarters of a step. 0: ENV LEN */
enum { HIT_SLICE=15, HIT_FULL=16, HIT_SOFT=32 };
typedef struct { uint32_t wait, every, life, first, last, stride; uint8_t left, hit, random; } StepRepeat;

enum { SCALE_ARP, SCALE_ORBIT, SCALE_EUCLID, SCALE_STEPS, SCALE_PAGES };
enum { SCALE_COUNT=6 };
static const uint16_t scale_intervals[SCALE_COUNT]={0xfffu,0xab5u,0x5adu,0x295u,0x4a9u,0x6adu};

static int mosaic_scale_note(int pitch,unsigned scale)
{
    while(!(scale_intervals[scale]&(1u<<((unsigned)(pitch+120)%12u)))) pitch--;
    return pitch;
}

static int mosaic_scale_degree(unsigned step,unsigned scale)
{
    if(!scale) return 0;
    unsigned notes=scale_intervals[scale];
    step%=(unsigned)__builtin_popcount(notes);
    while(step--) notes&=notes-1u;
    return __builtin_ctz(notes);
}

enum { ORBIT_FORWARD, ORBIT_REVERSE, ORBIT_BOUNCE, ORBIT_PARTICLE, ORBIT_DIRECTIONS };
enum { ORBIT_RATES=5, ORBIT_MAX_SWING=40, ORBIT_TRANSPOSE=12 };
/* Step lengths relative to a sixteenth, in units of one quarter step. */
static const uint8_t orbit_periods[ORBIT_RATES]={8,6,4,3,2};
typedef struct {
    uint8_t rate, direction, start, enabled;
    int8_t transpose;
} OrbitHead;
typedef struct {
    uint8_t length, swing, notes[RADIO_STEPS];
    OrbitHead head[RADIO_TRACKS];
} OrbitPhrase;
typedef struct {
    uint32_t wait, rng;
    uint8_t next, played, reverse, long_step;
    uint32_t rest;                                   /* What the wait lost to rounding, in 1/400 of a sample */
} OrbitMotion;
static const OrbitPhrase orbit_defaults={
    .length=16,
    .head={{2,ORBIT_FORWARD,0,1,0},{1,ORBIT_REVERSE,0,1,7},{0,ORBIT_BOUNCE,0,1,-12}}
};

typedef struct {
    uint32_t magic;
    uint16_t bpm;
    uint8_t autoplay, slot, live_favs, engines;
    uint16_t plate_config;
    uint32_t seq[RADIO_SLOTS];
    RadioLayer layer[RADIO_SLOTS];
    EchoSettings echo;
    uint8_t step_order;                              /* STEPS: two bits per channel */
    RadioInputMix input;
    uint8_t full_length;                             /* A bit per track: hits play the whole clip. From bit 4: ORBIT plays it */
    PlateShift plate_shift;
    uint8_t retired_effects[24];
    uint8_t fx_send[RADIO_TRACKS+1];
    RadioBusSends radio_sends;
    uint8_t fx_bypass, manual_gain;
    uint8_t legacy_mod[RADIO_TRACKS][4];
    uint32_t mod_reserved;
    MorphRoutes morph_routes[RADIO_TRACKS];
    MorphTiming morph_timing[RADIO_TRACKS];
    uint8_t morph_timing_reserved[2];
    RadioFxSettings radio_fx;
    _Alignas(4) OrbitPhrase orbit;
    _Alignas(4) struct { int16_t cents; int8_t notes, tune; } stretch_pitch[RADIO_TRACKS]; /* tune: CLIP and GRAIN cents */
    _Alignas(4) struct { int16_t point[2]; uint8_t seconds, curve; } fine_morph[RADIO_TRACKS];
    uint8_t scale[SCALE_PAGES];
    uint8_t step_short[(RADIO_TRACKS+1)/2];          /* STEPS: a nibble per channel, steps missing from 16 */
    _Alignas(4) StepParam step[RADIO_TRACKS][RADIO_STEPS];   /* Saved only when a step uses it */
} RadioScene;
static RadioScene *radio_scene;
enum { CLIP_TUNE_LIMIT=100 };
enum { SCALE_SCENE_BYTES=(offsetof(RadioScene,scale)+3u)&~3u, STEP_SCENE_BYTES=offsetof(RadioScene,step) };
_Static_assert(STEP_SCENE_BYTES==SCALE_SCENE_BYTES+4,"scale scene layout");

enum { LEGACY_SCENE_BYTES=276, DELAY_SCENE_BYTES=284, MIX_SCENE_BYTES=288, REVERB_SCENE_BYTES=292, DRIVE_SCENE_BYTES=304, LOFI_SCENE_BYTES=316, FX_SEND_SCENE_BYTES=320, RADIO_SEND_SCENE_BYTES=324, MOD_SCENE_BYTES=336, ROUTED_SCENE_BYTES=340, SHARED_MORPH_SCENE_BYTES=376, INDEPENDENT_SCENE_BYTES=432 };
_Static_assert(offsetof(RadioScene,seq)==12 && offsetof(RadioScene,echo)==LEGACY_SCENE_BYTES,"scene layout");
_Static_assert(offsetof(RadioScene,input)==DELAY_SCENE_BYTES,"radio input scene layout");
_Static_assert(offsetof(RadioScene,plate_shift)==MIX_SCENE_BYTES,"reverb scene layout");
_Static_assert(offsetof(RadioScene,retired_effects)==REVERB_SCENE_BYTES,"legacy effects scene layout");
_Static_assert(offsetof(RadioScene,fx_send)==LOFI_SCENE_BYTES,"FX send scene layout");
_Static_assert(offsetof(RadioScene,radio_sends)==FX_SEND_SCENE_BYTES,"radio sends layout");
_Static_assert(offsetof(RadioScene,legacy_mod)==RADIO_SEND_SCENE_BYTES &&
               offsetof(RadioScene,mod_reserved)==MOD_SCENE_BYTES && offsetof(RadioScene,morph_routes)==ROUTED_SCENE_BYTES && offsetof(RadioScene,morph_timing)==SHARED_MORPH_SCENE_BYTES && offsetof(RadioScene,radio_fx)==INDEPENDENT_SCENE_BYTES,"legacy MOD and morph scene layout");
enum { RADIO_FX_SCENE_BYTES=offsetof(RadioScene,orbit), ORBIT_SCENE_BYTES=offsetof(RadioScene,stretch_pitch), PITCH_SCENE_BYTES=offsetof(RadioScene,fine_morph) };

typedef struct {
    uint32_t magic, seq, frames, crc;
    uint8_t rate, reserved[3];
    char name[40];
    uint32_t head_crc;
} RadioTake;

typedef struct {
    const uint8_t *data;
    uint32_t frames, serial;
    uint8_t rate;
    char name[40];
} RadioClip;

typedef struct {
    uint16_t block;
    int16_t next;
    int16_t pcm[64];
} RadioCache;

typedef struct {
    uint16_t block;
    int16_t pcm[33];
} RadioHalfCache;

typedef struct {
    float filter_lo, filter_band, filter_f, filter_q;
    uint8_t active;
} MosaicInsert;

typedef struct {
    RadioCache cache[FM1_GRAIN_VOICES];
    RadioHalfCache dry_cache, fade_cache;
    Fm1GrainState grain;
    Fm1GrainParams param;
    uint32_t first, last, phase, stride, dry_stride, grain_stride, life, elapsed, serial;
    uint16_t grain_anchor, trim_ramp;
    int16_t grain_sample;
    uint8_t stretch_engine, release;
    int32_t grain_offset;
    uint8_t kind, reverse, gate, loop, sliced, delay_send, reverb_send, midi;
    int8_t transpose;                                /* MIDI: semitones over the Stretch pitch */
    float velocity, gain, clip_gain, pan, meter;
    float wet, wet_target;
    MosaicInsert insert;
    float fx_send, fx_send_target;
    float last_sample, trim_from;
} RadioVoice;

static const uint32_t take_flash[RADIO_SLOTS][2]={
    {0x98000u,0x9D000u}, {0xA2000u,0xA7000u},
    {0xB8000u,0xBD000u}, {0xC2000u,0xC7000u}
};
static const unsigned fade_ms[]={0,5,10,20,40,80};
static const uint8_t grain_rates[]={1,2,4,8,16,32,64};
enum { GRAIN_RATE_NORMAL=4 };
enum { GRAIN_SCAN_MASK=15u, GRAIN_INTERVAL_BITS=4u, GRAIN_INTERVAL_MAX=FM1_GRAIN_MAX_INTERVAL_SHIFT };
static const uint16_t fft_hz[FFT_BINS]={
    80,98,120,147,180,220,270,330,404,494,604,739,904,
    1106,1353,1655,2024,2476,3029,3705,4532,5544,6782,8296,10148,12414
};
/* The stream ring gives up 8 KiB for these transient states. */
enum { RADIO_MAX_KBPS=192, LIVE_FAV_MASK=0x1F, RADIO_CATALOG_WORDS=4 };

typedef struct {
    uint32_t notes, wait;
    uint8_t rate, order, gate, hold, index, sounding;
} MosaicArp;

typedef struct {
    uint32_t rejected_urls[12], key, catalog_seen[RADIO_CATALOG_WORDS];
    uint16_t observed, sum;
    uint8_t next, frames, admitted, rejected, retries, above, unavailable, catalog_item;
} RadioQuality;

typedef struct { uint8_t key, velocity; } MidiNote;

/* An external MIDI clock drives the sequencers through song time: SYNC_CLOCK units a
 * clock, SYNC_STEP a sixteenth, so every rate and swing divides it exactly and nothing
 * drifts. rtd_midi.c steers the units that pass in each output sample. */
enum { SYNC_CLOCK=800, SYNC_STEP=6*SYNC_CLOCK };
typedef struct {
    uint32_t now, last, first, hold_at;              /* output samples: this block, the last clock, the first measured */
    uint32_t clocks, at, limit;                      /* clocks received; song time played, and how far it may run */
    uint32_t step, frac;                             /* song time a sample, 16.16 */
    float rate;
    uint16_t bpm;                                    /* measured tempo, 0 until known */
    uint8_t count, on, hold, stopped, paused;
} MidiSync;

enum { LOOP_HEADS=12, LOOP_FADE_DEFAULT=2 };          /* 140 ms */
typedef struct {
    RadioQuality quality;
    MosaicInsert radio_insert[2];
    uint32_t home_save_at, home_knob_until, loop_pcm_start, loop_pcm_span, loop_estimate, loop_mix, loop_length;
    uint32_t loop_head_at[LOOP_HEADS];
    uint16_t loop_head_peak[LOOP_HEADS];
    uint8_t loop_heads;
    uint8_t home_knob_steps[4];
    const char *home_title;
    uint32_t home_title_next;
    uint16_t home_title_width, home_title_overflow, home_title_offset;
    uint8_t home_resume, radio_focus, radio_insert_active, loop_wait;
    uint8_t ap_region, ap_end, ap_fade, arp_active;
    float radio_level_target, radio_pan_target;
    RadioChop chop;
    RadioPunch punch;
    uint8_t plate_frozen;
    MosaicPlate plate;
    EchoFieldDelay echo;
    uint8_t last_take_error;
    uint8_t capture_slot;
    uint8_t replace_block[SAM_BLOCK];
    uint16_t replace_frames;
    uint32_t mix_redraw_until;
    RadioClip state_takes[RADIO_SLOTS];
    RadioVoice state_voices[RADIO_SLOTS];
    int8_t * state_delay_pcm;
    uint8_t state_delay_tick;
    uint8_t state_radio_ram_slot;
    uint8_t state_radio_recording;
    uint8_t state_radio_pattern;
    uint8_t state_radio_monitor;
    uint8_t state_radio_demo;
    uint8_t state_radio_demo_on;
    uint8_t state_radio_usb;
    uint32_t state_pattern_pos;
    uint32_t state_pattern_step;
    OrbitMotion orbit_motion[RADIO_TRACKS];
    uint32_t orbit_pos, step_unit;                   /* step_unit: the step length the waits were set for */
    uint8_t orbit_cursor, sequence_radio_focus, radio_gate_closed;
    uint8_t solo_mask, pattern_paused;               /* paused: tracks, and the radio gate */
    StepRepeat step_repeat[RADIO_TRACKS];
    uint32_t step_at;
    uint16_t step_held, step_keep;
    uint8_t step_repeats, step_slot, step_edit, step_show;
    uint8_t step_tick[RADIO_TRACKS+1];               /* Where each STEPS row is */
    MosaicArp arp[RADIO_TRACKS];
    uint32_t arp_ignored;
    MidiNote midi_next[RADIO_TRACKS];
    MidiSync sync;
    RadioDial dial;
    uint8_t midi_split;                              /* channels 1-4 are the tracks and the radio */
    uint8_t arp_key_slot;
    float radio_gate_gain;
    uint32_t state_morph_time[RADIO_SLOTS];
    uint8_t morph_ready;
    uint32_t state_radio_rng;
    uint32_t state_demo_frame;
    float state_monitor_amp, state_monitor_pan, monitor_fx, monitor_fx_target;
    float radio_delay, radio_delay_target, radio_reverb, radio_reverb_target;
    uint32_t state_radio_capture_serial;
    int state_radio_capture_done;
    float state_radio_input_meter;
    float monitor_power, clip_power[RADIO_SLOTS], output_mid_power, output_side_power;
    ap_track_t state_mosaic_bookmark, previous_aporee;
    uint8_t state_mosaic_bookmarked;
    uint8_t state_mosaic_fav_live;
    unsigned state_mosaic_fav_count;
    unsigned state_mosaic_source;
    unsigned state_mosaic_focus[7];
    int usb_link;                       /* the last USB connection seen by HOME */
    uint32_t home_started;
    const void *live_catalog;
    uint32_t catalog_write_base, catalog_write_until, live_scan_until;
    uint32_t live_scan_header[8];
    uint16_t catalog_write_size, catalog_write_pos;
    uint16_t live_country;
    uint8_t live_genre, live_scan;
    unsigned state_mosaic_fxpage;
    unsigned state_mosaic_patpage;
    unsigned state_mosaic_tuned_source;
    unsigned state_mosaic_tuned_item;
    uint8_t state_mosaic_mix_page;
    uint8_t state_mosaic_hit;
    uint8_t state_mosaic_bank;
    uint8_t state_mosaic_bank_item;
    uint8_t edit_page, edit_action, edit_target;
    uint8_t resample_live;
    uint8_t state_mosaic_clip_shift;
    uint8_t state_mosaic_shift_down;
    uint8_t state_mosaic_usb_view;
    uint32_t state_mosaic_keys;
    uint32_t state_mosaic_notice_until;
    char state_mosaic_notice_text[32];
    char state_mosaic_capture_name[40];
    uint8_t state_mosaic_auto_at_shift;
    int32_t state_mosaic_tune_lat;
    int32_t state_mosaic_tune_lon;
    int32_t state_globe_center_lat;
    int32_t state_globe_center_lon;
    int8_t state_wave_low[216];
    int8_t state_wave_high[216];
    uint32_t state_wave_serial;
    uint32_t state_wave_read;
    uint32_t state_wave_span;
    unsigned state_wave_slot;
    uint8_t usb_bank[4+RADIO_SLOTS*62];
    uint8_t usb_receiving,usb_slot,usb_rate;
    unsigned usb_frames,usb_pos,usb_bank_pos;
    uint32_t usb_until;
    char usb_name[40];
} RadioMemory;
static RadioMemory *radio_memory;
#define mosaic_storage_error (radio_memory->last_take_error)
typedef char radio_memory_budget[sizeof(RadioMemory)<=8192u?1:-1];

static void mosaic_punch_reset(void)
{
    if(radio_memory) {
        uint32_t key=plat_lock();
        RadioPunch *p=&radio_memory->punch;
        /* Drop the old station's history. Let the current return fade out. */
        p->requested=p->source=PUNCH_OFF;
        p->write=p->count=p->phase=0;
        p->sum=0;
        plat_unlock(key);
    }
}

#define mosaic (*radio_scene)
#define takes (radio_memory->state_takes)
#define radio_voices (radio_memory->state_voices)
#define delay_pcm (radio_memory->state_delay_pcm)
#define delay_tick (radio_memory->state_delay_tick)
#define radio_ram_slot (radio_memory->state_radio_ram_slot)
#define radio_recording (radio_memory->state_radio_recording)
#define radio_pattern (radio_memory->state_radio_pattern)
#define radio_monitor (radio_memory->state_radio_monitor)
#define radio_demo (radio_memory->state_radio_demo)
#define radio_demo_on (radio_memory->state_radio_demo_on)
#define DEMO_USB 4u                    /* radio_demo: the computer in place of a demo */
#define radio_usb_live (radio_demo_on && radio_demo==DEMO_USB)
#define radio_usb (radio_memory->state_radio_usb)
#define pattern_pos (radio_memory->state_pattern_pos)
#define pattern_step (radio_memory->state_pattern_step)
#define morph_time (radio_memory->state_morph_time)
#define radio_rng (radio_memory->state_radio_rng)
#define demo_frame (radio_memory->state_demo_frame)
#define monitor_amp (radio_memory->state_monitor_amp)
#define monitor_pan (radio_memory->state_monitor_pan)
#define radio_capture_serial (radio_memory->state_radio_capture_serial)
#define radio_capture_done (radio_memory->state_radio_capture_done)
#define radio_input_meter (radio_memory->state_radio_input_meter)
#define mosaic_bookmark (radio_memory->state_mosaic_bookmark)
#define mosaic_bookmarked (radio_memory->state_mosaic_bookmarked)
#define mosaic_fav_live (radio_memory->state_mosaic_fav_live)
#define mosaic_fav_count (radio_memory->state_mosaic_fav_count)
#define mosaic_source (radio_memory->state_mosaic_source)
#define mosaic_focus (radio_memory->state_mosaic_focus)
#define mosaic_fxpage (radio_memory->state_mosaic_fxpage)
#define mosaic_patpage (radio_memory->state_mosaic_patpage)
#define mosaic_tuned_source (radio_memory->state_mosaic_tuned_source)
#define mosaic_tuned_item (radio_memory->state_mosaic_tuned_item)
#define mosaic_mix_page (radio_memory->state_mosaic_mix_page)
#define mosaic_hit (radio_memory->state_mosaic_hit)
#define mosaic_bank (radio_memory->state_mosaic_bank)
#define mosaic_bank_item (radio_memory->state_mosaic_bank_item)
#define mosaic_clip_shift (radio_memory->state_mosaic_clip_shift)
#define mosaic_shift_down (radio_memory->state_mosaic_shift_down)
#define mosaic_usb_view (radio_memory->state_mosaic_usb_view)
#define mosaic_keys (radio_memory->state_mosaic_keys)
#define mosaic_notice_until (radio_memory->state_mosaic_notice_until)
#define mosaic_notice_text (radio_memory->state_mosaic_notice_text)
#define mosaic_capture_name (radio_memory->state_mosaic_capture_name)
#define mosaic_auto_at_shift (radio_memory->state_mosaic_auto_at_shift)
#define mosaic_tune_lat (radio_memory->state_mosaic_tune_lat)
#define mosaic_tune_lon (radio_memory->state_mosaic_tune_lon)
#define globe_center_lat (radio_memory->state_globe_center_lat)
#define globe_center_lon (radio_memory->state_globe_center_lon)
#define wave_low (radio_memory->state_wave_low)
#define wave_high (radio_memory->state_wave_high)
#define wave_serial (radio_memory->state_wave_serial)
#define wave_read (radio_memory->state_wave_read)
#define wave_span (radio_memory->state_wave_span)
#define wave_slot (radio_memory->state_wave_slot)

static int mosaic_track_playing(unsigned slot)
{
    uint32_t notes=radio_memory->arp[slot].notes;
    return radio_voices[slot].kind || (takes[slot].frames && (notes&(notes-1u)));
}

static int mosaic_limit(int value,int low,int high)
{
    return value<low?low:value>high?high:value;
}
/* Keep freeze and scan in their original four bits. Older scenes have a
 * zero interval shift, so they keep the original grain cadence. */
static unsigned mosaic_scan_index(const RadioLayer *l)
{
    unsigned index=(l->grain_scan&GRAIN_SCAN_MASK)>>1;
    return index?index-1u:GRAIN_RATE_NORMAL;
}
static unsigned mosaic_grain_interval(const RadioLayer *l) {return l->grain_scan>>GRAIN_INTERVAL_BITS;}
static unsigned mosaic_grain_wet(const RadioLayer *l) {return 100u-(l->grain_mix_side>>1);}
static unsigned mosaic_morph_side(const RadioLayer *l) {return l->grain_mix_side&1u;}
/* Zero keeps older scene files at unity. Nonzero settings use the byte
 * formerly reserved for alignment in the scene and USB-bank layouts. */
static int mosaic_clip_db(uint8_t trim)
{
    return trim && trim<=31u?(int)trim-13:0;
}
static void mosaic_output_levels(float left,float right)
{
    float mid=(left+right)*.5f, side=(left-right)*.5f;
    radio_memory->output_mid_power+=(mid*mid-radio_memory->output_mid_power)*.005f;
    radio_memory->output_side_power+=(side*side-radio_memory->output_side_power)*.005f;
}
static unsigned mosaic_wrap(int value,unsigned count)
{
    int result=value%(int)count;
    return (unsigned)(result<0?result+(int)count:result);
}
static unsigned mosaic_rand(void)
{
    radio_rng=radio_rng*1664525u+1013904223u;
    return radio_rng>>16;
}
static int demo_triangle(uint32_t phase)
{
    unsigned ramp=(phase>>5)&1023u;
    return (int)(ramp<512u?ramp:1023u-ramp)-256;
}
static unsigned mosaic_rate(const RadioClip *clip) {return 16000u>>clip->rate;}
static float mosaic_hz(unsigned cutoff)
{
    return 80.0f*fm_exp2f((float)cutoff*(6.550746f/127.0f));
}
/* The three echo controls each have one spare high bit. Store a signed
 * three-bit tone there so legacy scenes and bank records still fit. */
static unsigned mosaic_echo_send(const RadioLayer *l) {return l->echo&ECHO_VALUE_MASK;}
static unsigned mosaic_echo_time(const RadioLayer *l) {return l->delay&ECHO_VALUE_MASK;}
static unsigned mosaic_echo_feedback(const RadioLayer *l) {return l->feedback&ECHO_VALUE_MASK;}
static int mosaic_echo_tone(const RadioLayer *l)
{
    unsigned value=(l->echo>>7)|((l->delay>>7)<<1)|((l->feedback>>7)<<2);
    return (int)(value^4u)-4;
}
static void mosaic_echo_settings(RadioLayer *l,unsigned send,unsigned time,unsigned feedback,int tone)
{
    unsigned value=(unsigned)tone&7u;
    l->echo=(uint8_t)(send|((value&1u)<<7));
    l->delay=(uint8_t)(time|((value&2u)<<6));
    l->feedback=(uint8_t)(feedback|((value&4u)<<5));
}
static const EchoSettings echo_defaults={31,35,0,1,0,100,100};

static void mosaic_echo_from_layer(EchoSettings *echo,const RadioLayer *l)
{
    echo->time=(uint8_t)mosaic_echo_time(l);
    echo->feedback=(uint8_t)mosaic_echo_feedback(l);
    echo->tone=(int8_t)mosaic_echo_tone(l);
}

static int mosaic_echo_valid(const EchoSettings *echo)
{
    return echo->time<=100 && echo->feedback<=90 &&
        echo->tone>=ECHO_TONE_MIN && echo->tone<=ECHO_TONE_MAX &&
        echo->ping<=1 && echo->sync<=EF_ECHO_COMB && echo->width<=100 && echo->level<=100;
}

static void mosaic_echo_publish(EchoSettings echo)
{
    mosaic.echo=echo;
    for(unsigned i=0;i<RADIO_SLOTS;i++) {
        RadioLayer *l=&mosaic.layer[i];
        mosaic_echo_settings(l,mosaic_echo_send(l),echo.time,echo.feedback,echo.tone);
    }
}

static unsigned mosaic_tempo(void) { return radio_memory->sync.bpm?radio_memory->sync.bpm:mosaic.bpm; }
/* A new tempo or clock keeps STEPS, EUCLID and ORBIT together: what is left of each wait changes with it.
 * Waits stay under three steps and a step under 16538 samples, so 32 bits hold the product. */
static void mosaic_tempo_changed(void)
{
    RadioMemory *m=radio_memory;
    uint32_t key=plat_lock(),old=m->step_unit;
    m->step_unit=m->sync.on?SYNC_STEP:661500u/mosaic.bpm;
    if(radio_pattern && old && m->step_unit!=old) {
        pattern_pos=pattern_pos*m->step_unit/old;
        m->orbit_pos=m->orbit_pos*m->step_unit/old;
        for(unsigned i=0;i<RADIO_TRACKS;i++)
            m->orbit_motion[i].wait=m->orbit_motion[i].wait*m->step_unit/old;
    }
    plat_unlock(key);
}
static unsigned mosaic_echo_ms(void)
{
    return ef_echo_time_ms(mosaic.echo.time,mosaic_tempo(),mosaic.echo.sync);
}

static void mosaic_layer_default(RadioLayer *l)
{
    memset(l,0,sizeof *l);
    l->out=127;l->position=GRAIN_CENTER_DEFAULT;l->size=38;l->density=33;l->spread=20;l->level=100;
    l->steps=16;l->pulses=3;l->chance=100;l->cutoff=87;l->delay=31;l->feedback=35;
    l->seconds=12;l->attack=l->release=75;l->length=420;
    l->a[0]=l->b[0]=l->position;l->a[1]=l->b[1]=l->size;l->a[2]=l->b[2]=l->density;
    l->a[3]=l->b[3]=l->spread;l->a[4]=l->b[4]=l->cutoff;
}
static int mosaic_input_mix_valid(const RadioInputMix *mix)
{
    return mix->level<=100 && mix->pan>=-100 && mix->pan<=100 && mix->mute<=1;
}
static int mosaic_radio_sends_valid(const RadioBusSends *sends)
{
    return sends->delay<=100 && sends->reverb<=100;
}
static int mosaic_solo_excludes(unsigned channel)
{
    return radio_memory->solo_mask && !(radio_memory->solo_mask&(1u<<channel));
}

static int mosaic_radio_muted(void)
{
    return !radio_monitor || mosaic.input.mute || mosaic_solo_excludes(RADIO_INPUT);
}

static RadioLayer *mosaic_fx_layer(unsigned channel)
{
    return channel==RADIO_INPUT?&mosaic.radio_fx.layer:&mosaic.layer[channel];
}

static MorphRoutes *mosaic_fx_routes(unsigned channel)
{
    return channel==RADIO_INPUT?&mosaic.radio_fx.routes:&mosaic.morph_routes[channel];
}

static MorphTiming *mosaic_fx_timing(unsigned channel)
{
    return channel==RADIO_INPUT?&mosaic.radio_fx.timing:&mosaic.morph_timing[channel];
}

static unsigned mosaic_morph_base(const RadioLayer *l,unsigned parameter)
{
    switch(parameter) {
    case MORPH_POS:return l->position;
    case MORPH_SIZE:return l->size;
    case MORPH_DENS:return l->density;
    case MORPH_SPR:return l->spread;
    case MORPH_CUT:return l->cutoff;
    case MORPH_PAN:return (unsigned)(100+l->pan);
    case MORPH_LEVEL:return l->level;
    case MORPH_DELAY:return mosaic_echo_send(l);
    default:return l->room;
    }
}

static unsigned mosaic_channel_base(unsigned channel,unsigned dest)
{
    if(dest==MORPH_FINE) return mosaic.stretch_pitch[channel].cents+ST_CENT_LIMIT;
    if(channel==RADIO_INPUT) {
        switch(dest) {
        case MORPH_PAN:return (unsigned)(100+mosaic.input.pan);
        case MORPH_LEVEL:return mosaic.input.level;
        case MORPH_DELAY:return mosaic.radio_sends.delay;
        case MORPH_REVERB:return mosaic.radio_sends.reverb;
        default:break;
        }
    }
    return mosaic_morph_base(mosaic_fx_layer(channel),dest);
}

static unsigned mosaic_morph_max(unsigned parameter)
{
    if(parameter==MORPH_FINE) return 2u*ST_CENT_LIMIT;
    return parameter<MORPH_PAN?127u:parameter==MORPH_PAN?200u:100u;
}

static MorphRoutes mosaic_morph_defaults(const RadioLayer *l)
{
    MorphRoutes routes={.mask=MORPH_LEGACY_MASK};
    for(unsigned i=MORPH_PAN;i<MORPH_COUNT;i++)
        routes.extra[0][i-MORPH_PAN]=routes.extra[1][i-MORPH_PAN]=(uint8_t)mosaic_morph_base(l,i);
    return routes;
}

static uint8_t *mosaic_morph_byte_point(unsigned slot,unsigned side,unsigned parameter)
{
    RadioLayer *l=mosaic_fx_layer(slot);
    if(parameter<MORPH_PAN) return (side?l->b:l->a)+parameter;
    return &mosaic_fx_routes(slot)->extra[side][parameter-MORPH_PAN];
}

static unsigned mosaic_morph_point(unsigned slot,unsigned side,unsigned dest)
{
    if(dest==MORPH_FINE) return mosaic.fine_morph[slot].point[side]+ST_CENT_LIMIT;
    return *mosaic_morph_byte_point(slot,side,dest);
}

static void mosaic_set_morph_point(unsigned slot,unsigned side,unsigned dest,unsigned value)
{
    if(dest==MORPH_FINE) mosaic.fine_morph[slot].point[side]=(int16_t)((int)value-ST_CENT_LIMIT);
    else *mosaic_morph_byte_point(slot,side,dest)=(uint8_t)value;
}

static uint8_t *mosaic_morph_seconds(unsigned slot,unsigned dest)
{
    return dest==MORPH_FINE?&mosaic.fine_morph[slot].seconds:&mosaic_fx_timing(slot)->seconds[dest];
}

static uint8_t *mosaic_morph_curve(unsigned slot,unsigned dest)
{
    return dest==MORPH_FINE?&mosaic.fine_morph[slot].curve:&mosaic_fx_timing(slot)->curve[dest];
}

static int mosaic_morph_routes_valid(const MorphRoutes *routes,int fine)
{
    unsigned mask=MORPH_MASK|(fine?MORPH_FINE_MASK:0);
    if(routes->selected>=MORPH_COUNT+(unsigned)fine || (routes->mask&~mask)) return 0;
    for(unsigned side=0;side<2;side++)
        for(unsigned i=MORPH_PAN;i<MORPH_COUNT;i++)
            if(routes->extra[side][i-MORPH_PAN]>mosaic_morph_max(i)) return 0;
    return 1;
}

static int mosaic_morph_timing_valid(const MorphTiming *timing)
{
    for(unsigned dest=0;dest<MORPH_COUNT;dest++)
        if(timing->seconds[dest]<2 || timing->seconds[dest]>120 ||
           timing->curve[dest]>=MORPH_CURVES) return 0;
    return 1;
}

static void mosaic_radio_fx_defaults(RadioScene *scene)
{
    RadioFxSettings *fx=&scene->radio_fx;
    memset(fx,0,sizeof *fx);
    mosaic_layer_default(&fx->layer);
    fx->routes.selected=MORPH_CUT;
    for(unsigned side=0;side<2;side++) {
        fx->routes.extra[side][0]=(uint8_t)(100+scene->input.pan);
        fx->routes.extra[side][1]=scene->input.level;
        fx->routes.extra[side][2]=scene->radio_sends.delay;
        fx->routes.extra[side][3]=scene->radio_sends.reverb;
    }
    memset(fx->timing.seconds,fx->layer.seconds,MORPH_COUNT);
}

static void mosaic_track_defaults(unsigned i)
{
    mosaic_layer_default(&mosaic.layer[i]);
    mosaic.fx_send[i]=100;
    mosaic.full_length&=(uint8_t)~(17u<<i);
    mosaic.morph_routes[i]=mosaic_morph_defaults(&mosaic.layer[i]);
    memset(&mosaic.stretch_pitch[i],0,sizeof mosaic.stretch_pitch[i]);
    memset(&mosaic.fine_morph[i],0,sizeof mosaic.fine_morph[i]);
    mosaic.fine_morph[i].seconds=mosaic.layer[i].seconds;
    memset(mosaic.morph_timing[i].curve,0,MORPH_COUNT);
    memset(mosaic.morph_timing[i].seconds,mosaic.layer[i].seconds,MORPH_COUNT);
}
static void mosaic_defaults(void)
{
    unsigned i;
    memset(&mosaic,0,sizeof mosaic);
    mosaic.magic=SCENE_MAGIC;mosaic.autoplay=1;mosaic.bpm=100;mosaic.echo=echo_defaults;
    mosaic.input=radio_input_defaults;
    mosaic.orbit=orbit_defaults;
    mosaic_radio_fx_defaults(&mosaic);
    mosaic.plate_shift=plate_shift_defaults;
    mosaic.fx_send[RADIO_INPUT]=100;
    mosaic_layer_default(&mosaic.layer[RADIO_INPUT]);
    for(i=0;i<RADIO_TRACKS;i++) mosaic_track_defaults(i);
}
static int mosaic_orbit_valid(const OrbitPhrase *phrase)
{
    if(!phrase->length || phrase->length>RADIO_STEPS || phrase->swing>ORBIT_MAX_SWING) return 0;
    for(unsigned i=0;i<RADIO_STEPS;i++) if(phrase->notes[i]>NKEYS) return 0;
    for(unsigned i=0;i<RADIO_TRACKS;i++) {
        const OrbitHead *head=&phrase->head[i];
        if(head->rate>=ORBIT_RATES || head->direction>=ORBIT_DIRECTIONS || head->start>=RADIO_STEPS ||
           head->enabled>1 || head->transpose < -ORBIT_TRANSPOSE || head->transpose>ORBIT_TRANSPOSE) return 0;
    }
    return 1;
}
static int mosaic_layer_valid(const RadioLayer *l)
{
    unsigned i;
    if(l->in>=l->out || l->out>127 || l->loop>3 || l->fade>=sizeof fade_ms/sizeof *fade_ms || l->slices==1 || l->slices>8 ||
       l->position>127 || l->size>127 || l->density>127 || l->spread>127 ||
       mosaic_grain_interval(l)>GRAIN_INTERVAL_MAX ||
       l->pitch < -24 || l->pitch>24 || l->pan < -100 || l->pan>100 ||
       l->mode>2 || l->level>100 || l->mute>1 || !l->steps || l->steps>16 || l->pulses>l->steps ||
       l->rotation>=l->steps || l->chance>100 || l->filter>3 || l->cutoff>127 || l->res>127 ||
       mosaic_echo_send(l)>100 || mosaic_echo_time(l)>100 || mosaic_echo_feedback(l)>90 ||
       mosaic_echo_tone(l)<ECHO_TONE_MIN || l->room>100 ||
       l->morph>2 || l->grain_mix_side>>1>100u || l->seconds<2 || l->seconds>120 ||
       l->length<80 || l->length>800 || l->attack<5 || l->release<5 || l->attack+l->release>l->length) return 0;
    for(i=0;i<5;i++) if(l->a[i]>127 || l->b[i]>127) return 0;
    for(i=0;i<RADIO_STEPS;i++) if(l->hits[i]>9) return 0;
    return 1;
}
static const RadioTake *mosaic_take_at(unsigned slot,unsigned bank)
{
    const RadioTake *h=(const void *)plat_data(take_flash[slot][bank]);
    const uint8_t *p;
    unsigned n,i;
    if(!h || h->magic!=TAKE_MAGIC || !h->seq || h->frames<64 || h->frames>RADIO_TAKE ||
       h->rate>3 || h->name[sizeof h->name-1] ||
       h->head_crc!=clip_crc(h,sizeof *h-4u)) return 0;
    p=(const uint8_t *)h+sizeof *h;n=clip_bytes(h->frames);
    if(h->crc!=clip_crc(p,n)) return 0;
    for(i=0;i<n;i+=SAM_BLOCK) if(p[i+2]>88) return 0;
    return h;
}
static void mosaic_publish(unsigned slot,const uint8_t *data,unsigned frames,unsigned rate,
                           const char *name,uint32_t serial,int capture)
{
    RadioClip clip;
    uint32_t key;
    memset(&clip,0,sizeof clip);
    clip.data=data;clip.frames=frames;clip.rate=(uint8_t)rate;clip.serial=serial;
    w_cpy(clip.name,name,sizeof clip.name);
    key=plat_lock();
    if(capture) {
        radio_voices[slot].kind=0;
        mosaic.layer[slot].in=0;mosaic.layer[slot].out=127;
        if(volatile_take_bank) {
            uint8_t *dest=volatile_take_bank+slot*VOLATILE_TAKE_BYTES;
            memcpy(dest,data,clip_bytes(frames));
            clip.data=dest;
            radio_ram_slot=RADIO_SLOTS;
        }
    }
    takes[slot]=clip;
    plat_unlock(key);
}
static void mosaic_publish_capture(unsigned slot,const uint8_t *audio,unsigned frames,unsigned rate,const char *name)
{
    mosaic_publish(slot,audio,frames,rate,name,++radio_capture_serial,1);
}
static void mosaic_from_flash(unsigned slot,const RadioTake *h)
{
    mosaic_publish(slot,(const uint8_t *)h+sizeof *h,h->frames,h->rate,h->name,h->seq,0);
}
static void mosaic_grain_auto_poll(unsigned cpu,int radio_busy,int radio_low)
{
    if(grain_quality!=GRAIN_AUTO) return;
    uint32_t now=plat_ms();
    if((int32_t)(now-grain_auto_poll_at)<0) return;
    grain_auto_poll_at=now+50u;
    unsigned active=0;
    for(unsigned slot=0;slot<RADIO_TRACKS;slot++) {
        const RadioVoice *v=&radio_voices[slot];
        if(v->kind==RADIO_CLOUD || mosaic_sequenced_cloud(v->kind))
            active|=v->wet>0 || v->wet_target>0;
    }
    if(!active) {
        grain_eco=0;
        grain_auto_since=now;
        grain_auto_pressure=0;
        return;
    }
    int pressure=cpu>=82u || (radio_busy && (cpu>=74u || (cpu>=64u && radio_low)));
    int pending=grain_eco?cpu<=66u && !radio_low:pressure;
    if(!pending || !grain_auto_pressure) grain_auto_since=now;
    grain_auto_pressure=(uint8_t)pending;
    if(pending && now-grain_auto_since>=(grain_eco?8000u:350u)) {
        grain_eco^=1u;
        grain_auto_since=now;
        grain_auto_pressure=0;
    }
}

static void mosaic_stop(unsigned slot)
{
    uint32_t key=plat_lock();
    radio_voices[slot].kind=0;
    plat_unlock(key);
}
static void mosaic_set_engine(unsigned slot,unsigned engine)
{
    unsigned shift=slot*2u;
    mosaic.engines=(uint8_t)((mosaic.engines&~(3u<<shift))|(engine<<shift));
}
static unsigned mosaic_slot_engine(unsigned slot)
{
    unsigned engine=(mosaic.engines>>(slot*2u))&3u;
    return engine<=TRACK_STRETCH?engine:TRACK_CLIP;
}
static void mosaic_stretch_cancel(unsigned slot)
{
    uint32_t key=plat_lock();
    for(unsigned i=0;i<stretch_capacity;i++) if(stretch_owner[i]==slot) {
        stretch_last_underruns[slot]=stretch_buffer[i].underruns;
        stretch_owner[i]=RADIO_SLOTS;
        if(stretch_rendering==&stretch_buffer[i]) stretch_rendering=0;
    }
    if(radio_voices[slot].kind==RADIO_STRETCH) radio_voices[slot].kind=0;
    if(stretch_test_slot==slot) {
        for(unsigned i=0;i<RADIO_SLOTS;i++)
            if(stretch_test_mask&(1u<<i)) radio_voices[i].kind=0;
        stretch_test_mask=0;stretch_test_slot=RADIO_SLOTS;
    }
    plat_unlock(key);
}
/* Drop the active reference only. mosaic.seq protects the saved flash bank. */
static void mosaic_clear_sample(unsigned slot)
{
    mosaic_stretch_cancel(slot);
    uint32_t key=plat_lock();
    radio_voices[slot].kind=0;
    if(radio_ram_slot==slot) radio_ram_slot=RADIO_SLOTS;
    memset(&takes[slot],0,sizeof takes[slot]);
    plat_unlock(key);
}
enum { TAKE_UNAVAILABLE=-1, TAKE_ERASE_FAILED=-2, TAKE_WRITE_FAILED=-3, TAKE_VERIFY_FAILED=-4 };
static uint8_t *mosaic_mix_reserve(void)
{
    return stretch_buffer && !volatile_take_bank?(uint8_t *)stretch_buffer-MIX_TAKE_BYTES:0;
}
static unsigned mosaic_mix_reserve_slot(const uint8_t *reserve)
{
    if(reserve)
        for(unsigned slot=0;slot<RADIO_SLOTS;slot++)
            if(takes[slot].frames && takes[slot].data==reserve) return slot;
    return RADIO_SLOTS;
}
static int mosaic_spill_slot(unsigned slot,int keep_voice)
{
    RadioTake h;
    const RadioTake *a,*b,*written;
    unsigned bank,off,i,n;
    const uint8_t *stored,*audio;
    uint32_t seq;
    if(slot>=RADIO_SLOTS) return 0;
    audio=takes[slot].data;
    a=mosaic_take_at(slot,0);b=mosaic_take_at(slot,1);
    bank=mosaic.seq[slot] && a && a->seq==mosaic.seq[slot]?1u:0u;
    seq=1;
    if(a && a->seq>=seq) seq=a->seq+1u;
    if(b && b->seq>=seq) seq=b->seq+1u;
    if(!seq) seq=1;
    memset(&h,0,sizeof h);
    h.magic=TAKE_MAGIC;h.seq=seq;h.frames=takes[slot].frames;h.rate=takes[slot].rate;
    w_cpy(h.name,takes[slot].name,sizeof h.name);
    n=clip_bytes(h.frames);h.crc=clip_crc(audio,n);h.head_crc=clip_crc(&h,sizeof h-4u);
    off=take_flash[slot][bank];
    stored=plat_data(off);
    if(!stored) return TAKE_UNAVAILABLE;
    for(i=0;i<sizeof h+n;i+=4096u)
        if(plat_data_erase(off+i)) return TAKE_ERASE_FAILED;
    for(i=0;i<n;) {
        unsigned address=off+sizeof h+i;
        unsigned chunk=256u-(address&255u);
        if(chunk>n-i) chunk=n-i;
        if(plat_data_write(address,audio+i,chunk)) return TAKE_WRITE_FAILED;
        i+=chunk;
    }
    /* Keep the previous take live until the new audio is readable from flash.
     * The header is the commit record and goes down only after this check. */
    if(memcmp(stored+sizeof h,audio,n)) return TAKE_VERIFY_FAILED;
    if(plat_data_write(off,&h,sizeof h)) return TAKE_WRITE_FAILED;
    written=mosaic_take_at(slot,bank);
    if(!written || written->seq!=seq) return TAKE_VERIFY_FAILED;
    if(keep_voice) {
        /* Keep the same audio and decoder state in the running mix. */
        uint32_t key=plat_lock();
        RadioVoice *voice=&radio_voices[slot];
        if(voice->serial==takes[slot].serial) voice->serial=written->seq;
        takes[slot].data=(const uint8_t *)written+sizeof *written;
        takes[slot].serial=written->seq;
        plat_unlock(key);
    } else mosaic_from_flash(slot,written);
    if(slot==radio_ram_slot) radio_ram_slot=RADIO_SLOTS;
    return 0;
}
static int mosaic_spill(void)
{
    unsigned slot=radio_ram_slot;
    if(slot>=RADIO_SLOTS || !takes[slot].frames || takes[slot].data!=sam_data) return 0;
    return mosaic_spill_slot(slot,0);
}
/* Full MIX captures borrow the canvas tail until the selected take can
 * safely be replaced. The front stays available for a small REC indicator. */
enum { MIX_REC_PIXELS=CV_MAX-MIX_TAKE_BYTES/sizeof *cv_px };
_Static_assert(MIX_REC_PIXELS>=38u*15u,"MIX recording indicator must fit in the canvas");
static uint8_t *mosaic_canvas_capture(void)
{
    return (uint8_t *)(cv_px+MIX_REC_PIXELS);
}
static int mosaic_resample_make_room(unsigned target,uint8_t **capture)
{
    unsigned slot=radio_ram_slot;
    if(slot>=RADIO_SLOTS || !takes[slot].frames || takes[slot].data!=sam_data) return 0;
    uint8_t *reserve=mosaic_mix_reserve();
    if(!reserve) return mosaic_spill_slot(slot,1);
    if(mosaic_mix_reserve_slot(reserve)<RADIO_SLOTS) {
        reserve=mix_take_spare;
        if(mosaic_mix_reserve_slot(reserve)<RADIO_SLOTS) {
            /* The three playable tracks already own the three RAM banks.
             * A distinct fourth take is possible only through legacy import. */
            const uint8_t *old=takes[target].data;
            if(old!=sam_data && old!=mosaic_mix_reserve() && old!=mix_take_spare)
                return mosaic_spill_slot(slot,1);
            lcd_sync();
            cv_home_geometry_valid=0;
            cv_pixel_limit=MIX_REC_PIXELS;
            *capture=mosaic_canvas_capture();
            return 0;
        }
    }

    /* A pending take remains playable while the sampler records into sam_data. */
    memcpy(reserve,sam_data,clip_bytes(takes[slot].frames));
    uint32_t key=plat_lock();
    takes[slot].data=reserve;
    radio_ram_slot=RADIO_SLOTS;
    plat_unlock(key);
    return 0;
}
static const char *const mosaic_demo_names[]={"Berlin / fondo","Buenos Aires / aire","Tokyo / pulsos","Berlin / ecos"};

static void mosaic_reset_scene(const RadioScene *saved,int boot)
{
    unsigned i;
    radio_pattern=0;
    radio_memory->orbit_cursor=0;
    radio_memory->sequence_radio_focus=radio_memory->solo_mask=radio_memory->radio_gate_closed=radio_memory->pattern_paused=0;
    for(unsigned i=0;i<RADIO_TRACKS;i++) radio_memory->arp[i].notes=0;
    radio_memory->arp_key_slot=RADIO_TRACKS;
    radio_memory->plate_frozen=0;
    memset(radio_memory->radio_insert,0,sizeof radio_memory->radio_insert);
    for(i=0;i<RADIO_SLOTS;i++) mosaic_stretch_cancel(i);
    uint32_t morph_lock=plat_lock();
    memset(morph_time,0,sizeof morph_time);
    memset(morph_offsets,0,sizeof morph_offsets);
    radio_memory->morph_ready=0;
    memset(radio_voices,0,sizeof radio_voices);
    if(saved) mosaic=*saved;
    else {
        /* Preserve the bank references across NEW, even if later REC spills to flash. */
        uint32_t seq[RADIO_SLOTS];
        uint8_t fav=mosaic.live_favs,autoplay=mosaic.autoplay;
        memcpy(seq,mosaic.seq,sizeof seq);
        mosaic_defaults();
        memcpy(mosaic.seq,seq,sizeof seq);
        mosaic.live_favs=fav;
        mosaic.autoplay=autoplay;
        radio_memory->radio_focus=0;
        for(i=0;i<RADIO_TRACKS;i++) radio_memory->arp[i]=(MosaicArp){.rate=1,.gate=60};
    }
    plat_unlock(morph_lock);
    memset(takes,0,sizeof takes);radio_ram_slot=RADIO_SLOTS;
    if(!boot) {
        uint32_t key=plat_lock();
        memset(&radio_memory->echo,0,sizeof radio_memory->echo);
        plate_reset(&radio_memory->plate);
        plat_unlock(key);
    }
}

static int mosaic_scene_load(int boot)
{
    RadioScene saved={0};
    const RadioTake *samples[RADIO_SLOTS];
    unsigned i;
    int n=plat_store_load(OBJ_SCENE,&saved,sizeof saved);
    if((n!=(int)sizeof saved && n!=STEP_SCENE_BYTES && n!=SCALE_SCENE_BYTES && n!=PITCH_SCENE_BYTES && n!=ORBIT_SCENE_BYTES && n!=RADIO_FX_SCENE_BYTES && n!=LEGACY_SCENE_BYTES && n!=DELAY_SCENE_BYTES &&
        n!=MIX_SCENE_BYTES && n!=REVERB_SCENE_BYTES && n!=DRIVE_SCENE_BYTES && n!=LOFI_SCENE_BYTES &&
        n!=FX_SEND_SCENE_BYTES && n!=RADIO_SEND_SCENE_BYTES && n!=MOD_SCENE_BYTES && n!=ROUTED_SCENE_BYTES && n!=SHARED_MORPH_SCENE_BYTES && n!=INDEPENDENT_SCENE_BYTES) ||
       saved.magic!=SCENE_MAGIC || saved.bpm<40 || saved.bpm>240 ||
       saved.slot>=RADIO_SLOTS || saved.autoplay>1 || saved.live_favs>LIVE_FAV_MASK) return -1;
    for(i=0;i<RADIO_SLOTS;i++) {
        const RadioTake *h=0;
        if(!mosaic_layer_valid(&saved.layer[i])) return -1;
        if(saved.seq[i] && saved.seq[i]!=DEMO_SERIAL+i) {
            h=mosaic_take_at(i,0);
            if(!h || h->seq!=saved.seq[i]) h=mosaic_take_at(i,1);
            if(!h || h->seq!=saved.seq[i]) return -1;
        }
        samples[i]=h;
    }
    if(n==LEGACY_SCENE_BYTES) {
        saved.echo=echo_defaults;
        mosaic_echo_from_layer(&saved.echo,&saved.layer[saved.slot]);
    } else if(!mosaic_echo_valid(&saved.echo)) return -1;
    if(n<MIX_SCENE_BYTES) saved.input=radio_input_defaults;
    else if(!mosaic_input_mix_valid(&saved.input)) return -1;
    if(n<REVERB_SCENE_BYTES) saved.plate_shift=plate_shift_defaults;
    else if(!plate_shift_valid(&saved.plate_shift)) return -1;
    for(i=0;i<RADIO_TRACKS;i++) {
        if(n<SHARED_MORPH_SCENE_BYTES) saved.morph_routes[i]=mosaic_morph_defaults(&saved.layer[i]);
        else if(!mosaic_morph_routes_valid(&saved.morph_routes[i],n>PITCH_SCENE_BYTES)) return -1;
        if(n<INDEPENDENT_SCENE_BYTES)
            memset(saved.morph_timing[i].seconds,saved.layer[i].seconds,MORPH_COUNT);
        if(!mosaic_morph_timing_valid(&saved.morph_timing[i])) return -1;
    }
    if(n<FX_SEND_SCENE_BYTES) memset(saved.fx_send,100,sizeof saved.fx_send);
    else for(i=0;i<=RADIO_INPUT;i++) if(saved.fx_send[i]>100) return -1;
    if(n<RADIO_SEND_SCENE_BYTES) saved.radio_sends=(RadioBusSends){0};
    else if(!mosaic_radio_sends_valid(&saved.radio_sends)) return -1;
    if(n<RADIO_FX_SCENE_BYTES) mosaic_radio_fx_defaults(&saved);
    else if(!mosaic_layer_valid(&saved.radio_fx.layer) ||
            !mosaic_morph_routes_valid(&saved.radio_fx.routes,0) ||
            !mosaic_morph_timing_valid(&saved.radio_fx.timing)) return -1;
    if(n<ORBIT_SCENE_BYTES) saved.orbit=orbit_defaults;
    else if(!mosaic_orbit_valid(&saved.orbit)) return -1;
    for(i=0;i<RADIO_TRACKS;i++) {
        if(saved.stretch_pitch[i].notes < -ST_NOTE_LIMIT || saved.stretch_pitch[i].notes > ST_NOTE_LIMIT ||
           saved.stretch_pitch[i].cents < -ST_CENT_LIMIT || saved.stretch_pitch[i].cents > ST_CENT_LIMIT)
            return -1;
        if(saved.stretch_pitch[i].tune < -CLIP_TUNE_LIMIT || saved.stretch_pitch[i].tune > CLIP_TUNE_LIMIT)
            saved.stretch_pitch[i].tune=0;
        if(n<=PITCH_SCENE_BYTES) saved.fine_morph[i].seconds=saved.layer[i].seconds;
        if(saved.fine_morph[i].seconds<2 || saved.fine_morph[i].seconds>120 ||
           saved.fine_morph[i].curve>=MORPH_CURVES) return -1;
        for(unsigned side=0;side<2;side++)
            if(saved.fine_morph[i].point[side] < -ST_CENT_LIMIT ||
               saved.fine_morph[i].point[side] > ST_CENT_LIMIT) return -1;
    }
    for(i=0;i<SCALE_PAGES;i++)
        if(n<=SCALE_SCENE_BYTES || saved.scale[i]>=SCALE_COUNT) saved.scale[i]=0;
    for(i=0;i<RADIO_TRACKS*RADIO_STEPS;i++) {
        StepParam *p=&saved.step[0][0]+i;
        if(p->skip>STEP_SKIP_MAX || p->repeat>STEP_REPEAT_MAX || p->gate>STEP_GATE_FULL || p->random>STEP_RANDOM_MAX)
            *p=(StepParam){0};
    }
    if(n<STEP_SCENE_BYTES) {
        saved.step_order=0;
        memset(saved.step_short,0,sizeof saved.step_short);
    }
    saved.full_length&=17u*((1u<<RADIO_TRACKS)-1u);
    memset(saved.retired_effects,0,sizeof saved.retired_effects);
    memset(saved.radio_fx.retired_effects,0,sizeof saved.radio_fx.retired_effects);
    /* The former padding byte is zero in old scenes. Keep their explicit trims. */
    if(!(saved.manual_gain&128u)) {
        saved.manual_gain=0;
        for(i=0;i<RADIO_TRACKS;i++) if(saved.layer[i].clip_trim) saved.manual_gain|=1u<<i;
    }
    saved.fx_bypass=n<RADIO_SEND_SCENE_BYTES?0:(uint8_t)(saved.fx_bypass&15u);
    memset(saved.legacy_mod,0,sizeof saved.legacy_mod);
    memset(saved.radio_fx.legacy_mod,0,sizeof saved.radio_fx.legacy_mod);
    saved.mod_reserved=0;
    memset(saved.morph_timing_reserved,0,sizeof saved.morph_timing_reserved);
    if(saved.slot>=RADIO_TRACKS) saved.slot=RADIO_TRACKS-1;
    if(!plate_config_valid(saved.plate_config)) saved.plate_config=0;
    mosaic_reset_scene(&saved,boot);
    for(i=0;i<RADIO_SLOTS;i++) {
        if(samples[i]) mosaic_from_flash(i,samples[i]);
        else if(saved.seq[i]==DEMO_SERIAL+i) mosaic_publish(i,0,16000,1,mosaic_demo_names[i],saved.seq[i],0);
    }
    return 0;
}
static int mosaic_step_edited(const StepParam *p) { return p->skip || p->repeat || p->gate || p->random; }
static int mosaic_scene_save(void)
{
    unsigned i;
    RadioScene saved;
    if(volatile_take_bank ||
       mosaic_spill_slot(mosaic_mix_reserve_slot(mosaic_mix_reserve()),0) ||
       mosaic_spill_slot(mosaic_mix_reserve_slot(mix_take_spare),0) || mosaic_spill()) return -1;
    saved=mosaic;
    saved.manual_gain|=128u;
    for(i=0;i<RADIO_SLOTS;i++) saved.seq[i]=takes[i].frames?takes[i].serial:0;
    /* Without step parameters the scene keeps the size that earlier versions load. */
    unsigned size=STEP_SCENE_BYTES;
    for(i=0;i<RADIO_TRACKS*RADIO_STEPS;i++) {
        StepParam *p=&saved.step[0][0]+i;
        if(!saved.layer[i/RADIO_STEPS].hits[i%RADIO_STEPS]) *p=(StepParam){0};   /* Left behind by a removed step */
        if(mosaic_step_edited(p)) size=sizeof saved;
    }
    if(plat_store_save(OBJ_SCENE,&saved,size)) return -1;
    memcpy(mosaic.seq,saved.seq,sizeof saved.seq);
    return 0;
}
static void mosaic_init(void)
{
    unsigned i;
    sam_capture_frames=volatile_take_bank?RADIO_VOLATILE_TAKE:RADIO_TAKE;
    memset(radio_memory,0,sizeof *radio_memory);
    radio_memory->ap_fade=LOOP_FADE_DEFAULT;
    for(i=0;i<STRETCH_ENGINES;i++) stretch_owner[i]=RADIO_SLOTS;
    stretch_rendering=0;
    memcpy(stretch_sine_ram,stretch_sine,sizeof stretch_sine_ram);
    memcpy(clip_adpcm_steps,sam_steps,sizeof clip_adpcm_steps);
    memcpy(clip_adpcm_adjust,sam_adjust,sizeof clip_adpcm_adjust);
    stretch_quality=ST_AUTO;stretch_fft_ticks=stretch_read_ticks=0;
    mosaic_stretch_probe_reset();
    memset(stretch_ratios,1,sizeof stretch_ratios);
    memset(stretch_last_underruns,0,sizeof stretch_last_underruns);
    stretch_test_mask=0;stretch_test_slot=RADIO_SLOTS;
    mosaic_defaults();
    radio_memory->chop=(RadioChop){.gain=1};
    radio_memory->punch=(RadioPunch){0};
    mosaic_dial_defaults(&radio_memory->dial);
    radio_memory->plate_frozen=0;
    memset(takes,0,sizeof takes);memset(radio_voices,0,sizeof radio_voices);
    memset(morph_time,0,sizeof morph_time);
    memset(morph_offsets,0,sizeof morph_offsets);
    radio_ram_slot=RADIO_SLOTS;radio_recording=radio_capture_done=radio_demo_on=radio_demo=radio_pattern=radio_usb=0;
    radio_resampling=0;
    radio_monitor=1;monitor_amp=.50f;monitor_pan=0;
    radio_memory->radio_gate_gain=1;
    radio_memory->monitor_fx=radio_memory->monitor_fx_target=(mosaic.fx_bypass&(1u<<RADIO_INPUT))?0:mosaic.fx_send[RADIO_INPUT]*.01f;
    delay_tick=0;radio_capture_serial=0x80000000u;
    delay_pcm=sam_data?(int8_t *)sam_data+clip_bytes(RADIO_TAKE):0;

    if(!plate_pcm) plate_pcm=malloc(PLATE_BYTES);
    plate_reset(&radio_memory->plate);
    radio_rng=0x52414449u;
    if(!mosaic_scene_load(1)) return;
    if(sam_state==SAM_READY && sam_len>=64) {
        unsigned limit=(16000u>>sam_rate_shift)*4u;
        radio_ram_slot=0;
        if(limit>RADIO_TAKE) limit=RADIO_TAKE;
        mosaic_publish(0,sam_data,sam_len>limit?limit:sam_len,sam_rate_shift,"Previous clip",++radio_capture_serial,0);
        mosaic.layer[0].in=sam_start;mosaic.layer[0].out=sam_end;
    }
    for(i=0;i<RADIO_SLOTS;i++) morph_time[i]=0;
}
static void mosaic_close_capture(int audition)
{
    radio_capture_done=audition?1:-1;
    sam_finish();
}
static int mosaic_record(unsigned slot)
{
    int result;
    if(!sam_data || radio_memory->usb_receiving) return TAKE_UNAVAILABLE;
    radio_memory->replace_frames=0;
    uint8_t *capture=sam_data;
    if(!radio_resampling && slot<RADIO_TRACKS && slot==radio_ram_slot && takes[slot].data==sam_data && takes[slot].frames) {
        /* Hide the clip from retriggers. A rejected capture (<64 frames)
         * can only overwrite the first ADPCM block. */
        uint32_t key=plat_lock();
        radio_voices[slot].kind=0;
        radio_memory->replace_frames=takes[slot].frames;
        takes[slot].frames=0;
        memcpy(radio_memory->replace_block,sam_data,SAM_BLOCK);
        plat_unlock(key);
    } else {
        result=radio_resampling?mosaic_resample_make_room(slot,&capture):mosaic_spill();
        if(result) return result;
        if(!radio_resampling) mosaic_stop(slot);
    }
    if(capture==sam_data) radio_ram_slot=(uint8_t)slot;
    radio_memory->capture_slot=(uint8_t)slot;
    radio_recording=1;radio_capture_done=0;
    sam_quality=0;sam_layer=sam_dubbing=0;
    sam_record(capture);
#ifdef PLAT_HOST
    if(restart_demo_at_capture) {
        demo_frame=0;
        restart_demo_at_capture=0;
    }
#endif
    return 0;
}
static unsigned mosaic_bound(unsigned frames,unsigned trim) {return frames*trim/127u;}
static int16_t mosaic_demo_sample(unsigned channel,unsigned pos,unsigned rate)
{
    static const unsigned roots[]={110u,82u,147u};
    uint32_t phase=pos*(32768u*roots[channel]/rate);
    unsigned beat=(pos*64u/rate)%64u;
    unsigned edge=pos%(8u*rate);
    int wave=demo_triangle(phase)*(20+(int)(63u-beat)/2)+demo_triangle(phase*3u)*(int)(63u-beat)/4+
        demo_triangle(phase*3u/2u)*10;
    if(edge>4u*rate) edge=8u*rate-edge;
    if(edge<128u) wave=wave*(int)edge/128;
    return (int16_t)wave;
}
static void mosaic_decode(const RadioClip *clip,int16_t *pcm,unsigned first,unsigned count)
{
    unsigned i;
    if(clip->data) {
        const uint8_t *b=clip->data+(first/64u)*SAM_BLOCK;
        int pred=(int16_t)(b[0]|(unsigned)b[1]<<8), step=b[2];
        unsigned offset=first%64u;
        for(i=0;i<offset;i++) sam_decode((b[4+i/2]>>(4*(i&1u)))&15u,&pred,&step);
        for(i=offset;i<offset+count;i++) pcm[i-offset]=(int16_t)sam_decode((b[4+i/2]>>(4*(i&1u)))&15u,&pred,&step);
    } else {
        unsigned d=clip->serial-DEMO_SERIAL;
        if(d==3u) first+=16000u;
        for(i=0;i<count;i++) pcm[i]=mosaic_demo_sample(d==3u?0u:d,first+i,8000u);
    }
}
#ifndef PLAT_HOST
__attribute__((section(".ram_text.stretch_adpcm"),noinline))
#endif
static void mosaic_adpcm_decode(int16_t *pcm,const uint8_t *encoded,const int16_t *steps,
                                  const int8_t *adjust)
{
    int pred=(int16_t)(encoded[0]|(unsigned)encoded[1]<<8),index=encoded[2];
    for(unsigned i=0;i<32u;i++) {
        unsigned pair=encoded[i+4u];
        pcm[2u*i]=(int16_t)sam_decode_ima(pair&15u,&pred,&index,steps,adjust);
        pcm[2u*i+1u]=(int16_t)sam_decode_ima(pair>>4,&pred,&index,steps,adjust);
    }
}

static void (*const volatile adpcm_decode_in_ram)(int16_t *,const uint8_t *,const int16_t *,
                                                   const int8_t *)=mosaic_adpcm_decode;

static void mosaic_decode_cache_block(const RadioClip *clip,int16_t *pcm,unsigned block)
{
    if(!clip->data) {
        mosaic_decode(clip,pcm,block*64u,64);
        return;
    }
    uint8_t encoded[SAM_BLOCK];
    memcpy(encoded,clip->data+block*SAM_BLOCK,sizeof encoded);
    adpcm_decode_in_ram(pcm,encoded,clip_adpcm_steps,clip_adpcm_adjust);
}

static void mosaic_cache_block(const RadioClip *clip,RadioCache *cache,unsigned block)
{
    mosaic_decode_cache_block(clip,cache->pcm,block);
    cache->block=(uint16_t)block;
    if((block+1u)*64u<clip->frames) mosaic_decode(clip,&cache->next,(block+1u)*64u,1);
}
static int16_t mosaic_sample(const RadioClip *clip,RadioCache *cache,unsigned index)
{
    unsigned block=index/64u;
    /* Interpolation asks for both sides of a block boundary on consecutive
     * output frames. Keep the decoded first sample of the next block. */
    if(block==(unsigned)cache->block+1u && !(index%64u)) return cache->next;
    if(cache->block!=block) mosaic_cache_block(clip,cache,block);
    return cache->pcm[index%64u];
}
/* Keep the interpolation neighbour in the same 68 bytes. The second
 * half of an ADPCM block ends just before a new predictor header. */
static const int16_t *mosaic_half_pair(const RadioClip *clip,RadioHalfCache *cache,unsigned index)
{
    unsigned block=index/32u;
    if(cache->block!=block) {
        unsigned first=block*32u;
        if(block&1u) {
            mosaic_decode(clip,cache->pcm,first,32);
            if(first+32u<clip->frames) mosaic_decode(clip,cache->pcm+32,first+32u,1);
        } else mosaic_decode(clip,cache->pcm,first,33);
        cache->block=(uint16_t)block;
    }
    return cache->pcm+index%32u;
}
static int16_t mosaic_grain_interpolate(void *context,unsigned grain,uint32_t index,unsigned fraction)
{
    unsigned slot=*(const unsigned *)context;
    RadioVoice *voice=&radio_voices[slot];
    const RadioClip *clip=&takes[slot];
    RadioCache *cache=&voice->cache[grain];
    unsigned frame=voice->first+index, block=frame/64u, offset=frame%64u;
    if(!fraction && block==(unsigned)cache->block+1u && !offset) return cache->next;
    if(cache->block!=block) {
        const RadioCache *ready=0;
        for(unsigned i=0;i<FM1_GRAIN_VOICES;i++) {
            if(voice->cache[i].block==block) {
                ready=&voice->cache[i];
                break;
            }
        }
        if(ready) {
            *cache=*ready;
            grain_blocks_reused++;
        } else {
            mosaic_cache_block(clip,cache,block);
            grain_blocks_decoded++;
        }
    }
    int32_t a=cache->pcm[offset];
    if(!fraction) return (int16_t)a;
    int32_t b=offset==63u?cache->next:cache->pcm[offset+1u];
    return (int16_t)(a+(b-a)*(int32_t)fraction/256);
}
/* Notes out of the engines' range sound in the nearest octave that fits. */
static int mosaic_note_fold(int note)
{
    while(note>ST_NOTE_LIMIT) note-=12;
    while(note<-ST_NOTE_LIMIT) note+=12;
    return note;
}
static float mosaic_tuned(unsigned slot,float stride)
{
    int cents=mosaic.stretch_pitch[slot].tune;
    return cents?stride*fm_exp2f((float)cents/1200.0f):stride;
}
static void mosaic_voice(unsigned slot,unsigned kind,int note,unsigned slice)
{
    if(slot>=RADIO_TRACKS) return;
    const RadioClip *clip=&takes[slot];
    const RadioLayer *layer=&mosaic.layer[slot];
    RadioVoice *v=&radio_voices[slot];
    unsigned first,last,i,span;
    int hit=kind==RADIO_PULSE || kind==RADIO_EUCLID || kind==RADIO_ORBIT;
    int full=hit && ((mosaic.full_length>>slot&1u) || (slice&HIT_FULL)),soft=full || (hit && (slice&HIT_SOFT));
    if(hit) slice&=HIT_SLICE;
    int sliced=layer->slices && slice;
    if(!clip->frames) return;
    first=mosaic_bound(clip->frames,layer->in);
    last=mosaic_bound(clip->frames,layer->out);
    span=last-first;
    if(sliced) {
        slice=(slice-1u)%layer->slices;
        last=first+span*(slice+1u)/layer->slices;
        first+=span*slice/layer->slices;
    }
    if(last<first+2u) return;
    /* A new key can restart a one-shot mid-wave. Carry the last sample
     * through the same short handoff used by sequenced notes. */
    int retrigger=kind==RADIO_DIRECT && v->kind==RADIO_DIRECT;
    float outgoing=(retrigger || soft || kind==RADIO_ORBIT || kind==RADIO_ARP) && v->kind?v->last_sample:0;
    v->delay_send=(uint8_t)mosaic_echo_send(layer);
    v->reverb_send=layer->room;
    v->kind=0;v->first=first;v->last=last;v->sliced=(uint8_t)sliced;
    radio_memory->morph_ready&=(uint8_t)~(1u<<slot);
    v->trim_ramp=0;v->last_sample=0;
    v->velocity=1;v->release=v->midi=0;v->transpose=0;
    if(outgoing) {
        v->trim_from=outgoing;
        v->trim_ramp=RADIO_TRIM_FADE;
    }
    v->fx_send=v->fx_send_target=(mosaic.fx_bypass&(1u<<slot))?0:mosaic.fx_send[slot]*.01f;
    v->insert.active=layer->filter!=0;
    v->loop=sliced || (kind!=RADIO_DIRECT && kind!=RADIO_CLOUD && kind!=RADIO_PULSE && kind!=RADIO_STRETCH)?0u:layer->loop;
    if(full && v->loop!=2) v->loop=0;                /* One pass, whatever LOOP says */
    v->reverse=v->loop==2;
    v->phase=v->reverse?(last-first-1u)<<16:0;
    {
        float stride=mosaic_tuned(slot,mosaic_rate(clip)*(65536.0f/44100.0f));
        v->dry_stride=(uint32_t)stride;
        int pitch=note+(mosaic_sequenced_cloud(kind)?layer->pitch:0);
        if(kind==RADIO_ARP) pitch=mosaic_scale_note(pitch,mosaic.scale[SCALE_ARP]);
        else if(kind==RADIO_ORBIT) pitch=mosaic_scale_note(pitch,mosaic.scale[SCALE_ORBIT]);
        v->stride=(uint32_t)(stride*fm_exp2f((float)(sliced?0:pitch)/12.0f));
        if(kind==RADIO_ORBIT || kind==RADIO_PULSE || (kind==RADIO_EUCLID && mosaic.scale[SCALE_EUCLID])) v->dry_stride=v->stride;
        v->grain_stride=(uint32_t)(stride*fm_exp2f((float)layer->pitch/12.0f));
    }
    v->life=full?(span=last-first,(span<<16)/v->dry_stride):hit?layer->length*441u/10u:0;
    v->elapsed=0;v->gate=1;v->serial=clip->serial;
    for(i=0;i<FM1_GRAIN_VOICES;i++) v->cache[i].block=UINT16_MAX;
    v->dry_cache.block=v->fade_cache.block=UINT16_MAX;
    v->wet_target=(float)mosaic_grain_wet(layer)*.01f;
    v->wet=kind==RADIO_DIRECT || kind==RADIO_ARP?0:v->wet_target;
    fm1_grain_reset(&v->grain,mosaic_rand());
    v->grain_sample=0;
    v->kind=(uint8_t)kind;
}
static void mosaic_preview(unsigned slot,unsigned kind,int note,unsigned slice)
{
    uint32_t key=plat_lock();
    mosaic_voice(slot,kind,note,slice);
    plat_unlock(key);
}

typedef struct { uint32_t position;float sample;uint8_t kind,reverse; } MosaicResume;
static MosaicResume mosaic_resume(unsigned slot)
{
    const RadioClip *clip=&takes[slot];
    const RadioVoice *v=&radio_voices[slot];
    uint32_t key=plat_lock();
    MosaicResume r={0};
    if(v->serial==clip->serial) {
        r.kind=v->kind;
        if(r.kind==RADIO_STRETCH) {
            const MosaicStretch *s=&stretch_buffer[v->stretch_engine];
            unsigned index=stretch_play_index(s);
            r.position=(s->play_first<<16)+(index<<(17u-clip->rate));
            r.reverse=s->loop==2 || (s->loop==3 && s->play_phase>=(int)((s->play_frames-1u)*s->ratio));
        } else if(r.kind==RADIO_DIRECT || r.kind==RADIO_CLOUD) {
            r.position=(v->first<<16)+v->phase;
            r.reverse=v->reverse;
        } else r.kind=0;
        r.sample=v->last_sample;
    }
    plat_unlock(key);
    return r;
}

static void mosaic_fade_handoff(RadioVoice *v,MosaicResume r)
{
    if(!r.kind) return;
    v->trim_from=v->last_sample=r.sample;
    v->trim_ramp=RADIO_TRIM_FADE;
}

static void mosaic_sampler_play(unsigned slot,unsigned kind)
{
    MosaicResume r=mosaic_resume(slot);
    if(r.kind==kind) {mosaic_stop(slot);return;}
    const RadioClip *clip=&takes[slot];
    const RadioLayer *l=&mosaic.layer[slot];
    if(!clip->frames || mosaic_bound(clip->frames,l->out)<mosaic_bound(clip->frames,l->in)+2u) return;
    if(r.kind==RADIO_STRETCH) mosaic_stretch_cancel(slot);
    uint32_t key=plat_lock();
    mosaic_voice(slot,kind,0,0);
    mosaic_set_engine(slot,kind==RADIO_DIRECT?TRACK_CLIP:TRACK_GRAIN);
    RadioVoice *v=&radio_voices[slot];
    if(r.kind) {
        uint32_t first=v->first<<16,last=(v->last-1u)<<16;
        if(r.position<first) r.position=first;
        if(r.position>last) r.position=last;
        v->phase=r.position-first;
        if(v->loop==3) v->reverse=r.reverse;
        v->elapsed=RADIO_TRIM_FADE;
        mosaic_fade_handoff(v,r);
    }
    plat_unlock(key);
}

static void mosaic_preview_trim(unsigned slot)
{
    const RadioClip *clip=&takes[slot];
    const RadioLayer *l=&mosaic.layer[slot];
    RadioVoice *v=&radio_voices[slot];
    unsigned first=mosaic_bound(clip->frames,l->in),last=mosaic_bound(clip->frames,l->out);
    uint32_t key=plat_lock();
    if(v->kind==RADIO_STRETCH && v->serial==clip->serial)
        stretch_buffer[v->stretch_engine].trim_requested=1;
    if((v->kind==RADIO_DIRECT || v->kind==RADIO_CLOUD) && !v->sliced &&
       v->serial==clip->serial && last>=first+2u && (first!=v->first || last!=v->last)) {
        uint32_t absolute=(v->first<<16)+v->phase;
        uint32_t start=first<<16,end=(last-1u)<<16;
        int relocate=absolute<start || absolute>end;
        v->first=first;v->last=last;
        v->phase=relocate?(v->reverse?end-start:0):absolute-start;
        if(relocate || v->kind==RADIO_CLOUD) {
            v->trim_from=v->last_sample;
            v->trim_ramp=RADIO_TRIM_FADE;
            if(v->kind==RADIO_CLOUD) fm1_grain_reset(&v->grain,v->grain.seed);
        }
    }
    plat_unlock(key);
}
typedef struct {
    RadioCache *cache;
    const RadioClip *clip;
    unsigned first, last;
} StretchSource;

static int16_t mosaic_stretch_sample(StretchSource *source,RadioCache *pair,unsigned frame)
{
    unsigned block=frame/64u;
    /* Adjacent blocks take different ways, including during reverse playback. */
    RadioCache *cache=&pair[block&1u];
    if(cache->block!=block) {
        mosaic_decode_cache_block(source->clip,cache->pcm,block);
        cache->block=(uint16_t)block;
    }
    return cache->pcm[frame%64u];
}

static int16_t mosaic_stretch_read(void *context,unsigned index,int blend,unsigned high)
{
    StretchSource *source=context;
    RadioCache *cache=&source->cache[2u*blend];
    if(!high && !source->clip->rate) {
        unsigned frame=source->first+2u*index;
        unsigned prev=frame>source->first?frame-1u:frame;
        unsigned next=frame+1u<source->last?frame+1u:frame;
        int a=mosaic_stretch_sample(source,cache,prev);
        int b=frame==prev?a:mosaic_stretch_sample(source,cache,frame);
        int c=frame==next?b:mosaic_stretch_sample(source,cache,next);
        return (int16_t)((a+2*b+c)>>2);
    }
    unsigned shift=source->clip->rate+high-1u, frame=source->first+(index>>shift);
    int pcm=mosaic_stretch_sample(source,cache,frame);
    unsigned fraction=index&((1u<<shift)-1u);
    if(fraction && frame+1u<source->last) {
        int next=mosaic_stretch_sample(source,cache,frame+1u);
        pcm+=((next-pcm)*(int)fraction)>>shift;
    }
    return (int16_t)pcm;
}

static int mosaic_stretch_start(unsigned slot,MosaicResume r)
{
    if(slot>=RADIO_TRACKS) return 0;
    for(unsigned i=0;i<stretch_capacity;i++) if(stretch_owner[i]==RADIO_SLOTS) {
        const RadioClip *clip=&takes[slot];
        const RadioLayer *layer=&mosaic.layer[slot];
        unsigned first=mosaic_bound(clip->frames,layer->in), last=mosaic_bound(clip->frames,layer->out);
        unsigned fade=fade_ms[layer->fade]*ST_RATE/1000u;
        unsigned frames=((last-first)<<clip->rate)/2u;
        stretch_init(&stretch_buffer[i],first,frames,8u<<stretch_ratios[slot],layer->loop,fade,mosaic_rand(),stretch_quality);
        MosaicStretch *s=&stretch_buffer[i];
        if(r.kind) {
            unsigned frame=r.position>>16;
            unsigned index=frame>first?((frame-first)<<clip->rate)/2u:0;
            s->origin=stretch_phase_at(s,index,r.reverse);
            s->play_phase=s->origin*s->ratio;
            if(!s->loop) s->total=(frames-(unsigned)s->origin)*s->ratio;
        }
        uint32_t key=plat_lock();
        stretch_last_underruns[slot]=0;
        stretch_owner[i]=(uint8_t)slot;
        stretch_queues[slot]=(StretchFifo){.tail=stretch_fifo_tail+i*ST_FIFO_TAIL,
                                         .read_rate=ST_RATE_8,.write_rate=ST_RATE_8};
        mosaic_voice(slot,RADIO_STRETCH,0,0);
        radio_voices[slot].stretch_engine=(uint8_t)i; /* Published with voice kind under the same lock. */
        mosaic_fade_handoff(&radio_voices[slot],r);
        plat_unlock(key);
        return 1;
    }
    return 0;
}

#include "rtd_stretch_auto.h"

static unsigned mosaic_stretch_rate(unsigned slot,unsigned profile)
{
    switch(stretch_quality) {
    case ST_AUTO:return stretch_auto_rate(slot,stretch_auto.step);
    case ST_16K_PAIR:return profile<2u?ST_RATE_16:ST_RATE_4;
    case ST_16K_ALL:
    case ST_16K_ECO:return ST_RATE_16;
    default:return ST_RATE_8;
    }
}

static void mosaic_stretch_trim(unsigned slot,MosaicStretch *s)
{
    RadioVoice *v=&radio_voices[slot];
    const RadioClip *clip=&takes[slot];
    const RadioLayer *l=&mosaic.layer[slot];
    unsigned first=mosaic_bound(clip->frames,l->in),last=mosaic_bound(clip->frames,l->out);
    s->trim_requested=0;
    if(first==v->first && last==v->last) return;
    unsigned frames=((last-first)<<clip->rate)/2u;
    if(frames<2u) return;
    int old_phase=s->origin;
    if(old_phase>=(int)s->period) old_phase=(int)s->period-1;
    unsigned index=old_phase<0?stretch_intro_index(old_phase,s->source_frames-1u,s->fade,s->loop):
        stretch_source_index_at(s,(unsigned)old_phase,0);
    unsigned absolute=v->first+((index*2u)>>clip->rate);
    unsigned reverse=s->loop==3 && old_phase>=(int)s->source_frames-1;
    uint32_t key=plat_lock();
    stretch_window(s,frames,fade_ms[l->fade]*ST_RATE/1000u);
    int phase=reverse?(int)frames-1:0;
    if(absolute>=first && absolute<last) {
        unsigned offset=((absolute-first)<<clip->rate)/2u;
        phase=stretch_phase_at(s,offset,reverse);
    }
    /* Publish the cropped window with the first block that uses it. Keep
     * queued PCM and the overlap from the last block for a smooth seam. */
    v->first=first;v->last=last;
    s->origin=phase;s->trim_at=s->produced;s->trim_phase=phase*s->ratio;
    s->trim_pending=1;s->stage=ST_LOAD;s->refresh=1;
    if(!s->loop) s->total=s->produced+(frames-(unsigned)phase)*s->ratio;
    plat_unlock(key);
}

typedef struct { unsigned first,last,head,kind; } MosaicTransport;
static MosaicTransport mosaic_transport(unsigned slot)
{
    const RadioClip *clip=&takes[slot];
    const RadioVoice *v=&radio_voices[slot];
    uint32_t key=plat_lock();
    MosaicTransport state={v->first,v->last,v->first+(v->phase>>16),v->kind};
    if(state.kind==RADIO_STRETCH) {
        const MosaicStretch *s=&stretch_buffer[v->stretch_engine];
        state.first=s->play_first;
        state.last=state.first+((2u*s->play_frames)>>clip->rate);
        state.head=state.first+((2u*stretch_play_index(s))>>clip->rate);
    }
    plat_unlock(key);
    return state;
}

static int mosaic_stretch_reserve_below(unsigned frames)
{
    for(unsigned i=0;i<stretch_capacity;i++) {
        unsigned slot=stretch_owner[i];
        const MosaicStretch *s=&stretch_buffer[i];
        if(slot<RADIO_SLOTS && radio_voices[slot].kind==RADIO_STRETCH &&
           s->ready && s->stage!=ST_DONE && s->produced-s->consumed<frames)
            return 1;
    }
    return 0;
}

static int mosaic_stretch_low_reserve(void)
{
    return mosaic_stretch_reserve_below(ST_RATE*96u/1000u);
}

static unsigned mosaic_morph(unsigned slot,unsigned parameter);

static int mosaic_stretch_service(void)
{
    unsigned slot=RADIO_SLOTS, profile=0, selected_rate=ST_RATE_8;
    for(unsigned i=0;i<RADIO_TRACKS;i++) profile+=radio_voices[i].kind!=0;
    if(profile) profile--;
    if(stretch_quality==ST_AUTO) stretch_auto_poll();
    unsigned lookahead=profile>=2u && stretch_lookahead?ST_LOOKAHEAD:0u;
    if(stretch_use_fifo_space && stretch_active_tracks==1u) lookahead*=2u;
    uint32_t best=UINT32_MAX;
    MosaicStretch *render=0;
    for(unsigned i=0;i<stretch_capacity;i++) {
        unsigned owner=stretch_owner[i];
        if(owner>=RADIO_SLOTS) continue;
        const RadioVoice *v=&radio_voices[owner];
        if(v->kind!=RADIO_STRETCH || v->serial!=takes[owner].serial) {
            mosaic_stretch_cancel(owner);
            continue;
        }
        MosaicStretch *s=&stretch_buffer[i];
        StretchFifo *queue=&stretch_queues[owner];
        if(s==stretch_rendering) {
            unsigned rate=s->high?ST_RATE_16:s->fft_shift?ST_RATE_4:ST_RATE_8;
            if(s->stage==ST_OUTPUT && s->cursor-s->output_published>=stretch_fifo_room(queue,rate)) return 0;
            render=s;slot=owner;break;
        }
        if(s->trim_requested && !s->trim_pending) mosaic_stretch_trim(owner,s);
        unsigned rate=mosaic_stretch_rate(owner,profile);
        if(queue->pending) rate=queue->write_rate;
        unsigned frames=stretch_block_frames(s,stretch_hop_size(profile,rate,stretch_quality));
        uint32_t available=s->produced-s->consumed;
        /* Give a running lane its deadline ahead of an unprimed lane. */
        uint32_t priority=available+(!s->ready?ST_HOP:0);
        /* FIFO words track the actual space even while two rates coexist.
         * Low-rate audio can also use the ring's already allocated tail. */
        unsigned room=stretch_fifo_room(queue,rate);
        if(!stretch_use_fifo_space) {
            unsigned capacity=rate==ST_RATE_16?ST_FIFO_WORDS/2u:ST_FIFO;
            if(available+frames>capacity+lookahead) continue;
        }
        if(s->stage!=ST_DONE && frames<=room+lookahead && priority<best) {
            best=priority;render=s;slot=owner;selected_rate=rate;
        }
    }
    if(render) {
        uint32_t started=plat_ticks24();
        if(!stretch_rendering) {
            int cents=mosaic_note_fold(mosaic.stretch_pitch[slot].notes+radio_voices[slot].transpose)*100+(int)mosaic_morph(slot,MORPH_FINE)-ST_CENT_LIMIT;
            stretch_begin_block(render,profile,stretch_quality,selected_rate,cents);
            stretch_rendering=render;
            /* Exclude the initial prefill from the deadline measurements. */
            stretch_probe_slot=render->ready?slot:RADIO_SLOTS;
            stretch_probe_lead=render->produced-render->consumed;
            stretch_probe_begin=stretch_stage_last=started;stretch_probe_work=0;
        }
        RadioVoice *v=&radio_voices[slot];
        StretchSource source={&v->cache[0],&takes[slot],v->first,v->last};
        uint32_t produced=render->produced;
        uint32_t *ticks=render->stage==ST_LOAD?&stretch_read_ticks:
            render->stage==ST_FORWARD || render->stage==ST_INVERSE?&stretch_fft_ticks:0;
        unsigned stage=render->stage;
        stretch_work(render,stretch_bins,mosaic_stretch_read,&source,&stretch_queues[slot],stretch_publish_early);
        unsigned slices=1, limit=1;
        if(stretch_batch_fft==3u && !render->high && !render->fft_shift && stage<ST_OUTPUT) limit=3;
        else if(stretch_batch_fft && ((render->fft_shift && stage==ST_INVERSE) ||
            (!render->high && stretch_batch_fft>=2u && (stage==ST_FORWARD || stage==ST_INVERSE)))) limit=2;
        /* Complete more of the current stage while decoded radio audio
         * covers it. Let the mixer see output slices as soon as they land. */
        uint32_t budget=(limit==3u?1200u:800u)*PLAT_TICKS_PER_US;
        while(slices<limit && render->stage==stage && plat_ticks24()-started<budget && stretch_fft_can_batch()) {
            stretch_work(render,stretch_bins,mosaic_stretch_read,&source,&stretch_queues[slot],stretch_publish_early);
            slices++;
        }
        stretch_fft_batches+=slices-1u;
        uint32_t ended=plat_ticks24();
        uint32_t elapsed=ended-started;
        stretch_work_ticks+=elapsed;
        if(stretch_probe_slot==slot) {
            stretch_probe_work+=elapsed;
            stretch_stage_ticks[stage]+=elapsed;
            stretch_stage_gaps[stage]+=started-stretch_stage_last;
            stretch_stage_last=ended;
        }
        if(ticks && render->quality==stretch_quality) {
            /* Compare READ to the earlier build's 512-sample slices. */
            uint32_t slice_ticks=elapsed/slices;
            uint32_t scaled=ticks==&stretch_read_ticks?slice_ticks*4u:slice_ticks;
            *ticks=*ticks?*ticks-(*ticks>>4)+scaled:scaled<<4;
        }
        if(render->produced!=produced && render->stage!=ST_OUTPUT) {
            stretch_rendering=0;
            if(stretch_probe_slot==slot) {
                StretchProbe *probe=&stretch_probes[slot];
                uint32_t total=ended-stretch_probe_begin;
                if(total>(stretch_probe_lead*PLAT_TICKS_PER_US)*(1000000u/ST_RATE)) probe->late_blocks++;
                if(!probe->blocks || stretch_probe_lead<probe->min_start) probe->min_start=stretch_probe_lead;
                if(!probe->blocks || total>probe->longest) {
                    probe->longest=total;
                    probe->work_at_longest=stretch_probe_work;
                    probe->start_at_longest=stretch_probe_lead;
                }
                probe->blocks++;
                stretch_probe_slot=RADIO_SLOTS;
            }
        }
        return 1;
    }
    return 0;
}
static unsigned mosaic_morph_available(unsigned slot)
{
    if(slot==RADIO_INPUT) return MORPH_MASK&~((1u<<MORPH_CUT)-1u);
    unsigned kind=radio_voices[slot].kind;
    int granular=kind?(kind==RADIO_CLOUD || mosaic_sequenced_cloud(kind))
                     :mosaic_slot_engine(slot)==TRACK_GRAIN;
    unsigned shared=MORPH_MASK&~((1u<<MORPH_CUT)-1u);
    if(granular) return MORPH_MASK;
    int stretch=kind?kind==RADIO_STRETCH:mosaic_slot_engine(slot)==TRACK_STRETCH;
    return shared|(stretch?MORPH_FINE_MASK:0);
}

static unsigned mosaic_morph_selected(unsigned slot)
{
    const MorphRoutes *routes=mosaic_fx_routes(slot);
    unsigned options=mosaic_morph_available(slot);
    if(options&(1u<<routes->selected)) return routes->selected;
    for(unsigned dest=0;dest<MORPH_DEST_COUNT;dest++)
        if(options&(1u<<dest)) return dest;
    return MORPH_PAN;
}

static unsigned mosaic_morph_phase(unsigned slot,unsigned dest)
{
    uint32_t duration=*mosaic_morph_seconds(slot,dest)*44100u;
    uint32_t elapsed=morph_time[slot]-morph_offsets[slot][dest];
    if(elapsed>=duration) elapsed%=duration;
    return elapsed*512u/duration;
}

static unsigned mosaic_morph_weight(unsigned phase)
{
    return phase>255u?511u-phase:phase;
}

static unsigned mosaic_morph_shape(unsigned weight,unsigned curve)
{
    if(curve==MORPH_SMOOTH)
        return (weight*weight*(765u-2u*weight)+32512u)/65025u;
    return weight;
}

static unsigned mosaic_morph_amount(unsigned slot,unsigned dest,unsigned phase)
{
    return mosaic_morph_shape(mosaic_morph_weight(phase),*mosaic_morph_curve(slot,dest));
}

static void mosaic_morph_resize(unsigned slot,unsigned dest,unsigned seconds)
{
    uint8_t *timing=mosaic_morph_seconds(slot,dest);
    uint32_t old=*timing;
    uint32_t elapsed=(morph_time[slot]-morph_offsets[slot][dest])%(old*44100u);
    uint32_t next=(elapsed/old)*seconds+(elapsed%old)*seconds/old;
    morph_offsets[slot][dest]=morph_time[slot]-next;
    *timing=(uint8_t)seconds;
}

static unsigned mosaic_morph(unsigned slot,unsigned parameter)
{
    const RadioLayer *l=mosaic_fx_layer(slot);
    if(!l->morph || !(mosaic_fx_routes(slot)->mask&(1u<<parameter)))
        return mosaic_channel_base(slot,parameter);
    unsigned a=mosaic_morph_point(slot,0,parameter), b=mosaic_morph_point(slot,1,parameter);
    if(l->morph==1) return mosaic_morph_side(l)?b:a;
    unsigned weight=mosaic_morph_amount(slot,parameter,mosaic_morph_phase(slot,parameter));
    return ((255u-weight)*a+weight*b)/255u;
}
static unsigned mosaic_morph_live(unsigned slot,unsigned parameter)
{
    if(mosaic_fx_layer(slot)->morph==2 && (radio_memory->morph_ready&(1u<<slot)) &&
       (mosaic_fx_routes(slot)->mask&(1u<<parameter)))
        return (morph_live[slot][parameter]+128u)>>8;
    return mosaic_morph(slot,parameter);
}
static void mosaic_grain_cadence(RadioVoice *v,unsigned density,unsigned interval)
{
    unsigned previous=v->param.density,shift=v->param.interval_shift;
    if(v->grain.wait && previous && (interval!=shift || (interval && density!=previous))) {
        /* Retain the fraction of this interval already elapsed when the
         * knob moves. An active grain keeps its own duration and pitch. */
        uint32_t wait=v->grain.wait;
        if(interval<shift) wait>>=shift-interval;
        wait=wait*previous/density;
        if(interval>shift) wait<<=interval-shift;
        v->grain.wait=wait?wait:1u;
    }
    v->param.density=(uint16_t)density;
    v->param.interval_shift=(uint8_t)interval;
}
static void mosaic_morph_block(unsigned slot,const RadioLayer *l)
{
    unsigned bit=1u<<slot;
    if(l->morph==2) {
        unsigned mask=mosaic_fx_routes(slot)->mask&mosaic_morph_available(slot);
        for(unsigned i=0;i<MORPH_COUNT;i++) {
            if(!(mask&(1u<<i))) continue;
            uint32_t duration=mosaic_fx_timing(slot)->seconds[i]*44100u;
            uint32_t elapsed=morph_time[slot]-morph_offsets[slot][i];
            if(elapsed>=duration) {
                elapsed%=duration;
                morph_offsets[slot][i]=morph_time[slot]-elapsed;
            }
            unsigned weight=mosaic_morph_amount(slot,i,elapsed*512u/duration);
            uint16_t *value=&morph_live[slot][i];
            int target=(255u-weight)*(mosaic_morph_point(slot,0,i))+weight*(mosaic_morph_point(slot,1,i));
            if(radio_memory->morph_ready&bit) {
                int delta=target-*value;
                *value=(uint16_t)(*value+(delta>0?(delta+31)/32:(delta-31)/32));
            } else *value=(uint16_t)target;
        }
        radio_memory->morph_ready|=(uint8_t)bit;
    } else radio_memory->morph_ready&=(uint8_t)~bit;
}

static void mosaic_insert_configure(MosaicInsert *v,const RadioLayer *l,unsigned cutoff)
{
    if(l->filter) {
        v->filter_f=fm_sinf(FM_PI*mosaic_hz(cutoff)/44100.0f);
        v->filter_q=1.25f-(float)l->res*.0078f;
    }
}

static void mosaic_block(void)
{
    unsigned slot, active=0;
    mosaic_dial_block(&radio_memory->dial);
    ef_echo_configure(&radio_memory->echo,&mosaic.echo,mosaic_tempo());
    plate_configure_shift(&radio_memory->plate,&mosaic.plate_shift);
    radio_memory->monitor_fx_target=(mosaic.fx_bypass&(1u<<RADIO_INPUT))?0:mosaic.fx_send[RADIO_INPUT]*.01f;
    int muted=mosaic_radio_muted();
    int send_open=!muted && !(radio_recording && radio_usb);
    radio_memory->arp_active=0;
    RadioLayer *input=mosaic_fx_layer(RADIO_INPUT);
    mosaic_morph_block(RADIO_INPUT,input);
    radio_memory->radio_level_target=muted?0:mosaic_morph_live(RADIO_INPUT,MORPH_LEVEL)*.005f;
    radio_memory->radio_pan_target=((int)mosaic_morph_live(RADIO_INPUT,MORPH_PAN)-100)*.01f;
    unsigned cutoff=mosaic_morph_live(RADIO_INPUT,MORPH_CUT);
    unsigned inserts=0;
    for(unsigned side=0;side<2;side++) {
        MosaicInsert *insert=&radio_memory->radio_insert[side];
        mosaic_insert_configure(insert,input,cutoff);
        insert->active=input->filter!=0;
        inserts|=insert->active;
    }
    radio_memory->radio_insert_active=(uint8_t)inserts;
    radio_memory->radio_delay_target=send_open?mosaic_morph_live(RADIO_INPUT,MORPH_DELAY)*.0075f:0;
    radio_memory->radio_reverb_target=send_open?mosaic_morph_live(RADIO_INPUT,MORPH_REVERB)*.0060f:0;
    for(slot=0;slot<RADIO_TRACKS;slot++) {
        RadioLayer *l=&mosaic.layer[slot];
        RadioVoice *v=&radio_voices[slot];
        active+=v->kind!=0;
        if(radio_memory->arp[slot].notes) radio_memory->arp_active=1;
        v->fx_send_target=(mosaic.fx_bypass&(1u<<slot))?0:mosaic.fx_send[slot]*.01f;
        unsigned bit=1u<<slot;
        if(!v->kind && !(radio_pattern && takes[slot].frames)) {
            radio_memory->morph_ready&=(uint8_t)~bit;
            continue;
        }
        mosaic_morph_block(slot,l);
        v->clip_gain=fm_exp2f((float)mosaic_clip_db(l->clip_trim)*.1660964f);
        v->gain=l->mute || mosaic_solo_excludes(slot)?0:mosaic_morph_live(slot,MORPH_LEVEL)*.01f*v->clip_gain;
        v->pan=((int)mosaic_morph_live(slot,MORPH_PAN)-100)*.01f;
        v->delay_send=(uint8_t)mosaic_morph_live(slot,MORPH_DELAY);
        v->reverb_send=(uint8_t)mosaic_morph_live(slot,MORPH_REVERB);
        mosaic_insert_configure(&v->insert,l,mosaic_morph_live(slot,MORPH_CUT));
        v->insert.active=l->filter!=0;
        if(!radio_pattern && (v->kind==RADIO_STRETCH || (v->kind==RADIO_DIRECT && !v->wet))) continue;
        v->param.sample_rate=44100;
        v->param.source_length=v->last-v->first;
        unsigned position=mosaic_morph_live(slot,0);
        v->param.center_q16=(uint16_t)(position*516u);
        v->param.size_ms=(uint16_t)(10u+mosaic_morph_live(slot,1)*230u/127u);
        mosaic_grain_cadence(v,4u+mosaic_morph_live(slot,2)*76u/127u,mosaic_grain_interval(l));
        v->param.spread_q16=(uint16_t)(mosaic_morph_live(slot,3)*516u);
        v->param.freeze=l->grain_scan&1u;
        v->param.scan_rate=grain_rates[mosaic_scan_index(l)];
        v->grain_offset=((int32_t)position-GRAIN_CENTER_DEFAULT)*516;
        v->wet_target=(float)mosaic_grain_wet(l)*.01f;
        v->param.step_q16=v->stride;
    }
    stretch_active_tracks=(uint8_t)active;
}
static unsigned mosaic_orbit_particle(OrbitMotion *motion,unsigned length)
{
    uint8_t notes[RADIO_STEPS];
    unsigned count=0;
    for(unsigned i=0;i<length;i++)
        if(mosaic.orbit.notes[i]) notes[count++]=mosaic.orbit.notes[i];
    if(!count) return 0;
    uint32_t rng=motion->rng;
    rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
    motion->rng=rng;
    return notes[rng%count];
}

/* Each track follows one sequencer. All of them count from the same start. */
enum { SEQ_STEPS, SEQ_CONT, SEQ_EUCLID, SEQ_ORBIT };
static unsigned mosaic_sequencer(unsigned channel)
{
    return channel<RADIO_TRACKS && (mosaic.full_length>>(channel+4u)&1u)?(unsigned)SEQ_ORBIT:mosaic_fx_layer(channel)->mode;
}
static int mosaic_channel_running(unsigned channel)
{
    return radio_pattern && !(radio_memory->pattern_paused>>channel&1u);
}

static void mosaic_orbit_clock(void)
{
    const OrbitPhrase *phrase=&mosaic.orbit;
    unsigned length=phrase->length;
    uint32_t next=UINT32_MAX;
    /* Each head keeps its own deadline. Jump to the earliest one so the
     * audio loop only counts down a single timer between note events. */
    for(unsigned slot=0;slot<RADIO_TRACKS;slot++) {
        OrbitMotion *motion=&radio_memory->orbit_motion[slot];
        const OrbitHead *head=&phrase->head[slot];
        if(!motion->wait) {
            unsigned step=motion->next%length;
            unsigned note=phrase->notes[step];
            motion->played=(uint8_t)step;
            if(head->direction>=ORBIT_BOUNCE) {
                if(head->direction==ORBIT_PARTICLE)
                    note=step==0 || step==length-1u?mosaic_orbit_particle(motion,length):0;
                if(step==0) motion->reverse=0;
                else if(step==length-1u) motion->reverse=1;
            } else motion->reverse=head->direction==ORBIT_REVERSE;
            motion->next=(uint8_t)((step+(motion->reverse?length-1u:1u))%length);
            unsigned swing=motion->long_step?100u-phrase->swing:100u+phrase->swing;
            motion->long_step^=1u;
            /* From the same step as the grids, carrying the rest, so they never drift apart. */
            uint32_t wait=radio_memory->step_unit*orbit_periods[head->rate]*swing+motion->rest;
            motion->wait=wait/400u;motion->rest=wait%400u;
            if(note && head->enabled && mosaic_sequencer(slot)==SEQ_ORBIT && mosaic_channel_running(slot) &&
               !radio_memory->arp[slot].notes && radio_voices[slot].kind!=RADIO_STRETCH)
                mosaic_voice(slot,RADIO_ORBIT,(int)note-8+head->transpose,0);
        }
        if(motion->wait<next) next=motion->wait;
    }
    for(unsigned slot=0;slot<RADIO_TRACKS;slot++) radio_memory->orbit_motion[slot].wait-=next;
    radio_memory->orbit_pos=next-1u;
}

static int mosaic_euclid_pulse(const RadioLayer *layer,unsigned step)
{
    unsigned phase=(step+layer->steps-layer->rotation)%layer->steps;
    return layer->pulses && (phase*layer->pulses)%layer->steps<layer->pulses;
}

enum { STEP_FORWARD, STEP_REVERSE, STEP_BOUNCE, STEP_RANDOM, STEP_ORDERS };
static unsigned mosaic_step_length(unsigned channel) { return RADIO_STEPS-(mosaic.step_short[channel/2u]>>(channel%2u*4u)&15u); }
static unsigned mosaic_step_order(unsigned channel) { return mosaic.step_order>>(channel*2u)&3u; }
static int mosaic_steps_running(unsigned channel)
{
    return mosaic_channel_running(channel) && mosaic_sequencer(channel)==SEQ_STEPS;
}
/* Every row counts from the same clock, so one that starts later falls in place. */
static void mosaic_step_advance(unsigned channel)
{
    unsigned length=mosaic_step_length(channel),order=mosaic_step_order(channel),step=pattern_step-1u;
    if(order==STEP_RANDOM) step=(mosaic_rand()>>8)%length;
    else if(order==STEP_BOUNCE && length>1u) {
        step%=2u*length-2u;
        if(step>=length) step=2u*length-2u-step;
    } else {
        step%=length;
        if(order==STEP_REVERSE) step=length-1u-step;
    }
    radio_memory->step_tick[channel]=(uint8_t)step;
}
static void mosaic_clock_radio_gate(void)
{
    if(radio_memory->pattern_paused>>RADIO_INPUT&1u) {radio_memory->radio_gate_closed=0;return;}
    const RadioLayer *layer=&mosaic.radio_fx.layer;
    if(layer->mode==2) {
        unsigned step=(pattern_step-1u)%layer->steps;
        radio_memory->radio_gate_closed=!mosaic_euclid_pulse(layer,step) || mosaic_rand()%100u>=layer->chance;
    } else {
        /* An empty STEPS row passes the continuous radio through. */
        int programmed=0;
        for(unsigned i=0;i<RADIO_STEPS;i++) programmed|=layer->hits[i];
        radio_memory->radio_gate_closed=programmed && !layer->hits[radio_memory->step_tick[RADIO_INPUT]];
    }
}

static void mosaic_arp_clock(unsigned slot)
{
    MosaicArp *arp=&radio_memory->arp[slot];
    if(!arp->notes) return;
    if(arp->wait) {arp->wait--;return;}
    uint32_t notes=arp->notes;
    unsigned count=(unsigned)__builtin_popcount(notes);
    unsigned cycle=arp->order==2 && count>1?2u*count-2u:count;
    unsigned index=arp->index;
    if(count==1 && index) return;
    arp->index=(uint8_t)(count==1?1u:(index+1u)%cycle);
    index%=cycle;
    if(arp->order==1) index=count-1u-index;
    else if(index>=count) index=cycle-index;
    while(index--) notes&=notes-1u;
    unsigned interval=(1323000u/mosaic_tempo())>>arp->rate;
    arp->wait=(radio_memory->sync.on?(2u*SYNC_STEP)>>arp->rate:interval)-1u;
    if(!takes[slot].frames || radio_voices[slot].kind==RADIO_STRETCH) return;
    unsigned note=(unsigned)__builtin_ctz(notes);
    mosaic_voice(slot,RADIO_ARP,(int)note-7,0);
    if(radio_voices[slot].kind==RADIO_ARP) {
        arp->sounding=(uint8_t)note;
        radio_voices[slot].life=count==1?0u:interval*arp->gate/100u;
    }
}

/* Any other note of the STEPS scale, up to an octave away. The clip is the root. */
static int mosaic_step_note(void)
{
    unsigned scale=mosaic.scale[SCALE_STEPS];
    int notes=__builtin_popcount(scale_intervals[scale]);
    int degree=(int)((mosaic_rand()>>8)%(unsigned)(2*notes))-notes,octave=0;
    if(degree>=0) degree++;
    if(degree<0) {degree+=notes;octave=-12;}
    else if(degree==notes) {degree=0;octave=12;}
    return octave+(scale?mosaic_scale_degree((unsigned)degree,scale):degree);
}
/* RAND moves a hit to another slice, or to another note of the scale.
 * A repeat only rewinds the voice its step prepared: building it again costs the radio its share of the CPU. */
static void mosaic_step_hit(unsigned slot,StepRepeat *r,int repeat)
{
    const RadioLayer *l=&mosaic.layer[slot];
    RadioVoice *v=&radio_voices[slot];
    unsigned slice=l->slices && r->hit<=8u?r->hit:0;
    float jump=1;
    if(r->random && mosaic_rand()%10u<r->random) {
        if(slice) slice=1u+(mosaic_rand()>>8)%l->slices;
        else jump=fm_exp2f((float)mosaic_step_note()/12.0f);
    }
    int full=r->life==UINT32_MAX;
    if(repeat && !(slice && r->random) && (!v->kind || v->kind==RADIO_PULSE) &&
       v->serial==takes[slot].serial && v->first==r->first && v->last==r->last) {
        v->trim_from=v->kind?v->last_sample:0;
        v->trim_ramp=v->trim_from!=0?RADIO_TRIM_FADE:0;
        v->reverse=v->loop==2;
        v->phase=v->reverse?(v->last-v->first-1u)<<16:0;
        v->elapsed=0;v->velocity=1;v->release=0;
        v->stride=r->stride;
        v->kind=RADIO_PULSE;
    } else {
        mosaic_voice(slot,RADIO_PULSE,0,slice|HIT_SOFT|(full?HIT_FULL:0u));
        if(v->kind!=RADIO_PULSE) return;
        r->first=v->first;r->last=v->last;r->stride=v->stride;
    }
    if(r->life && !full) v->life=r->life;
    if(jump!=1) {
        v->stride=(uint32_t)((float)v->stride*jump);
        if(full) v->life=(uint32_t)((float)v->life/jump);
    }
}
static void mosaic_step_play(unsigned slot)
{
    const RadioLayer *l=&mosaic.layer[slot];
    unsigned tick=radio_memory->step_tick[slot],hit=l->hits[tick];
    const StepParam *p=&mosaic.step[slot][tick];
    if(!mosaic_step_edited(p)) {
        mosaic_voice(slot,RADIO_PULSE,0,l->slices && hit<=8u?hit:0);
        return;
    }
    if(p->skip && mosaic_rand()%10u<p->skip) return;
    unsigned count=p->repeat+1u,every=(pattern_pos+1u)/count,gate=p->gate;
    uint32_t span=661500u/mosaic_tempo()/count,life=0;
    if(gate==STEP_GATE_FULL) life=UINT32_MAX;
    else if(gate) life=span*step_gates[gate]/4u;
    /* A repeat never outlasts its share of the step. */
    if(count>1u) {
        uint32_t limit=l->length*441u/10u;
        if(!gate) life=limit;
        if(life>span) life=span;
    }
    StepRepeat *r=&radio_memory->step_repeat[slot];
    *r=(StepRepeat){.wait=every,.every=every,.life=life,.left=(uint8_t)(count-1u),.hit=(uint8_t)hit,.random=p->random};
    mosaic_step_hit(slot,r,0);
    if(count>1u) radio_memory->step_repeats|=(uint8_t)(1u<<slot);
}
static void mosaic_step_repeat_clock(void)
{
    for(unsigned slot=0;slot<RADIO_TRACKS;slot++) {
        StepRepeat *r=&radio_memory->step_repeat[slot];
        if(!(radio_memory->step_repeats&(1u<<slot)) || --r->wait) continue;
        r->wait=r->every;
        if(!--r->left) radio_memory->step_repeats&=(uint8_t)~(1u<<slot);
        if((radio_memory->pattern_paused&(1u<<slot)) || radio_memory->arp[slot].notes ||
           !takes[slot].frames || mosaic_sequencer(slot)!=SEQ_STEPS || radio_voices[slot].kind==RADIO_STRETCH) continue;
        mosaic_step_hit(slot,r,1);
    }
}
static void mosaic_pattern_clock(void)
{
    unsigned slot;
    if(!radio_pattern) return;
    if(radio_memory->orbit_pos) radio_memory->orbit_pos--;
    else mosaic_orbit_clock();
    if(pattern_pos) {
        if(radio_memory->step_repeats) mosaic_step_repeat_clock();
        pattern_pos--;return;
    }
    radio_memory->step_repeats=0;
    pattern_pos=(radio_memory->sync.on?SYNC_STEP:661500u/mosaic.bpm)-1u;pattern_step++;
    for(slot=0;slot<=RADIO_INPUT;slot++) mosaic_step_advance(slot);
    for(slot=0;slot<RADIO_TRACKS;slot++) {
        RadioLayer *l=&mosaic.layer[slot];
        unsigned step=(pattern_step-1u)%l->steps;
        if((radio_memory->pattern_paused&(1u<<slot)) || mosaic_sequencer(slot)==SEQ_ORBIT ||
           radio_memory->arp[slot].notes || !takes[slot].frames ||
           radio_voices[slot].kind==RADIO_STRETCH) continue;
        if(l->mode==1) {
            if(radio_voices[slot].kind!=RADIO_LOOP_CLOUD) mosaic_voice(slot,RADIO_LOOP_CLOUD,0,0);
        } else {
            int pulse=l->mode==2 && mosaic_euclid_pulse(l,step);
            if(radio_voices[slot].kind==RADIO_LOOP_CLOUD) radio_voices[slot].kind=0;
            if(pulse && mosaic_rand()%100u<l->chance)
                mosaic_voice(slot,RADIO_EUCLID,mosaic_scale_degree(step,mosaic.scale[SCALE_EUCLID]),0);
            if(l->mode==0 && l->hits[radio_memory->step_tick[slot]]) mosaic_step_play(slot);
        }
    }
    mosaic_clock_radio_gate();
}
static void mosaic_sequence_clock(void)
{
    mosaic_pattern_clock();
    if(radio_memory->arp_active && !radio_memory->sync.stopped)
        for(unsigned i=0;i<RADIO_TRACKS;i++) mosaic_arp_clock(i);
}
static void mosaic_sequence_run(void)
{
    MidiSync *s=&radio_memory->sync;
    if(s->hold) return;                              /* Start waits for its first clock. */
    if(!s->on) {mosaic_sequence_clock();return;}
    s->frac+=s->step;
    while(s->frac>=65536u) {
        s->frac-=65536u;
        if((int32_t)(s->limit-s->at)<=0) {s->frac=0;return;}
        s->at++;
        mosaic_sequence_clock();
    }
}
static float mosaic_dry_pcm(const RadioClip *clip,RadioVoice *v)
{
    unsigned span=v->last-v->first;
    uint32_t phase=v->phase, cycle=span<<16;
    float sample=0;
    if(v->wet<1.0f) {
        unsigned index=phase>>16;
        unsigned edge=index<span-index-1u?index:span-index-1u;
        const int16_t *pair=mosaic_half_pair(clip,&v->dry_cache,v->first+index);
        float a=pair[0], b=index+1u<span?pair[1]:a;
        float fade=fm_minf(1.0f,(float)(edge<<clip->rate)*(1.0f/48.0f));
        sample=(a+(b-a)*(float)(phase&65535u)*(1.0f/65536.0f))*fade*(1.0f/32768.0f);
    }
    phase+=v->dry_stride;
    if(phase>=cycle) {
        phase-=cycle;
        if(phase>=cycle) phase%=cycle; /* Pitched ORBIT on very short trims. */
    }
    v->phase=phase;
    return sample;
}
static float mosaic_ramp(float value,float target)
{
    float delta=target-value;
    return fm_fabsf(delta)<.001f?target:value+delta*.008f;
}
static float mosaic_transport_pcm(const RadioClip *clip,RadioVoice *v,unsigned fade)
{
    unsigned limit=v->last-1u, index=v->first+(v->phase>>16);
    const int16_t *pair=mosaic_half_pair(clip,&v->dry_cache,index);
    float value=pair[0];
    if(index<limit) value+=(pair[1]-value)*(float)(v->phase&65535u)*(1.0f/65536.0f);
    value*=1.0f/32768.0f;
    if(v->loop && fade) {
        unsigned edge=mosaic_rate(clip)*fade_ms[fade]/1000u;
        unsigned end=v->reverse?index-v->first:limit-index;
        if(edge>(limit-v->first)/2u) edge=(limit-v->first)/2u;
        if(edge && end<edge) {
            unsigned partner=v->reverse?limit-(edge-end):v->first+edge-end;
            float weight=1.0f-(float)end/(float)edge;
            value+=(mosaic_half_pair(clip,&v->fade_cache,partner)[0]*(1.0f/32768.0f)-value)*weight;
        }
    }
    return value;
}
static void mosaic_transport_advance(const RadioClip *clip,RadioVoice *v,unsigned fade,uint32_t stride)
{
    uint32_t extent=(v->last-v->first-1u)<<16;
    uint32_t edge=v->reverse?v->phase:extent-v->phase;
    if(stride<=edge) {
        if(v->reverse) v->phase-=stride;
        else v->phase+=stride;
        return;
    }
    uint32_t over=stride-edge;
    if(over>extent) over=extent;
    if(v->loop==3) {
        v->reverse^=1u;
        v->phase=v->reverse?extent-over:over;
    } else if(v->loop) {
        uint32_t skip=mosaic_rate(clip)*fade_ms[fade]/1000u;
        if(skip>(v->last-v->first-1u)/2u) skip=(v->last-v->first-1u)/2u;
        v->phase=v->reverse?extent-(skip<<16):skip<<16;
    } else v->kind=0;
}
static float mosaic_handoff_sample(RadioVoice *v,float value)
{
    value*=v->velocity;
    if(v->release && (v->velocity*=.98f)<.001f) v->kind=0;
    if(v->trim_ramp) {
        float weight=(float)v->trim_ramp--*(1.0f/RADIO_TRIM_FADE);
        value+=(v->trim_from-value)*weight;
    }
    v->last_sample=value;
    return value;
}
static int16_t mosaic_grain_sample(RadioVoice *v,unsigned slot)
{
    /* Advance grain ages, positions and cadence on every output sample.
     * ECO reuses one wet sample between renders, keeping pitch and time. */
    int render=!grain_eco || !(v->elapsed&1u) || !v->grain.source_length;
    int16_t sample=fm1_grain_tick(&v->grain,&v->param,0,mosaic_grain_interpolate,
                                  &slot,mosaic_grain_limit,render);
    if(render) v->grain_sample=sample;
    return v->grain_sample;
}
static float mosaic_pcm(unsigned slot)
{
    RadioVoice *v=&radio_voices[slot];
    const RadioLayer *l=&mosaic.layer[slot];
    const RadioClip *clip=&takes[slot];
    float value,env=1;
    if(!v->kind || !v->gate) return 0;
    if(v->kind==RADIO_STRETCH) {
        MosaicStretch *s=&stretch_buffer[v->stretch_engine];
        if(!s->loop && s->consumed>=s->total) {v->kind=0;return 0;}
        return mosaic_handoff_sample(v,stretch_sample(s,&stretch_queues[slot],v->first));
    }
    if(v->life && v->elapsed>=v->life) {v->kind=0;return 0;}
    if(v->serial!=clip->serial) {
        unsigned i;
        if(!clip->frames || v->last>clip->frames) {v->kind=0;return 0;}
        v->serial=clip->serial;
        for(i=0;i<FM1_GRAIN_VOICES;i++) v->cache[i].block=UINT16_MAX;
        v->dry_cache.block=v->fade_cache.block=UINT16_MAX;
    }
    if(mosaic_sequenced_cloud(v->kind)) {
        /* The sequencer has its own cloud clock and can trigger mid-block. */
        v->param.source_length=v->last-v->first;v->param.step_q16=v->stride;
        v->param.external_scan=v->param.reverse=0;
        value=(float)mosaic_grain_sample(v,slot)*(1.0f/32768.0f);
        if(v->wet!=v->wet_target) v->wet=mosaic_ramp(v->wet,v->wet_target);
        value=value*v->wet+mosaic_dry_pcm(clip,v)*(1.0f-v->wet);
    } else {
        int granular=v->kind==RADIO_CLOUD;
        uint32_t stride=granular && v->param.scan_rate?(v->stride*v->param.scan_rate)>>4:v->stride;
        float target=granular?v->wet_target:0;
        if(v->wet!=target) {
            float delta=target-v->wet;
            v->wet=fm_fabsf(delta)<.001f?target:v->wet+delta*.001f;
        }
        value=v->wet<1.0f?mosaic_transport_pcm(clip,v,l->fade)*(1.0f-v->wet):0;
        if(v->wet>0) {
            unsigned length=v->last-v->first;
            if(!v->grain.source_length || (!v->param.freeze && !v->grain.wait)) {
                uint32_t anchor=v->phase/(length-1u);
                v->grain_anchor=(uint16_t)(anchor>65535u?65535u:anchor);
            }
            v->param.source_length=length;
            v->param.center_q16=(uint16_t)mosaic_limit((int)v->grain_anchor+v->grain_offset,0,65535);
            v->param.step_q16=v->grain_stride;
            v->param.external_scan=1;v->param.reverse=v->reverse;
            value+=(float)mosaic_grain_sample(v,slot)*(v->wet/32768.0f);
        }
        if(!v->loop) {
            unsigned remaining=v->last-1u-v->first-(v->phase>>16);
            value*=fm_minf(1.0f,(float)remaining/(float)(mosaic_rate(clip)/200u));
        }
        mosaic_transport_advance(clip,v,l->fade,stride?stride:1u);
    }
    if(v->life) {
        unsigned attack=l->attack*441u/10u, release=l->release*441u/10u;
        if(attack+release>v->life) {                 /* A hit shorter than its envelope keeps the shape */
            attack=v->life*attack/(attack+release)+1u;
            release=v->life+1u-attack;
            if(!release) release=1;
        }
        env=fm_minf(1,fm_minf((float)v->elapsed/(float)attack,(float)(v->life-v->elapsed)/(float)release));
    } else if(v->elapsed<192u) env=(float)v->elapsed/192.0f;
    if(v->elapsed<UINT32_MAX) v->elapsed++;
    value*=env;
    return mosaic_handoff_sample(v,value);
}
static inline float mosaic_insert_mix(MosaicInsert *v,unsigned filter,float x)
{
    if(v->active && (x!=0 || fm_fabsf(v->filter_band)+fm_fabsf(v->filter_lo)>0.0001f)) {
        /* Two half steps keep the SVF stable at the display's 7.5 kHz ceiling. */
        float f=v->filter_f, q=v->filter_q, band=v->filter_band;
        float lo=v->filter_lo+f*band;
        float hi=x-lo-q*band;
        band+=f*hi;
        lo+=f*band;
        hi=x-lo-q*band;
        band+=f*hi;
        v->filter_lo=lo;
        v->filter_band=band;
        x=filter==1?lo:filter==2?hi:band;
    }
    return x;
}

static void mosaic_mix(float *left,float *right,int fresh)
{
    float send=0, echo_l=0, echo_r=0;
    unsigned input_mode=mosaic.radio_fx.layer.morph;
    if(input_mode==2) ++morph_time[RADIO_INPUT];
    mosaic_sequence_run();
    float gate_target=!(radio_pattern && radio_memory->radio_gate_closed);
    if(radio_memory->radio_gate_gain!=gate_target)
        radio_memory->radio_gate_gain=mosaic_ramp(radio_memory->radio_gate_gain,gate_target);
    float target=radio_memory->radio_level_target;
    int resample=radio_recording && radio_resampling;
    unsigned slot;
    int decimate=!delay_tick;
    if(decimate) radio_input_meter=fm_maxf(fm_fabsf((*left+*right)*.5f),radio_input_meter*.97f);
    if(monitor_amp!=target) monitor_amp=mosaic_ramp(monitor_amp,target);
    if(radio_memory->monitor_fx!=radio_memory->monitor_fx_target)
        radio_memory->monitor_fx=mosaic_ramp(radio_memory->monitor_fx,radio_memory->monitor_fx_target);
    float monitor_gain=monitor_amp*radio_memory->radio_gate_gain;
    (void)fresh;
    unsigned input_filter=mosaic.radio_fx.layer.filter;
    if(radio_memory->radio_insert_active && !(radio_recording && radio_usb) && radio_memory->monitor_fx) {
        float wet_l=mosaic_insert_mix(&radio_memory->radio_insert[0],input_filter,*left);
        float wet_r=mosaic_insert_mix(&radio_memory->radio_insert[1],input_filter,*right);
        *left+=(wet_l-*left)*radio_memory->monitor_fx;
        *right+=(wet_r-*right)*radio_memory->monitor_fx;
    }
    if(monitor_pan!=radio_memory->radio_pan_target)
        monitor_pan=mosaic_ramp(monitor_pan,radio_memory->radio_pan_target);
    if(radio_memory->radio_delay || radio_memory->radio_delay_target ||
       radio_memory->radio_reverb || radio_memory->radio_reverb_target) {
        if(radio_memory->radio_delay!=radio_memory->radio_delay_target)
            radio_memory->radio_delay=mosaic_ramp(radio_memory->radio_delay,radio_memory->radio_delay_target);
        if(radio_memory->radio_reverb!=radio_memory->radio_reverb_target)
            radio_memory->radio_reverb=mosaic_ramp(radio_memory->radio_reverb,radio_memory->radio_reverb_target);
        if(!(radio_recording && radio_usb)) {
            /* Preserve unity send at 100% despite the dry monitor headroom. */
            float fx=radio_memory->monitor_fx*(monitor_gain*2.0f);
            float input_l=*left*fx,input_r=*right*fx;
            echo_l=input_l*radio_memory->radio_delay;
            echo_r=input_r*radio_memory->radio_delay;
            if(monitor_pan>0) echo_l*=1-monitor_pan;
            else echo_r*=1+monitor_pan;
            send=(input_l+input_r)*.5f*radio_memory->radio_reverb;
        }
    }
    *left*=monitor_gain;*right*=monitor_gain;
    if(monitor_pan>0) *left*=1-monitor_pan;
    else *right*=1+monitor_pan;
    int omit_radio=resample && !radio_memory->resample_live;
    float monitor_l=omit_radio?*left:0, monitor_r=omit_radio?*right:0;
    if(decimate) radio_memory->monitor_power+=
        (((*left)*(*left)+(*right)*(*right))*.5f-radio_memory->monitor_power)*.005f;
    for(slot=0;slot<RADIO_TRACKS;slot++) {
        RadioLayer *l=&mosaic.layer[slot];
        RadioVoice *v=&radio_voices[slot];
        float x;
        if(l->morph==2) ++morph_time[slot];
        if(!v->kind &&
           !(l->filter && fm_fabsf(v->insert.filter_band)+fm_fabsf(v->insert.filter_lo)>0.0001f)) {
            if(decimate) {
                v->meter*=.998f;
                radio_memory->clip_power[slot]*=.995f;
            }
            continue;
        }
        x=mosaic_pcm(slot);
        if(v->fx_send!=v->fx_send_target) v->fx_send=mosaic_ramp(v->fx_send,v->fx_send_target);
        if(v->insert.active && v->fx_send) {
            float dry=x;
            x=mosaic_insert_mix(&v->insert,l->filter,x);
            if(v->fx_send!=1) x=dry+(x-dry)*v->fx_send;
        }
        if(decimate)
            v->meter=fm_maxf(fm_fabsf(x*v->gain),v->meter*.998f);
        x*=v->gain;
        if(v->reverb_send) send+=x*v->reverb_send*.0060f*v->fx_send;
        {
            float l_out=x,r_out=x;
            if(v->pan>0) l_out*=1-v->pan;
            else if(v->pan<0) r_out*=1+v->pan;
            unsigned amount=v->delay_send;
            if(amount) {
                float gain=(float)amount*.0075f*v->fx_send;
                echo_l+=l_out*gain;
                echo_r+=r_out*gain;
            }
            if(decimate) radio_memory->clip_power[slot]+=
                ((l_out*l_out+r_out*r_out)*.5f-radio_memory->clip_power[slot])*.005f;
            *left+=l_out;
            *right+=r_out;
        }
    }
#ifdef PLAT_HOST
    send+=plate_probe_input;
    plate_probe_input=0;
#endif
    send+=ef_echo_mix(&radio_memory->echo,delay_pcm,&mosaic.echo,echo_l,echo_r,left,right,
                      mosaic.plate_shift.delay_send);
    plate_mix(&radio_memory->plate,plate_pcm,send,mosaic.plate_config,&mosaic.plate_shift,
              radio_memory->plate_frozen,left,right);
    if(resample) {
        float mix=fm_clampf(((*left-monitor_l)+(*right-monitor_r))*.5f,-1.0f,1.0f);
        sam_capture(mix,mix,1);
    }
    if(++delay_tick==DELAY_DIV) delay_tick=0;
}
static void mosaic_demo_audio(float *left,float *right)
{
    if(!radio_demo_on) return;
    *left=*right=(float)mosaic_demo_sample(radio_demo-1u,demo_frame,44100u)*(1.0f/65536.0f);
    if(++demo_frame==8u*44100u) demo_frame=0;
}
