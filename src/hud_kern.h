/* Kerning of the HUD's fonts: the pair table after the glyphs of a font record (menu font spec 16.3/16.5). Header-only and
   pure; tools/hud_kern_test.c drives it. */
#ifndef OPENUG2_HUD_KERN_H
#define OPENUG2_HUD_KERN_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct { uint16_t code, previous; int8_t adjust; } HudKernPair;
typedef struct { HudKernPair *pair; size_t count; } HudKern;

static inline unsigned hud_kern_u16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static inline size_t hud_kern_u32(const unsigned char *p) { return hud_kern_u16(p) | (size_t)hud_kern_u16(p + 2) << 16; }

/* `font` is the payload of a font record ha_font() accepted. A record without a usable table has no kerning. */
static inline HudKern hud_kern_read(const unsigned char *font, size_t length) {
    HudKern out = {NULL, 0};
    if (!font || length < 640) return out;
    const unsigned char *head = font + 512, *glyph = head + 128;
    size_t size = length - 512, glyphs = hud_kern_u16(head + 10), table = 128 + 16 * glyphs, total = 0;
    if (hud_kern_u32(head + 24) != table || table > size || size - table < 4) return out;
    size_t pairs = hud_kern_u32(head + table);
    if (!pairs || pairs > (size - table - 4) / 4) return out;
    for (size_t i = 0; i < glyphs; i++) total += glyph[i * 16 + 11];
    if (!total || !(out.pair = malloc(total * sizeof *out.pair))) return out;
    for (size_t i = 0; i < glyphs; i++) {
        const unsigned char *g = glyph + i * 16;
        size_t first = hud_kern_u16(g + 12), n = g[11];
        if (first + n > pairs) continue;
        for (size_t k = first; k < first + n; k++) {
            const unsigned char *p = head + table + 4 + k * 4;
            out.pair[out.count++] = (HudKernPair){(uint16_t)hud_kern_u16(g), (uint16_t)hud_kern_u16(p), (int8_t)p[2]};
        }
    }
    return out;
}
/* What to add to the pen before `code` when it follows `previous` (0 at the start of a line). */
static inline int hud_kern(const HudKern *kern, unsigned previous, unsigned code) {
    if (previous) for (size_t i = 0; i < kern->count; i++)
        if (kern->pair[i].code == code && kern->pair[i].previous == previous) return kern->pair[i].adjust;
    return 0;
}
static inline void hud_kern_free(HudKern *kern) { free(kern->pair); kern->pair = NULL; kern->count = 0; }
#endif
