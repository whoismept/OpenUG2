/* Synthetic records and wheel state; installed assets are optional. */
#include "tyre_fx_drive.h"
#include "nfsu2.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void u32(unsigned char *p, uint32_t v) { for(int i=0;i<4;i++)p[i]=(unsigned char)(v>>(i*8)); }
static void f32(unsigned char *p, float f) { uint32_t v;memcpy(&v,&f,4);u32(p,v); }
static void fixture(unsigned char d[864])
{
    memset(d,0,864);
    u32(d,1);u32(d+4,8);
    u32(d+16,0x35021);u32(d+20,568);u32(d+40,4);u32(d+44,1);
    unsigned char *r=d+48;
    u32(r+8,123);memcpy(r+0x180,"XETT_RoadSk_SmkA",sizeof "XETT_RoadSk_SmkA");
    memcpy(r+0x1c0,"SYNTHETIC_SMOKE",sizeof "SYNTHETIC_SMOKE");
    f32(r+0x34,2);f32(r+0x3c,.5f);f32(r+0x68,-.3f);
    f32(r+0x130,30);f32(r+0x134,90);f32(r+0x138,150);f32(r+0x13c,200);
    f32(r+0x160,2);f32(r+0x170,1);
    u32(d+592,0x35020);u32(d+596,264);u32(d+616,6);u32(d+620,1);
    r=d+624;u32(r+0xc,123);f32(r+0x40,1);f32(r+0x54,1);f32(r+0x68,1);
}
static void reader(void)
{
    unsigned char d[864];NitroFlame f;fixture(d);
    assert(tyre_fx_read(&f,d,sizeof d)==1);
    assert(f.emitter[0].def.rate==2 && f.emitter[0].def.size[3]==1);
    assert(!strcmp(f.emitter[0].texture,"SYNTHETIC_SMOKE"));
    for(int n=0;n<864;n++)assert(!tyre_fx_read(&f,d,n));
    assert(!tyre_fx_read(&f,NULL,0));
    u32(d+44,0xffffffffu);assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    u32(d+40,9);assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    u32(d+624+0xc,999);assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    d[48+0x180]='?';assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    d[48+0x19]=5;assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    f32(d+48+0x3c,NAN);assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    f32(d+48+0x40,2);assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    f32(d+624+0x40,INFINITY);assert(!tyre_fx_read(&f,d,sizeof d));fixture(d);
    unsigned char nested[880]={0};u32(nested,0x80000001u);u32(nested+4,872);
    memcpy(nested+16,d,sizeof d);assert(tyre_fx_read(&f,nested,sizeof nested)==1);
}
static void drive_init(Stage1Drive *s)
{
    memset(s,0,sizeof *s);s->contact_ready=s->prepared=1;
    s->contact_pose.axes.forward[0]=s->contact_pose.axes.lateral[1]=s->contact_pose.axes.up[2]=1;
    for(int i=0;i<4;i++) {
        s->contacts.wheel[i].contact=1;s->contacts.wheel[i].surface=CT_SURFACE_ID_DEFAULT;
        s->contacts.wheel[i].centre[0]=(float)(10+i);
        s->contacts.wheel[i].centre[2]=.3f;
        s->drivetrain.wheel[i].slip_speed=4;
    }
}
static int count(const TyreFx *f) { return f->axle[0].count+f->axle[1].count; }
static void wheels(void)
{
    unsigned char d[864];fixture(d);static TyreFx f,other;Stage1Drive s;drive_init(&s);
    assert(tyre_fx_read(&f.effect,d,sizeof d));
    Stage1Drive before=s;
    tyre_fx_drive_step(&f,&s,1,1/60.0f);assert(count(&f)==12);
    assert(!memcmp(&s,&before,sizeof s));
    for(int axle=0;axle<2;axle++)for(int side=0;side<2;side++) {
        FlameParticle *p=&f.axle[axle].live[side*3].particle;
        assert(fabsf(p->p[0]-(10+axle*2+side))<.0001f && fabsf(p->p[2])<.0001f);
    }
    other=f;tyre_fx_drive_step(&f,&s,1,0);assert(!memcmp(&f,&other,sizeof f));
    tyre_fx_drive_step(&f,&s,1,NAN);assert(!memcmp(&f,&other,sizeof f));
    tyre_fx_reset(&f);assert(!count(&f) && f.effect.count==1);
    s.drivetrain.wheel[0].gripping=1;s.contacts.wheel[1].contact=0;
    s.contacts.wheel[2].surface=0;s.drivetrain.wheel[3].slip_speed=0;
    tyre_fx_drive_step(&f,&s,1,1/60.0f);assert(!count(&f));
    /* A stationary front-wheel burnout must emit without body drift. */
    s.drivetrain.wheel[0].gripping=0;
    tyre_fx_drive_step(&f,&s,1,1/60.0f);assert(f.axle[0].count==3 && !f.axle[1].count);
    FlameView view={.pos={0,0,-10},.right={1,0,0},.up={0,1,0},.forward={0,0,1}};
    static NitroFlameSprite sprite[NITRO_FLAME_LIVE];
    assert(nitro_flame_sprites(&f.axle[0],&f.effect,0,&view,sprite)==3);
    assert(sprite[0].rgba[3]==200 && sprite[0].uv[2]==1 && sprite[0].ax[0]==.5f);
    other=f;
    nitro_flame_sprites(&f.axle[0],&f.effect,0,&view,sprite);
    assert(!memcmp(&f,&other,sizeof f));
    for(int i=0;i<40;i++)tyre_fx_drive_step(&f,&s,0,1/60.0f);
    assert(!count(&f));
    /* Gripping wheels and a disabled session reset emission remainder. */
    tyre_fx_reset(&f);s.prepared=0;tyre_fx_drive_step(&f,&s,1,1/60.0f);assert(!count(&f));
    s.prepared=1;s.contact_ready=0;tyre_fx_drive_step(&f,&s,1,1/60.0f);assert(!count(&f));
    /* Steering and angular velocity affect the lateral slip at each wheel. */
    drive_init(&s);tyre_fx_reset(&f);
    for(int i=0;i<4;i++)s.drivetrain.wheel[i].slip_speed=0;
    s.contact_pose.velocity[0]=4;s.wheel_angle[0]=1.570796327f;
    tyre_fx_drive_step(&f,&s,1,1/60.0f);assert(f.axle[0].count==3 && !f.axle[1].count);
    tyre_fx_reset(&f);s.contact_pose.velocity[0]=0;s.wheel_angle[0]=0;
    s.contact_pose.omega[2]=2;s.contacts.wheel[2].arm[0]=2;
    tyre_fx_drive_step(&f,&s,1,1/60.0f);assert(!f.axle[0].count && f.axle[1].count==3);
    drive_init(&s);tyre_fx_reset(&f);f.effect.emitter[0].def.life=10;other=f;
    for(int i=0;i<60;i++)tyre_fx_drive_step(&f,&s,1,1/60.0f);
    for(int i=0;i<30;i++)tyre_fx_drive_step(&other,&s,1,1/30.0f);
    assert(count(&f)==count(&other));
    f.effect.emitter[0].def.life=60;
    for(int i=0;i<400;i++)tyre_fx_drive_step(&f,&s,1,1/60.0f);
    assert(count(&f)==2*NITRO_FLAME_LIVE);
}
static unsigned hash(const char *s) { unsigned h=0xffffffffu;while(*s)h=h*33u+(unsigned char)*s++;return h; }
static void assets(const char *root)
{
    if(!root || !*root){puts("installed assets: SKIP (set TYRE_FX_DATA to the data directory)");return;}
    char path[1024];long len=0;snprintf(path,sizeof path,"%s/GLOBAL/GLOBALB.BUN",root);
    unsigned char *d=n2_read_file(path,&len);
    if(!d){puts("installed assets: SKIP (bundle unavailable)");return;}
    NitroFlame f;assert(tyre_fx_read(&f,d,len)==1);free(d);
    printf("installed emitter: count=%d texture=%s rate=%g life=%g\n",f.count,f.emitter[0].texture,f.emitter[0].def.rate,f.emitter[0].def.life);
    static TyreFx live;live.effect=f;Stage1Drive drive;drive_init(&drive);
    for(int tick=0;tick<6;tick++)tyre_fx_drive_step(&live,&drive,1,1/60.0f);
    FlameView view={.pos={0,0,10},.right={1,0,0},.up={0,1,0},.forward={0,0,-1}};
    static NitroFlameSprite sprite[NITRO_FLAME_LIVE];int quads=0;
    for(int axle=0;axle<2;axle++)quads+=nitro_flame_sprites(&live.axle[axle],&live.effect,0,&view,sprite);
    assert(quads>0);printf("installed emitter: drawable quads after six ticks=%d\n",quads);
    snprintf(path,sizeof path,"%s/GLOBAL/InGameCommon.bun",root);d=n2_read_file(path,&len);
    if(!d){puts("installed texture: SKIP (bundle unavailable)");return;}
    N2Tpk t=n2_tpk_open(d,len);N2Tex tex={0};
    assert(n2_tpk_decode(d,len,t,hash(f.emitter[0].texture),&tex));
    int alpha=0;for(long i=0;tex.alpha && i<(long)tex.w*tex.h;i++)if(tex.alpha[i]>alpha)alpha=tex.alpha[i];
    printf("installed texture: %dx%d blend=%d alpha_max=%d\n",tex.w,tex.h,tex.blend,alpha);
    free(tex.rgb);free(tex.alpha);free(tex.dxt);free(t.blk);free(d);
}
int main(int argc,char **argv)
{
    reader();wheels();assets(argc>1?argv[1]:NULL);
    puts("tyre_fx_test: PASS (records, per-wheel gates, stationary front burnout, curves, clocks, capacity)");
    return 0;
}
