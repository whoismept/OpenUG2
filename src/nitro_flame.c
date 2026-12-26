#include "nitro_flame.h"
#include <math.h>
#include <string.h>
#include <stddef.h>

static inline uint32_t flame_u32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline float flame_f32(const unsigned char *p) { uint32_t u = flame_u32(p); float f; memcpy(&f, &u, 4); return f; }
/* n floats; 0 when one is not a number or beyond any size these effects can use. */
static inline int flame_floats(const unsigned char *p, float *out, int n) {
    int ok = 1;
    for (int i = 0; i < n; i++) { out[i] = flame_f32(p + 4 * i); ok &= isfinite(out[i]) && fabsf(out[i]) < 1e7f; }
    return ok;
}
static inline void flame_text(const unsigned char *p, int n, char *out, int cap) {
    int k = 0;
    for (; k < n && k < cap - 1 && p[k]; k++) out[k] = (char)p[k];
    out[k] = 0;
}

/* Reads the numbers of any definition record; 0 when one is out of range. */
static inline int flame_def_fields(const unsigned char *r, NitroFlameDef *f) {
    int ok = 1;
    memset(f, 0, sizeof *f);
    if (r[0x18] != 0 || r[0x19] > 4 || r[0x1a] > 4 || r[0x1b] != 0 || r[0x1f] != 0 || r[0x20] != 0) return 0;
    f->cols = (uint8_t)(1u << r[0x19]); f->rows = (uint8_t)(1u << r[0x1a]);
    f->random_frame = r[0x1c] != 0;
    ok &= flame_floats(r + 0x34, &f->rate, 1) & flame_floats(r + 0x38, &f->rate_var, 1);
    ok &= flame_floats(r + 0x3c, &f->life, 1) & flame_floats(r + 0x40, &f->life_var, 1);
    ok &= flame_floats(r + 0x44, &f->speed, 1) & flame_floats(r + 0x48, &f->speed_var, 1);
    ok &= flame_floats(r + 0x50, &f->cone, 1);
    ok &= flame_floats(r + 0x60, f->center, 3) & flame_floats(r + 0x70, f->extent, 3);
    for (int k = 0; k < 4; k++) {
        ok &= flame_floats(r + 0x100 + 16 * k, f->rgba[k], 4);
        ok &= flame_floats(r + 0x140 + 16 * k, &f->size[k], 1);
    }
    if (!ok || !(f->rate > 0 && f->rate <= 240) || !(f->life > 0 && f->life <= 60) ||
        f->rate_var < 0 || f->rate_var > 1 || f->life_var < 0 || f->life_var > 1 || f->speed_var < 0 || f->speed_var > 1)
        return 0;
    return 1;
}

/* The records of a chunk whose payload is [b, e) in the file, or NULL when the header does not fit it. */
static inline const unsigned char *flame_records(const unsigned char *d, size_t b, size_t e, uint32_t version, size_t bytes, size_t *count) {
    size_t pad = (16 - b % 16) % 16;
    if (pad > e - b || e - b - pad < 16) return NULL;
    size_t h = b + pad;
    if (e - h < 16 || flame_u32(d + h + 8) != version) return NULL;
    *count = flame_u32(d + h + 12);
    return *count <= (e - h - 16) / bytes ? d + h + 16 : NULL;
}

/* First chunk with this tag in [p, end), containers included; 0 when there is none. */
static inline int flame_chunk(const unsigned char *d, size_t p, size_t end, uint32_t tag, size_t *at, size_t *size, int depth) {
    if (depth > 32) return 0;
    while (end - p >= 8) {
        uint32_t t = flame_u32(d + p), n = flame_u32(d + p + 4);
        if ((size_t)n > end - p - 8) return 0;
        if (t == tag) { *at = p + 8; *size = (size_t)n; return 1; }
        if (t & 0x80000000u && flame_chunk(d, p + 8, p + 8 + (size_t)n, tag, at, size, depth + 1)) return 1;
        p += 8 + (size_t)n;
    }
    return 0;
}

/* Deterministic samples in [0, 1). */
static inline float flame_random(uint32_t *rng) {
    *rng = *rng * 1664525u + 1013904223u;
    return (float)(*rng >> 8) * (1.0f / 16777216.0f);
}
static inline float flame_cubic(const float c[4], float u) {
    return ((c[0] * u + c[1]) * u + c[2]) * u + c[3];
}
/* base x (1 - vary) up to base */
static inline float flame_vary(uint32_t *rng, float base, float vary) {
    return base * (1.0f - vary) + flame_random(rng) * base * vary;
}
static inline void flame_place(const FlamePlacement *s, const float in[3], float out[3]) {
    for (int a = 0; a < 3; a++) out[a] = in[0] * s->axis[0][a] + in[1] * s->axis[1][a] + in[2] * s->axis[2][a];
}

/* Sample one particle in world space. */
static inline void flame_emit(FlameParticle *p, uint32_t *rng, const FlamePlacement *s, const NitroFlameDef *f) {
    const float rad = 0.01745329252f;
    float dir[3], box[3], at[3];
    /* Host sampler: a uniform solid-angle cone about the local forward axis. */
    float azimuth = flame_random(rng) * 6.28318530718f;
    float z = 1 - flame_random(rng) * (1 - cosf(fminf(fabsf(f->cone), 360) * .5f * rad));
    float radius = sqrtf(fmaxf(0, 1 - z * z));
    float local[3] = {radius * cosf(azimuth), radius * sinf(azimuth), z};
    flame_place(s, local, dir);
    for (int a = 0; a < 3; a++) box[a] = f->center[a] + (flame_random(rng) - 0.5f) * f->extent[a];
    const float frame = flame_random(rng) * (f->random_frame ? (float)(f->cols * f->rows) : 1.0f);
    const float life = flame_vary(rng, f->life, f->life_var);
    const float speed = flame_vary(rng, f->speed, f->speed_var);
    flame_place(s, box, at);
    for (int a = 0; a < 3; a++) { p->p[a] = s->pos[a] + at[a]; p->v[a] = dir[a] * speed; }
    p->left = p->life = life; p->frame = (uint8_t)frame;
}

/* Moves one particle by dt; 0 when its life is over. */
static inline int flame_move(FlameParticle *p, float dt) {
    p->left -= dt;
    if (p->left <= 0) return 0;
    for (int a = 0; a < 3; a++) {
        p->p[a] += p->v[a] * dt;
        if (!isfinite(p->p[a]) || !isfinite(p->v[a])) return 0;
    }
    return 1;
}

static inline unsigned char flame_byte(float v) { return (unsigned char)(!isfinite(v) || v <= 0 ? 0 : v >= 255 ? 255 : v); }

/* The quad of one live particle; 0 when it is not drawn. */
static inline int flame_sprite(const NitroFlameDef *f, const FlameParticle *p, const FlameView *view, NitroFlameSprite *out) {
    const float u = 1.0f - p->left / p->life;
    float depth = 0, size = flame_cubic(f->size, u);
    for (int a = 0; a < 3; a++) depth += (p->p[a] - view->pos[a]) * view->forward[a];
    if (!isfinite(depth) || !isfinite(size) || depth <= 0 || size <= 0) return 0;
    for (int c = 0; c < 4; c++) out->rgba[c] = flame_byte(((f->rgba[0][c] * u + f->rgba[1][c]) * u + f->rgba[2][c]) * u + f->rgba[3][c]);
    if (!out->rgba[3]) return 0;
    const float w = 0.5f * size;
    memcpy(out->c, p->p, sizeof out->c);
    for (int a = 0; a < 3; a++) {
        out->ax[a] = view->right[a] * w; out->ay[a] = view->up[a] * w;
    }
    int frame = p->frame;
    const int col = frame % f->cols, row = frame / f->cols % f->rows;
    out->uv[0] = (float)col / f->cols; out->uv[2] = (float)(col + 1) / f->cols;
    out->uv[1] = (float)row / f->rows; out->uv[3] = (float)(row + 1) / f->rows;
    return 1;
}


int nitro_flame_read(NitroFlame *out, const unsigned char *data, long len)
{
    size_t at, size, nd = 0, np = 0;
    const unsigned char *defs, *placements;
    memset(out, 0, sizeof *out);
    if (!data || len < 8 || !flame_chunk(data, 0, (size_t)len, 0x35021u, &at, &size, 0)) return 0;
    defs = flame_records(data, at, at + size, 4, 0x220, &nd);
    if (!flame_chunk(data, 0, (size_t)len, 0x35020u, &at, &size, 0)) return 0;
    placements = flame_records(data, at, at + size, 6, 0xd0, &np);
    if (!defs || !placements) return 0;
    /* Bound work on damaged bundles as well as bounding particle storage. */
    if (nd > 4096 || np > 4096 || (nd && np > 1048576 / nd)) return 0;
    /* CARFX_NITRO uses the existing name hash convention. */
    uint32_t type = 0xffffffffu;
    const char *name = "CARFX_NITRO";
    while (*name) type = type * 33u + (uint8_t)*name++;
    for (size_t p = 0; p < np && out->count < NITRO_FLAME_EMITTERS; p++) {
        const unsigned char *place = placements + p * 0xd0;
        for (size_t d = 0; d < nd; d++) {
            const unsigned char *r = defs + d * 0x220;
            if (flame_u32(r + 8) != flame_u32(place + 0x0c) || flame_u32(r + 0x10) != type) continue;
            NitroFlameEmitter e;
            memset(&e, 0, sizeof e);
            int ok = flame_def_fields(r, &e.def);
            for (int a = 0; a < 3; a++) ok &= flame_floats(place + 0x40 + 16 * a, e.axis[a], 3);
            flame_text(r + 0x1c0, 0x30, e.texture, sizeof e.texture);
            /* Exhaust tips and camera-facing billboards only. */
            if (!ok || !e.texture[0]) break;
            out->emitter[out->count++] = e;
            break;
        }
    }
    return out->count;
}

void nitro_flame_step(NitroFlameState *state, const NitroFlame *effect,
    const float tip[2][3], const uint8_t have[2], const float model[16],
    int active, float dt)
{
    if (!(dt > 0) || !isfinite(dt)) return;
    dt = fminf(dt, 0.1f);
    int kept = 0;
    for (int i = 0; i < state->count; i++) {
        int e = state->live[i].emitter;
        if (e < effect->count && flame_move(&state->live[i].particle, dt))
            state->live[kept++] = state->live[i];
    }
    state->count = kept;
    if (!active) { memset(state->wait, 0, sizeof state->wait); return; }
    uint32_t rng = state->rng ? state->rng : 2654435761u;
    for (int e = 0; e < effect->count; e++) for (int side = 0; side < 2; side++) {
        if (!have[side]) continue;
        const NitroFlameEmitter *em = &effect->emitter[e];
        FlamePlacement at = {0};
        for (int a = 0; a < 3; a++) {
            at.pos[a] = model[12 + a];
            for (int k = 0; k < 3; k++) {
                at.pos[a] += tip[side][k] * model[4 * k + a];
                for (int row = 0; row < 3; row++) at.axis[row][a] += em->axis[row][k] * model[4 * k + a];
            }
        }
        /* Keep the nominal 60 Hz density independent of the update interval. */
        float *wait = &state->wait[e][side];
        *wait -= dt * 60.0f;
        while (*wait <= 0 && state->count < NITRO_FLAME_LIVE) {
            flame_emit(&state->live[state->count].particle, &rng, &at, &em->def);
            state->live[state->count++].emitter = (uint8_t)e;
            float rate = flame_vary(&rng, em->def.rate, em->def.rate_var);
            *wait += rate > 0 ? 1.0f / fminf(rate, 240) : INFINITY;
        }
        if (*wait < 0) *wait = 0; /* Capacity drops emissions, never defers a burst. */
    }
    state->rng = rng;
}

int nitro_flame_sprites(const NitroFlameState *state, const NitroFlame *effect,
    int emitter, const FlameView *view, NitroFlameSprite *out)
{
    int n = 0;
    if (emitter < 0 || emitter >= effect->count) return 0;
    for (int i = 0; i < state->count; i++) if (state->live[i].emitter == emitter)
        n += flame_sprite(&effect->emitter[emitter].def, &state->live[i].particle, view, &out[n]);
    return n;
}
