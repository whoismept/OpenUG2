/* Clocked VP6 pictures and a synchronized queue of 32 kHz stereo PCM. */
#ifndef MOVIE_PLAYER_H
#define MOVIE_PLAYER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MoviePlayer MoviePlayer;

#define MP_SAMPLE_RATE 32000
#define MP_CHANNELS 2

/* Open a movie (container + first video frame decoded eagerly, so width/height/frame
 * count and the first picture are available before the first mp_step).
 * Returns NULL if the file cannot be read, is not an EA movie, has no decodable video
 * frame, or exceeds the supported size, duration or frame rate. */
MoviePlayer *mp_open(const char *path);
void mp_close(MoviePlayer *mp);

/* Container facts (valid from mp_open until mp_close). */
int mp_width(const MoviePlayer *mp);
int mp_height(const MoviePlayer *mp);
double mp_fps(const MoviePlayer *mp);
uint32_t mp_frame_count(const MoviePlayer *mp);
int mp_has_audio(const MoviePlayer *mp);

const uint8_t *mp_frame(const MoviePlayer *mp, int plane);
int mp_y_stride(const MoviePlayer *mp);
int mp_c_stride(const MoviePlayer *mp);

/* Decode forward to wall time `now_seconds` (seconds since the stream started; frame k
 * is the picture for floor(now_seconds * fps)).  Repeated calls with a time inside the
 * current frame's window decode nothing.  Returns 1 when a new frame became visible by
 * this call, 0 when the picture is unchanged, -1 on a container/decoder error.
 * If `now` jumps ahead (a stalled host), the frames in between are decoded and dropped so
 * the due one is on screen after this call. Audio is decoded ahead into the queue. */
int mp_step(MoviePlayer *mp, double now_seconds);

/* Pull up to `max_frames` stereo frames (max_frames * MP_CHANNELS samples) of pending
 * PCM into `out` (s16 interleaved, MP_SAMPLE_RATE).  Returns the number of sample
 * *frames* copied; a short return only means the queue was not that full (or `mp` is
 * NULL), never an error.  The host drains this on its main thread. */
int mp_take_audio(MoviePlayer *mp, int16_t *out, int max_frames);

int64_t mp_played_audio_frames(const MoviePlayer *mp);
int64_t mp_queued_audio_frames(const MoviePlayer *mp);
int64_t mp_total_audio_frames(const MoviePlayer *mp);
uint32_t mp_current_frame(const MoviePlayer *mp);
/* The frame the last mp_step() asked for. */
uint32_t mp_pending_frame(const MoviePlayer *mp);

/* 1 once the last video frame is displayed and no audio is pending (or the stream hit
 * an error / end of file early), else 0. */
int mp_done(MoviePlayer *mp);
/* 1 once the whole soundtrack has been handed out: silence after this is not an underrun. */
int mp_audio_done(MoviePlayer *mp);

/* Rewind to the first frame and reset the audio predictor and queue (the movie restarts
 * at t = 0).  Returns 0 on success, -1 when the stream cannot be replayed. */
int mp_rewind(MoviePlayer *mp);

uint32_t mp_unpaired_audio_packets(const MoviePlayer *mp);

#ifdef __cplusplus
}
#endif

#endif /* MOVIE_PLAYER_H */
