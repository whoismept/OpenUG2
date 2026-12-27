#include "speed_blur.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef struct { float dir[4]; float alpha; int32_t pad[3]; } BlurParams;
static const RhiParamField fields[] = {
    {"uDir", RHI_PARAM_VEC4, offsetof(BlurParams,dir), 1},
    {"uAlpha", RHI_PARAM_FLOAT, offsetof(BlurParams,alpha), 1}
};
static const RhiParamLayout layout = {fields, 2, sizeof(BlurParams), "speed blur"};
static const RhiParamLayout *const blocks[] = {&layout};

/* Four radial samples per pass; the final pass blends over the scene. */
static const char fragment[] =
    "uniform sampler2D uTex0; uniform vec4 uDir; uniform float uAlpha; varying UVP vec2 vUV;"
    "void main(){if(uAlpha<0.0){UVP vec2 s=uDir.z*(2.0*vUV-1.0)-uDir.xy;"
    "gl_FragColor=0.25*(texture2D(uTex0,vUV)+texture2D(uTex0,vUV+s)"
    "+texture2D(uTex0,vUV+2.0*s)+texture2D(uTex0,vUV+3.0*s));}"
    "else gl_FragColor=vec4(texture2D(uTex0,vUV).rgb,uAlpha);}";

static int prepare_programs(SpeedBlur *b, RhiBackend backend) {
    static const char *const names[] = {"aPosition", "aUV"};
    static const float triangle[] = {-1,-1,0,0, 3,-1,2,0, -1,3,0,2};
    static const char vs_gl[] = "#version 120\nattribute vec2 aPosition;attribute vec2 aUV;varying vec2 vUV;void main(){vUV=aUV;gl_Position=vec4(aPosition,0.0,1.0);}";
    static const char vs_es[] = "attribute vec2 aPosition;attribute vec2 aUV;varying highp vec2 vUV;void main(){vUV=aUV;gl_Position=vec4(aPosition,0.0,1.0);}";
    char fs[1024];
    RhiShaderDesc sd = {0};
    RhiBufferDesc bd = {0};
    RhiPipelineDesc pd;
    if (b->blend.id) return 1;
    snprintf(fs, sizeof fs, "%s%s", backend == RHI_BACKEND_GLES2 ?
             "precision mediump float;\n#ifdef GL_FRAGMENT_PRECISION_HIGH\n#define UVP highp\n"
             "#else\n#define UVP mediump\n#endif\n" : "#version 120\n#define UVP\n", fragment);
    sd.vertex_source = backend == RHI_BACKEND_GLES2 ? vs_es : vs_gl;
    sd.fragment_source = fs; sd.attribute_names = names; sd.attribute_count = 2;
    sd.label = "speed blur"; sd.param_blocks = blocks; sd.param_block_count = 1;
    if (!b->shader.id) b->shader = rhi_shader_create(&sd);
    bd.usage = RHI_BUFFER_VERTEX; bd.update = RHI_UPDATE_STATIC; bd.size = sizeof triangle; bd.data = triangle;
    if (!b->vertices.id) b->vertices = rhi_buffer_create(&bd);
    if (!b->shader.id || !b->vertices.id) return 0;
    rhi_pipeline_desc_init(&pd);
    pd.shader = b->shader; pd.vertex.attrib_count = 2;
    pd.vertex.attribs[0].location = 0; pd.vertex.attribs[0].format = RHI_VERTEX_FLOAT2;
    pd.vertex.attribs[1].location = 1; pd.vertex.attribs[1].offset = 2*sizeof(float);
    pd.vertex.attribs[1].format = RHI_VERTEX_FLOAT2;
    pd.vertex.stride[0] = 4*sizeof(float);
    pd.depth_test = pd.depth_write = pd.blend = pd.stencil_test = 0;
    pd.cull = RHI_CULL_NONE; pd.color_write = 15;
    b->tap = rhi_pipeline_create(&pd);
    pd.blend = 1; pd.color_write = 7;
    pd.src_rgb = pd.src_alpha = RHI_BLEND_SRC_ALPHA;
    pd.dst_rgb = pd.dst_alpha = RHI_BLEND_ONE_MINUS_SRC_ALPHA;
    b->blend = rhi_pipeline_create(&pd);
    return b->tap.id && b->blend.id;
}

static void free_textures(SpeedBlur *b) {
    for (int i = 0; i < 2; i++) {
        if (b->tex[i].id) rhi_texture_destroy(b->tex[i]);
        b->tex[i].id = 0;
    }
    b->width = b->height = 0;
}

static int prepare_textures(SpeedBlur *b, int w, int h) {
    if (b->tex[0].id && b->tex[1].id && b->width == w && b->height == h) return 1;
    free_textures(b);
    RhiSampler s = rhi_sampler_create(&(RhiSamplerDesc){RHI_FILTER_LINEAR, RHI_FILTER_LINEAR,
                                      RHI_MIP_NONE, RHI_WRAP_CLAMP, RHI_WRAP_CLAMP, 1.f});
    if (!s.id) return 0;
    for (int i = 0; i < 2; i++) {
        RhiTextureDesc d = {RHI_TEXTURE_2D, RHI_FORMAT_RGBA8, w, h,
                            RHI_TEXTURE_SAMPLED | RHI_TEXTURE_COLOR_TARGET | (i ? 0 : RHI_TEXTURE_COPY_DST)};
        b->tex[i] = rhi_texture_create(&d);
        if (!b->tex[i].id || rhi_texture_upload(b->tex[i], 0, 0, NULL, 0) != RHI_OK ||
            rhi_texture_set_sampler(b->tex[i], s) != RHI_OK) {
            free_textures(b);
            return 0;
        }
    }
    b->width = w; b->height = h;
    return 1;
}

static void quad(SpeedBlur *b, RhiPipeline pipeline, RhiTexture source) {
    rhi_cmd_bind_pipeline(pipeline);
    rhi_cmd_bind_vertex_buffer(0, b->vertices, 0);
    rhi_cmd_bind_texture(0, source);
    rhi_cmd_draw(3, 0);
}

static int pass(SpeedBlur *b, RhiTexture dst, RhiTexture src, const float dir[3], float k) {
    RhiPassDesc d = {.color = {dst, 0}, .color_load = RHI_LOAD_KEEP};
    BlurParams *q = rhi_shader_params(b->shader, 0);
    if (!q || rhi_cmd_begin_pass(&d) != RHI_OK) return 0;
    for (int c = 0; c < 3; c++) q->dir[c] = k*dir[c];
    q->dir[3] = 0;
    q->alpha = -1.0f;
    quad(b, b->tap, src);
    rhi_cmd_end_pass();
    return 1;
}

int speed_blur_draw(SpeedBlur *b, int width, int height, RhiBackend backend,
                    int enabled, float speed_ms) {
    /* Project tuning: fade in from 20 to 60 m/s, up to half-strength.
     * Radial blur keeps the centre readable; two scales avoid a single echo. */
    float amount = fminf(1.0f, fmaxf(0.0f, (speed_ms - 20.0f) / 40.0f));
    const float dir[3] = {0, 0, 1};
    RhiStateSnapshot state;
    int ok = 0;
    if (!b || !enabled || !isfinite(speed_ms) || amount <= 0 || width < 2 || height < 2 ||
        (backend != RHI_BACKEND_GL && backend != RHI_BACKEND_GLES2)) return 0;
    /* Include lazy allocation and resize in the state boundary. */
    rhi_cmd_save_state(&state);
    if (!prepare_programs(b, backend) || !prepare_textures(b, width, height)) goto done;
    if (rhi_cmd_copy_main_to_texture(b->tex[0], 0, 0, width, height) != RHI_OK ||
        !pass(b, b->tex[1], b->tex[0], dir, amount * 0.01f) ||
        !pass(b, b->tex[0], b->tex[1], dir, amount * 0.02f)) goto done;
    /* The saved target may be multisampled: the copy resolves through the
     * rendering interface, and the composite goes back into that target. */
    rhi_cmd_restore_state(&state);
    rhi_cmd_set_viewport(0, 0, width, height);
    BlurParams *q = rhi_shader_params(b->shader, 0);
    if (!q) goto done;
    q->dir[3] = 0;
    q->alpha = amount * 0.5f;
    quad(b, b->blend, b->tex[0]);
    ok = 1;
done:
    rhi_cmd_restore_state(&state);
    return ok;
}

void speed_blur_destroy(SpeedBlur *b) {
    if (!b) return;
    free_textures(b);
    if (b->vertices.id) rhi_buffer_destroy(b->vertices);
    if (b->shader.id) rhi_shader_destroy(b->shader);
    memset(b, 0, sizeof *b);
}
