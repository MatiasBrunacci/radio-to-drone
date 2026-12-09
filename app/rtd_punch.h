/* SPDX-License-Identifier: MPL-2.0
 * History playback adapted from Charles Vestal's fm1-radio app/radio.c,
 * revision 494c2a655f4cf3bd5130886133b6ab67103c6bf9.
 */
enum { PUNCH_OFF };
enum { PUNCH_DIV=6, PUNCH_HIST=2816 };
/* Preserve the tested network and Stretch buffer layout. */
enum { PUNCH_BYTES=PUNCH_HIST*sizeof(int16_t) };
static int16_t *punch_pcm;

typedef struct {
    unsigned write, count, phase, start, length;
    float sum, pos, speed, mix, sample, previous, handoff;
    uint8_t requested, source;
} RadioPunch;
