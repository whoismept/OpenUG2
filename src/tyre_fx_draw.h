/* Resource and rendering adapter; included after the host loading helpers. */
#ifndef TYRE_FX_DRAW_H
#define TYRE_FX_DRAW_H
#include "tyre_fx_drive.h"
#include "tyre_smoke.h"
typedef struct {
    TyreFx fx;
    RhiTexture texture;
    int loaded, additive;
} TyreFxDraw;
static void tyre_fx_load(TyreFxDraw *d, const char *root)
{
    long len = 0;
    unsigned char *data = load_global_car_data(root, &len);
    d->loaded = 1;
    tyre_fx_read(&d->fx.effect, data, len);
    free(data);
    if (!d->fx.effect.count) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/GLOBAL/InGameCommon.bun", root);
    data = n2_read_file(path, &len);
    if (!data) return;
    N2Tpk tpk = n2_tpk_open(data, len); N2Tex tex = {0};
    if (n2_tpk_decode(data, len, tpk, shop_hash(d->fx.effect.emitter[0].texture), &tex)) {
        d->texture = upload_tex(&tex); d->additive = tex.blend == 2;
        render_texture_clamp_edges(d->texture);
    }
    free(tex.rgb); free(tex.alpha); free(tex.dxt); free(tpk.blk); free(data);
}
static int tyre_fx_draw(const TyreFxDraw *d, const RProg *rp, const float eye[3],
                        const float V[16], const float MVP[16])
{
    if (!d->texture.id) return 0;
    FlameView view = {0};
    for (int a = 0; a < 3; a++) {
        view.pos[a] = eye[a]; view.right[a] = V[4*a]; view.up[a] = V[4*a+1]; view.forward[a] = -V[4*a+2];
    }
    static NitroFlameSprite sprite[NITRO_FLAME_LIVE];
    static RenderSprite draw[NITRO_FLAME_LIVE];
    int draws = 0;
    for (int axle = 0; axle < 2; axle++) {
        int n = nitro_flame_sprites(&d->fx.axle[axle], &d->fx.effect, 0, &view, sprite);
        for (int i = 0; i < n; i++) {
            memcpy(draw[i].c, sprite[i].c, sizeof draw[i].c);
            memcpy(draw[i].ax, sprite[i].ax, sizeof draw[i].ax);
            memcpy(draw[i].ay, sprite[i].ay, sizeof draw[i].ay);
            memcpy(draw[i].uv, sprite[i].uv, sizeof draw[i].uv);
            memcpy(draw[i].rgba, sprite[i].rgba, sizeof draw[i].rgba);
        }
        draws += render_sprites(rp, d->texture, draw, n, MVP, d->additive);
    }
    return draws;
}
static void tyre_fx_destroy(TyreFxDraw *d)
{
    if (d->texture.id) rhi_texture_destroy(d->texture);
    memset(d, 0, sizeof *d);
}
/* The billowing smoke of the race cars (tyre_smoke.h); the caller owns the texture. */
static RhiTexture tyre_smoke_texture(const char *root)
{
    RhiTexture out = {0};
    char path[1024]; long len = 0;
    snprintf(path, sizeof path, "%s/GLOBAL/InGameCommon.bun", root);
    unsigned char *data = n2_read_file(path, &len);
    if (!data) return out;
    N2Tpk tpk = n2_tpk_open(data, len); N2Tex tex = {0};
    if (n2_tpk_decode(data, len, tpk, shop_hash("SFX_SMOKE_B_CS"), &tex) && tex.rgb && tex.alpha && tex.w > 1 && tex.h > 1) {
        unsigned char *work = malloc((size_t)tex.w * tex.h);
        if (work) {
            tyre_smoke_picture(tex.rgb, tex.alpha, work, tex.w, tex.h);
            free(tex.dxt); tex.dxt = NULL; tex.dxtlen = 0; tex.dxtfmt = 0;   /* the changed picture, not the stored blocks */
            out = upload_tex(&tex); render_texture_clamp_edges(out);
        }
        free(work);
    }
    free(tex.rgb); free(tex.alpha); free(tex.dxt); free(tpk.blk); free(data);
    return out;
}
static int tyre_smoke_draw(const TyreSmoke *s, RhiTexture texture, const RProg *rp, const float eye[3], const float V[16], const float MVP[16])
{
    static SmokeSprite sprite[TYRE_SMOKE_PUFFS];
    static RenderSprite draw[TYRE_SMOKE_PUFFS];
    static const unsigned char grey[3] = { 214, 215, 219 };
    if (!texture.id || !s->count) return 0;
    const float right[3] = { V[0], V[4], V[8] }, up[3] = { V[1], V[5], V[9] };
    int n = tyre_smoke_sprites(s, eye, right, up, grey, sprite);
    for (int i = 0; i < n; i++) {
        memcpy(draw[i].c, sprite[i].c, sizeof draw[i].c); memcpy(draw[i].ax, sprite[i].ax, sizeof draw[i].ax);
        memcpy(draw[i].ay, sprite[i].ay, sizeof draw[i].ay); memcpy(draw[i].uv, sprite[i].uv, sizeof draw[i].uv);
        memcpy(draw[i].rgba, sprite[i].rgba, sizeof draw[i].rgba);
    }
    return render_sprites(rp, texture, draw, n, MVP, 0);
}
#endif
