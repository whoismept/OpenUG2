#include "tyre_fx.h"
#include "asset_chunks.h"
#include <math.h>
#include <string.h>

typedef struct { const unsigned char *defs, *places; unsigned nd, np; } TyreRecords;
static int records(const unsigned char *d, uint32_t tag, long b, long e, void *user)
{
    TyreRecords *r = user;
    if (tag != 0x35021u && tag != 0x35020u) return (tag & 0x80000000u) != 0;
    long h = b + (16 - b % 16) % 16;
    if (h > e || e - h < 16) return 0;
    unsigned version = tag == 0x35021u ? 4 : 6;
    unsigned bytes = tag == 0x35021u ? 0x220 : 0xd0;
    unsigned n = asset_chunk_u32(d + h + 12);
    if (asset_chunk_u32(d + h + 8) != version || n > 4096 || n > (unsigned)((e - h - 16) / bytes)) return 0;
    if (tag == 0x35021u) { r->defs = d + h + 16; r->nd = n; }
    else { r->places = d + h + 16; r->np = n; }
    return 0;
}
static float number(const unsigned char *p)
{
    uint32_t u = asset_chunk_u32(p); float f; memcpy(&f, &u, 4); return f;
}
static int floats(const unsigned char *p, float *f, int n)
{
    for (int i = 0; i < n; i++) {
        f[i] = number(p + i * 4);
        if (!isfinite(f[i]) || fabsf(f[i]) >= 1e7f) return 0;
    }
    return 1;
}
int tyre_fx_read(NitroFlame *out, const unsigned char *data, long len)
{
    TyreRecords records_in = {0};
    memset(out, 0, sizeof *out);
    if (!asset_chunks_walk(data, 0, len, records, &records_in)) return 0;
    if (!records_in.defs || !records_in.places) return 0;
    for (unsigned i = 0; i < records_in.nd; i++) {
        const unsigned char *r = records_in.defs + i * 0x220;
        if (memcmp(r + 0x180, "XETT_RoadSk_SmkA", sizeof "XETT_RoadSk_SmkA")) continue;
        NitroFlameEmitter em = {0};
        NitroFlameDef *f = &em.def;
        if (r[0x18] || r[0x19] > 4 || r[0x1a] > 4 || r[0x1b] || r[0x1f] || r[0x20]) return 0;
        f->cols = (uint8_t)(1u << r[0x19]); f->rows = (uint8_t)(1u << r[0x1a]);
        f->random_frame = r[0x1c] != 0;
        int ok = floats(r + 0x34, &f->rate, 1) & floats(r + 0x38, &f->rate_var, 1);
        ok &= floats(r + 0x3c, &f->life, 1) & floats(r + 0x40, &f->life_var, 1);
        ok &= floats(r + 0x44, &f->speed, 1) & floats(r + 0x48, &f->speed_var, 1);
        ok &= floats(r + 0x50, &f->cone, 1);
        ok &= floats(r + 0x60, f->center, 3) & floats(r + 0x70, f->extent, 3);
        for (int k = 0; k < 4; k++) {
            ok &= floats(r + 0x100 + 16 * k, f->rgba[k], 4);
            ok &= floats(r + 0x140 + 16 * k, &f->size[k], 1);
        }
        if (!ok || !(f->rate > 0 && f->rate <= 240) || !(f->life > 0 && f->life <= 60) ||
            f->rate_var < 0 || f->rate_var > 1 || f->life_var < 0 || f->life_var > 1 ||
            f->speed_var < 0 || f->speed_var > 1) return 0;
        memcpy(em.texture, r + 0x1c0, 48); em.texture[48] = 0;
        if (!em.texture[0]) return 0;
        for (unsigned p = 0; p < records_in.np; p++) {
            const unsigned char *place = records_in.places + p * 0xd0;
            if (asset_chunk_u32(place + 0x0c) != asset_chunk_u32(r + 8)) continue;
            for (int a = 0; a < 3; a++) if (!floats(place + 0x40 + 16 * a, em.axis[a], 3)) return 0;
            out->emitter[0] = em; out->count = 1; return 1;
        }
    }
    return 0;
}
void tyre_fx_reset(TyreFx *fx) { memset(fx->axle, 0, sizeof fx->axle); }
void tyre_fx_step(TyreFx *fx, const TyreFxInput *in, int active, float dt)
{
    if (!(dt > 0) || !isfinite(dt)) return;
    float model[16] = {0}; model[15] = 1;
    for (int k = 0; k < 3; k++) for (int a = 0; a < 3; a++) model[4*k+a] = in->axes[k][a];
    for (int axle = 0; axle < 2; axle++) {
        float tip[2][3] = {{0}}; uint8_t have[2] = {0};
        for (int side = 0; side < 2; side++) {
            int i = axle * 2 + side;
            have[side] = active && in->emit[i];
            for (int k = 0; k < 3; k++) for (int a = 0; a < 3; a++)
                tip[side][k] += in->centre[i][a] * model[4*k+a];
            if (!have[side]) fx->axle[axle].wait[0][side] = 0;
        }
        nitro_flame_step(&fx->axle[axle], &fx->effect, (const float (*)[3])tip, have, model, active, dt);
    }
}
