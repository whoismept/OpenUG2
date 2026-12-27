#include "rear_mirror.h"
#include <assert.h>
#include <stdio.h>

static void policy_checks(void) {
    assert(rear_mirror_supported(RHI_BACKEND_GL));
    assert(rear_mirror_supported(RHI_BACKEND_GLES2));
    assert(!rear_mirror_supported(RHI_BACKEND_VULKAN));
    assert(!rear_mirror_supported(RHI_BACKEND_DEFAULT));
    StGameplay g={0};float r[4],eye[3],dir[3];
    for(int option=-1;option<=CAM_NOPT;option++) {
        assert(rear_mirror_camera_allowed(option)==(option==CAM_OPT_BUMPER || option==CAM_OPT_HOOD));
        for(int mask=0;mask<32;mask++) {
            g.rearview_mirror=mask&1;
            assert(rear_mirror_visible(&g,option,mask&2,mask&4,mask&8,mask&16)==
                (mask==1 && (option==CAM_OPT_BUMPER || option==CAM_OPT_HOOD)));
        }
    }
    assert(!rear_mirror_visible(NULL,CAM_OPT_HOOD,0,0,0,0));
    for(int i=0;i<3;i++) {
        int w=i==0?1170:i==1?640:1920,h=i==0?643:i==1?480:1080;
        rear_mirror_rect(w,h,r);
        assert(fabsf(r[0]*2+r[2]-w)<.001f);
        assert(fabsf(r[2]/r[3]-265.f/45)<.001f);
        assert(fabsf(r[1]/h-75.f/643)<.001f);
    }
    for(int k=0;k<4;k++) {
        float heading=k*1.5707963268f;
        rear_mirror_camera((float[]){10,20,30},heading,2,eye,dir);
        assert(eye[0]==10 && eye[1]==20 && fabsf(eye[2]-32.3f)<.001f);
        assert(fabsf(dir[0]*cosf(heading)+dir[1]*sinf(heading)+1)<.001f);
    }
    N2Batch b={0};b.index_count=3;
    assert(rear_mirror_batch_allowed(&b,(float[]){0,0,0}));
    b.unresolved=1;assert(!rear_mirror_batch_allowed(&b,eye));b.unresolved=0;
    b.drawmode=N2_DRAW_BLEND;assert(!rear_mirror_batch_allowed(&b,eye));
    b.drawmode=N2_DRAW_ADD;assert(!rear_mirror_batch_allowed(&b,eye));
    b.drawmode=N2_DRAW_CUTOUT;b.bbox_min[0]=b.bbox_max[0]=220;
    assert(rear_mirror_batch_allowed(&b,(float[]){0,0,0}));
    b.bbox_min[0]=b.bbox_max[0]=221;
    assert(!rear_mirror_batch_allowed(&b,(float[]){0,0,0}));
    puts("rear mirror: geometry, GL/GLES support, bumper/hood selection and visibility combinations PASS");
}
#ifdef REAR_MIRROR_GL_TEST
#include "rhi_gl.h"
/* Count backend draw calls independently of the module's counters. */
static int backend_draws;
static void counted_elements(GLenum mode,GLsizei count,GLenum type,const void *indices) {
    backend_draws++;glDrawElements(mode,count,type,indices);
}
static void counted_arrays(GLenum mode,GLint first,GLsizei count) {
    backend_draws++;glDrawArrays(mode,first,count);
}
#define glDrawElements counted_elements
#define glDrawArrays counted_arrays
#include "../src/rhi_gl.c"
#undef glDrawElements
#undef glDrawArrays
static unsigned char pixels[1170*643*4];
static void check_state(const RhiStateSnapshot *before) {
    RhiStateSnapshot after;rhi_cmd_save_state(&after);
    assert(!memcmp(before,&after,sizeof after));
    assert(glGetError()==GL_NO_ERROR);
}
static void gpu_checks(void) {
    SDL_SetMainReady();
    assert(SDL_Init(SDL_INIT_VIDEO)==0);
    assert(rhi_prepare_window(RHI_BACKEND_GL)==RHI_OK);
    SDL_Window *win=SDL_CreateWindow("rear mirror test",0,0,1170,643,
        rhi_window_flags(RHI_BACKEND_GL)|SDL_WINDOW_HIDDEN);assert(win);
    assert(rhi_device_create(&(RhiDeviceDesc){RHI_BACKEND_GL,0,win})==RHI_OK);
    RearMirror m={0};RProg rp=render_program();assert(rp.shader.id);
    UG2WorldPipelines wp;UG2CarPipelines cp;
    render_world_pipelines(&rp,&wp);render_car_pipelines(&rp,&cp);
    for(int frame=0;frame<3;frame++) {
        rhi_set_samples(frame==1?4:1);
        assert(rhi_frame_begin(NULL)==RHI_OK);
        assert(rhi_cmd_clear_main((float[]){0,1,0,1},1)==RHI_OK);
        rhi_cmd_bind_pipeline(wp.opaque);
        rhi_cmd_set_viewport(7,11,100,200);
        glEnable(GL_SCISSOR_TEST);glScissor(3,5,10,12);glEnable(GL_DITHER);
        RhiStateSnapshot before;rhi_cmd_save_state(&before);
        rear_mirror_reset(&m);int draws_before=backend_draws;
        assert(!m.ready && !m.scene_draws && !m.panel_draws);
        assert(!rear_mirror_draw(&m,1170,643));check_state(&before);
        assert(backend_draws==draws_before);
        assert(rhi_read_pixels(0,0,1170,643,RHI_READ_RGBA8,pixels,0)==RHI_OK);
        for(int i=0;i<1170*643;i++)
            assert(pixels[i*4]==0 && pixels[i*4+1]==255 && pixels[i*4+2]==0);
        check_state(&before);
        if(frame==0)assert(!m.color.id && !m.depth.id && !m.shader.id);
        assert(rear_mirror_begin(&m,(float[]){1,0,0}));
        glEnable(GL_SCISSOR_TEST);glScissor(128,0,128,40);
        glClearColor(0,0,1,1);glClear(GL_COLOR_BUFFER_BIT);
        glScissor(0,20,128,20);glClearColor(1,1,0,1);glClear(GL_COLOR_BUFFER_BIT);
        glScissor(128,20,128,20);glClearColor(0,1,1,1);glClear(GL_COLOR_BUFFER_BIT);
        glScissor(3,5,10,12); /* helpers do not change the caller's scissor rectangle */
        rear_mirror_finish(&m);check_state(&before);
        glDisable(GL_SCISSOR_TEST);rhi_cmd_save_state(&before);
        assert(rear_mirror_draw(&m,1170,643)==1);check_state(&before);
        assert(m.scene_draws==0 && m.panel_draws==1 && backend_draws==draws_before+1);
        assert(rhi_read_pixels(0,0,1170,643,RHI_READ_RGBA8,pixels,0)==RHI_OK);
        unsigned char *left=pixels+(95*1170+480)*4,*right=pixels+(95*1170+680)*4;
        assert(left[2]>240 && left[0]<10 && left[1]>240);
        assert(right[0]>240 && right[2]<10 && right[1]>240);
        assert(pixels[(110*1170+480)*4+1]<10);
        assert(pixels[(118*1170+453)*4+1]>240);
        assert(pixels[(140*1170+480)*4+1]>240);
        /* Every pixel outside the panel must retain the caller's scene. */
        for(int y=0;y<643;y++)for(int x=0;x<1170;x++)if(x<452 || x>=717 || y<75 || y>=120) {
            const unsigned char *p=pixels+(y*1170+x)*4;
            assert(p[0]==0 && p[1]==255 && p[2]==0);
        }
        assert(rhi_frame_end()==RHI_OK);
    }
    /* Real world draw through the shared renderer. One rear triangle, one
     * outside the rear frustum, one unresolved, one blended, one beyond range. */
    BatchedVertex verts[3]={{{-10,-3,-1},{0,0},{1,0,0},{255,255,255,255}},
                            {{-10,3,-1},{0,0},{1,0,0},{255,255,255,255}},
                            {{-10,0,1.5},{0,0},{1,0,0},{255,255,255,255}}};
    uint16_t indices[]={0,1,2};N2Batch batches[5];memset(batches,0,sizeof batches);
    RhiBuffer vb=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STATIC,sizeof verts,verts});
    RhiBuffer ib=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_INDEX,RHI_UPDATE_STATIC,sizeof indices,indices});
    for(int i=0;i<5;i++) {
        batches[i].vbo=vb;batches[i].ibo=ib;batches[i].index_count=3;
        memcpy(batches[i].bbox_min,(float[]){-10,-3,-1},12);
        memcpy(batches[i].bbox_max,(float[]){-10,3,1.5},12);
    }
    batches[1].bbox_min[0]=batches[1].bbox_max[0]=10;
    batches[2].unresolved=1;batches[3].drawmode=N2_DRAW_BLEND;
    batches[4].bbox_min[0]=batches[4].bbox_max[0]=-221;
    assert(rhi_frame_begin(NULL)==RHI_OK);
    assert(rhi_cmd_clear_main((float[]){0,1,0,1},1)==RHI_OK);
    rhi_cmd_bind_pipeline(wp.opaque);
    rp.p->uAmbient=.5f;rp.p->uDiffuse=.3f;rp.p->uHeadGain=2;rp.p->uRoadReflection=1;
    UG2Params params=*rp.p;RhiStateSnapshot before;rhi_cmd_save_state(&before);
    int draws_before=backend_draws;
    assert(rear_mirror_render(&m,&rp,&wp,&cp,batches,5,NULL,0,NULL,0,(float[]){0,0,0},0,0,1,0)==1);
    assert(!memcmp(&params,rp.p,sizeof params));check_state(&before);
    assert(rear_mirror_draw(&m,1170,643)==1);
    assert(m.scene_draws==1 && m.panel_draws==1 && backend_draws==draws_before+2);
    assert(rhi_read_pixels(0,0,1170,643,RHI_READ_RGBA8,pixels,0)==RHI_OK);
    unsigned char *center=pixels+(100*1170+585)*4;
    assert(center[0]>0 && center[1]<200); /* triangle reached the rear target */
    /* The sky must retain its texture colour after parameter reset. */
    RhiTexture white=rhi_texture_create(&(RhiTextureDesc){RHI_TEXTURE_2D,RHI_FORMAT_RGBA8,1,1,RHI_TEXTURE_SAMPLED});
    assert(white.id && rhi_texture_upload(white,0,0,(unsigned char[]){255,255,255,255},4)==RHI_OK);
    N2Batch sky=batches[0];sky.tex=white;
    rhi_cmd_save_state(&before);
    draws_before=backend_draws;
    assert(rear_mirror_render(&m,&rp,&wp,&cp,NULL,0,&sky,1,NULL,0,(float[]){0,0,0},0,0,1,0)==1);
    assert(!memcmp(&params,rp.p,sizeof params));check_state(&before);
    assert(rear_mirror_draw(&m,1170,643)==1);
    assert(rhi_read_pixels(0,0,1170,643,RHI_READ_RGBA8,pixels,0)==RHI_OK);
    center=pixels+(100*1170+585)*4;
    assert(center[0]>240 && center[1]>240 && center[2]>240);
    assert(backend_draws==draws_before+m.scene_draws+m.panel_draws);
    rhi_texture_destroy(white);
    /* Actor bodies and glass have their own rear-frustum test; actors in
     * front of the player or outside the 120 m actor range are omitted. */
    const float actor_vertices[]={0,-2,-1,0,0, 0,2,-1,1,0, 0,0,2,0,1};
    const float actor_normals[]={1,0,0, 1,0,0, 1,0,0};
    GpuMesh actor_gpu[3];memset(actor_gpu,0,sizeof actor_gpu);
    actor_gpu[0].vbo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STATIC,sizeof actor_vertices,actor_vertices});
    actor_gpu[0].nbo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STATIC,sizeof actor_normals,actor_normals});
    actor_gpu[0].ibo=ib;actor_gpu[0].nidx=3;
    actor_gpu[0].cat=N2_CAR_BODY;
    actor_gpu[1]=actor_gpu[0];actor_gpu[2]=actor_gpu[0];
    actor_gpu[2].cat=N2_CAR_GLASS;
    N2Mesh meshes[3];memset(meshes,0,sizeof meshes);meshes[1].car_mount=N2_MOUNT_WHEEL;
    meshes[2].cat=N2_CAR_GLASS;
    N2Scene scene={0};scene.meshes=meshes;scene.count=3;
    RearMirrorActor actors[3];memset(actors,0,sizeof actors);
    for(int k=0;k<3;k++) {
        actors[k].scene=&scene;actors[k].gpu=actor_gpu;actors[k].color[0]=1;actors[k].body_spec=.2f;
        memcpy(actors[k].bounds,(float[]){-2,-2,-1,2,2,2},sizeof actors[k].bounds);
        actors[k].pos[0]=k==0?-8:k==1?8:-130;
    }
    rhi_cmd_save_state(&before);
    draws_before=backend_draws;
    assert(rear_mirror_render(&m,&rp,&wp,&cp,batches,5,NULL,0,actors,3,(float[]){0,0,0},0,0,1,0)==3);
    assert(!memcmp(&params,rp.p,sizeof params));check_state(&before);
    assert(rear_mirror_draw(&m,1170,643)==1 && m.scene_draws==3 && m.panel_draws==1);
    assert(backend_draws==draws_before+m.scene_draws+m.panel_draws);
    assert(rhi_read_pixels(0,0,1170,643,RHI_READ_RGBA8,pixels,0)==RHI_OK);
    center=pixels+(100*1170+585)*4;
    assert(center[0]>center[1]+20 && center[0]>center[2]+20); /* red rear body occludes grey scenery */
    rhi_buffer_destroy(actor_gpu[0].vbo);rhi_buffer_destroy(actor_gpu[0].nbo);
    rhi_buffer_destroy(actor_gpu[0].cbo);
    rear_mirror_reset(&m);rhi_cmd_save_state(&before);draws_before=backend_draws;
    assert(!rear_mirror_draw(&m,1170,643));check_state(&before);
    assert(!m.scene_draws && !m.panel_draws && backend_draws==draws_before);
    /* A rejected pass frees partial resources, restores the caller, and stays
     * disabled instead of attempting allocation again every frame. */
    rhi_texture_destroy(m.depth);
    m.depth=rhi_texture_create(&(RhiTextureDesc){RHI_TEXTURE_2D,RHI_FORMAT_RGBA8,
        REAR_MIRROR_WIDTH,REAR_MIRROR_HEIGHT,RHI_TEXTURE_SAMPLED});
    rhi_cmd_save_state(&before);
    assert(!rear_mirror_begin(&m,(float[]){0,0,0}));check_state(&before);
    assert(m.failed && !m.color.id && !m.depth.id && !m.shader.id);
    assert(!rear_mirror_begin(&m,(float[]){0,0,0}));check_state(&before);
    assert(!rear_mirror_draw(&m,1170,643) && backend_draws==draws_before);
    /* A fresh lifetime must not retain an actor or a failed target. */
    rear_mirror_destroy(&m);
    assert(rear_mirror_render(&m,&rp,&wp,&cp,NULL,0,NULL,0,NULL,0,(float[]){100,200,0},1,2,1,0)==0);
    assert(m.ready && !m.failed && !m.scene_draws);
    assert(rear_mirror_draw(&m,1170,643)==1);
    assert(rhi_read_pixels(0,0,1170,643,RHI_READ_RGBA8,pixels,0)==RHI_OK);
    center=pixels+(100*1170+585)*4;
    for(int c=0;c<3;c++)assert(abs(center[c]-(int)lroundf(params.uFogColor[c]*255))<=1);
    assert(rhi_frame_end()==RHI_OK);
    rhi_buffer_destroy(vb);rhi_buffer_destroy(ib);rear_mirror_destroy(&m);
    assert(!m.color.id && !m.depth.id && !m.shader.id);
    assert(glGetError()==GL_NO_ERROR);
    rhi_shader_destroy(rp.shader);rhi_device_destroy();SDL_DestroyWindow(win);SDL_Quit();
    puts("rear mirror GPU: orientation, taper, placement, sample changes, target/command/uniform restoration PASS");
    puts("counted synthetic cost: scenery 1 + HUD 1; with actor body and glass 3 + 1; off 0 + 0");
}
#endif
int main(void) {
    policy_checks();
#ifdef REAR_MIRROR_GL_TEST
    gpu_checks();
#endif
    return 0;
}
