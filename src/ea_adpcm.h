
#ifndef EA_ADPCM_H
#define EA_ADPCM_H

#include <stddef.h>
#include <stdint.h>

/* Sanity cap on samples per channel per packet (retail max ~1288; 4096 is generous). */
#define EA_ADPCM_MAX_SAMPLES_PER_PACKET 4096

typedef struct {
    int32_t cur[2];   /* predictor: last output sample per channel (persists across packets) */
    int32_t prev[2];  /* predictor: the sample before cur */
    int channels;     /* 1 or 2, set by ea_adpcm_r3_reset() */
} ea_adpcm_state;

/* Clear the predictor state and set the channel count (call at stream start / seek).
 * `channels` other than 1 is treated as 2. */
void ea_adpcm_r3_reset(ea_adpcm_state *st, int channels);

/* Decode one audio packet (the SCDl payload) into interleaved s16 `out`
 * (stereo: L,R,L,R,...; mono: L,L,...).  `out` may be NULL to count only.
 * Returns the number of samples PER CHANNEL produced, or -1 on a malformed packet.
 * `max_samples` is the capacity of `out` in total samples (stereo: 2 * per-channel);
 * a non-NULL `out` smaller than the whole packet is rejected (-1) so the predictor
 * never advances past the caller's visible output.  The predictor state persists
 * packet-to-packet; see ea_adpcm_r3_reset(). */
int ea_adpcm_r3_decode(ea_adpcm_state *st, const uint8_t *pkt, size_t len,
                       int16_t *out, size_t max_samples);

#endif
