/* Exercise a nonzero window target without starting the application. */
#include "rhi_gl.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

#ifndef GLS_TEST_MAIN
/* An enum initializer requires a compile-time constant, on desktop and GLES. */
enum { WINDOW_FRAMEBUFFER = GLS_MAIN_FRAMEBUFFER };
int main(void) {
    assert(WINDOW_FRAMEBUFFER == 0);
    puts("production window accessor is constant 0 PASS");
    return 0;
}
#else

#define SIDE 64

typedef struct { GLuint fbo, rb[2]; } Target;

static Target target_create(void) {
    Target t;
    glGenFramebuffers(1, &t.fbo);
    glGenRenderbuffers(2, t.rb);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glBindRenderbuffer(GL_RENDERBUFFER, t.rb[0]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, SIDE, SIDE);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t.rb[0]);
    glBindRenderbuffer(GL_RENDERBUFFER, t.rb[1]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, SIDE, SIDE);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t.rb[1]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, t.rb[1]);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    return t;
}

static void binding_is(GLenum pname, GLuint expected) {
    GLint actual, tracked;
    glGetIntegerv(pname, &actual);
    gls_get_integerv(pname, &tracked);
    assert((GLuint)actual == expected && tracked == actual);
}

static void color_is(const unsigned char *p, int r, int g, int b) {
    assert(p[0] == r && p[1] == g && p[2] == b && p[3] == 255);
}

static void default_unchanged(void) {
    unsigned char color[SIDE * SIDE * 4], stencil[SIDE * SIDE];
    float depth[SIDE * SIDE];
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glReadPixels(0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE, color);
    glReadPixels(0, 0, SIDE, SIDE, GL_DEPTH_COMPONENT, GL_FLOAT, depth);
    glReadPixels(0, 0, SIDE, SIDE, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, stencil);
    for (int i = 0; i < SIDE * SIDE; i++) {
        color_is(color + i * 4, 0, 0, 255);
        assert(fabsf(depth[i] - .875f) < .00001f && stencil[i] == 5);
    }
}

int main(void) {
    assert(SDL_Init(SDL_INIT_VIDEO) == 0);
    assert(rhi_prepare_window(RHI_BACKEND_DEFAULT) == RHI_OK);
    SDL_Window *w = SDL_CreateWindow("main target test", 0, 0, SIDE, SIDE,
                                    SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    assert(w);
    RhiDeviceDesc device = {RHI_BACKEND_DEFAULT, 0, w};
    assert(rhi_device_create(&device) == RHI_OK);
    glViewport(0, 0, SIDE, SIDE);
    glClearColor(0, 0, 1, 1); glClearDepth(.875); glClearStencil(5);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    Target window[2] = {target_create(), target_create()};
    Target decoy = target_create();
    glClearColor(1, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT);

    const char *attrs[] = {"aPos"};
    RhiShaderDesc sd = {
        "attribute vec2 aPos;void main(){gl_Position=vec4(aPos,-0.5,1.0);}",
        "void main(){gl_FragColor=vec4(1.0,0.0,0.0,1.0);}",
        attrs, 1, "main target test", NULL, 0
    };
    RhiShader shader = rhi_shader_create(&sd); assert(shader.id);
    RhiPipelineDesc pd; rhi_pipeline_desc_init(&pd);
    pd.shader = shader;
    pd.vertex.attrib_count = 1;
    pd.vertex.attribs[0] = (RhiVertexAttrib){0, 0, 0, RHI_VERTEX_FLOAT2};
    pd.vertex.stride[0] = 2 * sizeof(float);
    pd.depth_test = pd.depth_write = 1;
    RhiPipeline pipeline = rhi_pipeline_create(&pd); assert(pipeline.id);
    const float vertices[] = {-1,-1, 0,-1, 0,1, -1,-1, 0,1, -1,1};
    RhiBuffer vb = rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,
        RHI_UPDATE_STATIC, sizeof vertices, vertices}); assert(vb.id);
    RhiTexture depth = rhi_texture_create(&(RhiTextureDesc){RHI_TEXTURE_2D,
        RHI_FORMAT_DEPTH, SIDE, SIDE, RHI_TEXTURE_SAMPLED | RHI_TEXTURE_COPY_DST});
    RhiTexture color = rhi_texture_create(&(RhiTextureDesc){RHI_TEXTURE_2D,
        RHI_FORMAT_RGBA8, SIDE, SIDE, RHI_TEXTURE_SAMPLED | RHI_TEXTURE_COPY_DST});
    assert(depth.id && color.id);

    /* Also change the supplied target between frames, as drawable recreation can. */
    for (int frame = 0; frame < 2; frame++) {
        gls_test_main_target(window[frame].fbo, window[frame].rb[0]);
        glBindFramebuffer(GL_FRAMEBUFFER, decoy.fbo);
        assert(rhi_frame_begin(NULL) == RHI_OK);
        binding_is(GL_FRAMEBUFFER_BINDING, window[frame].fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, decoy.fbo);
        glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 1, 1);
        glColorMask(0, 0, 0, 0); glDepthMask(0);
        const float green[] = {0, 1, 0, 1};
        assert(rhi_cmd_clear_main(green, .75f) == RHI_OK);
        binding_is(GL_FRAMEBUFFER_BINDING, window[frame].fbo);
        glColorMask(1, 1, 1, 1); glDepthMask(1);
        rhi_cmd_bind_pipeline(pipeline); rhi_cmd_bind_vertex_buffer(0, vb, 0);
        rhi_cmd_draw(6, 0);

        /* Read and both copies must select the window and restore a different binding. */
        glBindFramebuffer(GL_FRAMEBUFFER, decoy.fbo);
        unsigned char pixels[SIDE * SIDE * 4], copied[SIDE * SIDE * 4];
        float depths[SIDE * SIDE];
        assert(rhi_read_pixels(0, 0, SIDE, SIDE, RHI_READ_RGBA8, pixels, 0) == RHI_OK);
        binding_is(GL_FRAMEBUFFER_BINDING, decoy.fbo);
        for (int copy = 0; copy < 2; copy++) {  /* allocation and subimage paths */
            assert(rhi_cmd_copy_main_to_texture(depth, 0, 0, SIDE, SIDE) == RHI_OK);
            binding_is(GL_FRAMEBUFFER_BINDING, decoy.fbo);
            assert(rhi_cmd_copy_main_to_texture(color, 0, 0, SIDE, SIDE) == RHI_OK);
            binding_is(GL_FRAMEBUFFER_BINDING, decoy.fbo);
            glBindTexture(GL_TEXTURE_2D, rhi_gl_texture_name(depth));
            glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, depths);
            glBindTexture(GL_TEXTURE_2D, rhi_gl_texture_name(color));
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, copied);
            for (int i = 0; i < SIDE * SIDE; i++) {
                int left = i % SIDE < SIDE / 2;
                color_is(pixels + i * 4, left ? 255 : 0, left ? 0 : 255, 0);
                color_is(copied + i * 4, left ? 255 : 0, left ? 0 : 255, 0);
                assert(fabsf(depths[i] - (left ? .25f : .75f)) < .00001f);
            }
        }
        unsigned char untouched[4];
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, untouched);
        color_is(untouched, 255, 0, 255);
        default_unchanged();
        glBindFramebuffer(GL_FRAMEBUFFER, window[frame].fbo);
        glBindRenderbuffer(GL_RENDERBUFFER, decoy.rb[1]);
        assert(glGetError() == GL_NO_ERROR);
        assert(rhi_frame_end() == RHI_OK);
        binding_is(GL_RENDERBUFFER_BINDING, window[frame].rb[0]);
        /* Reset the default back buffer's sentinel after the swap. */
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0, 0, 1, 1); glClearDepth(.875); glClearStencil(5);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    }
    assert(glGetError() == GL_NO_ERROR);
    rhi_texture_destroy(depth); rhi_texture_destroy(color); rhi_buffer_destroy(vb);
    rhi_shader_destroy(shader);
    gls_test_main_target(0, 0);
    for (int i = 0; i < 2; i++) {
        glDeleteFramebuffers(1, &window[i].fbo); glDeleteRenderbuffers(2, window[i].rb);
    }
    glDeleteFramebuffers(1, &decoy.fbo); glDeleteRenderbuffers(2, decoy.rb);
    rhi_device_destroy(); SDL_DestroyWindow(w); SDL_Quit();
    puts("main target: clear, draw, readback, colour/depth copies, binding restore, swap renderbuffer and framebuffer 0 isolation PASS");
    return 0;
}

#endif
