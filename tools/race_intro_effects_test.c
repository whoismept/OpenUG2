#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "race_intro_effects.h"
#include "tyre_fx.h"
#define PHYS_TICKRATE 60
typedef struct { int id; } RhiTexture;
typedef struct { int value; } UG2Params;
typedef struct { UG2Params *p; } RProg;
typedef struct { int unused; } N2Scene;
typedef struct { NitroFlame effect; NitroFlameState state; RhiTexture texture[4]; int additive[4],loaded,mounts_ready; float tip[2][3]; uint8_t have[2]; } ExhaustFlame;
typedef struct { TyreFx fx; RhiTexture texture; int loaded,additive; } TyreFxDraw;
static int flames, smoke_front, smoke_rear, destroyed, missing;
static float rate_seen;
static void exhaust_flame_reset(ExhaustFlame *f) { memset(&f->state,0,sizeof f->state);f->mounts_ready=0; }
void tyre_fx_reset(TyreFx *t) { memset(t->axle,0,sizeof t->axle); }
static void exhaust_flame_load(ExhaustFlame *f,const char *r) { (void)r;f->loaded=1;if(!missing) { f->effect.count=1; f->effect.emitter[0].def.rate=8; } }
static void tyre_fx_load(TyreFxDraw *t,const char *r) { (void)r;t->loaded=1;t->texture.id=!missing; }
static void exhaust_flame_destroy(ExhaustFlame *f) { (void)f;destroyed++; }
static void tyre_fx_destroy(TyreFxDraw *t) { (void)t;destroyed++; }
static int n2_car_socket_frame(const unsigned char *p,long n,const N2Scene *s,uint32_t h,float m[16],int b) { (void)p;(void)n;(void)s;(void)h;(void)b;memset(m,0,16*sizeof *m);return 1; }
void nitro_flame_step(NitroFlameState *s,const NitroFlame *e,const float tip[2][3],const uint8_t have[2],const float m[16],int on,float dt) { (void)tip;(void)m;(void)dt;if(on && have[0] && e->count) { flames++;rate_seen=e->emitter[0].def.rate;s->count++; } }
void tyre_fx_step(TyreFx *t,const TyreFxInput *in,int on,float dt) { (void)on;(void)dt;smoke_front+=in->emit[0]+in->emit[1];smoke_rear+=in->emit[2]+in->emit[3];t->axle[1].count+=in->emit[2]; }
static int exhaust_flame_frame(ExhaustFlame *f,const RProg *r,const char *root,const unsigned char *g,long l,const N2Scene *s,const float m[16],int a,int t,const float eye[3],const float v[16],const float p[16],int shown) { (void)f;(void)r;(void)root;(void)g;(void)l;(void)s;(void)m;(void)a;(void)t;(void)eye;(void)v;(void)p;(void)shown;return 0; }
static int tyre_fx_draw(const TyreFxDraw *t,const RProg *r,const float eye[3],const float v[16],const float p[16]) { (void)t;(void)r;(void)eye;(void)v;(void)p;return 0; }
#include "race_intro_effects_draw.h"
static void actor(IntroFxDraw *d,const IntroFxTrack *track,int path,int tick,int visible) {
    static const float model[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float wheels[4][16]={{0}}; const float eye[3]={0}; N2Scene scene={0};UG2Params params={0};RProg rp={&params};
    intro_fx_actor(d,track,path,tick,&rp,"",(const unsigned char *)"x",1,&scene,model,wheels,eye,model,model,visible);
}
static void installed(const char *root) {
    int files=0, events=0, shifted=0;
    for(int i=1;i<=28;i++) {
        char path[4096], text[65536]; snprintf(path,sizeof path,"%s/NIS/Scene_IntroNis%02d_EvtTrk.txt",root,i);
        FILE *f=fopen(path,"rb"); if(!f) continue; size_t n=fread(text,1,sizeof text,f); fclose(f); assert(n<sizeof text);
        IntroFxTrack track; intro_fx_parse(&track,text,n); files++;
        for(int j=0;j<track.count;j++) {
            const IntroFxEvent *e=&track.event[j]; if(e->kind!=INTRO_FX_BURST || e->value<=0 || e->frame*2!=(int)(e->frame*2)) continue;
            IntroFxCue at[INTRO_HYD_CARS], before[INTRO_HYD_CARS]; int tick=(int)(e->frame*2);
            intro_fx_sample(&track,tick,at); intro_fx_sample(&track,tick-1,before);
            assert(at[e->car].burst>=e->value); assert(!before[e->car].burst); events++;
            IntroFxTrack wrong=track; for(int z=0;z<wrong.count;z++) wrong.event[z].frame+=.5f;
            intro_fx_sample(&wrong,tick,at); if(at[e->car].burst<e->value) shifted++;
        }
    }
    if(files) { assert(events && shifted==events); printf("installed: %d files, %d bursts, %d shifted controls\n",files,events,shifted); }
}
int main(int argc,char **argv) {
    const char *src="EVENT: 2 SEQ_CAR_NITRO 2 1f\n"
        "EVENT: 1 SEQ_CAR_BURNOUT 2 2f\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 1 CARFX_NOS_BLOWOFF 1f 0\n"
        "EVENT: 3 CAR_TRIGGER_EFFECT 1 CARFX_NOS_BLOWOFF 0f 0\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 1f 0\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 0f 0\n"
        "EVENT: nan SEQ_CAR_NITRO 1 1\nEVENT: 0 SEQ_CAR_NITRO 1bad 1\n"
        "EVENT: 0 CAR_TRIGGER_EFFECT 1 UNKNOWN 1 0\nEVENT: 0 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 1 bad\n"
        "EVENT: 0 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 1 9999999999999999999999\n";
    IntroFxTrack track;IntroFxCue cue[INTRO_HYD_CARS];intro_fx_parse(&track,src,strlen(src));assert(track.count==6);
    intro_fx_sample(&track,3,cue);assert(cue[1].burnout_until==3 && !cue[1].burst && !cue[0].purge);
    intro_fx_sample(&track,4,cue);assert(cue[1].burst==1 && cue[0].purge==1 && !cue[0].flame);
    assert(intro_fx_purge_enabled(1,0,cue,1));assert(!intro_fx_purge_enabled(1,0,cue,0));
    assert(!intro_fx_purge_enabled(1,1,cue,1));assert(!intro_fx_purge_enabled(0,0,cue,1));
    intro_fx_sample(&track,5,cue);assert(!cue[1].burst && cue[0].purge==1);
    intro_fx_sample(&track,6,cue);assert(!cue[0].purge);
    intro_fx_sample(NULL,4,cue);assert(!cue[1].burst && !cue[0].purge);
    IntroFxTrack unordered;
    const char *rows="EVENT: 8 CAR_TRIGGER_EFFECT 3 CARFX_NOS_BLOWOFF 1 4\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 3 CARFX_NOS_BLOWOFF .5 7\n"
        "EVENT: 8 CAR_TRIGGER_EFFECT 3 CARFX_NOS_BLOWOFF 0 9";
    intro_fx_parse(&unordered,rows,strlen(rows)); assert(unordered.count==3 && unordered.event[2].param==9);
    intro_fx_sample(&unordered,3,cue); assert(!cue[2].purge);
    intro_fx_sample(&unordered,15,cue); assert(cue[2].purge==.5f && !cue[0].purge && !cue[1].purge);
    intro_fx_sample(&unordered,16,cue); assert(!cue[2].purge);
    assert(!intro_fx_purge_enabled(1,-1,cue,1) && !intro_fx_purge_enabled(1,INTRO_HYD_CARS,cue,1));
    static IntroFxDraw draw;intro_fx_prepare(&draw,&track,"");
    actor(&draw,&track,0,4,0);assert(!flames && !smoke_rear);
    actor(&draw,&track,1,3,0);assert(!flames && smoke_rear==4 && !smoke_front);
    actor(&draw,&track,1,4,0);assert(flames==1 && smoke_rear==6);
    actor(&draw,&track,1,4,1);assert(flames==1 && smoke_rear==6);
    actor(&draw,&track,1,6,1);assert(flames==1 && smoke_rear==8);
    intro_fx_clear(&draw);assert(draw.tick[1]==-1 && !draw.flame[1].state.count && !draw.tyre[1].fx.axle[1].count);
    actor(&draw,&track,1,2,1);assert(flames==1);
    actor(&draw,&track,1,4,1);assert(flames==2 && rate_seen==8);
    track.event[0].value=.25f; actor(&draw,&track,1,2,0); actor(&draw,&track,1,4,1);
    assert(flames==3 && rate_seen==2); /* seek clears, then the authored tick fires at quarter strength */
    intro_fx_destroy(&draw);assert(destroyed==2);
    memset(&draw,0,sizeof draw); missing=1; intro_fx_prepare(&draw,&track,"");
    actor(&draw,&track,1,4,1); assert(flames==3); intro_fx_destroy(&draw);
    intro_fx_parse(&track,NULL,0);assert(!track.count);
    if(argc>1 && argv[1][0]) installed(argv[1]);
    puts("race_intro_effects_test: PASS");return 0;
}
