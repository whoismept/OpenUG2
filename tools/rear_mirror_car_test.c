/* Offscreen mirror integration test. The data root is supplied by the caller. */
static int n2_test_unused_main(int argc,char **argv);
#define main n2_test_unused_main
#include "../src/main.c"
#undef main
#include "rhi_gl.h"
#include <assert.h>
#include <time.h>
#ifdef N2_GLES
#define BACKEND RHI_BACKEND_GLES2
#define LABEL "gles"
#define PNG_PATH "build/scratch/mirror-car-gles.png"
#else
#define BACKEND RHI_BACKEND_GL
#define LABEL "desktop"
#define PNG_PATH "build/scratch/mirror-car.png"
#endif
#define W 1170
#define H 643
static unsigned char full[W*H*4], image[W*H*4], rgb[W*H*3];
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1000.0+t.tv_nsec/1000000.0; }
static void same_state(const RhiStateSnapshot *before) {
    RhiStateSnapshot after; rhi_cmd_save_state(&after); assert(!memcmp(before,&after,sizeof after));
}
static int differences(const unsigned char *a,const unsigned char *b) {
    int n=0; for(int y=75;y<120;y++)for(int x=452;x<717;x++)
        if(memcmp(a+(y*W+x)*4,b+(y*W+x)*4,4))n++;
    return n;
}
static int picture(RearMirror *m,RProg *r,const UG2WorldPipelines *wp,const UG2CarPipelines *cp,
                   const RearMirrorActor *a,unsigned char *out) {
    RhiStateSnapshot state; UG2Params params=*r->p;
    assert(rhi_frame_begin(NULL)==RHI_OK);
    assert(rhi_cmd_clear_main((float[]){0,.8f,0,1},1)==RHI_OK);
    rhi_cmd_bind_pipeline(wp->opaque); rhi_cmd_set_viewport(7,11,100,200);
    rhi_cmd_save_state(&state);
    int draws=rear_mirror_render(m,r,wp,cp,NULL,0,NULL,0,a,a?1:0,(float[]){0,0,0},0,1.3f,0,0);
    assert(!memcmp(&params,r->p,sizeof params));same_state(&state);
    assert(rear_mirror_draw(m,W,H));same_state(&state);
    assert(rhi_read_pixels(0,0,W,H,RHI_READ_RGBA8,out,0)==RHI_OK);
    for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(x<452||x>=717||y<75||y>=120) {
        const unsigned char *p=out+(y*W+x)*4;assert(p[0]==0&&p[1]==204&&p[2]==0&&p[3]==255);
    }
    assert(rhi_frame_end()==RHI_OK);return draws;
}
/* The original draft's actor loop, with its body-only, untextured material. */
static int old_flat(RearMirror *m,RProg *r,const UG2CarPipelines *cp,const RearMirrorActor *a) {
    UG2Params saved=*r->p;float eye[3],dir[3],p[16],v[16],matrix[16],model[16],mvp[16];int n=0;
    if(!rear_mirror_begin(m,r->p->uFogColor))return 0;
    rear_mirror_camera((float[]){0,0,0},0,1.3f,eye,dir);mat_lookat(eye,dir,v);
    mat_persp(.30f,265.f/45.f,.2f,REAR_MIRROR_DISTANCE,p);mat_mul(p,v,matrix);
    mat_car(a->pos,a->heading,(float[]){0,0,1},a->ride,model);mat_mul(matrix,model,mvp);
    rhi_cmd_bind_pipeline(cp->opaque[RHI_CULL_NONE]);ug2_copy(r->p->uMVP,mvp,16);render_model(r,model);
    ug2_copy(r->p->uColor,a->color,3);r->p->uSpec=.2f;r->p->uUseTex=0;r->p->uVColor=0;
    for(int i=0;i<a->scene->count;i++)if(a->scene->meshes[i].car_mount==N2_MOUNT_BODY && a->gpu[i].cat!=N2_CAR_GLASS && a->gpu[i].nidx>0) {
        render_draw_gpumesh(a->gpu+i);n++;
    }
    *r->p=saved;rear_mirror_finish(m);return n;
}
static void continuation(RearMirror *m,RProg *r,const UG2WorldPipelines *wp,
                         const UG2CarPipelines *cp,const RearMirrorActor *a) {
    GpuMesh quad=make_quad();unsigned char baseline[100*200*4],after[100*200*4];
    for(int pass=0;pass<2;pass++) {
        assert(rhi_frame_begin(NULL)==RHI_OK);
        assert(rhi_cmd_clear_main((float[]){0,.8f,0,1},1)==RHI_OK);
        rhi_cmd_bind_pipeline(cp->opaque[RHI_CULL_NONE]);rhi_cmd_set_viewport(7,11,100,200);
        UG2Params original=*r->p;
        memset(r->p,0,sizeof *r->p);r->p->uAlpha=1;r->p->uUnlit=1;
        r->p->uTex=original.uTex;r->p->uEnvCube=original.uEnvCube;
        r->p->uReflectionColor=original.uReflectionColor;r->p->uReflectionDepth=original.uReflectionDepth;
        memcpy(r->p->uHeadShadowMap,original.uHeadShadowMap,sizeof original.uHeadShadowMap);
        for(int i=0;i<4;i++)r->p->uMVP[i*5]=1;
        render_model(r,NULL);ug2_vec3(r->p->uColor,.8f,.2f,.4f);
        RhiStateSnapshot before;rhi_cmd_save_state(&before);UG2Params params=*r->p;
        if(pass) {
            rear_mirror_render(m,r,wp,cp,NULL,0,NULL,0,a,1,(float[]){0,0,0},0,1.3f,0,0);
            assert(rear_mirror_draw(m,W,H));same_state(&before);assert(!memcmp(&params,r->p,sizeof params));
        }
        render_draw_gpumesh(&quad);
        assert(rhi_read_pixels(7,H-11-200,100,200,RHI_READ_RGBA8,pass?after:baseline,0)==RHI_OK);
        *r->p=original;assert(rhi_frame_end()==RHI_OK);
    }
    int painted=0;
    for(int i=0;i<100*200;i++)if(baseline[i*4]>150 && baseline[i*4+1]<100)painted++;
    assert(painted>0 && !memcmp(baseline,after,sizeof baseline));
    rhi_buffer_destroy(quad.vbo);rhi_buffer_destroy(quad.nbo);rhi_buffer_destroy(quad.ibo);
}
int main(int argc,char **argv) {
    if(argc!=2) { fprintf(stderr,"usage: %s DATA_ROOT\n",argv[0]);return 2; }
    char path[1024];snprintf(path,sizeof path,"%s/CARS/GOLF/GEOMETRY.BIN",argv[1]);
    FILE *f=fopen(path,"rb");if(!f){printf("mirror car %s: SKIP (assets unavailable)\n",LABEL);return 0;}fclose(f);
    SDL_SetMainReady();assert(SDL_Init(SDL_INIT_VIDEO)==0);assert(rhi_prepare_window(BACKEND)==RHI_OK);
    SDL_Window *win=SDL_CreateWindow("mirror car test",0,0,W,H,rhi_window_flags(BACKEND)|SDL_WINDOW_HIDDEN);assert(win);
    assert(rhi_device_create(&(RhiDeviceDesc){BACKEND,0,win})==RHI_OK);
    CarSwitchCandidate car;assert(prepare_car_switch(&car,argv[1],"GOLF"));assert(car.ntextures>0 && car.stock_wheel>=0);
    car.body_floor=car_body_floor(&car.scene,car.bb[2]);
    RearMirrorActor a={0};a.scene=&car.scene;a.gpu=car.gpu;a.pos[0]=-14;a.heading=.50f;
    a.ride=ai_body_ride(&car.profile,car.body_floor,&car.wheel,1);
    a.color[0]=.08f;a.color[1]=.20f;a.color[2]=.82f;memcpy(a.bounds,car.bb,sizeof a.bounds);
    a.tex_keys=car.tex_keys;a.textures=car.textures;a.alpha=car.alpha;a.mode=car.mode;a.ntextures=car.ntextures;
    a.stock_wheel=car.stock_wheel;a.wheels=1;a.night=1;a.braking=1;a.head_gain=a.tail_gain=1;a.body_spec=.3f;
    float wt[4][16],bt[4][16],wm[16];ai_wheel_matrices(&car.wheel,1,0,0,NULL,wt,bt);
    mat_car(a.pos,a.heading,(float[]){0,0,1},car.profile.ride,wm);
    for(int i=0;i<4;i++)mat_mul(wm,wt[i],a.wheel_world[i]);
    RearMirror m={0};RProg rp=render_program();assert(rp.shader.id);UG2WorldPipelines wp;UG2CarPipelines cp;
    render_world_pipelines(&rp,&wp);render_car_pipelines(&rp,&cp);
    rp.p->uAmbient=.65f;rp.p->uDiffuse=.4f;ug2_vec3(rp.p->uLight,.25f,.40f,.88f);render_model(&rp,NULL);
    int draws=picture(&m,&rp,&wp,&cp,&a,full);assert(draws>0);
    GpuMesh *copy=malloc((size_t)car.nmesh*sizeof *copy);N2Mesh *meshes=malloc((size_t)car.nmesh*sizeof *meshes);assert(copy&&meshes);
    N2Scene scene=car.scene;scene.meshes=meshes;RearMirrorActor b=a;b.scene=&scene;b.gpu=copy;
    const char *names[]={"body","wheels","glass","textures","lamps"};
    for(int pass=0;pass<5;pass++) {
        memcpy(copy,car.gpu,(size_t)car.nmesh*sizeof *copy);memcpy(meshes,car.scene.meshes,(size_t)car.nmesh*sizeof *meshes);b.ntextures=a.ntextures;
        for(int i=0;i<car.nmesh;i++) {
            int c=copy[i].cat, mount=meshes[i].car_mount;
            if((pass==0&&mount==N2_MOUNT_BODY&&c!=N2_CAR_GLASS&&c!=N2_CAR_LIGHT&&c!=N2_CAR_BRAKELIGHT) ||
               (pass==1&&mount==N2_MOUNT_WHEEL) || (pass==4&&(c==N2_CAR_LIGHT||c==N2_CAR_BRAKELIGHT))) copy[i].nidx=0;
            if(pass==2 && (c==N2_CAR_GLASS || n2_lamp_clear_cover(c,copy[i].car_material)))meshes[i].car_mount=-1;
        }
        if(pass==3)b.ntextures=0;
        picture(&m,&rp,&wp,&cp,&b,image);int changed=differences(full,image);
        printf("%s %s pixels=%d\n",LABEL,names[pass],changed);fflush(stdout);assert(changed>0);
    }
    for(int i=0;i<W*H;i++)for(int c=0;c<3;c++)rgb[3*i+c]=full[4*i+c];
    write_png(PNG_PATH,W,H,rgb);
    continuation(&m,&rp,&wp,&cp,&a);assert(glGetError()==GL_NO_ERROR);
    assert(rhi_frame_begin(NULL)==RHI_OK);
    for(int i=0;i<4;i++){old_flat(&m,&rp,&cp,&a);rear_mirror_render(&m,&rp,&wp,&cp,NULL,0,NULL,0,&a,1,(float[]){0,0,0},0,1.3f,0,0);}
    int old=0;double start=now_ms();for(int i=0;i<30;i++)old=old_flat(&m,&rp,&cp,&a);double old_ms=(now_ms()-start)/30;
    start=now_ms();for(int i=0;i<30;i++)rear_mirror_render(&m,&rp,&wp,&cp,NULL,0,NULL,0,&a,1,(float[]){0,0,0},0,1.3f,0,0);double new_ms=(now_ms()-start)/30;
    assert(rhi_frame_end()==RHI_OK);
    printf("%s car draws old=%d new=%d panel=1 cpu_ms old=%.3f new=%.3f (30 warm submissions)\n",LABEL,old,draws,old_ms,new_ms);
    free(copy);free(meshes);rear_mirror_destroy(&m);car_switch_release(&car);rhi_shader_destroy(rp.shader);rhi_device_destroy();SDL_DestroyWindow(win);SDL_Quit();return 0;
}
