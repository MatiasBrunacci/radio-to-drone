/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* Internet radio: radio_net (net/radio_net.c) fetches an HTTP MP3 stream into a ring, the main loop decodes it with
 * minimp3 (lieff, CC0) into a ring of 16-bit stereo frames, and the audio interrupt plays those at 44.1 kHz (24-bit
 * out, MASTER as the gain). Part of the app's unity build (app.c). */
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "third_party/minimp3.h"

extern void *malloc(unsigned long n);
extern void free(void *p);

#ifdef RADIO_LOCAL_TEST
#include "test_mp3.h"                            /* build/gen: the decoder test's input (mode 2) */
#endif

#define RADIO_URL "https://stream0.wfmu.org/freeform-128k"
static char radio_url_buf[160] __attribute__((section(".noinit")));   /* the wire's url (0x43); RAM is full */
static const char *radio_url = RADIO_URL;
static uint8_t ap_audio_ended;
#ifdef PLAT_HOST
static unsigned ap_test_completed, ap_test_frames;
#endif
#define NET_RING (68u * 1024u) /* USB screen scratch occupies the last 4 KiB of the allocation. */
#define RADIO_USB_SCREEN_BYTES 4096u
static uint32_t radio_ring_size=NET_RING;
#define PCM_FRAMES 6912u       /* six MP3 frames: ~157 ms at 44.1 kHz */
#define LIN_MAX (6u * 1024u)                      /* the decoder's window when the ring wraps */

static volatile uint32_t pcm_r, pcm_w;            /* frames: the ISR reads, the main loop writes */
extern volatile int radio_net_state;
extern volatile int radio_net_aac;
extern volatile uint32_t radio_rd, radio_wr, radio_loop_at, radio_file_size;
extern char radio_net_why[32], radio_net_name[48];
int radio_net_start(const char *u, uint8_t *buf, uint32_t size, int retry);

/* for the https client's random generator (radio_net.c): no hardware generator is set up, so the time, MASTER's
 * reading, the audio's progress and the network's timing so far, mixed. BearSSL hashes it (HMAC-DRBG). Weak by a
 * security standard; fine for keeping a radio stream private-ish. */
void radio_entropy(uint8_t *p, unsigned n)
{
    static uint32_t carry = 0x9E3779B9u;
    uint32_t h = carry ^ plat_ms() ^ radio_wr * 0x85EBCA6Bu;
    unsigned i, k;
    for (i = 0; i < n; i++) {
        for (k = 0; k < 8u; k++) {
            h ^= plat_ms() + plat_master() * 0x27D4EB2Fu + pcm_r * 0x165667B1u;
            h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
            h ^= h >> 12;
        }
        p[i] = (uint8_t)(h ^ (h >> 8) ^ (h >> 16) ^ (h >> 24));
    }
    carry = h;
}
void radio_net_stop(void);
int radio_net_running(void);
enum { RN_IDLE, RN_CONNECTING, RN_STREAMING, RN_ERROR, RN_ENDED, RN_UNPLAYABLE };
static uint8_t radio_unplayable;                  /* the station is not MP3: no point trying again */

enum { RS_OFF, RS_CONNECTING, RS_BUFFERING, RS_PLAYING, RS_ERROR };
static uint8_t radio_st;
/* the isolation tests: 0 the stream, 1 the stream fetched and dropped (no decoding), 2 the built-in MP3
 * decoded in a loop (no network) */
static uint8_t radio_mode;
static uint32_t local_pos;
static uint32_t radio_dropped;
static uint8_t *net_buf;
static uint8_t lin_buf[LIN_MAX];                  /* in RAM (BLE's room): the heap's goes to https */
static int16_t *pcm_buf;                          /* PCM_FRAMES x 2 */
static mp3dec_t *mp3;
static volatile uint32_t radio_underruns;
static uint32_t radio_frames, radio_hz, radio_kbps;
static volatile uint32_t radio_step = 1u << 16;  /* stream frames per output frame, Q16 */
static uint32_t radio_frac;                      /* the render's position between two frames, Q16 (its own) */
static uint32_t radio_dec_us, radio_dec_n, radio_dec_max;   /* decode time, summed, frames timed, the longest */
#ifdef PLAT_HOST
static uint32_t dec_us_now(void) { return plat_ms() * 1000u; }
#else
static uint32_t dec_us_now(void) { return fm1_ticks() / FM1_TICKS_PER_US; }   /* (TIMER4: wraps every 179 s) */
#endif
static void dec_timed(uint32_t t0)                /* a frame decoded, from t0 */
{
    uint32_t d = dec_us_now() - t0;
    radio_dec_us += d;
    if (d > radio_dec_max)
        radio_dec_max = d;
    radio_dec_n++;
}
static uint32_t radio_rebuffers;
static uint32_t radio_reconnects, radio_retry_at;  /* the stream dropped: when to fetch it again (ms) */
static char radio_why[32];
static int16_t *pcm_tmp;                          /* MINIMP3_MAX_SAMPLES_PER_FRAME, from the heap */

#define SAMPLE_BYTES 24576u
static int16_t *sample_bank;

/* Aporee supplies MP3s. No AAC decoder or permanently reserved AAC arena. */
static uint8_t dec_kind; /* 0 none, 1 MP3 */
/* Only the CPU touches the decoder's state: it stays out of the heap WiFi and TLS share.
 * A subsection of its own, so what outlives a reset keeps its address. */
static mp3dec_t mp3_state __attribute__((section(".noinit.mp3")));
static void dec_drop(void)
{
    free(pcm_tmp); mp3 = 0; pcm_tmp = 0; dec_kind = 0;
}
static int dec_use(void)
{
    if (mp3 && pcm_tmp) return 0;
    mp3 = &mp3_state;
    pcm_tmp = malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof *pcm_tmp);
    if (!pcm_tmp) { dec_drop(); return -1; }
    mp3dec_init(mp3); dec_kind = 1; return 0;
}
/* Use the reserve already allocated, including for VBR files whose first frame
 * understates later demand. Leave room for the producer and decoder window. */
static uint32_t radio_buffer_target(void)
{
    return radio_ring_size - 4096u;
}

static int radio_alloc(void)
{
    if (net_buf)
        return 0;
    int use_ram=!plat_data(PLAT_DATA_LO);
#ifdef PLAT_HOST
    use_ram=use_ram || getenv("FM1_TEST_RAM_TAKES")!=0;
#endif
    stretch_capacity=use_ram?1u:STRETCH_ENGINES;
    unsigned stretch_bytes=stretch_capacity*sizeof(MosaicStretch)+ST_FFT*sizeof(StretchBin)+STRETCH_ENGINES*ST_FIFO_TAIL*sizeof(int16_t);
    unsigned take_bytes=use_ram?VOLATILE_BANK_BYTES:MIX_TAKE_BYTES;
    radio_ring_size=NET_RING-take_bytes-stretch_bytes;
    if(radio_ring_size<LIN_MAX+4096u)
        return -1;
    net_buf = malloc(NET_RING + RADIO_USB_SCREEN_BYTES);
    pcm_buf = malloc(PCM_FRAMES * 4u);
    if (!net_buf || !pcm_buf) {
        free(net_buf); free(pcm_buf);
        net_buf = 0;
        pcm_buf = 0;
        return -1;
    }
    volatile_take_bank=use_ram?net_buf+radio_ring_size:0;
    uint8_t *stretch_end=net_buf+NET_RING;
    stretch_bins=(StretchBin *)(stretch_end-ST_FFT*sizeof(StretchBin));
    stretch_buffer=(MosaicStretch *)(stretch_end-stretch_bytes);
    stretch_fifo_tail=(int16_t *)(stretch_buffer+stretch_capacity);
    if (!sample_bank) {                               /* former FX buffer, now the sample bank */
        sample_bank = malloc(SAMPLE_BYTES);
        if (sample_bank)
            memset(sample_bank, 0, SAMPLE_BYTES);
    }
    return 0;
}

static void radio_play(uint8_t mode)
{
    if (radio_st != RS_OFF && radio_st != RS_ERROR)
        return;
    radio_why[0] = 0;
    radio_mode = mode & 3u;
    if(radio_memory) {
        radio_memory->loop_pcm_start=radio_memory->loop_pcm_span=radio_memory->loop_estimate=0;
        radio_memory->loop_wait=0;
    }
    local_pos = 0;
    radio_dropped = 0;
    if (mode == 2) {
        if (radio_alloc()) {
            w_cpy(radio_why, "out of memory", sizeof radio_why);
            radio_st = RS_ERROR;
            return;
        }
        dec_drop();                               /* (the stream's format picks a decoder: dec_use) */
        pcm_r = pcm_w = 0;
        radio_frames = radio_hz = radio_kbps = 0;
        radio_dec_us = radio_dec_n = radio_rebuffers = 0;
        radio_underruns = 0;
        shim_log("radio: local mp3");
        radio_st = RS_BUFFERING;
        return;
    }
    if (wifi_st != WS_CONNECTED) {
        w_cpy(radio_why, "WiFi not connected", sizeof radio_why);
        radio_st = RS_ERROR;
        return;
    }
    if (radio_alloc()) {
        w_cpy(radio_why, "out of memory", sizeof radio_why);
        radio_st = RS_ERROR;
        return;
    }
    dec_drop();                                   /* (the stream's format picks a decoder: dec_use) */
    pcm_r = pcm_w = 0;
    radio_frames = radio_hz = radio_kbps = 0;
    radio_dec_us = radio_dec_n = radio_rebuffers = 0;
    radio_reconnects = radio_retry_at = 0;
    radio_underruns = 0;
    if (radio_net_start(radio_url, net_buf, radio_ring_size, mode >> 1)) {
        w_cpy(radio_why, "busy, try again", sizeof radio_why);
        radio_st = RS_ERROR;
        return;
    }
    shim_log("radio: start");
    radio_unplayable = 0;
    radio_st = RS_CONNECTING;
}

static void radio_stop(void)
{
    if (radio_st == RS_OFF)
        return;
    if (radio_mode != 2)
        radio_net_stop();
    radio_st = RS_OFF;
    pcm_r = pcm_w;
    dec_drop(); /* return decoder memory for WiFi reconnects */
    shim_log("radio: stop");
}

/* Once the decoder has sync, it can read a complete frame without lookahead. */
static uint32_t radio_buffered_mp3_frame(uint32_t at, uint32_t available)
{
    uint8_t header[HDR_SIZE];
    if (available < sizeof header || !mp3 || mp3->header[0] != 0xff)
        return 0;
    for (unsigned i = 0; i < sizeof header; i++) {
        uint32_t pos = at + i;
        header[i] = net_buf[pos < radio_ring_size ? pos : pos - radio_ring_size];
    }
    if (!hdr_compare(mp3->header, header) || !hdr_bitrate_kbps(header))
        return 0;
    uint32_t size = (uint32_t)(hdr_frame_bytes(header, 0) + hdr_padding(header));
    return size > sizeof header && size <= available ? size : 0;
}

/* Use spare decoded and compressed audio to advance a running Stretch block.
 * Bound the extra turn so the next Wi-Fi poll still gets its own time. */
static void radio_stretch_catch_up(void)
{
    if (radio_deadline_scheduler < 2u || radio_mode != 0 || radio_recording ||
        radio_st != RS_PLAYING || radio_net_state != RN_STREAMING)
        return;
    const uint32_t started = plat_ticks24();
    const uint32_t budget = (radio_deadline_scheduler == 2u ? 1500u : 3000u) * PLAT_TICKS_PER_US;
    while (pcm_w - pcm_r >= 4u * 1152u && radio_wr - radio_rd >= 4096u &&
           mosaic_stretch_reserve_below(ST_RATE * 160u / 1000u) &&
           plat_ticks24() - started < budget) {
        if (!mosaic_stretch_service())
            break;
        radio_stretch_turns++;
    }
}

static int stretch_fft_can_batch(void)
{
    return radio_st==RS_OFF || (radio_st==RS_PLAYING && pcm_w-pcm_r>=4u*1152u);
}

/* the main loop's: decode while there is input and room, for up to 15 ms a call, letting the network
 * tasks run between frames */
static int mosaic_quality_frame(unsigned kbps);
static void mosaic_quality_admit(void);

static void radio_poll(void)
{
    uint32_t t_start = plat_ms();
    if (grain_quality==GRAIN_AUTO) {
        int radio_busy=radio_mode==0 && (radio_st==RS_BUFFERING || radio_st==RS_PLAYING);
        int radio_low=radio_busy && (radio_st==RS_BUFFERING ||
            (radio_net_state==RN_STREAMING && radio_wr-radio_rd<radio_buffer_target()/2u));
        mosaic_grain_auto_poll(plat_cpu_pct(),radio_busy,radio_low);
    }
    if (radio_st == RS_OFF || radio_st == RS_ERROR)
        return;
    if (radio_mode == 1) {                        /* the network alone: count what arrives, drop it */
        if (radio_st == RS_CONNECTING && radio_net_state == RN_STREAMING)
            radio_st = RS_PLAYING;
        if (radio_net_state == RN_ERROR) {
            w_cpy(radio_why, radio_net_why, sizeof radio_why);
            radio_st = RS_ERROR;
        }
        radio_dropped += radio_wr - radio_rd;
        radio_rd = radio_wr;
        return;
    }
    if (radio_mode != 2 && radio_net_state == RN_UNPLAYABLE && !radio_net_running()) {
        w_cpy(radio_why, radio_net_why, sizeof radio_why);   /* "can't play AAC": said, not retried */
        radio_unplayable = 1;
        radio_st = RS_ERROR;
        return;
    }
    if (radio_mode != 2 && radio_net_aac) {
        w_cpy(radio_why, "Aporee needs an MP3", sizeof radio_why);
        radio_unplayable = 1; radio_st = RS_ERROR; radio_net_stop(); return;
    }
    /* the stream dropped (stalled, ended, refused): what is buffered plays on, and it is fetched again,
     * a few times with a pause; mp3 frames resynchronise by themselves */
    if (radio_mode != 2 && (radio_net_state == RN_ERROR) && !radio_net_running()) {
        if (!radio_retry_at) {
            radio_retry_at = plat_ms() + 2000u;
            shim_log(radio_net_why);
        } else if ((int32_t)(plat_ms() - radio_retry_at) >= 0) {
            radio_retry_at = 0;
            if (++radio_reconnects > 20u) {
                w_cpy(radio_why, radio_net_why, sizeof radio_why);
                radio_st = RS_ERROR;
                return;
            }
            if (radio_net_start(radio_url, net_buf, radio_ring_size, 1) == 0) {
                shim_log("radio: reconnect");
                if (radio_st == RS_PLAYING && pcm_w == pcm_r)
                    radio_st = RS_BUFFERING;
            }
        }
    }
    if (radio_mode != 2 && radio_net_state == RN_ENDED && !radio_net_running() &&
        radio_wr == radio_rd && pcm_w == pcm_r) {
#ifdef PLAT_HOST
        ap_test_completed++;
#endif
        radio_stop(); ap_audio_ended = 1; return;
    }
    if (radio_st == RS_CONNECTING && (radio_net_state == RN_STREAMING || radio_net_state == RN_ENDED))
        radio_st = RS_BUFFERING;
    if (radio_loop_at && radio_rd == radio_loop_at && pcm_w == pcm_r) {
        if(radio_memory && radio_memory->quality.catalog_item && radio_memory->ap_end) {
            radio_stop();ap_audio_ended=1;return;
        }
        if (mp3) mp3dec_init(mp3);
        if (radio_memory) {
            radio_memory->loop_pcm_span=pcm_r-radio_memory->loop_pcm_start;
            radio_memory->loop_pcm_start=pcm_r;
            radio_memory->loop_wait=1;
        }
        radio_loop_at = 0;
        radio_st = RS_BUFFERING;
#ifdef PLAT_HOST
        ap_test_completed++;
#endif
    }
    int stretch_turn = 0;
    while (plat_ms() - t_start < 15u) {
        uint32_t avail = radio_wr - radio_rd;
        /* When compressed input is low, let the loop return to the network
         * task even if a few decoded frames can still play. */
        if (radio_deadline_scheduler == 1u && radio_mode==0 && radio_net_state==RN_STREAMING &&
            radio_st==RS_PLAYING && !stretch_turn && pcm_w-pcm_r>=2u*1152u &&
            mosaic_stretch_low_reserve() && mosaic_stretch_service()) {
            stretch_turn=1;
            radio_stretch_turns++;
        }
        if (radio_deadline_scheduler != 1u && stretch_radio_priority && radio_st == RS_PLAYING && pcm_w-pcm_r >= 3u*1152u &&
            (radio_net_state != RN_STREAMING || avail >= radio_buffer_target()/2u) &&
            plat_cpu_pct() <= 68u && mosaic_stretch_low_reserve() && mosaic_stretch_service()) {
            stretch_radio_slices++;
            continue;
        }
        uint32_t at = radio_rd % radio_ring_size, n, t0;
        const uint8_t *in;
        mp3dec_frame_info_t info;
        int samples;
        const int16_t *src = pcm_tmp;
        if (PCM_FRAMES - (pcm_w - pcm_r) < 1152u)
            break;                                /* no room for a frame */
#ifdef RADIO_LOCAL_TEST
        if (radio_mode == 2) {                    /* the built-in MP3, round and round */
            if (local_pos >= sizeof test_mp3)
                local_pos = 0;
            in = test_mp3 + local_pos;
            n = sizeof test_mp3 - local_pos;
            if (n > LIN_MAX)
                n = LIN_MAX;
            t0 = dec_us_now();
            samples = mp3dec_decode_frame(mp3, in, (int)n, pcm_tmp, &info);
            dec_timed(t0);
            local_pos += info.frame_bytes ? (uint32_t)info.frame_bytes : n;
            goto decoded;
        }
#endif
        uint32_t end = radio_loop_at, tail = end - radio_rd;
        if (end && tail < avail) avail = tail;
        n = avail < LIN_MAX ? avail : LIN_MAX;
        if (radio_net_state == RN_STREAMING && !end && avail < 2048u)
            n = radio_buffered_mp3_frame(at, avail);
        if (!n)
            break;                                /* wait for input (or the end) */
        if (at + n <= radio_ring_size) {
            in = net_buf + at;
        } else {                                  /* wraps: one linear copy */
            uint32_t a = radio_ring_size - at;
            memcpy(lin_buf, net_buf + at, a);
            memcpy(lin_buf + a, net_buf, n - a);
            in = lin_buf;
        }
        if (dec_use()) {   /* (mode 2: the built-in MP3) */
            w_cpy(radio_why, "out of memory", sizeof radio_why);
            radio_st = RS_ERROR;
            return;
        }
        t0 = dec_us_now();
        samples = mp3dec_decode_frame(mp3, in, (int)n, pcm_tmp, &info);
        dec_timed(t0);
        if (!info.frame_bytes) {
            if (end && n == tail) radio_rd = end;
            else if (radio_net_state == RN_ENDED) radio_rd = radio_wr;
            else if (n >= LIN_MAX)
                radio_rd += n / 2u;               /* no frame in a full window: skip garbage */
            break;
        }
        radio_rd += (uint32_t)info.frame_bytes;
        src = pcm_tmp;
#ifdef RADIO_LOCAL_TEST
    decoded:
#endif
        if (samples <= 0)
            continue;                             /* ID3 or junk skipped */
        radio_frames++;
#ifdef PLAT_HOST
        ap_test_frames++;
#endif
        if (radio_hz != (uint32_t)info.hz && info.hz > 0)   /* the stream's rate to the output's 44.1 kHz */
            radio_step = ((uint32_t)info.hz << 16) / 44100u;
        radio_hz = (uint32_t)info.hz;
        radio_kbps = (uint32_t)info.bitrate_kbps;
        if(radio_mode==0 && !mosaic_quality_frame(radio_kbps)) return;
        {
            uint32_t w = pcm_w, remaining = (uint32_t)samples;
            while (remaining) {
                uint32_t at = w % PCM_FRAMES, count = PCM_FRAMES - at;
                if (count > remaining) count = remaining;
                if (w && count > 0u-w) count = 0u-w;  /* the sequence counter can wrap too */
                int16_t *dst = pcm_buf + 2u*at;
                if (info.channels == 2) {
                    memcpy(dst, src, 2u*count*sizeof *dst);
                    src += 2u*count;
                } else {
                    for (uint32_t i = 0; i < count; i++)
                        dst[2u*i] = dst[2u*i+1u] = src[i];
                    src += count;
                }
                w += count;
                remaining -= count;
            }
            RING_PUBLISH();
            pcm_w = w;
        }
        if (radio_deadline_scheduler == 1u && radio_mode==0 && radio_net_state==RN_STREAMING) {
            uint32_t pcm=pcm_w-pcm_r;
            /* Give the network another main-loop turn while PCM still covers
             * playback. The app loop also services Stretch after this call. */
            if (pcm>=3u*1152u && radio_wr-radio_rd<radio_buffer_target()/2u) {
                radio_network_turns++;
                break;
            }
            if (pcm>=2u*1152u && !stretch_turn && mosaic_stretch_low_reserve() &&
                mosaic_stretch_service()) {
                stretch_turn=1;
                radio_stretch_turns++;
            }
        } else mosaic_stretch_service();
#ifdef RADIO_RUN_BETWEEN
        shim_run();                               /* the network side gets its turn between frames */
#endif
    }
    /* Decode reserve plus a bitrate-aware compressed reserve; short files drain without waiting. */
    int looping=radio_memory && radio_memory->loop_wait;
    if (radio_st == RS_BUFFERING && ((radio_net_state == RN_ENDED && pcm_w != pcm_r) ||
        pcm_w - pcm_r >= (looping?4u*1152u:PCM_FRAMES-1152u)) &&
        (radio_mode == 2 || radio_wr - radio_rd >= (looping?4096u:radio_buffer_target()) ||
         radio_net_state != RN_STREAMING)) {
        if(radio_mode==0) mosaic_quality_admit();
        radio_st = RS_PLAYING;
    } else if (radio_mode != 2 && radio_st == RS_PLAYING && pcm_w == pcm_r &&
             radio_net_state == RN_STREAMING && !radio_loop_at) {
        uint32_t available = radio_wr - radio_rd;
        if (available >= 2048u || radio_buffered_mp3_frame(radio_rd % radio_ring_size, available))
            return;
        radio_st = RS_BUFFERING;
        radio_rebuffers++;
    }

}

static volatile uint32_t fx_beat=22050u; /* shared tap-tempo clock */
#include "field_gain.c"
#include "field_filter.c"
/* the audio interrupt's: n frames into o (24-bit in 32, stereo) */
static inline float radio_edge(float x)
{
    return x*x*(3.0f-2.0f*x);
}

#define RADIO_LOOP_EDGE 1536u
static void radio_render(int32_t *o, uint32_t n, uint32_t master_q12)
{
    /* The audio ISR owns this envelope. It follows decoded samples, so
     * buffering time does not consume any of the two-second fade-in. */
    static float fade, tail_l, tail_r;
    static unsigned tail_frames, capture_attack;
    static uint16_t loop_attack, loop_attack_total;
    uint32_t i, r = pcm_r;
    int playing = radio_st == RS_PLAYING;
    uint32_t seam = radio_loop_at;
    int draining = seam ? radio_rd == seam : radio_net_state == RN_ENDED && radio_rd == radio_wr;
    unsigned fade_shift=radio_memory && radio_memory->quality.catalog_item?radio_memory->ap_fade:0;
    unsigned edge_frames=radio_hz?(radio_hz*35u/1000u)<<fade_shift:RADIO_LOOP_EDGE;
    float edge_scale=draining?1.0f/(float)edge_frames:0.0f;
    float attack_scale=loop_attack?1.0f/loop_attack_total:0.0f;
    /* APP_GAIN already applies the pot taper. Leave 6 dB for the analog output. */
    float gain = (float)master_q12 * 1024.0f;
    uint32_t step = radio_step, w = pcm_w;
    int usb_source=radio_memory && radio_recording && radio_usb,usb_ready=0;
    if(radio_memory) {
        if(playing && r!=w && radio_memory->loop_wait) {
            /* Start the loop envelope on the first new PCM sample. */
            loop_attack=loop_attack_total=(uint16_t)(RADIO_LOOP_EDGE<<fade_shift);
            attack_scale=1.0f/loop_attack_total;
            fade=1.0f;
            radio_memory->loop_wait=0;
        }
        mosaic_block();
    }
    plat_usb_audio_begin(n);
    for (i = 0; i < n; i++) {
        float l = 0.0f, rr = 0.0f;
        int fresh=playing && r!=w;
        if (playing && r != w) {                  /* linear between frame r and the next */
            const int16_t *s = &pcm_buf[(r % PCM_FRAMES) * 2u];
            const int16_t *s1 = r + 1u != w ? &pcm_buf[((r + 1u) % PCM_FRAMES) * 2u] : s;
            float t = (float)radio_frac * (1.0f / 65536.0f);
            uint32_t adv;
            l = ((float)s[0] + (float)(s1[0] - s[0]) * t) * (1.0f / 32768.0f);
            rr = ((float)s[1] + (float)(s1[1] - s[1]) * t) * (1.0f / 32768.0f);
            /* A finite file can taper its actual tail before the decoder
             * and the capture buffer cross into the next HTTP response. */
            if (draining && w - r <= edge_frames) {
                float remaining = fm_maxf(0.0f, (float)(w - r - 1u) - t);
                float edge = radio_edge(remaining*edge_scale);
                l *= edge;
                rr *= edge;
            }
            radio_frac += step;
            adv = radio_frac >> 16;
            radio_frac &= 0xFFFFu;
            r += adv < w - r ? adv : w - r;
        } else if (playing) {
            radio_underruns++;
        }
        if(radio_memory && radio_demo_on) {mosaic_demo_audio(&l,&rr);fresh=1;}
        {float ul,ur;int uf=plat_usb_audio_read(&ul,&ur);usb_ready|=uf;
         if(usb_source) {l=ul;rr=ur;fresh=uf;}}
        /* The capture omits network waits. Taper the next PCM at the
         * same join in both the monitor and the recorded take. */
        int capture_stream=!usb_source && !(radio_memory && radio_demo_on);
        if (!capture_stream || !fresh) loop_attack=0;
        if (loop_attack) {
            float edge=radio_edge((float)(loop_attack_total-loop_attack--)*attack_scale);
            l*=edge;
            rr*=edge;
            capture_attack=256u;
        } else if (capture_stream && fresh && capture_attack<256u) {
            float edge=(float)capture_attack++ * (1.0f / 256.0f);
            l*=edge;
            rr*=edge;
        }
        if(!radio_resampling) sam_capture(l,rr,fresh);
        if (!fresh || (draining && r==w)) capture_attack=0;
        /* Smooth the stream monitor and its sends after the dry capture tap.
         * Hold and taper the last output for 256 frames when PCM disappears. */
        if (capture_stream) {
            if (fresh) {
                fade = fm_minf(1.0f, fade + 1.0f / (2.0f * 44100.0f));
                tail_l = l *= fade;
                tail_r = rr *= fade;
                tail_frames = draining && r==w ? 0u : 256u;
            } else if (tail_frames) {
                float tail = (float)--tail_frames * (1.0f / 256.0f);
                l = tail_l * tail;
                rr = tail_r * tail;
                fade = 0;
            }
        } else {
            fade = 0;
            tail_frames = 0;
        }
        if(radio_memory) mosaic_mix(&l,&rr,fresh); /* monitoring follows the capture tap */
        fil_process(&l,&rr);
        field_limit(&l,&rr,&field_output_gain);
        if(radio_memory && delay_tick==1u) {
            float scale=gain*(1.0f/8388608.0f);mosaic_output_levels(l*scale,rr*scale);
        }
        o[2u * i] = (int32_t)(l * gain);
        o[2u * i + 1u] = (int32_t)(rr * gain);
    }
    pcm_r = r;sam_usb_ready=(uint8_t)usb_ready;
}

static const char *radio_status_str(void)
{
    static const char *const S[] = {"OFF", "CONNECTING", "BUFFERING", "PLAYING", "STOPPED"};
    return radio_st < 5u ? S[radio_st] : "?";
}
