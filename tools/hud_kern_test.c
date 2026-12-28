/* Pair spacing of the HUD fonts: synthetic font records, and the shipped fonts when OPENUG2_DATA is set. */
#include "hud_kern.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *p, unsigned v) { put16(p, v & 0xffff); put16(p + 2, v >> 16); }
/* Two glyphs, A and B; B has two pairs: after A -2, after B +1. */
static size_t synthetic(unsigned char *d) {
    memset(d, 0, 1024);
    unsigned char *h = d + 512, *g = h + 128, *t = g + 32;
    memcpy(h, "FNTF", 4); put16(h + 10, 2); put32(h + 24, 160);
    put16(g, 'A'); put16(g + 16, 'B'); g[16 + 11] = 2; put16(g + 16 + 12, 0);
    put32(t, 2); put16(t + 4, 'A'); t[6] = 0xfe; put16(t + 8, 'B'); t[10] = 1;
    size_t length = 512 + 160 + 4 + 8; put32(h + 28, (unsigned)(length - 512));
    return length;
}
static int word(const HudKern *k, const char *s) {
    int sum = 0;
    for (const char *q = s; *q; q++) sum += hud_kern(k, q > s ? (unsigned char)q[-1] : 0, (unsigned char)*q);
    return sum;
}
static int shipped(const unsigned char *d, size_t n) {
    int found = 0;
    for (size_t at = 0; n - at >= 8 && at < n;) {
        size_t tag = hud_kern_u32(d + at), size = hud_kern_u32(d + at + 4);
        if (size > n - at - 8) break;
        if (tag == 0x30201 && size > 640) {
            char name[32]; size_t i = 0;
            for (; i < 31 && d[at + 8 + i]; i++) name[i] = (char)(d[at + 8 + i] | 32);
            name[i] = 0;
            if (strstr(name, "tt14i")) {
                HudKern k = hud_kern_read(d + at + 8, size); found = 1;
                assert(k.count > 0);
                assert(hud_kern(&k, 'i', 'm') == 1 && hud_kern(&k, 'm', 'e') == -1);   /* "Time:" */
                assert(word(&k, "100") == 0 && word(&k, "0123456789") == 0);           /* the measured digits step by their advance */
                hud_kern_free(&k);
            }
        }
        at += 8 + size;
    }
    return found;
}
int main(void) {
    unsigned char d[1024]; size_t n = synthetic(d);
    HudKern k = hud_kern_read(d, n);
    assert(k.count == 2 && hud_kern(&k, 'A', 'B') == -2 && hud_kern(&k, 'B', 'B') == 1);
    assert(hud_kern(&k, 0, 'B') == 0 && hud_kern(&k, 'B', 'A') == 0 && word(&k, "ABB") == -1);
    hud_kern_free(&k); assert(!k.pair && !k.count);
    for (size_t cut = 0; cut < n; cut++) { k = hud_kern_read(d, cut); assert(!k.count); hud_kern_free(&k); }
    synthetic(d); put16(d + 512 + 128 + 16 + 12, 1); k = hud_kern_read(d, n); assert(!k.count); hud_kern_free(&k);   /* pairs past the table */
    synthetic(d); put32(d + 512 + 160, 0x40000000u); k = hud_kern_read(d, n); assert(!k.count); hud_kern_free(&k);
    const char *root = getenv("OPENUG2_DATA");
    if (root) {
        char path[1024]; snprintf(path, sizeof path, "%s/LANGUAGES/English.bin", root);
        FILE *f = fopen(path, "rb"); assert(f);
        fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f);
        unsigned char *all = malloc((size_t)size); assert(all && fread(all, 1, (size_t)size, f) == (size_t)size); fclose(f);
        assert(shipped(all, (size_t)size)); free(all);
    }
    printf("hud kerning ok%s\n", root ? " (with the shipped font)" : "");
    return 0;
}
