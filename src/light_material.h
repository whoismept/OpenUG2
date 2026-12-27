/* The game's light materials: how paint, chrome and glass answer to the angle they are seen at.
 *
 * GLOBALB 0x00135200, one 160-byte record each: u32 name hash +12, name +20 (28 bytes), then 28 floats from +48. The
 * floats fall into the same pattern in all 186 records: diffuse level and R G B, twice; two opacities; a specular power;
 * specular level and R G B, twice; a reflection power; reflection level and R G B, twice. The first of each pair is read
 * as the edge-on answer and the second as the head-on one, because that is what glass needs: WINDSHIELD goes from 0.70
 * opacity and 0.90 reflection to 0.08 and 0.11. Chrome has no diffuse part at all and a reflection above 1.
 * PROVENANCE[REN-MAT]. Header-only and pure; tools/light_material_test.c drives it. */
#ifndef OPENUG2_LIGHT_MATERIAL_H
#define OPENUG2_LIGHT_MATERIAL_H
#include "asset_chunks.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

#define LIGHT_MATERIALS_MAX 256
typedef struct {
    uint32_t hash;
    char  name[29];
    float diffuse[2][3], specular[2][3], reflect[2][3];   /* [0] edge-on, [1] head-on: level times colour */
    float alpha[2], specular_power, reflect_power;
} LightMaterial;
typedef struct { LightMaterial item[LIGHT_MATERIALS_MAX]; int count; } LightMaterials;

static inline int light_material_record(const unsigned char *r, LightMaterial *out) {
    float v[28];
    memset(out, 0, sizeof *out);
    out->hash = asset_chunk_u32(r + 12);
    memcpy(out->name, r + 20, 28);
    for (int i = 0; i < 28; i++) {
        uint32_t u = asset_chunk_u32(r + 48 + 4*i); memcpy(&v[i], &u, 4);
        if (!isfinite(v[i]) || v[i] < 0 || v[i] > 64) return 0;
    }
    if (!out->hash || !out->name[0]) return 0;
    for (int side = 0; side < 2; side++) for (int c = 0; c < 3; c++) {
        out->diffuse[side][c] = v[4*side] * v[4*side + 1 + c];
        out->specular[side][c] = v[11 + 4*side] * v[12 + 4*side + c];
        out->reflect[side][c] = v[20 + 4*side] * v[21 + 4*side + c];
    }
    out->alpha[0] = v[8]; out->alpha[1] = v[9]; out->specular_power = v[10]; out->reflect_power = v[19];
    return 1;
}
static int light_material_chunk(const unsigned char *data, uint32_t tag, long begin, long end, void *user) {
    LightMaterials *m = user;
    if (tag != 0x00135200u) return (tag & 0x80000000u) != 0;
    if (end - begin == 160 && m->count < LIGHT_MATERIALS_MAX) m->count += light_material_record(data + begin, &m->item[m->count]);
    return 0;
}
/* Every readable record of a GLOBALB bundle; returns how many. */
static inline int light_materials_read(LightMaterials *out, const unsigned char *data, long len) {
    out->count = 0;
    if (!data || len <= 0 || !asset_chunks_walk(data, 0, len, light_material_chunk, out)) out->count = 0;
    return out->count;
}
static inline const LightMaterial *light_material_find(const LightMaterials *m, uint32_t hash) {
    for (int i = 0; m && hash && i < m->count; i++) if (m->item[i].hash == hash) return &m->item[i];
    return NULL;
}
#endif
