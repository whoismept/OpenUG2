/* Synthetic resource records only. Optional final argument: player's GLOBALB file. */
#include "nitro_flame.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void u32(unsigned char *p, uint32_t n) { for (int i=0;i<4;i++) p[i]=(unsigned char)(n>>(8*i)); }
static void f32(unsigned char *p, float f) { uint32_t n; memcpy(&n,&f,4); u32(p,n); }
static uint32_t hash(const char *s) { uint32_t h=0xffffffffu;while(*s)h=h*33u+(uint8_t)*s++;return h; }
static int near(float a,float b) { return fabsf(a-b)<0.0001f; }

/* Unrelated padding chunk, version-4 definitions, version-6 placements. */
static void fixture(unsigned char d[864])
{
    memset(d,0,864);
    u32(d,1);u32(d+4,8);
    u32(d+16,0x35021);u32(d+20,568);u32(d+40,4);u32(d+44,1);
    unsigned char *r=d+48;
    u32(r+8,123);u32(r+0x10,hash("CARFX_NITRO"));
    f32(r+0x34,4);f32(r+0x3c,0.5f);f32(r+0x44,2);
    f32(r+0x60,0.25f);
    f32(r+0x130,30);f32(r+0x134,90);f32(r+0x138,150);f32(r+0x13c,200);
    f32(r+0x140,1);f32(r+0x150,2);f32(r+0x160,3);f32(r+0x170,4);
    memcpy(r+0x1c0,"MADE_UP_FLAME",14);
    u32(d+592,0x35020);u32(d+596,264);u32(d+616,6);u32(d+620,1);
    r=d+624;u32(r+0xc,123);
    f32(r+0x40,1);f32(r+0x54,1);f32(r+0x68,1);
}
static void reader(void)
{
    unsigned char d[864]; NitroFlame f;
    fixture(d);
    assert(nitro_flame_read(&f,d,sizeof d)==1);
    assert(near(f.emitter[0].def.rate,4) && near(f.emitter[0].def.size[3],4));
    assert(!strcmp(f.emitter[0].texture,"MADE_UP_FLAME"));
    for (int n=0;n<864;n++) assert(nitro_flame_read(&f,d,n)==0);
    assert(nitro_flame_read(&f,NULL,0)==0);
    u32(d+40,9);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    u32(d+624+0xc,456);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    f32(d+48+0x3c,NAN);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    f32(d+48+0x40,2);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    d[48+0x19]=5;assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    d[48+0x1b]=1;assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    u32(d+20,0xffffffffu);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    u32(d+44,0xffffffffu);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    u32(d+620,0x80000000u);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    u32(d,0x80000001u);u32(d+4,0xffffffffu);assert(!nitro_flame_read(&f,d,sizeof d));fixture(d);
    /* A container may contain the two resource chunks. */
    unsigned char nested[880]={0};u32(nested,0x80000001u);u32(nested+4,872);
    memcpy(nested+16,d,sizeof d);
    assert(nitro_flame_read(&f,nested,sizeof nested)==1);
    /* Deterministic mutations exercise chunk bounds and float validation. */
    uint32_t seed=123;
    for(int trial=0;trial<2000;trial++) {
        fixture(d);
        for(int k=0;k<8;k++) {
            seed=seed*1664525u+1013904223u;
            d[seed%sizeof d]^=(unsigned char)(seed>>24);
        }
        int n=nitro_flame_read(&f,d,sizeof d);
        assert(n>=0 && n<=NITRO_FLAME_EMITTERS);
    }
}
static void particles(void)
{
    unsigned char d[864];fixture(d);NitroFlame f;assert(nitro_flame_read(&f,d,sizeof d)==1);
    static NitroFlameState s,other;
    const float model[16]={0,1,0,0, -1,0,0,0, 0,0,1,0, 10,20,30,1};
    const float tip[2][3]={{-2,1,0},{-2,-1,0}};
    uint8_t have[2]={1,0};
    nitro_flame_step(&s,&f,tip,have,model,1,0);
    assert(!s.count);
    nitro_flame_step(&s,&f,tip,have,model,1,1/60.0f);
    assert(s.count==5 && !other.count);
    assert(near(s.live[0].particle.p[0],9) && near(s.live[0].particle.p[1],18.25f));
    assert(near(s.live[0].particle.p[2],30));
    assert(near(s.live[0].particle.v[0],0) && near(s.live[0].particle.v[1],0) && near(s.live[0].particle.v[2],2));
    FlameView view={.pos={10,20,20},.right={1,0,0},.up={0,1,0},.forward={0,0,1}};
    static NitroFlameSprite sprite[NITRO_FLAME_LIVE];
    assert(nitro_flame_sprites(&s,&f,0,&view,sprite)==5);
    assert(near(sprite[0].ax[0],2) && sprite[0].rgba[0]==30 && sprite[0].rgba[3]==200);
    assert(near(sprite[0].uv[2],1) && near(sprite[0].uv[3],1));
    /* Each particle traverses the whole curve over its sampled lifetime. */
    s.live[0].particle.life=0.25f;s.live[0].particle.left=0.125f;
    nitro_flame_sprites(&s,&f,0,&view,sprite);
    assert(near(sprite[0].ax[0],3.0625f));
    /* Zero elapsed time freezes both particles and the emission clock. */
    other=s;nitro_flame_step(&s,&f,tip,have,model,1,0);
    assert(!memcmp(&s,&other,sizeof s));memset(&other,0,sizeof other);
    /* The selected atlas tile wraps within both dimensions. */
    f.emitter[0].def.cols=2;f.emitter[0].def.rows=2;
    s.live[0].particle.frame=3;
    assert(nitro_flame_sprites(&s,&f,0,&view,sprite)==5);
    assert(near(sprite[0].uv[0],.5f) && near(sprite[0].uv[1],.5f));
    f.emitter[0].def.cols=f.emitter[0].def.rows=1;
    have[1]=1;nitro_flame_step(&other,&f,tip,have,model,1,1/60.0f);
    assert(other.count==10 && near(other.live[5].particle.p[0],11));
    have[0]=have[1]=0;
    int count=s.count;
    nitro_flame_step(&s,&f,tip,have,model,1,1/60.0f);assert(s.count==count);
    for(int i=0;i<40;i++)nitro_flame_step(&s,&f,tip,have,model,0,1/60.0f);
    assert(!s.count);
    have[0]=1;f.emitter[0].def.life=60;
    for(int i=0;i<400;i++)nitro_flame_step(&s,&f,tip,have,model,1,1/60.0f);
    assert(s.count==NITRO_FLAME_LIVE);
}
static void cadence(void)
{
    unsigned char d[864];fixture(d);NitroFlame f;assert(nitro_flame_read(&f,d,sizeof d));
    static NitroFlameState a,b;
    const float model[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float tip[2][3]={{0}};const uint8_t have[2]={1,0};
    f.emitter[0].def.life=10;
    for(int i=0;i<60;i++)nitro_flame_step(&a,&f,tip,have,model,1,1/60.0f);
    for(int i=0;i<30;i++)nitro_flame_step(&b,&f,tip,have,model,1,1/30.0f);
    assert(a.count==b.count && a.count==241);
    /* Invalid motion is discarded before it reaches the renderer. */
    a.live[0].particle.v[0]=INFINITY;
    int old=a.count;nitro_flame_step(&a,&f,tip,have,model,0,1/60.0f);
    assert(a.count==old-1);
}
static void optional_data(const char *path)
{
    FILE *fp=path?fopen(path,"rb"):NULL;
    if(!fp){puts("player data: SKIP (supply FLAME_DATA=path/to/GLOBALB.BUN)");return;}
    assert(!fseek(fp,0,SEEK_END));long len=ftell(fp);rewind(fp);
    assert(len>0);unsigned char *d=malloc((size_t)len);assert(d);
    assert(fread(d,1,(size_t)len,fp)==(size_t)len);fclose(fp);
    NitroFlame f;int n=nitro_flame_read(&f,d,len);assert(n>0);
    for(int i=0;i<n;i++) printf("player emitter: texture=%s rate=%g life=%g speed=%g\n",f.emitter[i].texture,
        f.emitter[i].def.rate,f.emitter[i].def.life,f.emitter[i].def.speed);
    free(d);
}
int main(int argc,char **argv)
{
    reader();particles();cadence();optional_data(argc>1?argv[1]:NULL);
    puts("nitro_flame_test: PASS (reader, transforms, curves, lifecycle, capacity)");
    return 0;
}
