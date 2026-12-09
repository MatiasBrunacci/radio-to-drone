/* SPDX-License-Identifier: MPL-2.0
 * Momentary chops adapted from Charles Vestal's fm1-radio app/radio.c,
 * revision 494c2a655f4cf3bd5130886133b6ab67103c6bf9.
 */
typedef struct {
    uint32_t phase, period;
    float gain;
    uint8_t requested, held;
} RadioChop;
