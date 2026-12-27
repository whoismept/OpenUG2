/* Synthetic pictures exercise the optional world filter and caller state. */
#include "speed_blur.h"
#include "rhi_gl.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static RhiPipeline plain;
static RhiBuffer triangle;

static void setup(void) {
    static const float v[] = {0,0,0,0, -1,-1,0,0, 3,-1,2,0, -1,3,0,2};
    static const char *names[] = {"aPosition", "aUV"};
    const int es = rhi_caps()->backend == RHI_BACKEND_GLES2;
    RhiShaderDesc sd = {0}; RhiBufferDesc bd = {0}; RhiPipelineDesc pd;
    sd.vertex_source = es
        ? "attribute vec2 aPosition; attribute vec2 aUV; varying highp vec2 vUV; void main(){vUV=aUV; gl_Position=vec4(aPosition,0.,1.);}"
        : "#version 120\nattribute vec2 aPosition; attribute vec2 aUV; varying vec2 vUV; void main(){vUV=aUV; gl_Position=vec4(aPosition,0.,1.);}";
    sd.fragment_source = es
        ? "precision mediump float; uniform sampler2D uTex0; varying highp vec2 vUV; void main(){gl_FragColor=texture2D(uTex0,vUV);}"
        : "#version 120\nuniform sampler2D uTex0; varying vec2 vUV; void main(){gl_FragColor=texture2D(uTex0,vUV);}";
    sd.attribute_names = names; sd.attribute_count = 2; sd.label = "scene composite";
    RhiShader s = rhi_shader_create(&sd); assert(s.id);
    bd.usage = RHI_BUFFER_VERTEX; bd.update = RHI_UPDATE_STATIC; bd.size = sizeof v; bd.data = v;
    triangle = rhi_buffer_create(&bd); assert(triangle.id);
    rhi_pipeline_desc_init(&pd); pd.shader = s; pd.vertex.attrib_count = 2;
    pd.vertex.attribs[0].location = 0; pd.vertex.attribs[0].format = RHI_VERTEX_FLOAT2;
    pd.vertex.attribs[1].location = 1; pd.vertex.attribs[1].offset = 2*sizeof(float);
    pd.vertex.attribs[1].format = RHI_VERTEX_FLOAT2; pd.vertex.stride[0] = 4*sizeof(float);
    pd.depth_test = pd.depth_write = 0; pd.color_write = 15;
    plain = rhi_pipeline_create(&pd); assert(plain.id);
}

/* An 8 px checkerboard, or a 4 px line a quarter of the height above centre
 * (rows count from the bottom). */
static RhiTexture picture(int w, int h, int line) {
    unsigned char *p = malloc((size_t)w*h*4);
    assert(p);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            unsigned char v = (line ? y >= h/2 + h/4 && y < h/2 + h/4 + 4 : ((x/8 + y/8) & 1)) ? 255 : 0;
            p[4*(y*w+x)] = p[4*(y*w+x)+1] = p[4*(y*w+x)+2] = v; p[4*(y*w+x)+3] = 97;
        }
    RhiTextureDesc d = {RHI_TEXTURE_2D, RHI_FORMAT_RGBA8, w, h, RHI_TEXTURE_SAMPLED};
    RhiTexture t = rhi_texture_create(&d);
    assert(t.id && rhi_texture_upload(t, 0, 0, p, (size_t)w*h*4) == RHI_OK);
    assert(rhi_texture_set_sampler(t, rhi_sampler_create(&(RhiSamplerDesc){RHI_FILTER_NEAREST, RHI_FILTER_NEAREST,
        RHI_MIP_NONE, RHI_WRAP_CLAMP, RHI_WRAP_CLAMP, 1.f})) == RHI_OK);
    free(p);
    return t;
}

static int frame(SpeedBlur *b, int enabled, float speed, int w, int h,
                 unsigned char *pixels, int hostile) {
    const float black[4] = {0,0,0,.37f};
    assert(rhi_frame_begin(NULL) == RHI_OK);
    assert(rhi_cmd_clear_main(black, .625f) == RHI_OK);
    RhiTexture t = picture(w, h, 0);
    rhi_cmd_bind_pipeline(plain); rhi_cmd_bind_vertex_buffer(0, triangle, 0);
    rhi_cmd_bind_texture(0, t); rhi_cmd_draw(3, 1);
    unsigned char *caller = hostile ? NULL : malloc((size_t)w*h*4);
    if (!hostile) {
        assert(caller);
        assert(rhi_read_pixels(0,0,w,h,RHI_READ_RGBA8,caller,0)==RHI_OK);
    }
    if (hostile) {
        glEnable(GL_SCISSOR_TEST); glScissor(0,0,w/2,h/2);
        glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_GEQUAL);
        glEnable(GL_STENCIL_TEST); glStencilFunc(GL_NEVER, 3, 7);
        glStencilOp(GL_INCR, GL_DECR, GL_INVERT); glStencilMask(0x35);
        glEnable(GL_CULL_FACE); glCullFace(GL_FRONT);
        glEnable(GL_BLEND); glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_SUBTRACT);
        glColorMask(0,1,0,1); glViewport(3,5,w-7,h-9);
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, rhi_gl_texture_name(t));
    }
    RhiStateSnapshot before, after;
    rhi_cmd_save_state(&before);
    int drew = speed_blur_draw(b,w,h,rhi_caps()->backend,enabled,speed);
    rhi_cmd_save_state(&after);
    assert(!memcmp(&before,&after,sizeof before));
    if (hostile) {
        GLint value, box[4];
        glGetIntegerv(GL_CULL_FACE_MODE,&value); assert(value == GL_FRONT);
        glGetIntegerv(GL_STENCIL_FUNC,&value); assert(value == GL_NEVER);
        glGetIntegerv(GL_STENCIL_WRITEMASK,&value); assert(value == 0x35);
        glGetIntegerv(GL_STENCIL_FAIL,&value); assert(value == GL_INCR);
        glGetIntegerv(GL_SCISSOR_BOX,box); assert(box[0]==0 && box[1]==0 && box[2]==w/2 && box[3]==h/2);
        glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    }
    if (pixels) assert(rhi_read_pixels(0,0,w,h,RHI_READ_RGBA8,pixels,0)==RHI_OK);
    if (caller) {
        unsigned char *next=malloc((size_t)w*h*4); assert(next);
        assert(rhi_cmd_clear_main(black,.625f)==RHI_OK);
        /* A pending caller draw must keep its own vertex buffer, without
         * any rebind. First vertex 1 exceeds the filter's three vertices. */
        rhi_cmd_draw(3,1);
        assert(rhi_read_pixels(0,0,w,h,RHI_READ_RGBA8,next,0)==RHI_OK);
        assert(!memcmp(caller,next,(size_t)w*h*4));
        free(caller);free(next);
    }
    assert(glGetError()==GL_NO_ERROR);
    assert(rhi_frame_end()==RHI_OK);
    rhi_texture_destroy(t);
    return drew;
}

static double difference(const unsigned char *a, const unsigned char *b, int w,
                         int x0, int y0, int x1, int y1) {
    double sum = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) sum += abs(a[4*(y*w+x)] - b[4*(y*w+x)]);
    return sum / ((x1-x0)*(y1-y0));
}

int main(void) {
    assert(SDL_Init(SDL_INIT_VIDEO)==0);
    assert(rhi_prepare_window(RHI_BACKEND_DEFAULT)==RHI_OK);
    SDL_Window *win=SDL_CreateWindow("speed blur",0,0,320,180,
        rhi_window_flags(RHI_BACKEND_DEFAULT)|SDL_WINDOW_HIDDEN); assert(win);
    RhiDeviceDesc device={RHI_BACKEND_DEFAULT,0,win};
    assert(rhi_device_create(&device)==RHI_OK);
    setup();
    SpeedBlur b={0};
    for (int samples=0; samples<=8; samples=samples ? samples*2 : 4) {
        rhi_set_samples(samples);
        for (int size=0;size<2;size++) {
            int w=size ? 256 : 320, h=size ? 144 : 180;
            SDL_SetWindowSize(win,w,h);SDL_PumpEvents();
            unsigned char *sharp=malloc((size_t)w*h*4), *out=malloc((size_t)w*h*4);
            assert(sharp && out);
            assert(!frame(&b,0,100,w,h,sharp,0));
            assert(!frame(&b,1,20,w,h,out,0));
            assert(!memcmp(sharp,out,(size_t)w*h*4));
            assert(!frame(&b,1,NAN,w,h,out,0));
            assert(!frame(&b,1,INFINITY,w,h,out,0));
            assert(frame(&b,1,80,w,h,out,0));
            double centre=difference(sharp,out,w,w/2-3,h/2-3,w/2+3,h/2+3);
            double edge=difference(sharp,out,w,0,0,w/8,h/8);
            printf("samples=%d actual=%d %dx%d centre=%.2f edge=%.2f\n",
                   samples,rhi_caps()->samples,w,h,centre,edge);
            assert(edge>15 && centre<edge/2);
            for(int i=0;i<w*h;i++)assert(sharp[i*4+3]==out[i*4+3]);
            assert(!frame(&b,0,80,w,h,out,0));
            assert(!memcmp(sharp,out,(size_t)w*h*4));
            assert(frame(&b,1,80,w,h,NULL,1));
            /* Size validation leaves all state untouched. */
            RhiStateSnapshot before,after;
            rhi_cmd_save_state(&before);
            assert(!speed_blur_draw(&b,1,h,rhi_caps()->backend,1,80));
            rhi_cmd_save_state(&after);assert(!memcmp(&before,&after,sizeof before));
            free(sharp);free(out);
        }
    }
    speed_blur_destroy(&b);
    assert(!b.shader.id && !b.tex[0].id && !b.tex[1].id);
    /* Fresh allocations and copy failure must restore caller state too. */
    assert(!frame(&b,0,100,256,144,NULL,1));assert(!b.shader.id);
    assert(frame(&b,1,80,256,144,NULL,1));
    assert(rhi_frame_begin(NULL)==RHI_OK);
    RhiStateSnapshot before,after;rhi_cmd_save_state(&before);
    assert(!speed_blur_draw(&b,257,144,rhi_caps()->backend,1,80));
    rhi_cmd_save_state(&after);assert(!memcmp(&before,&after,sizeof before));
    assert(rhi_frame_end()==RHI_OK);
    speed_blur_destroy(&b);
    rhi_device_destroy();SDL_DestroyWindow(win);SDL_Quit();
    puts("speed_blur_test: PASS");
    return 0;
}
