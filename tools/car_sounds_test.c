#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "car_sounds.h"

static void put32(unsigned char *p, unsigned x) { p[0]=x;p[1]=x>>8;p[2]=x>>16;p[3]=x>>24; }
static long long energy(const int16_t *p,int n) {
    long long v=0;for(int i=0;i<n;i++) v+=(long long)p[i]*p[i];return v;
}
static void init_fixture(CarSounds *g, int16_t *loop, int16_t *silent) {
    memset(g,0,sizeof *g);g->rate=44100;g->mix=sfx_player_create(g->rate);assert(g->mix);
    g->nos_bus=1;CarNitrous *v=&g->nos[0];v->loaded=1;
    v->envelope_ms=450;v->delay_ms=300;v->pitch_ms=6000;v->pitch_base=1;
    for (int i=0;i<4;i++) { v->clip[i]=(SfxClip){i<2?silent:loop,512,44100};v->sample_gain[i]=1; }
    v->gain[0]=v->gain[1]=v->gain[2]=1;
}
static void check_early_release(void) {
    int16_t loop[512],silence[512]={0},out[512];
    for (int i=0;i<512;i++) loop[i]=12000;
    CarSounds g;init_fixture(&g,loop,silence);g.nos[0].delay_ms=10000;
    for (int i=0;i<8;i++) { memset(out,0,sizeof out);car_sounds_render(&g,1,0,1,out,512); }
    long long last=-1;
    for (int i=0;i<12;i++) {
        memset(out,0,sizeof out);car_sounds_render(&g,0,0,1,out,512);
        long long now=energy(out,512);if (last>=0) assert(now<=last);last=now;
    }
    car_sounds_render(&g,1,0,1,out,512);assert(g.nos_on && !g.nos_fading);
    memset(out,0,sizeof out);car_sounds_render(&g,1,0,0,out,512);
    assert(!energy(out,512) && !g.nos_on && !g.nos_fading);
    car_sounds_render(&g,1,0,1,out,512);car_sounds_reset(&g);
    memset(out,0,sizeof out);car_sounds_render(&g,0,0,1,out,512);
    assert(!energy(out,512) && !g.nos_on && !g.nos_fading);
    sfx_player_destroy(g.mix);
}
static void check_partition(void) {
    enum { COUNT=32768 }; int16_t loop[512],silent[512]={0};
    int16_t *x=calloc(COUNT,sizeof *x),*y=calloc(COUNT,sizeof *y);assert(x && y);
    for (int i=0;i<512;i++) loop[i]=(int16_t)(i*19-4500);
    CarSounds a,b;init_fixture(&a,loop,silent);init_fixture(&b,loop,silent);
    for (int i=0;i<COUNT;i+=1024) car_sounds_render(&a,i<16384,0,1,x+i,1024);
    for (int i=0;i<COUNT;i+=64) car_sounds_render(&b,i<16384,0,1,y+i,64);
    assert(energy(x,COUNT)>0 && !memcmp(x,y,COUNT*sizeof *x));
    sfx_player_destroy(a.mix);sfx_player_destroy(b.mix);free(x);free(y);
}
static void check_invalid(void) {
    unsigned char data[2048]={0};CarNitrous v={0};
    v.bank.file=data;v.bank.file_len=sizeof data;v.bank.count=1;
    memcpy(data,"ABKC",4);put32(data+0x1c,0x40);data[0x64]=4;put32(data+0x6c,0x100);
    for (int i=0;i<4;i++) { put32(data+0x7c+4*i,0x300+0x20*i);put32(data+0x400+0x20*i+4,0x600); }
    put32(data+0x600,1);put32(data+0x604,0xff00);put32(data+0x608,1);
    put32(data+0x414,0xffffffffu);assert(!car_nitrous_parse(&v));
    put32(data+0x414,0);put32(data+0x404,0xffffffffu);assert(!car_nitrous_parse(&v));
    put32(data+0x404,0x600);put32(data+0x154,0x7fc00000u);put32(data+0x158,1);assert(!car_nitrous_parse(&v));
    put32(data+0x154,0);assert(!car_nitrous_parse(&v));
    v.bank.file=NULL;assert(!car_nitrous_parse(&v));
    assert(!car_nitrous_mix_parse(NULL,0,NULL));
    int16_t out[512]={0};CarSounds *missing=car_sounds_create("build/scratch/no-such-sound-data",44100);assert(missing);
    car_sounds_render(missing,1,0,1,out,512);assert(!energy(out,512));car_sounds_destroy(missing);
}
static void check_installed(const char *root) {
    CarSounds *g=car_sounds_create(root,44100);assert(g && g->nos_bus>0);
    assert(g->nos[0].loaded && g->nos[1].loaded);
    size_t n=g->nos[0].bank.file_len;unsigned char *d=malloc(n);assert(d);
    CarNitrous bad={0};bad.bank=g->nos[0].bank;bad.bank.file=d;
    memcpy(d,g->nos[0].bank.file,n);
    size_t mod=mix_u32(d+0x1c),t=mix_u32(d+mod+0x2c),node=t+mix_u32(d+mod+0x3c);
    put32(d+node+0x14,0xffffffffu);assert(!car_nitrous_parse(&bad));
    memcpy(d,g->nos[0].bank.file,n);put32(d+node+4,0xffffffffu);assert(!car_nitrous_parse(&bad));
    memcpy(d,g->nos[0].bank.file,n);put32(d+t+0x54,0x7fc00000u);assert(!car_nitrous_parse(&bad));
    memcpy(d,g->nos[0].bank.file,n);put32(d+t+0x1a0,0);assert(!car_nitrous_parse(&bad));
    free(d);
    int16_t out[1024]={0};car_sounds_render(g,1,1,1,out,1024);
    assert(g->nos_on && g->nos_bank==1);
    for (int i=0;i<12;i++) car_sounds_render(g,1,1,1,out,1024);
    assert(sfx_active(g->mix,g->nos_voice[0]) && sfx_active(g->mix,g->nos_voice[1]));
    car_sounds_render(g,0,1,1,out,1024);assert(g->nos_fading && !g->nos_on);
    for (int i=0;i<40;i++) car_sounds_render(g,0,1,1,out,1024);
    assert(!g->nos_fading && !sfx_active(g->mix,g->nos_voice[0]) && !sfx_active(g->mix,g->nos_voice[1]));
    car_sounds_destroy(g);
}
int main(int argc,char **argv) {
    check_invalid();check_early_release();check_partition();
    if (argc>1) check_installed(argv[1]);
    puts("car_sounds_test: PASS");return 0;
}
