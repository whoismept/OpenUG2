#include "vp6.h"
#include "ea_movie.h"
#include "ea_adpcm.h"
#include "movie_player.h"
#include "synth_movie.h"
#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/mman.h>

/* Protect the byte after each input even when ASan cannot run. */
static void *guard_base;
static size_t guard_size;
static uint8_t *guard_input(const uint8_t *src, size_t len) {
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    size_t accessible = (len / page + 1) * page;
    guard_size = accessible + page;
    guard_base = mmap(NULL, guard_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(guard_base != MAP_FAILED);
    assert(mprotect((uint8_t *)guard_base + accessible, page, PROT_NONE) == 0);
    uint8_t *p = (uint8_t *)guard_base + accessible - len;
    memcpy(p, src, len);
    return p;
}
static void guard_release(void) { assert(munmap(guard_base, guard_size) == 0); }

static uint32_t rng = 27;
static uint32_t random_word(void) { rng = rng * 1664525u + 1013904223u; return rng; }
static void probe(const uint8_t *bytes, size_t len, vp6 *decoder) {
    ea_movie *m = ea_movie_open_mem(bytes, len);
    ea_adpcm_state state;
    struct { int16_t before[16], pcm[8192], after[16]; } output;
    int16_t *pcm = output.pcm;
    ea_packet packet;
    for (int i = 0; i < 16; i++) output.before[i] = output.after[i] = 12345;
    ea_adpcm_r3_reset(&state, 2);
    ea_adpcm_r3_decode(&state, bytes, len, pcm, 8192);
    for (int i = 0; i < 16; i++) assert(output.before[i] == 12345 && output.after[i] == 12345);
    vp6_decode(decoder, bytes, len);
    if (!m) return;
    while (ea_movie_next(m, &packet) > 0) {
        if (packet.type == EA_PKT_VIDEO_KEY || packet.type == EA_PKT_VIDEO_DELTA)
            vp6_decode(decoder, packet.data, packet.size);
        if (packet.type == EA_PKT_AUDIO_DATA)
            ea_adpcm_r3_decode(&state, packet.data, packet.size, pcm, 8192);
    }
    ea_movie_rewind(m);
    ea_movie_next(m, &packet);
    ea_movie_close(m);
    for (int i = 0; i < 16; i++) assert(output.before[i] == 12345 && output.after[i] == 12345);
}
int main(int argc, char **argv) {
    uint8_t bytes[8192], altered[8192], key[2048], audio[134];
    size_t n = movie_fixture(bytes, 1), key_size = movie_key(key);
    vp6 *decoder = vp6_create();
    ea_movie *m = ea_movie_open_mem(bytes, n);
    ea_packet packet;
    int16_t pcm[8192];
    ea_adpcm_state state;
    char path[1024];
    assert(argc == 2 && decoder && m);
    assert(!ea_movie_open_mem(bytes, SIZE_MAX));
    assert(ea_movie_next(m, &packet) == 1 && packet.type == EA_PKT_VIDEO_KEY);
    assert(vp6_decode(decoder, packet.data, packet.size) == 0);
    assert(vp6_width(decoder) == 16 && vp6_height(decoder) == 16);
    for (int plane = 0; plane < 3; plane++) {
        int stride; const uint8_t *p = vp6_plane(decoder, plane, &stride);
        for (int i = 0; i < stride * stride; i++) assert(p[i] == (plane ? 255 : 128));
    }
    size_t delta_size = movie_delta(altered);
    assert(vp6_decode(decoder, altered, delta_size) == 0);
    ea_movie_rewind(m);
    assert(ea_movie_next(m, &packet) == 1 && packet.type == EA_PKT_VIDEO_KEY);
    ea_movie_close(m);
    ea_adpcm_r3_reset(&state, 2);
    assert(ea_adpcm_r3_decode(&state, audio, movie_audio(audio), pcm, 8192) == 28);
    for (int i = 0; i < 56; i++) assert(pcm[i] == 0x1234);
    assert(ea_adpcm_r3_decode(&state, audio, sizeof audio, pcm, 55) == -1);
    assert(ea_adpcm_r3_decode(&state, audio, sizeof audio - 1, pcm, 8192) == -1);
    assert(snprintf(path, sizeof path, "%s/movie-input-%ld.vp6", argv[1], (long)getpid()) < (int)sizeof path);
    FILE *f = fopen(path, "wb"); assert(f); assert(fwrite(bytes, 1, n, f) == n); fclose(f);
    MoviePlayer *player = mp_open(path); assert(player);
    assert(mp_step(player, 0) >= 0 && mp_current_frame(player) == 0);
    assert(mp_take_audio(player, pcm, 4096) == 28);
    assert(mp_step(player, .04) >= 0 && mp_current_frame(player) == 1);
    assert(mp_done(player));
    assert(mp_rewind(player) == 0 && mp_current_frame(player) == 0);
    assert(mp_step(player, INFINITY) >= 0);
    mp_close(player);
    /* Container/codec dimension disagreement must fail before the host reads a plane. */
    bytes[12] = 32;
    f = fopen(path, "wb"); assert(f); assert(fwrite(bytes, 1, n, f) == n); fclose(f);
    assert(!mp_open(path)); bytes[12] = 16;
    /* A tiny frame rate cannot turn a small header into years of playback. */
    memcpy(altered, bytes, n);
    movie_le32(altered + 24, 1); movie_le32(altered + 28, UINT32_MAX);
    f = fopen(path, "wb"); assert(f); assert(fwrite(altered, 1, n, f) == n); fclose(f);
    assert(!mp_open(path));
    /* Reject surplus video instead of decoding past the declared last picture. */
    memcpy(altered, bytes, n); movie_le32(altered + 16, 1);
    f = fopen(path, "wb"); assert(f); assert(fwrite(altered, 1, n, f) == n); fclose(f);
    player = mp_open(path); assert(player);
    assert(mp_step(player, 0) == -1); mp_close(player);
    /* A clean packet boundary can still truncate the promised video sequence. */
    m = ea_movie_open_mem(bytes, n); assert(m);
    assert(ea_movie_next(m, &packet) == 1);
    size_t short_size = packet.file_offset + packet.size + 8;
    ea_movie_close(m);
    f = fopen(path, "wb"); assert(f); assert(fwrite(bytes, 1, short_size, f) == short_size); fclose(f);
    player = mp_open(path); assert(player);
    assert(mp_step(player, 1.0) == -1); mp_close(player);
    assert(!unlink(path));
    ea_adpcm_r3_reset(&state, 1);
    assert(ea_adpcm_r3_decode(&state, audio, sizeof audio, pcm, 27) == -1);
    /* Every prefix, plus repeatable mutations of valid packets and arbitrary bytes.
     * Protected input tails catch even one byte of over-read. */
    for (size_t len = 0; len < n; len++) {
        uint8_t *p = guard_input(bytes, len);
        probe(p, len, decoder); guard_release();
    }
    for (size_t len = 0; len < key_size; len++) {
        uint8_t *p = guard_input(key, len);
        probe(p, len, decoder); guard_release();
    }
    delta_size = movie_delta(altered);
    for (size_t len = 0; len < delta_size; len++) {
        assert(vp6_decode(decoder, key, key_size) == 0);
        uint8_t *p = guard_input(altered, len);
        probe(p, len, decoder); guard_release();
    }
    for (int i = 0; i < 1500; i++) {
        size_t len;
        if (i % 3 == 0) {
            assert(vp6_decode(decoder, key, key_size) == 0);
            len = movie_delta(altered);
        }
        else if (i % 3 == 1) { memcpy(altered, bytes, n); len = n; }
        else { len = random_word() % 1024; for (size_t j = 0; j < len; j++) altered[j] = (uint8_t)random_word(); }
        for (int j = 0; j < 4 && len; j++) altered[random_word() % len] ^= (uint8_t)random_word();
        uint8_t *p = guard_input(altered, len);
        probe(p, len, decoder); guard_release();
    }
    vp6_destroy(decoder);
    puts("movie input: synthetic playback, rewind, dimensions, truncation and 1500 fuzz cases passed");
    return 0;
}
