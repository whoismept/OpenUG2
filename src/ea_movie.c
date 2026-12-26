/* EA VP6 container: 8-byte chunk headers and little-endian sizes.
 * https://wiki.multimedia.cx/index.php/Electronic_Arts_VP6 */
#include "data_path.h"

#include "ea_movie.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ea_movie {
    const uint8_t *data;
    size_t len;
    uint8_t *owned;
    size_t pos, start;
    int width, height;
    uint32_t frames, max_chunk, rate, scale;
};

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

ea_movie *ea_movie_open_mem(const uint8_t *data, size_t len)
{
    ea_movie *m;
    uint32_t sz;
    const uint8_t *h;

    if (!data || len > EA_MOVIE_MAX_BYTES || len < 8 + 24 || memcmp(data, "MVhd", 4) != 0)
        return NULL;
    sz = rd32(data + 4);
    if (sz < 8 + 24 || sz > len)
        return NULL;
    m = (ea_movie *)calloc(1, sizeof(*m));
    if (!m)
        return NULL;
    m->data = data;
    m->len = len;
    h = data + 8;
    m->width = (int)rd16(h + 4);
    m->height = (int)rd16(h + 6);
    m->frames = rd32(h + 8);
    m->max_chunk = rd32(h + 12);
    m->rate = rd32(h + 16);
    m->scale = rd32(h + 20);
    m->pos = m->start = sz;
    if (m->width <= 0 || m->height <= 0 || m->scale == 0 || m->rate == 0) {
        free(m);
        return NULL;
    }
    return m;
}

ea_movie *ea_movie_open_file(const char *path)
{
    FILE *f = n2_data_fopen(path, "rb");
    uint8_t *buf;
    long n;
    ea_movie *m;

    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || (unsigned long)n > EA_MOVIE_MAX_BYTES || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (uint8_t *)malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    m = ea_movie_open_mem(buf, (size_t)n);
    if (!m) {
        free(buf);
        return NULL;
    }
    m->owned = buf;
    return m;
}

void ea_movie_close(ea_movie *m)
{
    if (!m)
        return;
    free(m->owned);
    free(m);
}

ea_movie *ea_movie_clone(const ea_movie *m)
{
    return m ? ea_movie_open_mem(m->data, m->len) : NULL;
}

int ea_movie_width(const ea_movie *m) { return m->width; }
int ea_movie_height(const ea_movie *m) { return m->height; }
uint32_t ea_movie_frame_count(const ea_movie *m) { return m->frames; }
uint32_t ea_movie_max_chunk(const ea_movie *m) { return m->max_chunk; }

double ea_movie_fps(const ea_movie *m)
{
    return (double)m->rate / (double)m->scale;
}

void ea_movie_fps_ratio(const ea_movie *m, uint32_t *num, uint32_t *den)
{
    if (num)
        *num = m->rate;
    if (den)
        *den = m->scale;
}

void ea_movie_rewind(ea_movie *m)
{
    m->pos = m->start;
}

int ea_movie_next(ea_movie *m, ea_packet *pkt)
{
    const uint8_t *c;
    uint32_t sz;

    if (m->pos >= m->len)
        return 0;
    if (m->len - m->pos < 8)
        return -1;
    c = m->data + m->pos;
    sz = rd32(c + 4);
    if (sz < 8 || sz > m->len - m->pos)
        return -1;
    if (!memcmp(c, "MV0K", 4))
        pkt->type = EA_PKT_VIDEO_KEY;
    else if (!memcmp(c, "MV0F", 4))
        pkt->type = EA_PKT_VIDEO_DELTA;
    else if (!memcmp(c, "SCHl", 4))
        pkt->type = EA_PKT_AUDIO_HEADER;
    else if (!memcmp(c, "SCDl", 4))
        pkt->type = EA_PKT_AUDIO_DATA;
    else if (!memcmp(c, "SCCl", 4))
        pkt->type = EA_PKT_AUDIO_COUNT;
    else if (!memcmp(c, "SCEl", 4))
        pkt->type = EA_PKT_AUDIO_END;
    else
        pkt->type = EA_PKT_OTHER;
    pkt->data = c + 8;
    pkt->size = sz - 8;
    pkt->file_offset = m->pos;
    m->pos += sz;
    return 1;
}
