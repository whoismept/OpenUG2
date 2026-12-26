/* The movie host's PCM ring between the main thread (mpcm_push) and the audio callback
 * (mpcm_fill): single producer and consumer, serialized by the host device lock. 32 kHz stereo in, mono out. */
#ifndef MOVIE_PCM_H
#define MOVIE_PCM_H

#include <stdint.h>

#define MPCM_CAP  32768   /* sample frames: 1 s */
#define MPCM_LEAD 16000   /* kept decoded ahead of the callback: 500 ms */

typedef struct {
    int16_t pcm[MPCM_CAP * 2];
    int64_t head, tail;       /* stream positions, in sample frames */
    unsigned fraction;
    int eof;               /* no more sound is coming: silence is not an underrun */
    int64_t underruns;        /* callback buffers that ran dry */
    int64_t missing;          /* output samples of silence in them */
} MoviePcm;

/* Sample frames the producer should push now. */
static inline int mpcm_room(const MoviePcm *r)
{
    int64_t head = r->head, tail = r->tail < head ? r->tail : head;
    int64_t room = MPCM_LEAD - (head - tail);
    return room > 0 ? (int)room : 0;
}

static inline void mpcm_push(MoviePcm *r, const int16_t *stereo, int frames)
{
    int64_t head = r->head;
    for (int i = 0; i < frames; i++) {
        int64_t slot = (head + i) % MPCM_CAP;
        r->pcm[slot * 2] = stereo[i * 2];
        r->pcm[slot * 2 + 1] = stereo[i * 2 + 1];
    }
    r->head = head + frames;        /* slots are filled before the head moves past them */
}

/* Down-mix and linear resample, fixed point. An empty ring gives silence. */
static inline void mpcm_fill(MoviePcm *r, int16_t *out, int frames, int in_rate, int out_rate)
{
    const long step = (long)((double)in_rate / out_rate * 65536.0 + 0.5);
    const int64_t head = r->head;
    int64_t pos = ((r->tail > head ? head : r->tail) << 16) + r->fraction;
    int dry = 0;
    for (int i = 0; i < frames; i++, pos += step) {
        const int64_t idx = (pos >> 16);
        const long frac = (long)(pos & 0xffff);
        if (idx >= head) { out[i] = 0; dry++; continue; }
        const long a = idx % MPCM_CAP, b = (idx + 1 < head ? idx + 1 : idx) % MPCM_CAP;
        int left = r->pcm[a * 2] + (int)(((int64_t)(r->pcm[b * 2] - r->pcm[a * 2]) * frac) >> 16);
        int right = r->pcm[a * 2 + 1] + (int)(((int64_t)(r->pcm[b * 2 + 1] - r->pcm[a * 2 + 1]) * frac) >> 16);
        int v = (left + right) / 2;
        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    r->tail = pos >> 16;
    r->fraction = (unsigned)(pos & 0xffff);
    if (dry && !r->eof) { r->underruns++; r->missing += dry; }
}

#endif
