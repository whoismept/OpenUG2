/* Made-up 16x16 constant-picture movie, with optional raw ADPCM blocks.
 * Boolean encoder uses the public VP6 arithmetic interval; no game bytes. */
#ifndef SYNTH_MOVIE_H
#define SYNTH_MOVIE_H
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint32_t low, range; int count; size_t n; uint8_t bytes[2048]; } MovieBits;
static void movie_bit(MovieBits *b, int bit) {
    uint32_t split = 1 + ((b->range - 1) * 128 >> 8);
    int shift = 0;
    if (bit) { b->low += split; b->range -= split; } else b->range = split;
    while (b->range < 128) { b->range <<= 1; shift++; }
    b->count += shift;
    if (b->count >= 0) {
        int offset = shift - b->count;
        if ((b->low << (offset - 1)) & 0x80000000u) {
            size_t k = b->n;
            while (k && b->bytes[k - 1] == 255) b->bytes[--k] = 0;
            assert(k); b->bytes[k - 1]++;
        }
        assert(b->n < sizeof b->bytes);
        b->bytes[b->n++] = (uint8_t)(b->low >> (24 - offset));
        b->low <<= offset;
        shift = b->count;
        b->low &= 0xffffff;
        b->count -= 8;
    }
    b->low <<= shift;
}
static void movie_byte(MovieBits *b, unsigned v) {
    for (int i = 7; i >= 0; i--) movie_bit(b, (v >> i) & 1);
}
static size_t movie_key(uint8_t *out) {
    MovieBits b = {0, 255, -24, 0, {0}};
    movie_byte(&b, 1); movie_byte(&b, 1); /* macroblock rows, columns */
    movie_byte(&b, 1); movie_byte(&b, 1); /* output dimensions */
    /* scaling, coefficient updates and all coefficients are zero. */
    for (int i = 0; i < 8192; i++) movie_bit(&b, 0);
    out[0] = 20; out[1] = 7 << 3; out[2] = 0; out[3] = 4;
    memcpy(out + 4, b.bytes, b.n);
    return b.n + 4;
}
static size_t movie_delta(uint8_t *out) {
    memset(out, 0, 1024);
    out[0] = 0x80 | 20; out[2] = 3;
    return 1024;
}
static void movie_le32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static void movie_be32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[3 - i] = (uint8_t)(v >> (8 * i));
}
static size_t movie_chunk(uint8_t *p, const char *tag, const uint8_t *data, size_t n) {
    memcpy(p, tag, 4); movie_le32(p + 4, (uint32_t)n + 8);
    memcpy(p + 8, data, n); return n + 8;
}
static size_t movie_audio(uint8_t *p) {
    memset(p, 0, 134);
    movie_be32(p, 28); movie_be32(p + 8, 61);
    for (int ch = 0; ch < 2; ch++) {
        p[12 + ch * 61] = 0xee;
        for (int i = 0; i < 28; i++) { p[17 + ch * 61 + i * 2] = 0x12; p[18 + ch * 61 + i * 2] = 0x34; }
    }
    return 134;
}
static size_t movie_fixture(uint8_t *p, int sound) {
    uint8_t key[2048], header[28] = {0}, audio[134]; size_t n;
    memcpy(header, "VP60", 4); header[4] = header[6] = 16;
    movie_le32(header + 8, 2); movie_le32(header + 12, 4096);
    movie_le32(header + 16, 25); movie_le32(header + 20, 1);
    n = movie_chunk(p, "MVhd", header, sizeof header); /* includes legal extension */
    n += movie_chunk(p + n, "MV0K", key, movie_key(key));
    if (sound) n += movie_chunk(p + n, "SCDl", audio, movie_audio(audio));
    n += movie_chunk(p + n, "MV0F", key, movie_delta(key));
    return n;
}
#endif
