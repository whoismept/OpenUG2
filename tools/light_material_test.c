/* light-material-test: src/light_material.h over a synthetic GLOBALB bundle. No game data needed. */
#include <assert.h>
#include <stdio.h>
#include "../src/light_material.h"

static unsigned char d[4096];
static long at;
static void u32(uint32_t v) { for (int k = 0; k < 4; k++) d[at++] = (unsigned char)(v >> 8*k); }
static void f32(float v) { uint32_t u; memcpy(&u, &v, 4); u32(u); }
/* one record; float k is 0.01*(k+1) except the four levels, 2 */
static void record(uint32_t hash, const char *name, long size, int bad) {
    long begin;
    u32(0x00135200u); u32((uint32_t)size); begin = at;
    for (int k = 0; k < 3; k++) u32(0);
    u32(hash); u32(0);
    memcpy(d + at, name, strlen(name)); at += 28;
    for (int k = 0; k < 28 && at < begin + size; k++)
        f32(k == bad ? NAN : k == 0 || k == 4 || k == 11 || k == 15 || k == 20 || k == 24 ? 2.0f : .01f * (float)(k + 1));
    at = begin + size;
}
static int near(float a, float b) { return fabsf(a - b) < 1e-5f; }

int main(void) {
    static LightMaterials m;
    u32(0x80135000u); long size_at = at; u32(0);          /* a container round the records */
    record(0x11u, "PAINT", 160, -1);
    record(0x22u, "BROKEN", 160, 9);
    record(0x33u, "SHORT", 156, -1);
    record(0x44u, "CHROME", 160, -1);
    long len = at; at = size_at; u32((uint32_t)(len - 8)); at = len;
    assert(light_materials_read(&m, d, len) == 2);         /* not the one with a NaN, not the short one */
    const LightMaterial *p = light_material_find(&m, 0x11u);
    assert(p && !strcmp(p->name, "PAINT") && light_material_find(&m, 0x44u) && !light_material_find(&m, 0x22u) &&
           !light_material_find(&m, 0) && !light_material_find(NULL, 0x11u));
    /* every colour is its level times its RGB, edge-on first */
    assert(near(p->diffuse[0][0], 2*.02f) && near(p->diffuse[0][2], 2*.04f) && near(p->diffuse[1][0], 2*.06f));
    assert(near(p->alpha[0], .09f) && near(p->alpha[1], .10f) && near(p->specular_power, .11f));
    assert(near(p->specular[0][0], 2*.13f) && near(p->specular[1][2], 2*.19f) && near(p->reflect_power, .20f));
    assert(near(p->reflect[0][0], 2*.22f) && near(p->reflect[1][0], 2*.26f) && near(p->reflect[1][2], 2*.28f));
    assert(light_materials_read(&m, d, len - 3) == 0 && m.count == 0 && light_materials_read(&m, NULL, 9) == 0);
    puts("light-material-test: ok");
    return 0;
}
