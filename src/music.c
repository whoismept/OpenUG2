/* In-game music decoder; see music.h. */
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#include "../third_party/minimp3/minimp3.h"
#include "music.h"
#include "data_path.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* ---- big-endian bit access ---- */
static unsigned getbits(const uint8_t *b, size_t len, size_t *pos, int n, int *bad)
{
    unsigned v = 0;
    for (int i = 0; i < n; i++, (*pos)++) {
        if ((*pos >> 3) >= len) { *bad = 1; return 0; }
        v = (v << 1) | ((b[*pos >> 3] >> (7 - (*pos & 7))) & 1u);
    }
    return v;
}
static void putbits(uint8_t *b, size_t *pos, unsigned v, int n)
{
    for (int i = n - 1; i >= 0; i--, (*pos)++) {
        uint8_t m = (uint8_t)(0x80u >> (*pos & 7));
        if ((v >> i) & 1u) b[*pos >> 3] |= m; else b[*pos >> 3] &= (uint8_t)~m;
    }
}
static void copybits(uint8_t *dst, size_t *dpos, const uint8_t *src, size_t len, size_t spos, size_t n, int *bad)
{
    while (n) {
        int k = n > 24 ? 24 : (int)n;
        putbits(dst, dpos, getbits(src, len, &spos, k, bad), k);
        n -= (size_t)k;
    }
}

/* One EA granule (variant EL31): 8-bit flag, MPEG version/rate/mode/mode-extension (2 bits each),
 * granule index (1), scfsi (4 per channel, granule 1 of MPEG-1 only), 59-bit MPEG-1 side info per
 * channel, the channels' main data, then the next byte boundary. */
typedef struct Granule {
    unsigned flag, ver, sr, mode, modeext, index, nch, scfsi[2];
    size_t side_pos, main_pos, main_bits;
} Granule;

static int read_granule(const uint8_t *b, size_t len, size_t *pos, Granule *g)
{
    int bad = 0;
    memset(g, 0, sizeof *g);
    g->flag = getbits(b, len, pos, 8, &bad);
    g->ver = getbits(b, len, pos, 2, &bad);
    g->sr = getbits(b, len, pos, 2, &bad);
    g->mode = getbits(b, len, pos, 2, &bad);
    g->modeext = getbits(b, len, pos, 2, &bad);
    g->index = getbits(b, len, pos, 1, &bad);
    if (bad || g->flag || g->ver != 3 || g->sr == 3) return 0;   /* MPEG-1 only; trailers unsupported */
    g->nch = g->mode == 3 ? 1 : 2;
    if (g->index == 1)
        for (unsigned c = 0; c < g->nch; c++) g->scfsi[c] = getbits(b, len, pos, 4, &bad);
    g->side_pos = *pos;
    for (unsigned c = 0; c < g->nch; c++) {
        size_t p = *pos;
        g->main_bits += getbits(b, len, &p, 12, &bad);           /* part2_3_length */
        *pos += 59;
    }
    g->main_pos = *pos;
    *pos += g->main_bits;
    *pos = (*pos + 7) & ~(size_t)7;
    return !bad && (*pos >> 3) <= len;
}

static const int kbps[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
static const int rates[3] = {44100, 48000, 32000};

int music_ea_frame(const uint8_t *buf, size_t len, size_t *bitpos, uint8_t *frame, size_t cap)
{
    size_t pos = *bitpos;
    Granule g0, g1;
    if ((pos >> 3) >= len || buf[pos >> 3] == 0xee) return 0;
    if (!read_granule(buf, len, &pos, &g0) || g0.index != 0) return 0;
    if (!read_granule(buf, len, &pos, &g1) || g1.index != 1 || g1.nch != g0.nch ||
        g1.sr != g0.sr || g1.mode != g0.mode) return -1;
    size_t side = g0.nch == 1 ? 17 : 32;
    size_t need = 4 + side + (g0.main_bits + g1.main_bits + 7) / 8;
    int bi = 0, size = 0;
    for (int i = 1; i < 15; i++) {
        size = 144 * kbps[i] * 1000 / rates[g0.sr];
        if ((size_t)size >= need) { bi = i; break; }
    }
    if (!bi || (size_t)size > cap) return -1;
    memset(frame, 0, (size_t)size);
    size_t w = 0;
    int bad = 0;
    putbits(frame, &w, 0x7ff, 11); putbits(frame, &w, 3, 2); putbits(frame, &w, 1, 2);
    putbits(frame, &w, 1, 1);                         /* no CRC */
    putbits(frame, &w, (unsigned)bi, 4); putbits(frame, &w, g0.sr, 2);
    putbits(frame, &w, 0, 2);                         /* padding, private */
    putbits(frame, &w, g0.mode, 2); putbits(frame, &w, g0.modeext, 2);
    putbits(frame, &w, 0, 4);                         /* copyright, original, emphasis */
    putbits(frame, &w, 0, 9);                         /* main_data_begin: no reservoir */
    putbits(frame, &w, 0, g0.nch == 1 ? 5 : 3);
    for (unsigned c = 0; c < g0.nch; c++) putbits(frame, &w, g1.scfsi[c], 4);
    copybits(frame, &w, buf, len, g0.side_pos, 59 * g0.nch, &bad);
    copybits(frame, &w, buf, len, g1.side_pos, 59 * g1.nch, &bad);
    copybits(frame, &w, buf, len, g0.main_pos, g0.main_bits, &bad);
    copybits(frame, &w, buf, len, g1.main_pos, g1.main_bits, &bad);
    if (bad) return -1;
    *bitpos = pos;
    return size;
}

/* ---- archive ---- */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int seek_file(FILE *f, uint64_t offset)
{
    return offset > LONG_MAX ? -1 : fseek(f, (long)offset, SEEK_SET);
}

int music_open(MusicFile *m, const char *dataroot)
{
    char path[1024];
    uint8_t h[16];
    memset(m, 0, sizeof *m);
    if (!dataroot || snprintf(path, sizeof path, "%s/SDATA/sdat.viv", dataroot) >= (int)sizeof path) return 0;
    if (!(m->f = n2_data_fopen(path, "rb")) || fread(h, 1, 16, m->f) != 16 || memcmp(h, "BIG", 3)) {
        snprintf(m->error, sizeof m->error, "cannot read SDATA/sdat.viv"); music_close(m); return 0;
    }
    if (fseek(m->f, 0, SEEK_END)) { music_close(m); return 0; }
    long file_size = ftell(m->f);
    if (file_size < 16 || fseek(m->f, 16, SEEK_SET)) { music_close(m); return 0; }
    uint32_t n = be32(h + 8);
    if (n > 4096) { music_close(m); return 0; }
    for (uint32_t i = 0; i < n && i < 4096; i++) {
        uint8_t e[8]; char name[128]; int k = 0, c;
        if (fread(e, 1, 8, m->f) != 8) { music_close(m); return 0; }
        while ((c = fgetc(m->f)) > 0 && k < 127) name[k++] = (char)c;
        name[k] = 0;
        if (c != 0 || (uint64_t)be32(e) + be32(e + 4) > (uint64_t)file_size) {
            music_close(m); return 0;
        }
        if (!strcmp(name, "pfdata/MusicSFx.mus")) { m->mus_off = be32(e); m->mus_size = be32(e + 4); }
        if (!strcmp(name, "pfdata/MusicSFx.mpf")) { m->mpf_off = be32(e); m->mpf_size = be32(e + 4); }
    }
    if (!m->mus_size) { snprintf(m->error, sizeof m->error, "no pfdata/MusicSFx.mus"); music_close(m); return 0; }
    /* Streams are SCHl..SCEl runs separated by zero padding: walk blocks, skip padding in 4-byte steps. */
    uint32_t p = 0;
    unsigned blocks = 0;
    while (p <= m->mus_size && m->mus_size - p >= 8 && m->nstreams < MUSIC_MAX_STREAMS) {
        if (++blocks > (1u << 20)) { music_close(m); return 0; }
        uint8_t b[8];
        if (seek_file(m->f, (uint64_t)m->mus_off + p) || fread(b, 1, 8, m->f) != 8) break;
        if (!memcmp(b, "SC", 2)) {
            uint32_t sz = le32(b + 4);
            if (sz < 8 || sz > m->mus_size - p) break;
            if (!memcmp(b, "SCHl", 4)) m->stream_off[m->nstreams++] = p;
            p += sz;
        } else {
            if (le32(b)) { music_close(m); return 0; }
            p += 4;
        }
    }
    /* MPF ("xDFP" v4): u16 node offsets (x4 bytes) from 0x20, then the nodes; the section table
     * (u32 offset/128, u32 length/32 per section) ends the file. Song nodes of kind
     * 20 00 00 10 10 04 carry 1-based sections; their order is used for saved track indices. */
    if (m->mpf_size >= 0x24 && m->mpf_size <= 65536) {
        uint8_t *d = malloc(m->mpf_size);
        if (d && !seek_file(m->f, m->mpf_off) && fread(d, 1, m->mpf_size, m->f) == m->mpf_size &&
            !memcmp(d, "xDFP", 4)) {
            unsigned first = (d[0x20] | d[0x21] << 8) * 4u;
            unsigned nnodes = first >= 0x24 && first <= m->mpf_size ? (first - 0x20) / 2 : 0;

            for (unsigned i = 0; i < nnodes; i++) {
                unsigned a = (d[0x20 + 2 * i] | d[0x21 + 2 * i] << 8) * 4u;
                if (a + 20 > m->mpf_size) break;
                if (!memcmp(d + a + 2, "\x20\x00\x00\x10\x10\x04", 6) && m->nsongs < MUSIC_MAX_STREAMS) {
                    int sec = (d[a] | d[a + 1] << 8) - 1;
                    m->song_stream[m->nsongs++] = sec >= 0 && sec < m->nstreams ? sec : -1;
                }
            }
            /* The section table is the file's last 8 * nstreams bytes; check it against the SCHl walk. */
            unsigned table = m->mpf_size >= 8u * (unsigned)m->nstreams ? m->mpf_size - 8u * (unsigned)m->nstreams : m->mpf_size;
            for (int i = 0; i < m->nstreams && table + 8u * (unsigned)(i + 1) <= m->mpf_size; i++)
                if ((uint64_t)le32(d + table + 8 * i) * 128 == m->stream_off[i] &&
                    le32(d + table + 8 * i + 4) <= UINT32_MAX / 32)
                    m->stream_len[i] = le32(d + table + 8 * i + 4) * 32u;
        }
        free(d);
    }
    if (!m->nstreams) { music_close(m); return 0; }
    return 1;
}

int music_song_stream(const MusicFile *m, int song)
{
    return song >= 0 && song < m->nsongs ? m->song_stream[song] : -1;
}

void music_close(MusicFile *m)
{
    if (m->f) fclose(m->f);
    m->f = NULL;
}

/* ---- streaming ---- */
struct MusicStream {
    MusicFile *m;
    uint32_t pos, end;
    int rate, channels, done;
    mp3dec_t dec;
    int16_t *pcm; int npcm, rd;        /* decoded frames waiting to be read (interleaved) */
};

static int read_pt(const uint8_t *d, size_t len, int *rate, int *channels, int *codec)
{
    size_t p = 4;                       /* after "PT\0\0" */
    while (p + 2 <= len) {
        unsigned tag = d[p++];
        if (tag == 0xff) break;
        if (tag == 0xfc || tag == 0xfd || tag == 0xfe) continue;
        unsigned n = d[p++]; uint32_t v = 0;
        if (p + n > len || ((tag == 0x84 || tag == 0x82 || tag == 0xa0) && n > 4)) return 0;
        for (unsigned i = 0; i < n; i++) v = v << 8 | d[p + i];
        p += n;
        if (tag == 0x84) *rate = (int)v;
        else if (tag == 0x82) *channels = (int)v;
        else if (tag == 0xa0) *codec = (int)v;
    }
    return 1;
}

MusicStream *music_stream_open(MusicFile *m, int index, int *rate, int *channels)
{
    if (!m->f || index < 0 || index >= m->nstreams) return NULL;
    uint8_t h[256];
    uint32_t off = m->stream_off[index];
    if (seek_file(m->f, (uint64_t)m->mus_off + off) || fread(h, 1, 8, m->f) != 8) return NULL;
    uint32_t sz = le32(h + 4);
    if (sz < 12 || sz > m->mus_size - off || sz > sizeof h || fread(h + 8, 1, sz - 8, m->f) != sz - 8) return NULL;
    int r = 32000, ch = 1, codec = 0;
    if (memcmp(h + 8, "PT", 2) || !read_pt(h + 8, sz - 8, &r, &ch, &codec) || codec != 0x17 ||
        (ch != 1 && ch != 2) || (r != 32000 && r != 44100 && r != 48000)) return NULL;
    MusicStream *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->m = m; s->pos = off + sz; s->rate = r; s->channels = ch;
    s->end = index + 1 < m->nstreams ? m->stream_off[index + 1] : m->mus_size;
    mp3dec_init(&s->dec);
    if (rate) *rate = r;
    if (channels) *channels = ch;
    return s;
}

/* Decodes the next SCDl into s->pcm. 1 ok, 0 end, -1 error. */
static int next_packet(MusicStream *s)
{
    uint8_t b[8];
    for (int skipped = 0; skipped < 64; skipped++) {
        if (s->pos > s->end || s->end - s->pos < 8) return 0;
        if (seek_file(s->m->f, (uint64_t)s->m->mus_off + s->pos) || fread(b, 1, 8, s->m->f) != 8) return -1;
        uint32_t sz = le32(b + 4);
        if (!memcmp(b, "SCEl", 4)) return 0;
        if (memcmp(b, "SC", 2) || sz < 8 || sz > s->end - s->pos || sz > (1u << 20)) return 0;
        s->pos += sz;
        if (memcmp(b, "SCDl", 4)) continue;
        uint8_t *pl = malloc(sz - 8);
        if (!pl || fread(pl, 1, sz - 8, s->m->f) != sz - 8 || sz < 20) { free(pl); return -1; }
        size_t len = sz - 8;
        uint32_t declared = le32(pl);
        if (declared > 65536) { free(pl); return -1; }
        int frames = (int)declared;
        int ch = s->channels;
        int16_t *dec = malloc(sizeof(int16_t) * (size_t)(frames + 2 * 1152 * 4) * (size_t)ch);
        if (!dec) { free(pl); return -1; }
        int16_t *raw = NULL; int nraw = 0, ndec = 0, bad = 0;
        size_t bit = 12 * 8;
        uint8_t frame[1500];
        while (dec && (bit >> 3) + 2 < len) {
            if (pl[bit >> 3] == 0xee) {        /* uncompressed block: count, offset (BE16), BE16 PCM */
                size_t q = (bit >> 3) + 1;
                if (q + 4 > len) { bad = 1; break; }
                int count = pl[q] << 8 | pl[q + 1];
                q += 4;
                if (raw || q + (size_t)count * 2 * (size_t)ch > len) { bad = 1; break; }
                raw = malloc(sizeof(int16_t) * (size_t)count * (size_t)ch + 1);
                if (!raw) { bad = 1; break; }
                nraw = count;
                for (int i = 0; raw && i < count * ch; i++) raw[i] = (int16_t)(pl[q + 2 * i] << 8 | pl[q + 2 * i + 1]);
                bit = (q + (size_t)count * 2 * (size_t)ch) * 8;
                continue;
            }
            int n = music_ea_frame(pl, len, &bit, frame, sizeof frame);
            if (n <= 0) break;
            mp3dec_frame_info_t info;
            int16_t tmp[MINIMP3_MAX_SAMPLES_PER_FRAME];
            int got = mp3dec_decode_frame(&s->dec, frame, n, tmp, &info);
            /* The decoder may consume a priming frame without output. */
            if (!got) continue;
            if (info.channels != ch || info.hz != s->rate || ndec + got > frames + 2 * 1152 * 4) {
                bad = 1; break;
            }
            memcpy(dec + (size_t)ndec * ch, tmp, sizeof(int16_t) * (size_t)got * ch);
            ndec += got;
        }
        if (bad || !frames || nraw + ndec < frames) {
            free(dec); free(raw); free(pl); return -1;
        }
        /* Emit raw PCM followed by the last decoded frames up to the SCDl count.
         * Placement of the raw prefix remains approximate. */
        free(s->pcm);
        s->pcm = malloc(sizeof(int16_t) * (size_t)(frames > 0 ? frames : 1) * (size_t)ch);
        s->npcm = 0; s->rd = 0;
        if (s->pcm && frames > 0) {
            int head = nraw < frames ? nraw : frames;
            if (head) memcpy(s->pcm, raw, sizeof(int16_t) * (size_t)head * ch);
            int tail = frames - head; if (tail > ndec) tail = ndec;
            if (tail > 0) memcpy(s->pcm + (size_t)head * ch, dec + (size_t)(ndec - tail) * ch, sizeof(int16_t) * (size_t)tail * ch);
            s->npcm = head + tail;
        }
        free(dec); free(raw); free(pl);
        return s->pcm ? 1 : -1;
    }
    return -1;
}

int music_stream_read(MusicStream *s, int16_t *out, int frames)
{
    int w = 0;
    while (s && !s->done && w < frames) {
        if (s->rd >= s->npcm) {
            int r = next_packet(s);
            if (r <= 0) { s->done = 1; break; }
            continue;
        }
        int k = s->npcm - s->rd; if (k > frames - w) k = frames - w;
        memcpy(out + (size_t)w * s->channels, s->pcm + (size_t)s->rd * s->channels, sizeof(int16_t) * (size_t)k * s->channels);
        s->rd += k; w += k;
    }
    return w;
}

void music_stream_close(MusicStream *s)
{
    if (!s) return;
    free(s->pcm);
    free(s);
}
