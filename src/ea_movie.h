
#ifndef EA_MOVIE_H
#define EA_MOVIE_H

#include <stddef.h>
#include <stdint.h>

/* Files are loaded into memory; keep damaged sizes bounded. */
#define EA_MOVIE_MAX_BYTES (128u * 1024u * 1024u)

typedef enum {
    EA_PKT_VIDEO_KEY = 0,  /* MV0K: VP6 intra frame */
    EA_PKT_VIDEO_DELTA,    /* MV0F: VP6 inter frame */
    EA_PKT_AUDIO_HEADER,   /* SCHl */
    EA_PKT_AUDIO_DATA,     /* SCDl */
    EA_PKT_AUDIO_COUNT,    /* SCCl */
    EA_PKT_AUDIO_END,      /* SCEl */
    EA_PKT_OTHER
} ea_packet_type;

typedef struct {
    ea_packet_type type;
    const uint8_t *data;   /* payload (chunk header stripped), valid while movie open */
    uint32_t size;         /* payload size in bytes */
    size_t file_offset;  /* offset of the chunk header in the file */
} ea_packet;

typedef struct ea_movie ea_movie;

/* Open from memory (not copied, must outlive the movie) or from a file. */
ea_movie *ea_movie_open_mem(const uint8_t *data, size_t len);
ea_movie *ea_movie_open_file(const char *path);
void ea_movie_close(ea_movie *m);
/* A second read cursor on the same data, from the start; close it before the original. */
ea_movie *ea_movie_clone(const ea_movie *m);

int ea_movie_width(const ea_movie *m);
int ea_movie_height(const ea_movie *m);
uint32_t ea_movie_frame_count(const ea_movie *m);   /* from MVhd */
uint32_t ea_movie_max_chunk(const ea_movie *m);
double ea_movie_fps(const ea_movie *m);
void ea_movie_fps_ratio(const ea_movie *m, uint32_t *num, uint32_t *den);

/* Next packet: 1 = packet returned, 0 = end of file, -1 = corrupt chunk. */
int ea_movie_next(ea_movie *m, ea_packet *pkt);
void ea_movie_rewind(ea_movie *m);

#endif
