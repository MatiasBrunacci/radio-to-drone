/* SPDX-License-Identifier: MPL-2.0
 * History playback adapted from Charles Vestal's fm1-radio app/radio.c,
 * revision 494c2a655f4cf3bd5130886133b6ab67103c6bf9.
 */
enum { PUNCH_OFF };
enum { PUNCH_DIV=6 };
typedef struct {
    unsigned write, count, phase, start, length;
    float sum, pos, speed, mix, sample, previous, handoff;
    uint8_t requested, source;
} RadioPunch;
