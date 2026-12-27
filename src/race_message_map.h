/* Data and authored button geometry for a race message. */
#ifndef OPENUG2_RACE_MESSAGE_MAP_H
#define OPENUG2_RACE_MESSAGE_MAP_H
#include "gui_view.h"
#include "ugui/ugui_bundle.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct RaceMapTrackRead { int id, matches, bad; uint32_t length; } RaceMapTrackRead;
static int race_map_track_chunk(void *ctx, const UgChunkRef *chunk) {
    RaceMapTrackRead *r = ctx;
    if (chunk->id != 0x34201u) return 0;
    if (chunk->size % 296) { r->bad = 1; return 1; }
    for (size_t i = 0; i < chunk->size; i += 296) {
        const uint8_t *p = chunk->payload + i;
        int id = (int16_t)((uint16_t)p[138] | (uint16_t)p[139] << 8);
        if (id == r->id) {
            r->length = (uint32_t)p[152] | (uint32_t)p[153] << 8 | (uint32_t)p[154] << 16 | (uint32_t)p[155] << 24;
            r->matches++;
        }
    }
    return 1;
}
static int race_map_track_length(const char *root, int id, uint32_t *length) {
    char path[768], err[160]; UgBuf data = {0};
    if (!root || id <= 0 || id > 32767 || !length ||
        snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", root) >= (int)sizeof path ||
        !ug_bundle_read(path, &data, err, sizeof err)) return 0;
    RaceMapTrackRead read = {id, 0, 0, 0};
    int ok = ug_chunks_walk(data.data, data.len, race_map_track_chunk, &read, err, sizeof err);
    ug_buf_free(&data);
    if (!ok || read.bad || read.matches != 1 || !read.length) return 0;
    *length = read.length; return 1;
}
static void race_map_number(char *out, size_t cap, const char *number, const char *language) {
    int french = !strcasecmp(language, "French");
    int european = french || !strcasecmp(language, "German") || !strcasecmp(language, "Italian") ||
        !strcasecmp(language, "Spanish") || !strcasecmp(language, "Dutch") ||
        !strcasecmp(language, "Swedish") || !strcasecmp(language, "Danish");
    const char *point = strchr(number, '.');
    size_t digits = point ? (size_t)(point - number) : strlen(number), used = 0;
    if (!cap) return;
    for (size_t i = 0; i < digits && used + 1 < cap; i++) {
        if (i && (digits - i) % 3 == 0 && used + 1 < cap) out[used++] = french ? ' ' : european ? '.' : ',';
        if (used + 1 < cap) out[used++] = number[i];
    }
    if (point && used + 1 < cap) {
        out[used++] = european ? ',' : '.';
        for (point++; *point && used + 1 < cap; point++) out[used++] = *point;
    }
    out[used] = 0;
}
static uint32_t race_map_button(int map, int right) {
    return 0x949f4947u + (uint32_t)right - (uint32_t)!!map;
}
static int race_map_button_bounds_impl(const UgScene *s, int map, int right, UgRect *out, int visible) {
    int parent = ug_scene_find_name(s, race_map_button(map, right)), found = 0;
    float left = 0, top = 0, r = 0, b = 0;
    if (parent < 0 || (visible && !s->nodes[parent].visible)) return 0;
    for (int i = 0; i < s->n; i++) {
        const UgNode *n = &s->nodes[i];
        if (n->parent != parent || n->obj->type != UG_OBJ_IMAGE ||
            (visible && (!n->visible || !n->wcolor.a))) continue;
        float w = fabsf(n->props.w[UG_P_SIZE] * n->wa) + fabsf(n->props.w[UG_P_SIZE+1] * n->wc);
        float h = fabsf(n->props.w[UG_P_SIZE] * n->wb) + fabsf(n->props.w[UG_P_SIZE+1] * n->wd);
        float x0=n->we-w*.5f, x1=n->we+w*.5f, y0=n->wf-h*.5f, y1=n->wf+h*.5f;
        if (!found || x0 < left) left=x0;
        if (!found || x1 > r) r=x1;
        if (!found || y0 < top) top=y0;
        if (!found || y1 > b) b=y1;
        found=1;
    }
    if (found) *out=(UgRect){left, top, r-left, b-top};
    return found;
}
static int race_map_button_bounds(const UgScene *s, int map, int right, UgRect *out) {
    return race_map_button_bounds_impl(s, map, right, out, 0);
}
typedef struct RaceMapData {
    int tex;
    const char *kind;
    char distance[128], purse[32];
} RaceMapData;
static int race_map_prepare(UgAssets *a, int track, int mode, int purse, int imperial, RaceMapData *out) {
    uint32_t length;
    if (!race_map_track_length(a->dir, track, &length)) return 0;
    char name[64], path[96], raw[64], number[96];
    snprintf(name, sizeof name, "TRACKMAP%d", track);
    snprintf(path, sizeof path, "TRACKS/TRACKMAP%d.BIN", track);
    int tex = gv_texture(a, ug_hash_upper(name));
    if (!tex && ug_assets_add_textures(a, path) > 0) tex = gv_texture(a, ug_hash_upper(name));
    const char *unit = ug_strtab_get(&a->strings, ug_hash_upper(imperial ? "UI_MILES_ABBR" : "UI_KILOMETERS_ABBR"));
    const char *key = mode == 1 ? "MINIMAP_SPRINT" : mode == 2 ? "MINIMAP_STREETX" :
        mode == 4 ? "MINIMAP_DRAG" : mode == 5 ? "MINIMAP_DRIFT" : "MINIMAP_CIRCUIT";
    const char *kind = ug_strtab_get(&a->strings, ug_hash_upper(key));
    if (!tex || !unit || !kind) return 0;
    UgTexture *t = &a->tex.t[tex-1];
    if (t->fmt == UG_PF_DXT3 && t->rgba) {
        size_t pixels = (size_t)t->w * t->h, i;
        for (i = 0; i < pixels && !t->rgba[i*4+3]; i++) {}
        if (i == pixels) for (i = 0; i < pixels; i++) t->rgba[i*4+3] = 255;
    }
    snprintf(raw, sizeof raw, "%.3f", (double)length * (double).000625f);
    race_map_number(number, sizeof number, raw, a->language);
    snprintf(out->distance, sizeof out->distance, "%s %s", number, unit);
    snprintf(raw, sizeof raw, "%d", purse);
    race_map_number(out->purse, sizeof out->purse, raw, a->language);
    out->tex = tex; out->kind = kind;
    return 1;
}
static int race_map_bind(GvScreen *s, UgAssets *a, int tex, const char *kind,
                         const char *distance, const char *purse, const char *body) {
    static const uint32_t nodes[] = { 0x0ab77dfau, 0x5998d5c9u, 0x038283aeu,
        0x15e1351bu, 0x080c9daau, 0xb54b81a7u, 0xfeced617u, 0x2c167533u, 0xde075b62u };
    for (size_t i = 0; i < sizeof nodes / sizeof nodes[0]; i++) {
        int n = ug_scene_find_name(&s->scene, nodes[i]);
        if (n < 0 || !s->scene.nodes[n].face) return 0;
        if (i < 3 && s->scene.nodes[n].obj->has_label_hash &&
            !ug_strtab_get(&a->strings, s->scene.nodes[n].obj->label_hash)) return 0;
    }
    int map = ug_scene_find_name(&s->scene, 0x0f365871u);
    int body_node = ug_scene_find_name(&s->scene, 0xde075b62u);
    UgRect bounds;
    if (map < 0 || !race_map_button_bounds(&s->scene, 1, 0, &bounds)) return 0;
    const UgNode *n = &s->scene.nodes[body_node];
    float scale = n->props.w[UG_P_SIZE];
    if (scale <= 0 || n->obj->max_width <= 0 || bounds.y <= n->wf) return 0;
    const UgFace *previous = ug_text_face();
    ug_text_set_face(n->face);
    UgTextLayout layout;
    ug_text_layout(&layout, body, n->obj->max_width, (float)n->obj->leading, UG_GLYPHS_MOUSE);
    int fits = layout.height * scale <= bounds.y - n->wf;
    ug_text_layout_free(&layout);
    ug_text_set_face(previous);
    if (!fits || !race_map_button_bounds(&s->scene, 1, 1, &bounds)) return 0;
    s->scene.nodes[map].tex_override = tex;
    gv_set_text(s, 0x15e1351bu, kind);
    gv_set_text(s, 0x080c9daau, distance);
    gv_set_text(s, 0xb54b81a7u, purse);
    return gv_screen_ready(s);
}
#endif
