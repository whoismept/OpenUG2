/* Synthetic views through the existing renderer boundary: no installed assets. */
#include "rhi_gl.h"
#include "split_view.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    assert(SDL_Init(SDL_INIT_VIDEO)==0);
    assert(rhi_prepare_window(RHI_BACKEND_DEFAULT)==RHI_OK);
    SDL_Window *window=SDL_CreateWindow("local views",0,0,64,65,
        rhi_window_flags(RHI_BACKEND_DEFAULT)|SDL_WINDOW_HIDDEN|SDL_WINDOW_RESIZABLE);assert(window);
    assert(rhi_device_create(&(RhiDeviceDesc){RHI_BACKEND_DEFAULT,0,window})==RHI_OK);
    const char *names[]={"p","c"};
    RhiShader shader=rhi_shader_create(&(RhiShaderDesc){
        "attribute vec2 p;attribute vec4 c;varying vec4 color;void main(){color=c;gl_Position=vec4(p,0.0,1.0);}",
        "varying vec4 color;void main(){gl_FragColor=color;}",names,2,"local views",NULL,0});assert(shader.id);
    RhiPipelineDesc desc;rhi_pipeline_desc_init(&desc);desc.shader=shader;
    desc.vertex.attrib_count=2;desc.vertex.stride[0]=6*sizeof(float);
    desc.vertex.attribs[0]=(RhiVertexAttrib){0,0,0,RHI_VERTEX_FLOAT2};
    desc.vertex.attribs[1]=(RhiVertexAttrib){1,0,2*sizeof(float),RHI_VERTEX_FLOAT4};
    RhiPipeline pipe=rhi_pipeline_create(&desc);assert(pipe.id);
    const float vertices[]={-1,-1,1,0,0,1, 3,-1,1,0,0,1, -1,3,1,0,0,1,
                             -1,-1,0,0,1,1, 3,-1,0,0,1,1, -1,3,0,0,1,1};
    RhiBuffer buffer=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STATIC,sizeof vertices,vertices});assert(buffer.id);
    for(int resized=0;resized<2;resized++) {
        if(resized) {SDL_SetWindowSize(window,83,79);SDL_PumpEvents();}
        rhi_set_samples(resized?4:0);
        RhiFrameInfo frame;assert(rhi_frame_begin(&frame)==RHI_OK);
        assert(rhi_cmd_clear_main((float[4]){0,0,0,1},1)==RHI_OK);
        SvRect rect[2];assert(sv_layout(2,frame.width,frame.height,rect)==2);
        rhi_cmd_bind_pipeline(pipe);rhi_cmd_bind_vertex_buffer(0,buffer,0);
        for(int i=0;i<2;i++) {
            assert(rhi_cmd_set_viewport(0,frame.height-rect[i].y-rect[i].h,rect[i].w,rect[i].h)==RHI_OK);
            RhiStateSnapshot saved;rhi_cmd_save_state(&saved);
            rhi_cmd_set_viewport(0,0,1,1);rhi_cmd_restore_state(&saved);
            rhi_cmd_draw(3,i*3);
        }
        rhi_cmd_set_viewport(0,0,frame.width,frame.height);
        size_t bytes=(size_t)frame.width*frame.height*3;unsigned char *pixels=malloc(bytes);assert(pixels);
        assert(rhi_read_pixels(0,0,frame.width,frame.height,RHI_READ_RGB8,pixels,0)==RHI_OK);
        for(int y=0;y<frame.height;y++) for(int x=0;x<frame.width;x++) {
            const unsigned char *p=pixels+3*(y*frame.width+x);
            int top=y<rect[0].h,bottom=y>=rect[1].y;
            assert(p[0]==(top?255:0) && p[1]==0 && p[2]==(bottom?255:0));
        }
        free(pixels);assert(rhi_frame_end()==RHI_OK);
    }
    rhi_buffer_destroy(buffer);rhi_shader_destroy(shader);rhi_device_destroy();SDL_DestroyWindow(window);SDL_Quit();
    puts("split_render_test: PASS (two views, divider, state restore, resize, MSAA request)");return 0;
}
