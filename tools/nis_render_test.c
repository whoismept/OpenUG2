/* Invented assets and a recording graphics boundary; no window or player files. */
#define main character_test_main
#include "nis_char_test.c"
#undef main
#include "nis_render.h"

static unsigned next_id, buffers, textures, draws, uploads, fail_at;
static UG2Params *current;
static float first_x, first_y, first_z;
RhiBuffer rhi_buffer_create(const RhiBufferDesc *d) {
    CHECK(d->size > 0);
    if (++next_id == fail_at) return (RhiBuffer){0};
    buffers++; return (RhiBuffer){next_id};
}
void rhi_buffer_destroy(RhiBuffer b) { if (b.id) { CHECK(buffers > 0); buffers--; } }
RhiResult rhi_buffer_replace(RhiBuffer b, size_t n, const void *p) {
    CHECK(b.id && n && p); uploads++;
    first_x = ((const float *)p)[0]; first_y = ((const float *)p)[1]; first_z = ((const float *)p)[2];
    return RHI_OK;
}
RhiTexture upload_tex(const N2Tex *t) {
    CHECK(t->rgb && t->w == 4 && t->h == 4);
    if (++next_id == fail_at) return (RhiTexture){0};
    textures++; return (RhiTexture){next_id};
}
void rhi_texture_destroy(RhiTexture t) { if (t.id) { CHECK(textures > 0); textures--; } }
void render_car_pipelines(const RProg *r, UG2CarPipelines *p) {
    CHECK(r != NULL); memset(p, 0, sizeof *p);
    p->opaque[RHI_CULL_NONE].id = 1; p->glass.id = 2; p->halo.id = 3;
}
void mat_mul(const float *a, const float *b, float *o) {
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) {
        o[c*4+r] = 0;
        for (int k = 0; k < 4; k++) o[c*4+r] += a[k*4+r] * b[c*4+k];
    }
}
void render_model(const RProg *r, const float m[16]) { memcpy(r->p->uModel, m, 64); }
void rhi_cmd_bind_pipeline(RhiPipeline p) { CHECK(p.id >= 1 && p.id <= 3); }
void rhi_cmd_bind_vertex_buffer(uint32_t s, RhiBuffer b, uint32_t o) {
    CHECK(s < 3); if (s == 1) CHECK(o == 3 * 5 * sizeof(float)); if (s < 2) CHECK(b.id);
}
void rhi_cmd_bind_index_buffer(RhiBuffer b) { CHECK(b.id); }
void rhi_cmd_bind_texture(uint32_t slot, RhiTexture t) { CHECK(slot == 0 && t.id); }
void rhi_cmd_draw_indexed(uint32_t n, uint32_t first) {
    CHECK(n == 3 && first == 0); draws++;
    CHECK(current->uUseTex == 1 && current->uUnlit == 0);
    CHECK(fabsf(current->uModel[12] - 100) < 1e-5f);
}
static int missing, damaged;
static unsigned char *read_scene(const char *path, long *length) {
    CHECK(strstr(path, "/NIS/Scene_IntroNis01_BundleB.bun") != NULL);
    if (missing) return NULL;
    Buf b; synth_bundle(&b);
    if (damaged) b.n = 13;
    unsigned char *p = malloc(b.n); memcpy(p, b.p, b.n); *length = (long)b.n;
    return p;
}
int main(void) {
    NisRender *nr = NULL;
    static RaceIntro intro; intro.ready = intro.running = 1; intro.c = 20; intro.scene = 1;
    intro.anchor.pos[0] = 100; intro.anchor.yaw = 0.5f;
    RaceIntro before = intro;
    UG2Params p = {0}, saved; p.uUnlit = 1; p.uEmissiveTex = 1;
    RProg r = {0}; r.p = &p; current = &p;
    float vp[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    for (unsigned fail = 1; fail <= 3; fail++) {
        next_id = 0; fail_at = fail;
        nis_render_load(&nr, "invented", &intro, read_scene);
        CHECK(!nr && buffers == 0 && textures == 0);
    }
    fail_at = 0;
    nis_render_load(&nr, "invented", &intro, read_scene);
    CHECK(nr && buffers == 2 && textures == 1);
    nis_render_load(&nr, "invented", &intro, read_scene);
    CHECK(nr && buffers == 2 && textures == 1); /* repeated race replaces old resources */
    saved = p;
    CHECK(nis_render_draw(&nr, &r, &intro, 1, vp, 0) == 1 && draws == 1 && uploads == 1);
    CHECK(fabsf(first_x - 10) < 1e-3f && fabsf(first_y - 1.25f) < 1e-3f && fabsf(first_z - 1) < 1e-3f);
    CHECK(!memcmp(&p, &saved, sizeof p));
    CHECK(nis_render_draw(&nr, &r, &intro, 1, vp, 8) == 1 && uploads == 2);
    CHECK(first_y > 2.24f);
    CHECK(nis_render_draw(&nr, &r, &intro, 0, vp, 8) == 0);
    CHECK(!nr && buffers == 0 && textures == 0);
    missing = 1; nis_render_load(&nr, "invented", &intro, read_scene); CHECK(!nr);
    missing = 0; damaged = 1; nis_render_load(&nr, "invented", &intro, read_scene); CHECK(!nr);
    CHECK(!memcmp(&intro, &before, sizeof intro));
    CHECK(nis_render_draw(&nr, &r, &intro, 1, vp, 0) == 0);
    CHECK(!memcmp(&p, &saved, sizeof p));
    puts(fails ? "nis-render-test: FAIL" : "nis-render-test: PASS");
    return fails != 0;
}
