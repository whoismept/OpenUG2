
#include "movie_player.h"

#include "ea_adpcm.h"
#include "ea_movie.h"
#include "vp6.h"

#include <math.h>
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* PCM ring capacity in sample frames: 10 s at 32 kHz (stereo = 1.28 MB). */
#define MP_RING_FRAMES 320000

/* How far the pump may queue audio beyond what the host has already been handed.  One
 * second is enough that a 2048-sample (64 ms) callback never starves and small enough that
 * the ring cannot overflow while the slowest frame decodes. */
#define MP_AUDIO_LEAD 1.0
#define MP_GAP 0.2        /* picture this far ahead of the sound is a silent stretch */
#define MP_GAP_KEEP 0.08

/* ea_adpcm's own per-packet cap; a larger payload is rejected by the decoder. */
#define MP_PKT_CAP EA_ADPCM_MAX_SAMPLES_PER_PACKET

struct MoviePlayer {
    ea_movie *mov;
    ea_movie *aud;          /* second cursor: sound is decoded ahead of the picture */
    uint32_t aud_frames;    /* video packets the audio cursor has passed */
    int64_t aud_total;         /* sample frames queued so far, silence included */
    int aud_eos;
    vp6 *dec;

    int width, height;
    double fps;
    uint32_t hdr_frames;

    /* Decode cursor: `visual_frame` counts the video packets decoded so far; the picture on
     * screen is frame visual_frame - 1 (VP6 keeps no history beyond the last frame, so
     * catching up requires decoding each intervening frame).  `decode_target` is the frame index the last mp_step()
     * asked for, which a paced pump may not have reached yet. */
    uint32_t packets_frames;
    uint32_t visual_frame;
    uint32_t decode_target;
    int eos;    /* ea_movie_next reported end of data */
    int error;  /* container/decoder error: playback stops, the queue still drains */
    int opened; /* the first frame decoded */

    ea_adpcm_state adpcm;
    int16_t *pkt_pcm; /* per-packet decode scratch: MP_PKT_CAP * MP_CHANNELS samples */
    int16_t *ring;    /* MP_RING_FRAMES * MP_CHANNELS s16 samples, or NULL (no audio) */
    int64_t ring_head, ring_tail;
    int64_t played_frames; /* sample frames handed out by mp_take_audio */

    /* Audio packets after the declared video sequence. */
    uint32_t unpaired_audio;

    SDL_mutex *lock;
};

static int ring_usedLocked(const MoviePlayer *mp)
{
    return (int)(mp->ring_head - mp->ring_tail);
}

/* Copy [src, src + n * MP_CHANNELS) samples into the ring.  On overflow the oldest audio
 * is dropped: losing sound beats the alternatives of blocking the caller inside a lock the
 * audio callback waits on, or growing an unbounded queue. */
static void ring_writeLocked(MoviePlayer *mp, const int16_t *src, int n)
{
    int i;

    if (!mp->ring || n <= 0)
        return;
    if (n > MP_RING_FRAMES) {
        src += (n - MP_RING_FRAMES) * MP_CHANNELS;
        n = MP_RING_FRAMES;
    }
    if (ring_usedLocked(mp) + n > MP_RING_FRAMES)
        mp->ring_tail += ring_usedLocked(mp) + (long)n - MP_RING_FRAMES;
    for (i = 0; i < n; i++) {
        int64_t slot = (mp->ring_head + i) % MP_RING_FRAMES;

        mp->ring[slot * MP_CHANNELS + 0] = src[i * MP_CHANNELS + 0];
        mp->ring[slot * MP_CHANNELS + 1] = src[i * MP_CHANNELS + 1];
    }
    mp->ring_head += n;
}

/* Decode one SCDl payload and queue it (with no ring, just run the predictor so the sample
 * count and the predictor state stay truthful for a video-only host). */
static void push_audioLocked(MoviePlayer *mp, const ea_packet *p)
{
    int n = ea_adpcm_r3_decode(&mp->adpcm, p->data, p->size, mp->pkt_pcm,
                               (size_t)(mp->pkt_pcm ? MP_PKT_CAP : 0) * MP_CHANNELS);

    if (n < 0) {
        mp->error = 1;
        return;
    }
    if (n == 0)
        return;
    if (mp->aud_frames >= mp->hdr_frames)
        mp->unpaired_audio++;
    ring_writeLocked(mp, mp->pkt_pcm, n);
    mp->aud_total += n;
}

/* Walk the video cursor until `frames` video packets are decoded. */
static void pump_locked(MoviePlayer *mp, uint32_t frames)
{
    ea_packet p;

    while (!mp->error && !mp->eos && mp->packets_frames < frames) {
        int r = ea_movie_next(mp->mov, &p);

        if (r == 0) {
            mp->eos = 1;
            if (mp->packets_frames < mp->hdr_frames) mp->error = 1;
            break;
        }
        if (r < 0) {
            mp->error = 1;
            break;
        }
        switch (p.type) {
        case EA_PKT_VIDEO_KEY:
        case EA_PKT_VIDEO_DELTA:
            if (mp->packets_frames >= mp->hdr_frames) {
                mp->error = 1;
                return;
            }
            if (vp6_decode(mp->dec, p.data, p.size) != 0 ||
                vp6_width(mp->dec) != mp->width || vp6_height(mp->dec) != mp->height) {
                mp->error = 1;
                return; /* keep the last good picture rather than a torn one */
            }
            mp->packets_frames++;
            mp->visual_frame = mp->packets_frames;
            if (!mp->opened)
                mp->opened = 1;
            break;
        default:
            break;
        }
    }
}

/* A stretch of pictures without sound (story reels, up to several seconds) becomes silence, so
 * the sound after it stays with its picture. Ordinary interleave lags by under 0.1 s. */
static void pad_silenceLocked(MoviePlayer *mp)
{
    static const int16_t zero[1024 * MP_CHANNELS];
    double video = mp->aud_frames / mp->fps;

    if (video - (double)mp->aud_total / MP_SAMPLE_RATE <= MP_GAP)
        return;
    int64_t want = (int64_t)((video - MP_GAP_KEEP) * MP_SAMPLE_RATE);
    while (mp->aud_total < want) {
        int n = want - mp->aud_total < 1024 ? (int)(want - mp->aud_total) : 1024;
        ring_writeLocked(mp, zero, n);
        mp->aud_total += n;
    }
}

/* Walk the audio cursor until MP_AUDIO_LEAD seconds are queued, whatever the picture does. */
static void audio_fill_locked(MoviePlayer *mp)
{
    ea_packet p;

    while (mp->aud && !mp->error && !mp->aud_eos &&
           ring_usedLocked(mp) < (int)(MP_AUDIO_LEAD * MP_SAMPLE_RATE)) {
        int r = ea_movie_next(mp->aud, &p);

        if (r == 0) {
            mp->aud_eos = 1;
            break;
        }
        if (r < 0) {
            mp->error = 1;
            break;
        }
        if (p.type == EA_PKT_VIDEO_KEY || p.type == EA_PKT_VIDEO_DELTA) {
            mp->aud_frames++;
            if (mp->aud_total)
                pad_silenceLocked(mp);
        } else if (p.type == EA_PKT_AUDIO_DATA) {
            push_audioLocked(mp, &p);
        }
    }
}

/* Frame index whose display window contains `t`: frame k owns [k/fps, (k+1)/fps), so the
 * answer is floor(t*fps) as movie_player.h promises.  A boundary time computed as
 * k * (1/fps) can land a hair below the exact integer (30 fps: 1/30 is not representable),
 * so a small tolerance is applied before flooring.  Clamped so a time at or past
 * the end of the stream keeps the last frame on screen. */
static uint32_t frame_at(const MoviePlayer *mp, double t)
{
    double index = floor(t * mp->fps + 1e-6);
    uint32_t want = index >= mp->hdr_frames ? mp->hdr_frames - 1 : (uint32_t)index;

    if (mp->hdr_frames && want > mp->hdr_frames - 1)
        want = mp->hdr_frames - 1;
    return want;
}

/* Decode only the first picture; sound has its own cursor. */
static void prime_locked(MoviePlayer *mp)
{
    pump_locked(mp, 1);
}

MoviePlayer *mp_open(const char *path)
{
    MoviePlayer *mp;

    if (!path)
        return NULL;
    mp = (MoviePlayer *)calloc(1, sizeof(*mp));
    if (!mp)
        return NULL;
    if (!(mp->lock = SDL_CreateMutex())) {
        free(mp);
        return NULL;
    }
    mp->mov = ea_movie_open_file(path);
    if (!mp->mov) {
        SDL_DestroyMutex(mp->lock);
        free(mp);
        return NULL;
    }
    mp->dec = vp6_create();
    mp->pkt_pcm = (int16_t *)malloc((size_t)MP_PKT_CAP * MP_CHANNELS * sizeof(int16_t));
    mp->ring = (int16_t *)malloc((size_t)MP_RING_FRAMES * MP_CHANNELS * sizeof(int16_t));
    mp->width = ea_movie_width(mp->mov);
    mp->height = ea_movie_height(mp->mov);
    mp->fps = ea_movie_fps(mp->mov);
    mp->hdr_frames = ea_movie_frame_count(mp->mov);

    /* Allocate both cursors before playback starts. */
    if (!mp->dec || !mp->pkt_pcm || !mp->ring || mp->fps <= 0.0 || mp->fps > 240.0 ||
        mp->hdr_frames == 0 || (double)mp->hdr_frames / mp->fps > 3600.0 || mp->hdr_frames > 240u * 60u * 60u ||
        mp->width > 1024 || mp->height > 1024) {
        mp_close(mp);
        return NULL;
    }
    ea_adpcm_r3_reset(&mp->adpcm, MP_CHANNELS);
    if (mp->ring && !(mp->aud = ea_movie_clone(mp->mov))) {
        mp_close(mp);
        return NULL;
    }
    prime_locked(mp);
    if (!mp->opened || vp6_width(mp->dec) != mp->width || vp6_height(mp->dec) != mp->height) {
        mp_close(mp);
        return NULL;
    }
    return mp;
}

void mp_close(MoviePlayer *mp)
{
    if (!mp)
        return;
    SDL_DestroyMutex(mp->lock);
    vp6_destroy(mp->dec);
    free(mp->pkt_pcm);
    free(mp->ring);
    ea_movie_close(mp->aud);
    ea_movie_close(mp->mov);
    free(mp);
}

int mp_width(const MoviePlayer *mp) { return mp ? mp->width : 0; }
int mp_height(const MoviePlayer *mp) { return mp ? mp->height : 0; }
double mp_fps(const MoviePlayer *mp) { return mp ? mp->fps : 0.0; }
uint32_t mp_frame_count(const MoviePlayer *mp) { return mp ? mp->hdr_frames : 0; }
int mp_has_audio(const MoviePlayer *mp) { return mp ? (mp->ring != NULL) : 0; }
uint32_t mp_unpaired_audio_packets(const MoviePlayer *mp)
{
    return mp ? mp->unpaired_audio : 0;
}

const uint8_t *mp_frame(const MoviePlayer *mp, int plane)
{
    if (!mp || !mp->dec || plane < 0 || plane > 2)
        return NULL;
    return vp6_plane(mp->dec, plane, NULL);
}

int mp_y_stride(const MoviePlayer *mp)
{
    int stride = 0;

    if (mp && mp->dec)
        vp6_plane(mp->dec, 0, &stride);
    return stride;
}

int mp_c_stride(const MoviePlayer *mp)
{
    int stride = 0;

    if (mp && mp->dec)
        vp6_plane(mp->dec, 1, &stride);
    return stride;
}

int mp_take_audio(MoviePlayer *mp, int16_t *out, int max_frames)
{
    int taken = 0;

    if (!mp || !mp->ring || !out || max_frames <= 0)
        return 0;
    SDL_LockMutex(mp->lock);
    while (taken < max_frames && mp->ring_tail < mp->ring_head) {
        int64_t slot = mp->ring_tail % MP_RING_FRAMES;

        out[taken * MP_CHANNELS + 0] = mp->ring[slot * MP_CHANNELS + 0];
        out[taken * MP_CHANNELS + 1] = mp->ring[slot * MP_CHANNELS + 1];
        mp->ring_tail++;
        taken++;
    }
    mp->played_frames += taken;
    SDL_UnlockMutex(mp->lock);
    return taken;
}

/* The counters below are mutex-guarded state, so the const handle is cast away here. */
int64_t mp_played_audio_frames(const MoviePlayer *mp)
{
    MoviePlayer *m = (MoviePlayer *)mp;
    int64_t v = 0;

    if (!m)
        return 0;
    SDL_LockMutex(m->lock);
    v = m->played_frames;
    SDL_UnlockMutex(m->lock);
    return v;
}

int64_t mp_queued_audio_frames(const MoviePlayer *mp)
{
    MoviePlayer *m = (MoviePlayer *)mp;
    int64_t v = 0;

    if (!m)
        return 0;
    SDL_LockMutex(m->lock);
    v = ring_usedLocked(m);
    SDL_UnlockMutex(m->lock);
    return v;
}

int64_t mp_total_audio_frames(const MoviePlayer *mp)
{
    MoviePlayer *m = (MoviePlayer *)mp;
    int64_t v = 0;

    if (!m)
        return 0;
    SDL_LockMutex(m->lock);
    v = m->ring_head;
    SDL_UnlockMutex(m->lock);
    return v;
}

uint32_t mp_current_frame(const MoviePlayer *mp)
{
    if (!mp || !mp->visual_frame)
        return 0;
    return mp->visual_frame - 1; /* the index of the picture mp_frame() returns */
}

uint32_t mp_pending_frame(const MoviePlayer *mp)
{
    return mp ? mp->decode_target : 0;
}

int mp_step(MoviePlayer *mp, double now_seconds)
{
    uint32_t want, first;
    int changed;

    if (!mp)
        return -1;
    SDL_LockMutex(mp->lock);
    if (!(now_seconds > 0.0)) /* also catches NaN */
        now_seconds = 0.0;

    want = frame_at(mp, now_seconds); /* frame k owns [k/fps, (k+1)/fps) */
    mp->decode_target = want;
    first = mp->visual_frame ? mp->visual_frame - 1 : 0;
    changed = (int)(want > first);

    /* The clock is the only gate on the video; sound has its own cursor. */
    if (want + 1 > mp->visual_frame)
        pump_locked(mp, want + 1);
    if (mp->packets_frames >= mp->hdr_frames)
        pump_locked(mp, UINT32_MAX);
    audio_fill_locked(mp);

    if (mp->error) {
        SDL_UnlockMutex(mp->lock);
        return -1;
    }
    SDL_UnlockMutex(mp->lock);
    return changed;
}

int mp_done(MoviePlayer *mp)
{
    int done;

    if (!mp)
        return 1;
    SDL_LockMutex(mp->lock);
    done = (mp->eos || mp->error) && (mp->aud_eos || !mp->aud || mp->error) &&
           ring_usedLocked(mp) == 0 && mp->opened &&
           (!mp->hdr_frames || mp->packets_frames >= mp->hdr_frames || mp->error);
    SDL_UnlockMutex(mp->lock);
    return done ? 1 : 0;
}

int mp_audio_done(MoviePlayer *mp)
{
    int done;

    if (!mp || !mp->aud)
        return 1;
    SDL_LockMutex(mp->lock);
    done = (mp->aud_eos || mp->error) && ring_usedLocked(mp) == 0;
    SDL_UnlockMutex(mp->lock);
    return done;
}

int mp_rewind(MoviePlayer *mp)
{
    if (!mp)
        return -1;
    SDL_LockMutex(mp->lock);
    ea_movie_rewind(mp->mov);
    if (mp->aud)
        ea_movie_rewind(mp->aud);
    mp->aud_frames = 0;
    mp->aud_total = 0;
    mp->aud_eos = 0;
    mp->packets_frames = 0;
    mp->visual_frame = 0;
    mp->decode_target = 0;
    mp->eos = 0;
    mp->error = 0;
    mp->opened = 0;
    mp->unpaired_audio = 0;
    mp->ring_head = mp->ring_tail = 0;
    mp->played_frames = 0;
    ea_adpcm_r3_reset(&mp->adpcm, MP_CHANNELS);
    prime_locked(mp);
    if (!mp->opened)
        mp->error = 1;
    SDL_UnlockMutex(mp->lock);
    return mp->opened ? 0 : -1;
}
