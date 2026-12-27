/* Synthetic clips only; optional installed-bank check emits aggregate counts. */
#include "sfx_game.h"
#include "sfx_bank.h"
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p,0700)
#endif
#include "sfx_test_bank.h"

#ifdef SFX_RENDER_GUARD
static int rendering;
void *__real_malloc(size_t n);
void *__real_calloc(size_t n, size_t size);
void *__real_realloc(void *p, size_t n);
FILE *__real_fopen(const char *p, const char *m);
size_t __real_fread(void *p, size_t s, size_t n, FILE *f);
void *__wrap_malloc(size_t n) { assert(!rendering); return __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t s) { assert(!rendering); return __real_calloc(n,s); }
void *__wrap_realloc(void *p, size_t n) { assert(!rendering); return __real_realloc(p,n); }
FILE *__wrap_fopen(const char *p, const char *m) { assert(!rendering); return __real_fopen(p,m); }
size_t __wrap_fread(void *p, size_t s, size_t n, FILE *f) {
    assert(!rendering); return __real_fread(p,s,n,f);
}
#endif
static void render(SfxGame *g, float hit, float master, int16_t *out, int n) {
    SfgInput in = {.hit=hit, .master=master, .sfx_volume=1, .tire_volume=1};
#ifdef SFX_RENDER_GUARD
    rendering = 1;
#endif
    sfg_render(g, &in, out, n);
#ifdef SFX_RENDER_GUARD
    rendering = 0;
#endif
}
static void installed(void) {
    const char *root = getenv("OPENUG2_DATA");
    if (!root || !*root) { puts("installed collision bank: SKIP (OPENUG2_DATA unset)"); return; }
    char path[1024]; SfxBank b = {0};
    int n = snprintf(path, sizeof path, "%s/SOUND/IG_GLOBAL/MB_Stich_Collision.abk", root);
    if (n < 0 || n >= (int)sizeof path || !sfx_bank_open_file(&b, path)) {
        puts("installed collision bank: SKIP (bank unavailable)"); return;
    }
    unsigned minrate = UINT32_MAX, maxrate = 0;
    for (int i = 0; i < b.count; i++) {
        if (b.samples[i].rate < minrate) minrate = b.samples[i].rate;
        if (b.samples[i].rate > maxrate) maxrate = b.samples[i].rate;
    }
    SfxGame *g = sfg_create(root, 44100); assert(g);
    printf("installed collision bank: records=%d index=%d decoded=%d rate=%u..%u\n",
           b.count, sfx_bank_index_count(&b), sfg_clip_count(g), minrate, maxrate);
    assert(sfg_clip_count(g) == b.count);
    int16_t out[4096] = {0};
    for (int i = 0; i < b.count; i++) render(g, .45f, 1, out, 4096);
    sfg_destroy(g); sfx_bank_close(&b);
}
int main(int argc, char **argv) {
    assert(argc == 2);
    char root[512], path[600];
    snprintf(root, sizeof root, "%s/sfx-game-fixture", argv[1]);
    assert(!sfg_create(NULL, 8000)); assert(!sfg_create("missing-sfx-install", 8000));
    collision_fixture(root, path, sizeof path);
    assert(!sfg_create(root, 0));
    SfxGame *g = sfg_create(root, 8000); assert(g);
    assert(sfg_groups(g) == SFG_HAS_IMPACT && sfg_clip_count(g) == 18);
    assert(remove(path) == 0); /* render owns decoded clips, not an open bank */
    int16_t out[512];
    memset(out, 0, sizeof out); render(g, 0, 1, out, 512);
    for (int i = 0; i < 512; i++) assert(out[i] == 0);
    /* Each hit uses the next clip at unchanged pitch; one-shots end. */
    for (int k = 0; k < 20; k++) {
        memset(out, 0, sizeof out); render(g, .45f, 1, out, 512);
        int expected = (int)floorf((8192 + k%18)*.4f + .5f);
        for (int i = 0; i < 280; i++) assert(out[i] == expected);
        for (int i = 280; i < 512; i++) assert(out[i] == 0);
    }
    memset(out, 0, sizeof out); render(g, .45f, 1, out, 1);
    render(g, .45f, NAN, out, 512);
    memset(out, 0, sizeof out); render(g, 0, 1, out, 512);
    for (int i = 0; i < 512; i++) assert(out[i] == 0);
    for (int i = 0; i < 512; i++) out[i] = 123;
    render(g, NAN, 1, out, 512);
    for (int i = 0; i < 512; i++) assert(out[i] == 123);
    render(g, .45f, 1, out, 0); assert(out[0] == 123);
    for (int i = 0; i < 512; i++) out[i] = 32760;
    render(g, INFINITY, 2, out, 512); assert(out[0] == 32767);
    sfg_destroy(g); sfg_destroy(NULL);
    /* A damaged first clip must not disable later playable clips. */
    collision_fixture(root, path, sizeof path);
    FILE *f = fopen(path, "r+b"); assert(f);
    assert(fseek(f, 64+1024, SEEK_SET) == 0); assert(fputc(0xf0, f) != EOF);
    assert(fclose(f) == 0);
    g = sfg_create(root, 8000); assert(g && sfg_clip_count(g) == 17);
    sfg_destroy(g);
    /* Completely undecodable data keeps the host fallback. */
    f = fopen(path, "r+b"); assert(f);
    for (int i = 0; i < 18; i++) {
        assert(fseek(f, 64+1024+610*i, SEEK_SET) == 0); assert(fputc(0xf0, f) != EOF);
    }
    assert(fclose(f) == 0); assert(!sfg_create(root, 8000));
    assert(remove(path) == 0);
    installed();
#ifdef SFX_RENDER_GUARD
    puts("render guard: PASS (no allocation or file reads)");
#endif
    puts("sfx_game_check: PASS (rotation, end, mute, saturation, partial bank)");
    return 0;
}
