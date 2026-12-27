/* Synthetic pack -> lookup -> authored HUD quad -> offscreen pixel. */
#include "render.h"
#include "rhi_gl.h"
#include "hud.h"
#include "hud_texture.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NDEBUG
#error "hud_blend_test requires assertions"
#endif

static void u32(unsigned char *p,uint32_t v){
    for(int i=0;i<4;i++)p[i]=(unsigned char)(v>>(i*8));
}
static void fixture(unsigned char data[1281],unsigned char blend,unsigned char alpha){
    memset(data,0,1281);
    u32(data,0xb3300000u);u32(data+4,1273);
    u32(data+8,0x33310004);u32(data+12,124);
    unsigned char *r=data+16;
    memcpy(r+12,"SYNTHETIC",10);u32(r+36,123);
    u32(r+52,1);u32(r+56,1);u32(r+60,1024);u32(r+64,1);
    r[68]=r[70]=1;r[86]=blend;
    u32(data+140,0x33310005);u32(data+144,32);u32(data+168,41);
    u32(data+180,0x33320002);u32(data+184,1093);
    /* Pixel body starts at aligned file offset 256: index 0, then BGRA. */
    data[257]=50;data[258]=100;data[259]=200;data[260]=alpha;
}
int main(void){
    assert(SDL_Init(SDL_INIT_VIDEO)==0);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,8);
    SDL_Window*w=SDL_CreateWindow("HUD blend",0,0,128,128,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN);assert(w);
    SDL_GLContext context=SDL_GL_CreateContext(w);assert(context);
    RProg rp=render_program();assert(rp.prog);
    const unsigned char modes[]={0,1,2,3,5,6,255},alphas[]={0,128,255};
    const unsigned char tint[]={128,192,255,128};
    const unsigned char bg[2][4]={{32,64,96,80},{250,240,230,37}};
    unsigned checks=0;
    for(size_t m=0;m<sizeof modes;m++)for(size_t a=0;a<sizeof alphas;a++){
        unsigned char data[1281];fixture(data,modes[m],alphas[a]);
        HaPixels pixels;
        assert(ha_texture_find(data,sizeof data,123,&pixels)==1);
        assert(pixels.blend==modes[m]);assert(pixels.rgba[0]==200);
        free(pixels.rgba);
        Hud*h=hud_test_texture_widget(data,sizeof data,123,tint);assert(h);
        for(int b=0;b<2;b++){
            glViewport(0,0,128,128);
            glClearColor(bg[b][0]/255.f,bg[b][1]/255.f,bg[b][2]/255.f,bg[b][3]/255.f);
            glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_BLEND);glBlendFuncSeparate(GL_ONE,GL_ZERO,GL_ONE,GL_ZERO);
            HudState state={0};state.career_context=1;state.hide_map=state.hide_gauge=1;
            hud_draw(h,NULL,NULL,&state,128,128);
            unsigned char actual[4];glReadPixels(64,64,1,1,GL_RGBA,GL_UNSIGNED_BYTE,actual);
            double coverage=alphas[a]/255.0*tint[3]/255.0;
            const double texel[]={200,100,50};
            for(int c=0;c<4;c++){
                double src=c<3?texel[c]*tint[c]/255.0:coverage*255;
                double expected=modes[m]==2?(c<3?bg[b][c]+src*coverage:bg[b][c]):src*coverage+bg[b][c]*(1-coverage);
                expected=fmin(255,expected);
                if(fabs(actual[c]-expected)>2){
                    fprintf(stderr,"mode %u alpha %u background %d channel %d: %u expected %.2f\n",modes[m],alphas[a],b,c,actual[c],expected);
                    return 1;
                }
                checks++;
            }
            GLint factor;glGetIntegerv(GL_BLEND_DST_RGB,&factor);assert(factor==GL_ZERO);
            assert(glGetError()==GL_NO_ERROR);
        }
        hud_free(&h);
    }
    rhi_shader_destroy(rp.shader);
    SDL_GL_DeleteContext(context);SDL_DestroyWindow(w);SDL_Quit();
    printf("hud_blend_test: %u pixel checks PASS\n",checks);
    return 0;
}
