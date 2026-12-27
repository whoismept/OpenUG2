/* Exercise the render adapter with synthetic resources and no graphics device. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nitro_flame.h"
#define PHYS_TICKRATE 60
/* Reuse the made-up bundle builder, not the optional asset check. */
#define main flame_unit_main
#include "nitro_flame_test.c"
#undef main

typedef struct { int id; } RhiTexture;
typedef struct { int unused; } RProg;
typedef struct { int unused; } N2Scene;
typedef struct { int dbase; } Block;
typedef struct { int nblk; Block *blk; } N2Tpk;
typedef struct { int blend; void *rgb, *alpha, *dxt; } N2Tex;
typedef NitroFlameSprite RenderSprite;
static int missing, no_bundle, no_texture, upload_failed, no_sockets, sockets, uploads, destroys, draws;
static float socket_height=10;
static unsigned char *load_global_car_data(const char *root, long *len) {
    (void)root; *len=864;
    if(missing)return NULL;
    unsigned char *d=malloc(864);assert(d);fixture(d);return d;
}
static unsigned char *n2_read_file(const char *path,long *len) {
    (void)path;*len=1;return no_bundle ? NULL : malloc(1);
}
static N2Tpk n2_tpk_open(const unsigned char *d,long n) { (void)d;(void)n;return (N2Tpk){0}; }
static uint32_t shop_hash(const char *s) { return hash(s); }
static int n2_tpk_decode(const unsigned char *d,long n,N2Tpk t,uint32_t h,N2Tex *tex) {
    (void)d;(void)n;(void)t;(void)h;tex->blend=2;return !no_texture;
}
static RhiTexture upload_tex(const N2Tex *t) { (void)t;if(upload_failed)return (RhiTexture){0};uploads++;return (RhiTexture){1}; }
static void render_texture_clamp_edges(RhiTexture t) { (void)t; }
static void rhi_texture_destroy(RhiTexture t) { assert(t.id);destroys++; }
static int n2_car_socket_frame(const unsigned char *d,long n,const N2Scene *s,uint32_t h,float m[16],int b) {
    (void)d;(void)n;(void)s;(void)h;(void)b;sockets++;memset(m,0,16*sizeof *m);m[14]=socket_height;return !no_sockets;
}
static int render_sprites(const RProg *r,RhiTexture t,const RenderSprite *s,int n,const float m[16],int a) {
    (void)r;(void)s;(void)m;assert(t.id && a);draws+=n;return n>0;
}
#include "exhaust_flame_draw.h"
static int frame(ExhaustFlame *d,int active,int ticks,int visible) {
    static const float model[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float eye[3]={0,0,20};const RProg rp={0};const N2Scene car={0};
    return exhaust_flame_frame(d,&rp,"",(const unsigned char *)"",1,&car,model,active,ticks,eye,
        model,model,visible);
}
int main(void) {
    static ExhaustFlame d;
    /* Idle, paused and hidden cars never load assets. */
    assert(!frame(&d,0,1,1) && !d.loaded);
    assert(!frame(&d,1,0,1) && !d.loaded);
    assert(!frame(&d,1,1,0) && !d.loaded);
    assert(frame(&d,1,1,1) && d.state.count && sockets==2 && uploads==1);
    NitroFlameState paused=d.state;
    assert(frame(&d,1,0,1) && !memcmp(&paused,&d.state,sizeof paused));
    frame(&d,0,60,1);assert(!d.state.count); /* Particle option off: live particles finish. */
    frame(&d,1,1,1);assert(d.state.count);
    /* Car/kit/track/career transitions reset even if allocation addresses repeat. */
    socket_height=12;
    exhaust_flame_reset(&d);assert(!d.state.count && !d.mounts_ready);
    assert(!frame(&d,0,1,1) && !d.mounts_ready && sockets==2);
    assert(!frame(&d,1,0,1) && !d.mounts_ready && sockets==2);
    frame(&d,1,1,1);assert(d.state.count && sockets==4 && uploads==1);
    assert(near(d.state.live[0].particle.p[2],12));
    int before=draws;assert(!frame(&d,1,60,0) && draws==before && !d.state.count);
    exhaust_flame_destroy(&d);assert(destroys==1 && !d.loaded);
    exhaust_flame_destroy(&d);assert(destroys==1);
    missing=1;assert(!frame(&d,1,1,1) && !d.effect.count);
    assert(uploads==1 && destroys==1);
    exhaust_flame_destroy(&d);missing=0;no_sockets=1;
    assert(!frame(&d,1,1,1) && !d.state.count);
    exhaust_flame_destroy(&d);no_sockets=0;no_texture=1;
    assert(!frame(&d,1,1,1));exhaust_flame_destroy(&d);
    no_texture=0;no_bundle=1;
    assert(!frame(&d,1,1,1));exhaust_flame_destroy(&d);no_bundle=0;
    upload_failed=1;assert(!frame(&d,1,1,1));exhaust_flame_destroy(&d);
    assert(uploads==destroys);
    puts("exhaust_flame_test: PASS (pause, release, resets, hidden car, missing data, ownership)");
    return 0;
}
