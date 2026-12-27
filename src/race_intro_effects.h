#ifndef RACE_INTRO_EFFECTS_H
#define RACE_INTRO_EFFECTS_H
#include "race_intro_hydraulics.h"
#include <errno.h>
#include <limits.h>
#define INTRO_FX_EVENTS 256
enum { INTRO_FX_BURST=1, INTRO_FX_FLAME, INTRO_FX_PURGE, INTRO_FX_BURNOUT, INTRO_FX_ADDITIVE };
typedef struct { float frame, value; int param; unsigned char car, kind; } IntroFxEvent;
typedef struct { int count; IntroFxEvent event[INTRO_FX_EVENTS]; } IntroFxTrack;
typedef struct { float burst, flame, purge, burnout_until, additive; } IntroFxCue;
/* The event text is owned by the film loader and discarded after parsing. */
static inline void intro_fx_parse(IntroFxTrack *track, const char *text, size_t size) {
    track->count=0;
    if (!text) return;
    for (size_t at=0; at<size;) {
        size_t end=at; while (end<size && text[end]!='\n') end++;
        size_t len=end-at;
        if (len<512 && !memchr(text+at,0,len)) {
            char line[512], tag[32], frame[32], name[64], car[32], arg[64], value[32], param[32];
            memcpy(line,text+at,len); line[len]=0;
            int n=sscanf(line,"%31s %31s %63s %31s %63s %31s %31s",tag,frame,name,car,arg,value,param);
            int kind=0, parameter=0; const char *number=arg;
            if (n>=5 && !strcmp(tag,"EVENT:")) {
                if (!strcmp(name,"SEQ_CAR_NITRO")) kind=INTRO_FX_BURST;
                else if (!strcmp(name,"SEQ_CAR_BURNOUT")) kind=INTRO_FX_BURNOUT;
                else if (!strcmp(name,"CAR_BURNOUT_ADDITIVE")) kind=INTRO_FX_ADDITIVE;
                else if (n>=7 && !strcmp(name,"CAR_TRIGGER_EFFECT")) {
                    if (!strcmp(arg,"CARFX_NITRO")) kind=INTRO_FX_FLAME;
                    else if (!strcmp(arg,"CARFX_NOS_BLOWOFF")) kind=INTRO_FX_PURGE;
                    char *tail; errno=0; long p=strtol(param,&tail,10);
                    if (tail==param || *tail || errno==ERANGE || p<INT_MIN || p>INT_MAX) kind=0;
                    else parameter=(int)p;
                    number=value;
                }
                char *tail; long c=strtol(car,&tail,10); float f,v;
                if (kind && tail!=car && !*tail && c>=1 && c<=INTRO_HYD_CARS &&
                    intro_hyd_float(frame,&f) && f>=0 && f<18000 &&
                    intro_hyd_float(number,&v) && track->count<INTRO_FX_EVENTS) {
                    IntroFxEvent *e=&track->event[track->count++];
                    e->frame=f; e->value=v; e->param=parameter; e->car=(unsigned char)(c-1); e->kind=(unsigned char)kind;
                }
            }
        }
        at=end<size?end+1:end;
    }
}
/* Later rows at the same time win; burst sequences act on their authored tick. */
static inline void intro_fx_sample(const IntroFxTrack *track, int tick, IntroFxCue out[INTRO_HYD_CARS]) {
    float latest[INTRO_HYD_CARS][5];
    memset(out,0,sizeof(IntroFxCue)*INTRO_HYD_CARS);
    for(int c=0;c<INTRO_HYD_CARS;c++) for(int k=0;k<5;k++) latest[c][k]=-1;
    if (!track || tick<0) return;
    for(int i=0;i<track->count && i<INTRO_FX_EVENTS;i++) {
        const IntroFxEvent *e=&track->event[i]; int c=e->car,k=e->kind-1;
        if(c>=INTRO_HYD_CARS || k<0 || k>=5 || !isfinite(e->frame) || !isfinite(e->value) ||
           e->frame<0 || e->frame>tick*.5f) continue;
        if(e->kind==INTRO_FX_BURST) {
            if(e->frame*2==tick && e->value>out[c].burst) out[c].burst=e->value;
            continue;
        }
        if(e->frame<latest[c][k]) continue;
        latest[c][k]=e->frame;
        if(e->kind==INTRO_FX_FLAME) out[c].flame=e->value;
        else if(e->kind==INTRO_FX_PURGE) out[c].purge=e->value;
        else if(e->kind==INTRO_FX_BURNOUT) out[c].burnout_until=e->frame+e->value;
        else out[c].additive=e->value;
    }
}
static inline int intro_fx_purge_enabled(int cinematic, int slot, const IntroFxCue cue[INTRO_HYD_CARS], int fitted) {
    return cinematic && fitted>0 && slot>=0 && slot<INTRO_HYD_CARS && cue[slot].purge>0;
}
#endif
