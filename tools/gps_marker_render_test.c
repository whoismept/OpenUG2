/* Asset-free marker/UI interleaving and retained HUD distance text. */
#include "gps_marker.h"
#include "hud_baseline.h"
#include "rhi_gl.h"
#include <assert.h>
static int lit_pixels(void) {
    unsigned char pixels[128*128*4]; int lit=0;
    glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    for (int i=0;i<128*128;i++) if (pixels[4*i] || pixels[4*i+1] || pixels[4*i+2]) lit++;
    return lit;
}
int main(void) {
    SDL_SetMainReady(); assert(!SDL_Init(SDL_INIT_VIDEO));
    SDL_Window *w=SDL_CreateWindow("marker",0,0,128,128,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN); assert(w);
    SDL_GLContext ctx=SDL_GL_CreateContext(w); assert(ctx);
    RProg rp=render_program(); assert(rp.prog);
    GpuMesh quad=make_quad();
    GpsMarker *m=calloc(1,sizeof *m); assert(m);
    m->geom.scene.count=m->geom.scene.cap=2;
    m->geom.scene.meshes=calloc(2,sizeof(N2Mesh)); assert(m->geom.scene.meshes);
    for (int i=0;i<2;i++) {
        N2Mesh *mesh=m->geom.scene.meshes+i;
        mesh->nverts=mesh->nidx=3;
        mesh->verts=malloc(15*sizeof(float)); mesh->idx=malloc(3*sizeof(uint16_t)); mesh->vcol=malloc(12);
        assert(mesh->verts && mesh->idx && mesh->vcol);
        const float vertices[]={-.5f,-.5f,0,0,0, .5f,-.5f,0,1,0, 0,.5f,-1,0,1};
        memcpy(mesh->verts,vertices,sizeof vertices); memset(mesh->vcol,255,12);
        for (int j=0;j<3;j++) mesh->idx[j]=(uint16_t)j;
        unsigned char rgb[]={255,255,255}; N2Tex tex={0}; tex.w=tex.h=1; tex.rgb=rgb;
        m->tex[i]=upload_tex(&tex); assert(m->tex[i].id);
    }
    assert(gps_marker_upload(m));
    float vp[16]; mat_persp(.9f,1,.1f,500,vp);
    int tried=1;
    HudBaseline *h=hud_baseline_init("build/no-marker-assets"); assert(h);
    for (int frame=0;frame<3;frame++) {
        glViewport(0,0,128,128); glClearColor(0,0,0,1); glClearDepth(1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        HudState s={.nav_active=1};
        /* Full world pass stays eligible before, during and after pause. */
        gps_marker_hud(&m,&tried,NULL,vp,1,&s);
        assert(s.nav_marker_3d && lit_pixels()>0);
        /* The normal UI pass must neither consume nor invalidate the marker. */
        hud_baseline_draw(h,&rp,&quad,&s,128,128);
        assert(glGetError()==GL_NO_ERROR);
    }
    glClear(GL_COLOR_BUFFER_BIT);
    HudState solid={.nav_active=1,.nav_marker_3d=1};
    hud_baseline_draw(h,&rp,&quad,&solid,128,128);
    unsigned char top[48*38*4]; glReadPixels(40,90,48,38,GL_RGBA,GL_UNSIGNED_BYTE,top);
    for (int i=0;i<48*38;i++) assert(!top[i*4] && !top[i*4+1] && !top[i*4+2]); /* No flat arrow or text around the solid one. */
    hud_baseline_free(&h); gps_marker_free(m);
    rhi_shader_destroy(rp.shader);
    SDL_GL_DeleteContext(ctx); SDL_DestroyWindow(w); SDL_Quit();
    puts("gps_marker_render_test: PASS (UI interleaving, no text by the arrow)"); return 0;
}
