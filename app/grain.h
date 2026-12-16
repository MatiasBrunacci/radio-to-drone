/* SPDX-License-Identifier: MPL-2.0 */
/* SPDX-License-Identifier: MPL-2.0 */
#ifndef FM1_GRAIN_H
#define FM1_GRAIN_H

#include <stdint.h>

#define FM1_GRAIN_VOICES 4
#define FM1_GRAIN_MAX_INTERVAL_SHIFT 6

typedef int16_t (*Fm1GrainReader)(void *context, unsigned voice, uint32_t index);
typedef int16_t (*Fm1GrainInterpolator)(void *context, unsigned voice, uint32_t index, unsigned fraction);

typedef struct {
    uint32_t sample_rate;
    uint32_t source_length;
    /* Inclusive normalized source coordinates across the supplied trim. */
    uint16_t center_q16;
    uint16_t size_ms;
    uint16_t density;
    uint16_t spread_q16;
    /* Source frames advanced per output frame. Zero defaults to unity. */
    uint32_t step_q16;
    uint8_t freeze;
    uint8_t scan_rate; /* Sixteenths of the base rate. Zero keeps the base rate. */
    uint8_t external_scan, reverse;
    uint8_t interval_shift; /* Doubles the interval between onsets per step. */
} Fm1GrainParams;

typedef struct {
    uint32_t position;
    uint32_t step;
    uint32_t phase_step;
    uint32_t age;
    uint32_t frames;
    uint8_t backward;
} Fm1GrainVoice;

typedef struct {
    Fm1GrainVoice voices[FM1_GRAIN_VOICES];
    uint32_t seed;
    uint32_t wait;
    uint32_t starts;
    uint32_t scan_phase;
    uint32_t scan_step;
    uint32_t sample_rate;
    uint32_t source_length;
    uint16_t center;
    uint8_t voice_end; /* Exclusive upper bound, including any gaps between voices. */
} Fm1GrainState;

static inline void fm1_grain_reset(Fm1GrainState *state, uint32_t seed)
{
    const Fm1GrainState blank = {.seed = seed};
    *state = blank;
}

static inline void fm1_grain_start(Fm1GrainState *state, const Fm1GrainParams *params,
                                   uint32_t source_limit, unsigned max_active)
{
    unsigned slot = FM1_GRAIN_VOICES, active = 0;
    for (unsigned i = 0; i < FM1_GRAIN_VOICES; ++i) {
        if (state->voices[i].frames) ++active;
        else if (slot == FM1_GRAIN_VOICES) slot = i;
    }
    if (active >= max_active || slot == FM1_GRAIN_VOICES) return;

    if (slot >= state->voice_end) state->voice_end = slot + 1;
    ++state->starts;
    Fm1GrainVoice *voice = &state->voices[slot];
    uint32_t size = params->size_ms;
    if (size < 8) size = 8;
    if (size > 500) size = 500;
    voice->frames = params->sample_rate * size / 1000;
    if (voice->frames < 3) voice->frames = 3;
    voice->age = 0;
    voice->phase_step = (1u << 24) / (voice->frames - 1);

    uint32_t step = params->step_q16;
    if (!step) step = 65536;
    if (step > (16u << 16)) step = 16u << 16;
    const uint32_t read_steps = voice->frames - 1;
    const uint8_t fits = read_steps <= source_limit / step;
    const uint32_t extent = fits ? read_steps * step : 0;
    if (!source_limit) step = 0;
    else if (step > source_limit) step %= source_limit * 2;
    voice->backward = step > source_limit;
    voice->step = voice->backward ? source_limit * 2 - step : step;

    state->seed = state->seed * 1664525u + 1013904223u;
    int32_t jitter = ((int32_t)(state->seed >> 17) - 16384) * params->spread_q16 / 32768;
    uint32_t scan = params->external_scan ? 0 : state->scan_phase >> 16;
    int32_t center = (int32_t)((params->center_q16 + scan) & 65535u) + jitter;
    if (center < 0) center = 0;
    if (center > 65535) center = 65535;
    uint32_t position = (uint32_t)center * (state->source_length - 1);
    if (fits) {
        const uint32_t half = extent / 2;
        const uint32_t last_start = source_limit - extent;
        position = position > half ? position - half : 0;
        if (position > last_start) position = last_start;
        if (params->reverse) position += extent;
    }
    if (params->reverse) voice->backward = !voice->backward;
    voice->position = position;
}

static inline void fm1_grain_advance(Fm1GrainVoice *voice, uint32_t limit)
{
    uint32_t pos = voice->position, step = voice->step;
    if (!voice->backward) {
        if (step <= limit - pos) { voice->position = pos + step; return; }
        voice->position = limit - (step - (limit - pos));
        voice->backward = 1;
    } else {
        if (step <= pos) { voice->position = pos - step; return; }
        voice->position = step - pos;
        voice->backward = 0;
    }
}

/* Process one PCM frame. The reader may cache a decoded ADPCM block per voice. */
static inline int16_t fm1_grain_tick(Fm1GrainState *state, const Fm1GrainParams *params,
                                     Fm1GrainReader read, Fm1GrainInterpolator interpolate,
                                     void *context, unsigned max_active, int render)
{
    if (!params->source_length || !params->sample_rate || params->sample_rate > 192000) return 0;
    uint32_t length = params->source_length;
    if (length > 65536) length = 65536;
    if (length != state->source_length || params->sample_rate != state->sample_rate) {
        fm1_grain_reset(state, state->seed);
        state->source_length = length;
        state->sample_rate = params->sample_rate;
        state->scan_step = UINT32_MAX / params->sample_rate / 4;
    }
    if (!params->external_scan && !params->scan_rate && state->center != params->center_q16) {
        state->center = params->center_q16;
        state->scan_phase = 0;
    }
    const uint32_t source_limit = (length - 1) << 16;
    if (!state->wait) {
        uint32_t density = params->density;
        if (!density) density = 1;
        if (density > 100) density = 100;
        fm1_grain_start(state, params, source_limit, max_active);
        unsigned interval = params->interval_shift <= FM1_GRAIN_MAX_INTERVAL_SHIFT ?
            params->interval_shift : FM1_GRAIN_MAX_INTERVAL_SHIFT;
        state->wait = (params->sample_rate / density) << interval;
        if (!state->wait) state->wait = 1;
    }
    --state->wait;
    if (!params->external_scan && !params->freeze)
        state->scan_phase += (state->scan_step * (params->scan_rate ? params->scan_rate : 16u)) >> 4;

    int32_t mixture = 0;
    uint32_t total_weight = 0;
    for (unsigned i = 0; i < state->voice_end; ++i) {
        Fm1GrainVoice *voice = &state->voices[i];
        if (!voice->frames) continue;
        if (render) {
            const uint32_t tail = voice->frames - 1 - voice->age;
            const uint32_t edge = voice->age < tail ? voice->age : tail;
            const uint32_t ramp = (edge * voice->phase_step) >> 15;
            /* Smoothstep on both halves gives zero derivative at grain boundaries. */
            const uint32_t weight = (ramp * ramp * (768 - 2 * ramp)) >> 16;
            if (weight) {
                const uint32_t index = voice->position >> 16;
                const unsigned fraction = index + 1 < length ? (voice->position >> 8) & 255u : 0u;
                int32_t pcm;
                if (interpolate) {
                    pcm = interpolate(context, i, index, fraction);
                } else {
                    pcm = read(context, i, index);
                    if (fraction) {
                        const int32_t next = read(context, i, index + 1);
                        pcm += (next - pcm) * (int32_t)fraction / 256;
                    }
                }
                mixture += pcm * (int32_t)weight;
                total_weight += weight;
            }
        }
        if (++voice->age == voice->frames) {
            voice->frames = 0;
            while (state->voice_end && !state->voices[state->voice_end - 1].frames)
                --state->voice_end;
        } else fm1_grain_advance(voice, source_limit);
    }
    const int32_t normalized = total_weight > 256 ? mixture / (int32_t)total_weight : mixture / 256;
    return (int16_t)(normalized * 3 / 4);
}

static inline int16_t fm1_grain_render_frame(Fm1GrainState *state, const Fm1GrainParams *params,
                                             Fm1GrainReader read, Fm1GrainInterpolator interpolate,
                                             void *context, unsigned max_active)
{
    return fm1_grain_tick(state, params, read, interpolate, context, max_active, 1);
}

static inline int16_t fm1_grain_render(Fm1GrainState *state, const Fm1GrainParams *params,
                                      Fm1GrainReader read, void *context)
{
    return fm1_grain_render_frame(state, params, read, 0, context, FM1_GRAIN_VOICES);
}

#endif
