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
static void exhaust_flame_tips(const unsigned char *p,long n,const N2Scene *s,float tip[2][3],uint8_t have[2]) { (void)n;(void)s;memset(tip,0,6*sizeof(float));have[0]=have[1]=p!=NULL; }
void nitro_flame_step(NitroFlameState *s,const NitroFlame *e,const float tip[2][3],const uint8_t have[2],const float m[16],int on,float dt) { (void)tip;(void)m;(void)dt;if(on && have[0] && e->count) { assert(s->wait[0][0]==0); s->wait[0][0]=.5f; flames++;rate_seen=e->emitter[0].def.rate;s->count++; } }
void tyre_fx_step(TyreFx *t,const TyreFxInput *in,int on,float dt) { (void)on;(void)dt;smoke_front+=in->emit[0]+in->emit[1];smoke_rear+=in->emit[2]+in->emit[3];t->axle[1].count+=in->emit[2]; }
static int exhaust_flame_frame(ExhaustFlame *f,const RProg *r,const char *root,const unsigned char *g,long l,const N2Scene *s,const float m[16],int a,int t,const float eye[3],const float v[16],const float p[16],int shown) { (void)f;(void)r;(void)root;(void)g;(void)l;(void)s;(void)m;(void)a;(void)t;(void)eye;(void)v;(void)p;(void)shown;return 0; }
static int tyre_fx_draw(const TyreFxDraw *t,const RProg *r,const float eye[3],const float v[16],const float p[16]) { (void)t;(void)r;(void)eye;(void)v;(void)p;return 0; }
#include "race_intro_effects_draw.h"
static const float (*own_tips)[3];static const uint8_t *own_have;static const unsigned char *file=(const unsigned char *)"x";
static void actor(IntroFxDraw *d,const IntroFxTrack *track,int path,int tick,int visible) {
    static const float model[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float wheels[4][16]={{0}}; const float eye[3]={0}; N2Scene scene={0};UG2Params params={0};RProg rp={&params};
    intro_fx_actor(d,track,path,tick,&rp,"",file,1,own_tips,own_have,&scene,model,wheels,eye,model,model,visible);
}
static IntroFxCue sample(const char *text, int tick, int car) {
    IntroFxTrack track; IntroFxCue cue[INTRO_HYD_CARS];
    intro_fx_parse(&track,text,strlen(text)); intro_fx_sample(&track,tick,cue); return cue[car];
}
static void installed(const char *root) {
    int files=0, events=0, shifted=0;
    for(int i=1;i<=28;i++) {
        char path[4096], text[65536]; snprintf(path,sizeof path,"%s/NIS/Scene_IntroNis%02d_EvtTrk.txt",root,i);
        FILE *f=fopen(path,"rb"); if(!f) continue; size_t n=fread(text,1,sizeof text,f); fclose(f); assert(n<sizeof text);
        IntroFxTrack track; intro_fx_parse(&track,text,n); files++;
        for(int j=0;j<track.count;j++) {
            IntroFxEvent e=track.event[j]; if(e.kind!=INTRO_FX_BURST || e.value<=0 || e.frame*2!=(int)(e.frame*2)) continue;
            IntroFxTrack one={0}; IntroFxCue cue[INTRO_HYD_CARS]; one.count=1; one.event[0]=e;
            int start=(int)(2*(e.frame+2)), end=(int)(2*(e.frame+5));
            intro_fx_sample(&one,start-1,cue); assert(!cue[e.car].flame);
            for(int t=start;t<end;t++) { intro_fx_sample(&one,t,cue); assert(cue[e.car].flame==2*e.value); }
            intro_fx_sample(&one,end,cue); assert(!cue[e.car].flame); events++;
            one.event[0].frame+=.5f; intro_fx_sample(&one,start,cue); if(!cue[e.car].flame) shifted++;
        }
    }
    if(files) { assert(events && shifted==events); printf("installed: %d files, %d sequences, %d shifted controls\n",files,events,shifted); }
}
int main(int argc, char **argv) {
    const char *src="EVENT: 2 SEQ_CAR_NITRO 2 1f\n"
        "EVENT: 1 SEQ_CAR_BURNOUT 2 30f\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 1 CARFX_NOS_BLOWOFF 1f 0\n"
        "EVENT: 3 CAR_TRIGGER_EFFECT 1 CARFX_NOS_BLOWOFF 0f 0\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 1f 0\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 0f 0\n"
        "EVENT: nan SEQ_CAR_NITRO 1 1\nEVENT: 0 SEQ_CAR_NITRO 1bad 1\n"
        "EVENT: 0 CAR_TRIGGER_EFFECT 1 UNKNOWN 1 0\nEVENT: 0 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 1 bad\n"
        "EVENT: 0 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 1 9999999999999999999999\n";
    IntroFxTrack track; IntroFxCue cue[INTRO_HYD_CARS]; intro_fx_parse(&track,src,strlen(src)); assert(track.count==6);
    intro_fx_sample(&track,3,cue); assert(cue[1].additive==5 && !cue[1].flame && !cue[0].purge);
    intro_fx_sample(&track,4,cue); assert(!cue[1].flame && cue[0].purge==1 && !cue[0].flame);
    assert(intro_fx_purge_enabled(1,0,cue,1)); assert(!intro_fx_purge_enabled(1,0,cue,0));
    assert(!intro_fx_purge_enabled(1,1,cue,1)); assert(!intro_fx_purge_enabled(0,0,cue,1));
    intro_fx_sample(&track,6,cue); assert(!cue[0].purge && !cue[1].flame);
    for(int t=8;t<14;t++) { intro_fx_sample(&track,t,cue); assert(cue[1].flame==2); }
    intro_fx_sample(&track,14,cue); assert(!cue[1].flame);
    intro_fx_sample(NULL,4,cue); assert(!cue[1].flame && !cue[0].purge);
    const char *overlap="EVENT: 0 SEQ_CAR_NITRO 1 1\nEVENT: 3 SEQ_CAR_NITRO 1 2\n";
    assert(sample(overlap,9,0).flame==2); assert(sample(overlap,10,0).flame==4);
    assert(sample(overlap,15,0).flame==4); assert(!sample(overlap,16,0).flame);
    overlap="EVENT: 0 SEQ_CAR_NITRO 1 1\nEVENT: 3 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 3 7\n";
    assert(sample(overlap,6,0).flame==3); assert(!sample(overlap,10,0).flame);
    overlap="EVENT: 0 SEQ_CAR_NITRO 1 1\nEVENT: 5 CAR_TRIGGER_EFFECT 1 CARFX_NITRO 3 7\n";
    assert(sample(overlap,10,0).flame==3);
    const char *smoke="EVENT: 10 SEQ_CAR_BURNOUT 1 40\n";
    const int times[]={19,20,25,26,59,60,69,70,79,80,89,90,99,100};
    const float values[]={0,5,5,10,10,10,10,8,8,6,6,3,3,0};
    for(unsigned i=0;i<sizeof times/sizeof times[0];i++) assert(sample(smoke,times[i],0).additive==values[i]);
    const char *short_smoke="EVENT: 30 SEQ_CAR_BURNOUT 1 12\n";
    assert(sample(short_smoke,43,0).additive==0); assert(sample(short_smoke,44,0).additive==10);
    assert(sample(short_smoke,54,0).additive==8); assert(sample(short_smoke,60,0).additive==5);
    assert(sample(short_smoke,64,0).additive==6); assert(sample(short_smoke,66,0).additive==10);
    assert(sample(short_smoke,74,0).additive==3); assert(sample(short_smoke,84,0).additive==0);
    for(int n=0;n<23;n++) {
        char line[80]; snprintf(line,sizeof line,"EVENT: 30 SEQ_CAR_BURNOUT 1 %d\n",n);
        int offsets[]={0,3,n-20,n-15,n-10,n-5,n};
        int amounts[]={5,10,10,8,6,3,0};
        for(int frame=0;frame<60;frame++) {
            int latest=-1000, expected=0;
            for(int j=0;j<7;j++) if(30+offsets[j]<=frame && 30+offsets[j]>=latest) {
                latest=30+offsets[j]; expected=amounts[j];
            }
            assert(sample(line,frame*2,0).additive==expected);
        }
    }
    assert(sample("EVENT: 0 SEQ_CAR_BURNOUT 1 30\nEVENT: 4 CAR_BURNOUT_ADDITIVE 1 2\n",8,0).additive==2);
    const char *rows="EVENT: 8 CAR_TRIGGER_EFFECT 3 CARFX_NOS_BLOWOFF 1 4\n"
        "EVENT: 2 CAR_TRIGGER_EFFECT 3 CARFX_NOS_BLOWOFF .5 7\n"
        "EVENT: 8 CAR_TRIGGER_EFFECT 3 CARFX_NOS_BLOWOFF 0 9";
    IntroFxTrack unordered; intro_fx_parse(&unordered,rows,strlen(rows)); assert(unordered.count==3 && unordered.event[2].param==9);
    intro_fx_sample(&unordered,15,cue); assert(cue[2].purge==.5f && !cue[0].purge && !cue[1].purge);
    intro_fx_sample(&unordered,16,cue); assert(!cue[2].purge);
    assert(!intro_fx_purge_enabled(1,-1,cue,1) && !intro_fx_purge_enabled(1,INTRO_HYD_CARS,cue,1));
    static IntroFxDraw draw; intro_fx_prepare(&draw,&track,"");
    actor(&draw,&track,0,4,0); assert(!flames && !smoke_rear);
    actor(&draw,&track,1,7,0); assert(!flames && smoke_rear && !smoke_front);
    actor(&draw,&track,1,8,0); assert(flames==1 && rate_seen==16);
    actor(&draw,&track,1,8,1); assert(flames==1);
    actor(&draw,&track,1,14,1); assert(flames==6);
    actor(&draw,&track,1,7,1); assert(flames==6);
    actor(&draw,&track,1,8,1); assert(flames==7 && rate_seen==16);
    intro_fx_clear(&draw); assert(draw.tick[1]==-1 && !draw.flame[1].state.count && !draw.tyre[1].fx.axle[1].count);
    intro_fx_destroy(&draw); assert(destroyed==2);
    memset(&draw,0,sizeof draw); missing=1; intro_fx_prepare(&draw,&track,"");
    actor(&draw,&track,1,8,1); assert(flames==7); intro_fx_destroy(&draw);
    /* a rival whose geometry file is gone burns at the exhausts kept from it, and not at all without them */
    const float tips[2][3]={{-2,.5f,.3f},{-2,-.5f,.3f}};const uint8_t both[2]={1,1};int before=flames;missing=0;
    memset(&draw,0,sizeof draw);file=NULL;intro_fx_prepare(&draw,&track,"");actor(&draw,&track,1,8,1);assert(flames==before);
    own_tips=tips;own_have=both;intro_fx_clear(&draw);actor(&draw,&track,1,8,1);assert(flames==before+1 && draw.flame[1].tip[0][0]==-2);
    intro_fx_destroy(&draw);
    intro_fx_parse(&track,NULL,0); assert(!track.count);
    if(argc>1 && argv[1][0]) installed(argv[1]);
    puts("race_intro_effects_test: PASS"); return 0;
}
