#include "race_intro_host.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static RhiPipelineDesc last_desc;
static int create_count, bind_count, draw_count, overlay_count;
static RhiPipeline last_bound;
static UG2Params observed;
static const RProg *active_rprog;
static GpuMesh mesh;
static UG2OverlayPipelines overlay;

void rhi_pipeline_desc_init(RhiPipelineDesc *d) { memset(d, 0, sizeof *d); }
RhiPipeline rhi_pipeline_create(const RhiPipelineDesc *d) {
    last_desc = *d;
    create_count++;
    return (RhiPipeline){(uint32_t)(100 + create_count)};
}
void rhi_cmd_bind_pipeline(RhiPipeline p) { last_bound = p; bind_count++; }
void render_draw_gpumesh(const GpuMesh *g) { assert(g == &mesh); observed = *active_rprog->p; draw_count++; }
const UG2OverlayPipelines *render_overlay_pipelines(const RProg *r) {
    (void)r;
    overlay_count++;
    return &overlay;
}

static int same_params(const UG2Params *a, const UG2Params *b) {
    return memcmp(a, b, sizeof *a) == 0;
}
static void check_params_during_draw(const RProg *r, float gain) {
    (void)r;
    const UG2Params *p = &observed;
    assert(fabsf(p->uMVP[0] - 2) < 1e-6f);
    assert(fabsf(p->uMVP[5] - 2) < 1e-6f);
    assert(fabsf(p->uMVP[10] - 1) < 1e-6f);
    assert(fabsf(p->uMVP[12] + 1) < 1e-6f);
    assert(fabsf(p->uMVP[13] + 1) < 1e-6f);
    assert(p->uUnlit == 1 && p->uUseTex == 0);
    assert(p->uEnvCube != p->uTex);   /* a cube sampler on a flat texture's unit makes GL refuse the draw */
    assert(p->uAlpha == 0 && p->uFogDensity == 0 && p->uVista == 0);
    assert(fabsf(p->uColor[0] - gain) < 1e-6f);
    assert(fabsf(p->uColor[1] - gain) < 1e-6f);
    assert(fabsf(p->uColor[2] - gain) < 1e-6f);
}

int main(void) {
    UG2Params params, saved;
    memset(&params, 0x5a, sizeof params);
    params.uTex = 0; params.uEnvCube = 5;
    saved = params;
    RProg r = {{7}, 0, &params};
    active_rprog = &r;
    overlay.screen = (RhiPipeline){77};
    overlay.screen_blend = (RhiPipeline){78};

    race_intro_draw_flash(&r, &mesh, 0);
    assert(create_count == 0 && draw_count == 0 && bind_count == 0);

    race_intro_draw_flash(&r, &mesh, 0.7f);
    assert(create_count == 1 && draw_count == 1 && bind_count == 2);
    assert(last_desc.shader.id == 7);
    assert(last_desc.depth_test == 0 && last_desc.depth_write == 0);
    assert(last_desc.blend == 1 && last_desc.src_rgb == RHI_BLEND_DST_COLOR);
    assert(last_desc.dst_rgb == RHI_BLEND_ONE);
    assert(last_desc.src_alpha == RHI_BLEND_ZERO && last_desc.dst_alpha == RHI_BLEND_ONE);
    assert(last_bound.id == overlay.screen.id && overlay_count == 1);
    check_params_during_draw(&r, 0.7f);
    assert(same_params(&params, &saved));

    race_intro_draw_flash(&r, &mesh, 0.3f);
    assert(create_count == 1 && draw_count == 2 && bind_count == 4);
    check_params_during_draw(&r, 0.3f);
    assert(same_params(&params, &saved));

    r.shader.id = 8;
    race_intro_draw_flash(&r, &mesh, 0.1f);
    assert(create_count == 2 && draw_count == 3 && bind_count == 6);
    assert(last_desc.shader.id == 8 && same_params(&params, &saved));

    puts("race_intro_host_test: PASS");
    return 0;
}
