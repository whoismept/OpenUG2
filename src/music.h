/* In-game music: EA SCHl streams in SDATA/sdat.viv pfdata/MusicSFx.mus.
 * Codec 23 (PT tag 0xa0 = 0x17) carries MPEG-1 layer-3 granules in EA's own packing; this module
 * rebuilds standard MPEG frames from them and decodes with third_party/minimp3. */
#ifndef MUSIC_H
#define MUSIC_H

#include <stdint.h>
#include <stdio.h>

#define MUSIC_MAX_STREAMS 64

typedef struct MusicFile {
    FILE *f;
    uint32_t mus_off, mus_size;         /* MusicSFx.mus inside the archive */
    uint32_t mpf_off, mpf_size;
    int nstreams;
    uint32_t stream_off[MUSIC_MAX_STREAMS];  /* SCHl offsets relative to the .mus start */
    uint32_t stream_len[MUSIC_MAX_STREAMS];  /* frames, from the MPF section table (x32) */
    int nsongs;
    int song_stream[MUSIC_MAX_STREAMS];      /* saved track index -> stream */
    char error[96];
} MusicFile;

typedef struct MusicStream MusicStream;

/* Opens <dataroot>/SDATA/sdat.viv and indexes the SCHl streams of MusicSFx.mus. 1 ok, 0 error. */
int  music_open(MusicFile *m, const char *dataroot);
void music_close(MusicFile *m);

/* Stream playing song `song` (0..nsongs-1), or -1. */
int  music_song_stream(const MusicFile *m, int song);

/* Stream `index` (0..nstreams-1). Keep m open until streams are closed.
 * Main thread only; rate/channels from the PT header. NULL on error. */
MusicStream *music_stream_open(MusicFile *m, int index, int *rate, int *channels);
/* Up to `frames` interleaved s16 frames into out; returns frames written, 0 at the end. */
int  music_stream_read(MusicStream *s, int16_t *out, int frames);
void music_stream_close(MusicStream *s);

/* Exposed for tests: rebuilds one MPEG-1 layer-3 frame from two EA granules starting at bit
 * *bitpos of buf (len bytes). Returns the frame length in bytes written to frame (cap bytes),
 * 0 if the data is not a granule pair, -1 on malformed input. Advances *bitpos past both granules
 * (each granule ends on a byte boundary). */
int  music_ea_frame(const uint8_t *buf, size_t len, size_t *bitpos, uint8_t *frame, size_t cap);

#endif
