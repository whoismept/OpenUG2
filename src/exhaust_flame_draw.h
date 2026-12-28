/* Exhaust flames, using the existing socket parser and sprite renderer.
 * Included by main.c after the resource-loading helpers. */
#ifndef EXHAUST_FLAME_DRAW_H
#define EXHAUST_FLAME_DRAW_H
#include "nitro_flame.h"

typedef struct {
    NitroFlame effect;
    NitroFlameState state;
    RhiTexture texture[NITRO_FLAME_EMITTERS];
    int additive[NITRO_FLAME_EMITTERS], loaded;
    int mounts_ready;
    float tip[2][3];
    uint8_t have[2];
} ExhaustFlame;

static void exhaust_flame_reset(ExhaustFlame *d)
{
    memset(&d->state, 0, sizeof d->state);
    d->mounts_ready = 0;
}

static void exhaust_flame_load(ExhaustFlame *d, const char *root)
{
    long len = 0;
    unsigned char *data = load_global_car_data(root, &len);
    d->loaded = 1;
    nitro_flame_read(&d->effect, data, len);
    free(data);
    if (!d->effect.count) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/GLOBAL/InGameCommon.bun", root);
    data = n2_read_file(path, &len);
    if (!data) return;
    N2Tpk tpk = n2_tpk_open(data, len);
    for (int i = 0; i < d->effect.count; i++) {
        N2Tex tex = {0};
        if (n2_tpk_decode(data, len, tpk, shop_hash(d->effect.emitter[i].texture), &tex)) {
            d->texture[i] = upload_tex(&tex);
            d->additive[i] = tex.blend == 2;
            render_texture_clamp_edges(d->texture[i]);
        }
        free(tex.rgb); free(tex.alpha); free(tex.dxt);
    }
    free(tpk.blk); free(data);
}

/* Where a car's two exhausts end, from its geometry file. */
static void exhaust_flame_tips(const unsigned char *geometry, long len, const N2Scene *car, float tip[2][3], uint8_t have[2])
{
    static const uint32_t marker[2] = { 0xbcf8a18bu, 0xbd7cf15eu };
    for (int side = 0; side < 2; side++) {
        float frame[16];
        have[side] = geometry && n2_car_socket_frame(geometry, len, car, marker[side], frame, 1) > 0;
        if (have[side]) memcpy(tip[side], frame + 12, sizeof tip[side]);
    }
}
/* A flame for another car: `from`'s effect and textures (which stay its own), the tips kept from that car's file. */
static void exhaust_flame_share(ExhaustFlame *d, const ExhaustFlame *from, const float tip[2][3], const uint8_t have[2])
{
    if (d->loaded) return;
    *d = *from; exhaust_flame_reset(d);
    memcpy(d->tip, tip, sizeof d->tip); memcpy(d->have, have, sizeof d->have); d->mounts_ready = 1;
}
static int exhaust_flame_frame(ExhaustFlame *d, const RProg *rp, const char *root,
    const unsigned char *geometry, long len, const N2Scene *car, const float model[16],
    int active, int ticks, const float eye[3],
    const float V[16], const float MVP[16], int visible)
{
    if (!d->loaded && active && ticks && visible) exhaust_flame_load(d, root);
    if (!d->loaded) return 0;
    if (!d->mounts_ready && active && ticks && visible) {
        d->mounts_ready = 1;
        exhaust_flame_tips(geometry, len, car, d->tip, d->have);
    }
    for (int tick = 0; tick < ticks; tick++)
        nitro_flame_step(&d->state, &d->effect, (const float (*)[3])d->tip, d->have,
            model, active && visible, 1.0f / PHYS_TICKRATE);
    if (!visible) return 0;
    FlameView view = {0};
    for (int a = 0; a < 3; a++) {
        view.pos[a] = eye[a]; view.right[a] = V[4*a]; view.up[a] = V[4*a+1]; view.forward[a] = -V[4*a+2];
    }
    static NitroFlameSprite sprite[NITRO_FLAME_LIVE];
    static RenderSprite draw[NITRO_FLAME_LIVE];
    int draws = 0;
    for (int e = 0; e < d->effect.count; e++) {
        if (!d->texture[e].id) continue;
        int n = nitro_flame_sprites(&d->state, &d->effect, e, &view, sprite);
        for (int i = 0; i < n; i++) {
            memcpy(draw[i].c, sprite[i].c, sizeof draw[i].c);
            memcpy(draw[i].ax, sprite[i].ax, sizeof draw[i].ax);
            memcpy(draw[i].ay, sprite[i].ay, sizeof draw[i].ay);
            memcpy(draw[i].uv, sprite[i].uv, sizeof draw[i].uv);
            memcpy(draw[i].rgba, sprite[i].rgba, sizeof draw[i].rgba);
        }
        draws += render_sprites(rp, d->texture[e], draw, n, MVP, d->additive[e]);
    }
    return draws;
}
static void exhaust_flame_destroy(ExhaustFlame *d)
{
    for (int e = 0; e < d->effect.count; e++) if (d->texture[e].id) rhi_texture_destroy(d->texture[e]);
    memset(d, 0, sizeof *d);
}
#endif
