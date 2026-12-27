/* Film-only state using the existing exhaust and tyre emitters. */
#ifndef RACE_INTRO_EFFECTS_DRAW_H
#define RACE_INTRO_EFFECTS_DRAW_H
typedef struct {
    ExhaustFlame flame[INTRO_HYD_CARS];
    TyreFxDraw tyre[INTRO_HYD_CARS];
    int tick[INTRO_HYD_CARS], active;
} IntroFxDraw;
static void intro_fx_clear(IntroFxDraw *d) {
    d->active=0;
    for(int c=0;c<INTRO_HYD_CARS;c++) {
        exhaust_flame_reset(&d->flame[c]);
        tyre_fx_reset(&d->tyre[c].fx);
        d->tick[c]=-1;
    }
}
static void intro_fx_prepare(IntroFxDraw *d, const IntroFxTrack *track, const char *root) {
    int flame=0, tyre=0;
    intro_fx_clear(d); d->active=1;
    for(int i=0;i<track->count;i++) {
        int k=track->event[i].kind;
        flame |= k==INTRO_FX_BURST || (k==INTRO_FX_FLAME && track->event[i].value>0);
        tyre |= k==INTRO_FX_BURNOUT || k==INTRO_FX_ADDITIVE;
    }
    if(flame && !d->flame[0].loaded) exhaust_flame_load(&d->flame[0],root);
    if(tyre && !d->tyre[0].loaded) tyre_fx_load(&d->tyre[0],root);
    for(int c=1;c<INTRO_HYD_CARS;c++) {
        d->flame[c]=d->flame[0]; d->tyre[c]=d->tyre[0];
    }
}
static void intro_fx_destroy(IntroFxDraw *d) {
    exhaust_flame_destroy(&d->flame[0]); tyre_fx_destroy(&d->tyre[0]);
    memset(d,0,sizeof *d);
}
static int intro_fx_actor(IntroFxDraw *d, const IntroFxTrack *track, int path, int tick,
    const RProg *rp, const char *root, const unsigned char *geometry, long length,
    const N2Scene *scene, const float model[16], const float wheels[4][16],
    const float eye[3], const float view[16], const float mvp[16], int visible) {
    if(path<0 || path>=INTRO_HYD_CARS || tick<0) return 0;
    ExhaustFlame *f=&d->flame[path]; TyreFxDraw *t=&d->tyre[path];
    if(tick<d->tick[path]) {
        exhaust_flame_reset(f); tyre_fx_reset(&t->fx); d->tick[path]=-1;
    }
    if(!f->mounts_ready && f->loaded) {
        static const uint32_t marker[2]={0xbcf8a18bu,0xbd7cf15eu};
        f->mounts_ready=1;
        for(int s=0;s<2;s++) {
            float socket[16];
            f->have[s]=geometry && n2_car_socket_frame(geometry,length,scene,marker[s],socket,1)>0;
            if(f->have[s]) memcpy(f->tip[s],socket+12,sizeof f->tip[s]);
        }
    }
    TyreFxInput in={0};
    for(int a=0;a<3;a++) for(int b=0;b<3;b++) in.axes[a][b]=model[4*a+b];
    for(int w=0;w<4;w++) memcpy(in.centre[w],wheels[w]+12,sizeof in.centre[w]);
    for(int at=d->tick[path]+1;at<=tick;at++) {
        IntroFxCue cue[INTRO_HYD_CARS]; intro_fx_sample(track,at,cue);
        const IntroFxCue *c=&cue[path];
        if(f->loaded) {
            float strength=fmaxf(0.f,c->flame);
            NitroFlame effect=f->effect;
            for(int e=0;e<effect.count;e++) effect.emitter[e].def.rate*=strength;
            if(strength>0) memset(f->state.wait,0,sizeof f->state.wait);
            nitro_flame_step(&f->state,&effect,(const float (*)[3])f->tip,f->have,
                model,strength>0,1.0f/PHYS_TICKRATE);
        }
        /* The additive affects wheel speed; its effect on smoke density is unknown. */
        in.emit[2]=in.emit[3]=(c->additive>0);
        if(t->loaded && t->texture.id) tyre_fx_step(&t->fx,&in,1,1.0f/PHYS_TICKRATE);
    }
    d->tick[path]=tick;
    if (!visible) return 0;
    UG2Params saved=*rp->p;
    int draws=exhaust_flame_frame(f,rp,root,geometry,length,scene,model,0,0,eye,view,mvp,1);
    draws+=tyre_fx_draw(t,rp,eye,view,mvp);
    *rp->p=saved;
    return draws;
}
#endif
