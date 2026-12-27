/* Authored tip particles and their sprite drawing. */
#ifndef OPENUG2_WORLD_TIP_DRAW_H
#define OPENUG2_WORLD_TIP_DRAW_H
#include <math.h>
#include <stdint.h>
#include <string.h>
enum { TIP_MAX_PLACEMENTS = 16, TIP_MAX_DEFS = 2, TIP_MAX_TEXTURES = 2 };
typedef struct {
    uint32_t hash;
    uint8_t texture;
    uint8_t radial;
    uint8_t cols, rows;
    uint8_t random_frame;
    uint8_t random_turn;
    uint8_t shape;
    uint8_t flat;
    uint8_t always;
    float frame_rate;
    float rate, rate_var;
    float life, life_var;
    float speed, speed_var;
    float turn;
    float cone;
    float center[3], extent[3];
    float reach;
    float accel, drag;
    float max_pixels;
    float key_time[4];
    float key_rgba[4][4];
    float key_size[4];
    float rgba[4][4];
    float size[4], spin[4];
} TipFxDef;
typedef struct {
    uint32_t group;
    int def;
    float axis[3][3], pos[3];
} TipPlacement;
typedef struct {
    int nplacement, ndef, ntexture;
    TipPlacement placement[TIP_MAX_PLACEMENTS];
    TipFxDef def[TIP_MAX_DEFS];
    char texture[TIP_MAX_TEXTURES][32];
} TipMarkers;
static inline int tip_floats(const unsigned char *p, float *out, int n) {
    int ok = 1;
    for (int i = 0; i < n; i++) { out[i] = shop_rd_f32(p + 4 * i); ok &= isfinite(out[i]) && fabsf(out[i]) < 1e7f; }
    return ok;
}
static inline void tip_text(const unsigned char *p, int n, char *out, int cap) {
    int k = 0;
    for (; k < n && k < cap - 1 && p[k]; k++) out[k] = (char)p[k];
    out[k] = 0;
}
static inline int tip_fx_def_fields(const unsigned char *r, TipFxDef *f) {
    int ok = 1;
    memset(f, 0, sizeof *f);
    f->hash = shop_rd_u32(r + 0x08);
    if (r[0x18] > 1 || r[0x19] > 4 || r[0x1a] > 4 || r[0x1f] > 2 || r[0x20] > 1) return 0;
    f->radial = r[0x18]; f->cols = (uint8_t)(1u << r[0x19]); f->rows = (uint8_t)(1u << r[0x1a]);
    f->frame_rate = r[0x1b]; f->random_frame = r[0x1c]; f->random_turn = r[0x1d];
    f->shape = r[0x1f]; f->flat = r[0x20]; f->always = r[0x21];
    ok &= tip_floats(r + 0x34, &f->rate, 1) & tip_floats(r + 0x38, &f->rate_var, 1);
    ok &= tip_floats(r + 0x3c, &f->life, 1) & tip_floats(r + 0x40, &f->life_var, 1);
    ok &= tip_floats(r + 0x44, &f->speed, 1) & tip_floats(r + 0x48, &f->speed_var, 1);
    ok &= tip_floats(r + 0x4c, &f->turn, 1) & tip_floats(r + 0x50, &f->cone, 1);
    ok &= tip_floats(r + 0x60, f->center, 3) & tip_floats(r + 0x70, f->extent, 3);
    ok &= tip_floats(r + 0x80, &f->reach, 1) & tip_floats(r + 0x84, &f->accel, 1);
    ok &= tip_floats(r + 0x88, &f->drag, 1) & tip_floats(r + 0x8c, &f->max_pixels, 1);
    ok &= tip_floats(r + 0x90, f->key_time, 4) & tip_floats(r + 0xe0, f->key_size, 4);
    for (int k = 0; k < 4; k++) {
        ok &= tip_floats(r + 0xa0 + 16 * k, f->key_rgba[k], 4) & tip_floats(r + 0x100 + 16 * k, f->rgba[k], 4);
        ok &= tip_floats(r + 0x140 + 16 * k, &f->size[k], 1) & tip_floats(r + 0x144 + 16 * k, &f->spin[k], 1);
    }
    if (!ok || !(f->rate > 0 && f->rate <= 240) || !(f->life > 0 && f->life <= 60) || !(f->reach > 0) || f->drag < 0 ||
        f->rate_var < 0 || f->rate_var > 1 || f->life_var < 0 || f->life_var > 1 || f->speed_var < 0 || f->speed_var > 1)
        return 0;
    return 1;
}
enum { TIP_FX_LIVE = 48 };
typedef struct {
    float p[3], v[3];
    float left;
    float turn;
    int8_t way;
    uint8_t frame;
} TipParticle;
typedef struct {
    uint32_t rng;
    float wait;
    int n;
    TipParticle live[TIP_FX_LIVE];
} TipEmitter;
typedef struct { TipEmitter emitter[TIP_MAX_PLACEMENTS]; } TipFx;
typedef struct {
    float pos[3], right[3], up[3], forward[3];
    float pixels;
    float cap;
} TipFxView;
static inline void tip_fx_reset(TipFx *fx, uint32_t seed) {
    memset(fx, 0, sizeof *fx);
    for (int i = 0; i < TIP_MAX_PLACEMENTS; i++) fx->emitter[i].rng = (seed + (uint32_t)i + 1u) * 2654435761u | 1u;
}
static inline float tip_fx_random(TipEmitter *e) {
    uint32_t x = e->rng;
    x ^= x << 17; x ^= x >> 13; x ^= x << 5;
    e->rng = x;
    return (float)(x & 0x7fffffffu) * (1.0f / 2147483648.0f);
}
static inline float tip_fx_cubic(const float *c, int stride, float u) {
    return ((c[0] * u + c[stride]) * u + c[2 * stride]) * u + c[3 * stride];
}
static inline float tip_fx_vary(TipEmitter *e, float base, float vary) {
    return base * (1.0f - vary) + tip_fx_random(e) * base * vary;
}
static inline void tip_fx_turn(float v[3], int a, float angle) {
    const int i = (a + 1) % 3, j = (a + 2) % 3;
    const float c = cosf(angle), s = sinf(angle), x = v[i], y = v[j];
    v[i] = x * c - y * s; v[j] = x * s + y * c;
}
static inline void tip_fx_place(const TipPlacement *s, const float in[3], float out[3]) {
    for (int a = 0; a < 3; a++) out[a] = in[0] * s->axis[0][a] + in[1] * s->axis[1][a] + in[2] * s->axis[2][a];
}
static inline void tip_fx_emit(TipEmitter *e, const TipPlacement *s, const TipFxDef *f) {
    const float rad = 0.01745329252f;
    float dir[3], box[3], at[3];
    if (f->radial) {
        const float around = (tip_fx_random(e) - 0.5f) * 360.0f * rad;
        float local[3] = { cosf(around), sinf(around), 0 };
        tip_fx_turn(local, 1, (tip_fx_random(e) - 0.5f) * f->cone * rad);
        tip_fx_place(s, local, dir);
    } else {
        memcpy(dir, s->axis[2], sizeof dir);
        for (int a = 0; a < 3; a++) tip_fx_turn(dir, a, (tip_fx_random(e) - 0.5f) * f->cone * rad);
    }
    for (int a = 0; a < 3; a++) box[a] = f->center[a] + (tip_fx_random(e) - 0.5f) * f->extent[a];
    const float frame = tip_fx_random(e) * (f->random_frame ? (float)(f->cols * f->rows) : 1.0f);
    const float life = tip_fx_vary(e, f->life, f->life_var);
    const float speed = tip_fx_vary(e, f->speed, f->speed_var);
    const float turn = (tip_fx_random(e) - 0.5f) * f->turn * rad;
    if (e->n >= TIP_FX_LIVE) return;
    TipParticle *p = &e->live[e->n++];
    tip_fx_place(s, box, at);
    for (int a = 0; a < 3; a++) { p->p[a] = s->pos[a] + at[a]; p->v[a] = dir[a] * speed; }
    p->left = life; p->turn = turn; p->frame = (uint8_t)frame;
    p->way = f->random_turn && (e->rng & 1u) ? -1 : 1;
}
static inline int tip_fx_near(const TipPlacement *s, const float cam[3], float reach) {
    const float x = s->pos[0] - cam[0], y = s->pos[1] - cam[1], z = s->pos[2] - cam[2];
    return x * x + y * y + z * z < reach * reach;
}
static inline int tip_fx_move(TipParticle *p, const TipFxDef *f, float dt) {
    p->left -= dt;
    if (p->left <= 0) return 0;
    for (int a = 0; a < 3; a++) {
        p->v[a] += (-fabsf(p->v[a]) * p->v[a] * f->drag - (a == 2 ? f->accel : 0)) * dt;
        p->p[a] += p->v[a] * dt;
    }
    return 1;
}
static inline int tip_fx_step(TipFx *fx, const TipMarkers *m, uint32_t group, const float cam[3], float dt, int particles) {
    int live = 0;
    if (!(dt > 0)) dt = 0;
    if (dt > 0.1f) dt = 0.1f;
    for (int i = 0; i < m->nplacement; i++) {
        TipEmitter *e = &fx->emitter[i];
        const TipPlacement *s = &m->placement[i];
        const TipFxDef *f = &m->def[s->def];
        const int on = (!s->group || s->group == group) && tip_fx_near(s, cam, f->reach);
        if (!e->n && !on) continue;
        if (on && dt > 0) {
            float t = dt;
            while (t >= e->wait) {
                t -= e->wait;
                if (particles || f->always) tip_fx_emit(e, s, f);
                const float rate = tip_fx_vary(e, f->rate, f->rate_var);
                e->wait = rate > 0 ? 1.0f / fminf(rate, 240.0f) : 0.1f;
            }
            e->wait -= t;
        }
        int kept = 0;
        for (int k = 0; k < e->n; k++) {
            TipParticle *p = &e->live[k];
            if (!tip_fx_move(p, f, dt)) continue;
            if (kept != k) e->live[kept] = *p;
            kept++;
        }
        e->n = kept;
        live += kept;
    }
    return live;
}
static inline unsigned char tip_fx_byte(float v) { return (unsigned char)(v <= 0 ? 0 : v >= 255 ? 255 : v); }
static inline int tip_fx_sprite(const TipFxDef *f, const TipParticle *p, const TipFxView *view, RenderSprite *out) {
    static const float shape[3][2] = { { 1, 1 }, { 1, 0.5f }, { 0.5f, 1 } };
    const float u = 1.0f - p->left / f->life;
    float depth = 0, size = tip_fx_cubic(f->size, 1, u);
    for (int a = 0; a < 3; a++) depth += (p->p[a] - view->pos[a]) * view->forward[a];
    if (depth <= 0 || size <= 0) return 0;
    for (int c = 0; c < 4; c++) out->rgba[c] = tip_fx_byte(tip_fx_cubic(&f->rgba[0][c], 4, u));
    if (!f->flat && out->rgba[3] <= 20) return 0;
    const float cap = f->max_pixels > 0 ? fminf(f->max_pixels, 512.0f) * view->cap / 512.0f : view->cap;
    if (size * view->pixels > cap * depth) size = cap * depth / view->pixels;
    const float w = 0.5f * size * shape[f->shape][0], h = 0.5f * size * shape[f->shape][1];
    memcpy(out->c, p->p, sizeof out->c);
    if (f->flat) {
        const float angle = p->turn + p->way * tip_fx_cubic(f->spin, 1, u) * (6.283185307f / 65536.0f);
        const float c = cosf(angle), s = sinf(angle);
        out->ax[0] = c * w; out->ax[1] = s * w; out->ax[2] = 0;
        out->ay[0] = -s * h; out->ay[1] = c * h; out->ay[2] = 0;
    } else for (int a = 0; a < 3; a++) {
        out->ax[a] = view->right[a] * w; out->ay[a] = view->up[a] * h;
    }
    int frame = p->frame;
    if (f->frame_rate > 0) frame += (int)((f->life - p->left) * f->frame_rate);
    const int col = frame % f->cols, row = frame / f->cols % f->rows;
    out->uv[0] = (float)col / f->cols; out->uv[2] = (float)(col + 1) / f->cols;
    out->uv[1] = (float)row / f->rows; out->uv[3] = (float)(row + 1) / f->rows;
    return 1;
}


typedef struct { TipMarkers markers; int definitions; } TipAssetRead;
static int tip_asset_chunk(const unsigned char *data, uint32_t tag, long beg, long end, void *ctx) {
    TipAssetRead *read = ctx; TipMarkers *m = &read->markers;
    if (tag != (read->definitions ? 0x35021u : 0x35020u)) return (tag >> 28) == 8;
    long h = (beg + 15) & ~15L;
    long bytes = read->definitions ? 0x220 : 0xd0;
    if (h + 16 > end || shop_rd_u32(data+h+8) != (read->definitions ? 4u : 6u)) return 0;
    uint32_t count = shop_rd_u32(data+h+12);
    if ((uint64_t)count > (uint64_t)(end-h-16)/(uint64_t)bytes) return 0;
    for (uint32_t i = 0; i < count; i++) {
        const unsigned char *r = data+h+16+(long)i*bytes;
        if (read->definitions) {
            char name[64], texture[32]; tip_text(r+0x180, 0x40, name, sizeof name);
            if (strcmp(name, "XEE_Game_Tip_IconA_01") && strcmp(name, "XEE_Game_Tip_RingA_01")) continue;
            if (m->ndef >= TIP_MAX_DEFS) continue;
            TipFxDef f;
            if (!tip_fx_def_fields(r, &f)) continue;
            tip_text(r+0x1c0, 0x30, texture, sizeof texture);
            int t = 0; while (t < m->ntexture && strcmp(m->texture[t], texture)) t++;
            if (!texture[0] || t >= TIP_MAX_TEXTURES) continue;
            if (t == m->ntexture) { snprintf(m->texture[t], sizeof m->texture[t], "%s", texture); m->ntexture++; }
            f.texture = (uint8_t)t; m->def[m->ndef++] = f;
        } else {
            if (m->nplacement >= TIP_MAX_PLACEMENTS || shop_rd_u32(r+0x10) != 3 || shop_rd_u32(r+0x14) != 0) continue;
            uint32_t link = shop_rd_u32(r+0xc); int k = 0, ok = 1;
            while (k < m->ndef && m->def[k].hash != link) k++;
            if (k == m->ndef) continue;
            float v[3];
            for (int a = 0; a < 3; a++) ok &= tip_floats(r+0x40+16*a, v, 3);
            ok &= tip_floats(r+0x70, v, 3);
            if (!ok) continue;
            TipPlacement *s = &m->placement[m->nplacement++];
            memset(s, 0, sizeof *s); s->def = k; s->group = 1;
            for (int a = 0; a < 3; a++) s->axis[a][a] = 1;
        }
    }
    return 0;
}
static int tip_assets_read(TipMarkers *m, const unsigned char *data, long len) {
    TipAssetRead read = {0};
    if (data && len > 0) {
        read.definitions = 1; asset_chunks_walk(data, 0, len, tip_asset_chunk, &read);
        read.definitions = 0; asset_chunks_walk(data, 0, len, tip_asset_chunk, &read);
    }
    *m = read.markers;
    return m->nplacement;
}
typedef struct {
    TipMarkers m; TipFx fx; RhiTexture texture[TIP_MAX_TEXTURES];
    uint8_t additive[TIP_MAX_TEXTURES]; int initialized, selected;
} TipDraw;
static void tip_draw_init(TipDraw *t, const char *root) {
    if (t->initialized) return;
    t->initialized = 1; t->selected = -1;
    long len = 0; unsigned char *data = load_global_car_data(root, &len);
    tip_assets_read(&t->m, data, len); free(data); tip_fx_reset(&t->fx, 1);
    for (int pack = 0; pack < 2; pack++) {
        char path[1024];
        if (pack) data = load_global_car_data(root, &len);
        else { snprintf(path, sizeof path, "%s/GLOBAL/InGameCommon.bun", root); data = n2_read_file(path, &len); }
        if (!data) continue;
        N2Tpk tpk = n2_tpk_open(data, len);
        if (!pack) for (int b = 0; b < tpk.nblk; b++) tpk.blk[b].dbase = tm_payload_base(data, tpk.blk[b].dbase);
        for (int i = 0; i < t->m.ntexture; i++) {
            N2Tex tex = {0};
            if (t->texture[i].id || !n2_tpk_decode(data, len, tpk, shop_hash(t->m.texture[i]), &tex)) continue;
            t->texture[i] = upload_tex(&tex); t->additive[i] = tex.blend == 2;
            render_texture_clamp_edges(t->texture[i]);
            free(tex.rgb); free(tex.alpha); free(tex.dxt);
        }
        free(tpk.blk); free(data);
    }
}
static int tip_draw_frame(TipDraw *t, int selected, const float pos[3], const RProg *rp, const char *root,
                          float dt, const float eye[3], const float V[16], const float P[16], const float MVP[16], int width) {
    tip_draw_init(t, root);
    for (int i = 0; i < t->m.nplacement; i++) {
        TipPlacement *p = &t->m.placement[i];
        if (t->selected != selected) { t->fx.emitter[i].n = 0; t->fx.emitter[i].wait = 0; }
        p->group = selected >= 0 ? 2 : 1;
        if (selected >= 0) memcpy(p->pos, pos, sizeof p->pos);
    }
    t->selected = selected;
    if (!tip_fx_step(&t->fx, &t->m, 2, eye, dt, 1)) return 0;
    TipFxView view = { .pixels = P[0] * .5f * (float)(width < 1280 ? width : 1280), .cap = 512 };
    for (int a = 0; a < 3; a++) { view.pos[a] = eye[a]; view.right[a] = V[4*a]; view.up[a] = V[4*a+1]; view.forward[a] = -V[4*a+2]; }
    RenderSprite sprites[TIP_MAX_PLACEMENTS * TIP_FX_LIVE]; int draws = 0;
    for (int pass = 0; pass < 3; pass++) for (int tex = 0; tex < t->m.ntexture; tex++) {
        if (!t->texture[tex].id || (pass < 2 && t->additive[tex] != (pass == 0))) continue;
        int n = 0;
        for (int i = 0; i < t->m.nplacement; i++) {
            const TipFxDef *f = &t->m.def[t->m.placement[i].def];
            if (f->texture != tex || f->flat != (pass == 2)) continue;
            TipEmitter *e = &t->fx.emitter[i];
            for (int j = 0; j < e->n; j++) n += tip_fx_sprite(f, &e->live[j], &view, &sprites[n]);
        }
        if (n) draws += render_sprites(rp, t->texture[tex], sprites, n, MVP, t->additive[tex]);
    }
    return draws;
}
#endif
