#ifndef RACE_INTRO_HOST_H
#define RACE_INTRO_HOST_H
#include "nis_render.h"

/* Actor-bearing scenes are checked before the selected film becomes ready. */
static inline int race_intro_validate_people(const unsigned char *data, size_t size) {
    NisSceneChars *people = nis_scene_chars_load(data, size);
    int ok = people != NULL;
    nis_scene_chars_free(people);
    return ok;
}

/* PROVENANCE[RACE-03]: the original flash multiplies the picture's colour.
 * This host applies the same gain after its world pass, before the HUD. */
static inline void race_intro_draw_flash(const RProg *r, const GpuMesh *quad, float gain) {
    static RhiPipeline pipeline;
    static uint32_t shader;
    if (gain <= 0) return;
    if (!pipeline.id || shader != r->shader.id) {
        RhiPipelineDesc d;
        rhi_pipeline_desc_init(&d);
        d.shader = r->shader;
        d.vertex.attribs[0] = (RhiVertexAttrib){3, 2, 0, RHI_VERTEX_UNORM8X4};
        d.vertex.attribs[1] = (RhiVertexAttrib){0, 0, 0, RHI_VERTEX_FLOAT3};
        d.vertex.attribs[2] = (RhiVertexAttrib){1, 0, 12, RHI_VERTEX_FLOAT2};
        d.vertex.attribs[3] = (RhiVertexAttrib){2, 1, 0, RHI_VERTEX_FLOAT3};
        d.vertex.attrib_count = 4;
        d.vertex.stride[0] = 5 * sizeof(float);
        d.vertex.stride[1] = 3 * sizeof(float);
        d.vertex.stride[2] = 4;
        d.cull = RHI_CULL_NONE;
        d.depth_test = d.depth_write = 0;
        d.blend = 1;
        d.src_rgb = RHI_BLEND_DST_COLOR; d.dst_rgb = RHI_BLEND_ONE;
        d.src_alpha = RHI_BLEND_ZERO; d.dst_alpha = RHI_BLEND_ONE;
        pipeline = rhi_pipeline_create(&d);
        shader = r->shader.id;
    }
    if (!pipeline.id) return;
    UG2Params saved = *r->p;
    memset(r->p, 0, sizeof *r->p);
    r->p->uEnvCube = saved.uEnvCube;   /* a cube and a flat texture may not share unit 0: GL refuses the draw */
    const float screen[16] = {2,0,0,0, 0,2,0,0, 0,0,1,0, -1,-1,0,1};
    ug2_copy(r->p->uMVP, screen, 16);
    ug2_vec3(r->p->uColor, gain, gain, gain);
    r->p->uUnlit = 1;
    rhi_cmd_bind_pipeline(pipeline);
    render_draw_gpumesh(quad);
    *r->p = saved;
    rhi_cmd_bind_pipeline(render_overlay_pipelines(r)->screen);
}
#endif
