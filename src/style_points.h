/* Player-owned style configuration. STYLE-01. */
#ifndef OPENUG2_STYLE_POINTS_H
#define OPENUG2_STYLE_POINTS_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <limits.h>
#include "asset_chunks.h"

enum { STYLE_ROW_COUNT=39 };
typedef struct {
    uint32_t language;
    unsigned char id, group, timed, modes;
    float delay, grace, minimum, cap, max_multiplier;
    float multiplier_step, scale, crash_scale, rate;
    unsigned char flags[4];
} StyleRow;
typedef struct StyleConfig { StyleRow row[STYLE_ROW_COUNT]; int valid; } StyleConfig;
static inline float style_float(const unsigned char *p) {
    uint32_t bits=asset_chunk_u32(p);float value;memcpy(&value,&bits,4);return value;
}
typedef struct { StyleConfig config; int found, bad; } StyleRead;
static int style_chunk(const unsigned char *data,uint32_t tag,long begin,long end,void *context) {
    StyleRead *read=context;
    if(tag!=0x34a07u)return !!(tag&0x80000000u);
    if(read->found++){read->bad=1;return 0;}
    long aligned=(begin+15)&~15L;
    if(aligned>end || end-aligned!=STYLE_ROW_COUNT*48){read->bad=1;return 0;}
    for(int i=0;i<STYLE_ROW_COUNT;i++) {
        const unsigned char *p=data+aligned+i*48;StyleRow *r=&read->config.row[i];
        r->language=asset_chunk_u32(p);r->id=p[4];r->group=p[5];r->timed=p[6];r->modes=p[7];
        if(r->id!=i || r->group>=STYLE_ROW_COUNT || r->timed>1){read->bad=1;return 0;}
        float values[9];
        for(int j=0;j<9;j++) {
            values[j]=style_float(p+8+j*4);
            if(!isfinite(values[j])){read->bad=1;return 0;}
        }
        r->delay=values[0];r->grace=values[1];r->minimum=values[2];
        r->cap=values[3];r->max_multiplier=values[4];
        r->multiplier_step=values[5];r->scale=values[6];r->crash_scale=values[7];r->rate=values[8];
        memcpy(r->flags,p+44,4);
    }
    return 0;
}
static inline int style_config_read(StyleConfig *out,const unsigned char *data,size_t length) {
    if(!out)return 0;
    *out=(StyleConfig){0};
    if(!data || length>LONG_MAX)return 0;
    StyleRead read={0};
    if(!asset_chunks_walk(data,0,(long)length,style_chunk,&read) || read.bad || read.found!=1)return 0;
    read.config.valid=1;*out=read.config;return 1;
}
static inline const StyleRow *style_config_row(const StyleConfig *config,int row,unsigned mode) {
    return config && config->valid && row>=0 && row<STYLE_ROW_COUNT &&
        (config->row[row].modes&mode)?&config->row[row]:NULL;
}

enum { STYLE_EV_NONE, STYLE_EV_SHOW, STYLE_EV_UPDATE, STYLE_EV_BANK, STYLE_EV_CRASH, STYLE_EV_IMMEDIATE };
enum { STYLE_IDLE, STYLE_BUILDING, STYLE_VISIBLE };
typedef struct { int phase, score, multiplier, delta; } StyleEvent;
typedef struct {
    int state, occurrences;
    double multiplier, start, last, raw, score, start_distance, last_distance, factor;
    double longest_seconds, longest_distance, best_score;
} StyleState;
static inline unsigned style_mode(int drag,int drift,int streetx,int point_to_point) {
    return drift?4u:drag?2u:streetx?64u:point_to_point?8u:1u;
}
static inline int style_integer(double value) {
    if(value>=INT_MAX)return INT_MAX;
    if(value<=INT_MIN)return INT_MIN;
    return (int)value;
}
static inline double style_multiplier(const StyleState *state) {
    return state->multiplier>0 && isfinite(state->multiplier)?state->multiplier:1;
}
static inline void style_chain_reset(StyleState *state) { if(state)state->multiplier=1; }
static inline void style_chain_advance(StyleState *state,const StyleRow *row) {
    double m=style_multiplier(state);
    if(isfinite(row->max_multiplier) && row->max_multiplier>0 &&
       isfinite(row->multiplier_step) && row->multiplier_step>0)
        m=fmin(row->max_multiplier,m+row->multiplier_step);
    state->multiplier=m;
}
static inline int style_available(const StyleState *state,const StyleRow *row) {
    int limit=(int)(int8_t)row->flags[0];
    return limit<0 || state->occurrences<limit;
}
static inline double style_capped(double value,const StyleRow *row) {
    if(row->cap>0 && value>row->cap)return row->cap;
    if(row->cap<0 && value<row->cap)return row->cap;
    return value;
}
static inline StyleEvent style_finish(StyleState *state,const StyleRow *row,double now) {
    StyleEvent event={0};
    if(!state || !row || !isfinite(now))return event;
    if(state->state==STYLE_VISIBLE) {
        int points=style_integer(state->score);
        event=(StyleEvent){STYLE_EV_BANK,points,style_integer(style_multiplier(state)),points};
        state->longest_seconds=fmax(state->longest_seconds,now-state->start);
        state->longest_distance=fmax(state->longest_distance,state->last_distance-state->start_distance);
        state->best_score=fmax(state->best_score,state->score);
        style_chain_advance(state,row);
    }
    state->state=STYLE_IDLE;return event;
}
static inline StyleEvent style_immediate(StyleState *state,const StyleRow *row,double factor) {
    StyleEvent event={0};
    if(!state || !row || row->timed || !isfinite(factor) || !isfinite(row->rate) ||
       !style_available(state,row))return event;
    double multiplier=style_multiplier(state);
    double score=style_capped(row->rate*factor*multiplier,row);
    if(!isfinite(score) || (row->rate>=0 ? score<row->minimum : score>row->minimum))return event;
    event=(StyleEvent){STYLE_EV_IMMEDIATE,style_integer(score),style_integer(multiplier),style_integer(score)};
    state->occurrences++;style_chain_advance(state,row);return event;
}
static inline StyleEvent style_timed_step(StyleState *state,const StyleRow *row,
        double now,double dt,int active,double factor,int crash,double distance) {
    StyleEvent event={0};
    if(!state || !row || !row->timed || !isfinite(now) || !isfinite(dt) || dt<=0 ||
       !isfinite(factor) || !isfinite(distance) || !isfinite(row->rate))return event;
    double multiplier=style_multiplier(state);
    if(crash) {
        if(state->state==STYLE_VISIBLE)
            event=(StyleEvent){STYLE_EV_CRASH,style_integer(state->score),style_integer(multiplier),0};
        state->state=STYLE_IDLE;return event;
    }
    if(active && (state->state!=STYLE_IDLE || style_available(state,row))) {
        if(state->state==STYLE_IDLE) {
            state->state=STYLE_BUILDING;state->start=now;state->start_distance=distance;
            state->score=state->raw=0;
        }
        state->last=now;state->last_distance=distance;state->factor=factor;
    }
    if(state->state==STYLE_IDLE)return event;
    if(now<state->last || now<state->start){state->state=STYLE_IDLE;return event;}
    if(now-state->last>row->grace) {
        return style_finish(state,row,now);
    }
    if(now-state->last<2*dt) {
        double raw=row->rate*state->factor*dt;
        state->raw+=raw;state->score=style_capped(state->score+raw*multiplier,row);
    }
    if(state->state==STYLE_BUILDING && now-state->start>row->delay &&
       (row->rate>=0 ? state->raw>=row->minimum : state->raw<=row->minimum)) {
        state->state=STYLE_VISIBLE;state->occurrences++;event.phase=STYLE_EV_SHOW;
    }else if(state->state==STYLE_VISIBLE)event.phase=STYLE_EV_UPDATE;
    event.score=style_integer(state->score);event.multiplier=style_integer(multiplier);
    return event;
}

/* Pure detector predicates use SI units; each upstream veto remains explicit. */
static inline int style_spray_show(int activation,int burning,float throttle,float speed) {
    return activation && burning && isfinite(throttle) && isfinite(speed) &&
        (fabsf(throttle)<=.001f || speed*2.237f<=5.0f);
}
static inline float style_powerslide_factor(int enabled,float speed,float slip,int wheels) {
    if(!enabled || !isfinite(speed) || !isfinite(slip) || speed<=17.88109f ||
       fabsf(slip)<=.0872665f || wheels!=4)return 0;
    return fminf(1,speed*fabsf(slip)/20);
}
static inline int style_reverse(int enabled,float forward) {
    return enabled && isfinite(forward) && forward< -17.88109f;
}
static inline float style_drafting_factor(int enabled,float speed,float strength) {
    return enabled && isfinite(speed) && isfinite(strength) && speed>20 && strength>.25f?strength:0;
}
static inline int style_head_start(int active,int entrants,double elapsed,int position,float speed) {
    return active && entrants>1 && isfinite(elapsed) && elapsed>1 && elapsed<1.5 &&
        position==1 && isfinite(speed) && speed>2.2351362705230713f;
}
static inline int style_gain_position(int active,double elapsed,int position,int *best) {
    if(!best || !active || !isfinite(elapsed) || elapsed<=1.5 || position<1)return 0;
    if(*best<=0){*best=position;return 0;}   /* the first position counted is the one after the start */
    if(position>=*best || position>4)return 0;
    *best=position;return 33-position;
}
static inline int style_jturn_step(int *armed,int enabled,int wheels,double contact_age,float longitudinal,float speed) {
    if(!armed || !isfinite(contact_age) || !isfinite(longitudinal) || !isfinite(speed))return 0;
    if(!enabled || wheels!=4 || contact_age<=.1){*armed=0;return 0;}
    if(longitudinal<=-13.410818f)*armed=1;
    if(*armed && speed>=8.940545f && longitudinal>=8.940545f){*armed=0;return 1;}
    return 0;
}
typedef struct { int stage; double heading; } StyleSpin;
static inline int style_spin_step(StyleSpin *spin,int enabled,int wheels,double yaw_rate,double heading) {
    const double pi=3.14159265358979323846;
    if(!spin)return 0;
    if(!enabled || wheels!=4 || !isfinite(yaw_rate) || !isfinite(heading) ||
       fabs(yaw_rate)<=(spin->stage?1.0:2.0)) {*spin=(StyleSpin){0};return 0;}
    if(!spin->stage){spin->stage=1;spin->heading=heading;return 0;}
    if(fabs(remainder(heading-spin->heading,2*pi))>=170*pi/180) {
        spin->heading=heading;
        if(++spin->stage==3){*spin=(StyleSpin){0};return 1;}
    }
    return 0;
}
static inline float style_drafting_pair(const float delta[3],const float velocity[3]) {
    if(!delta || !velocity)return 0;
    float dist=hypotf(hypotf(delta[0],delta[1]),delta[2]);
    float speed=hypotf(hypotf(velocity[0],velocity[1]),velocity[2]);
    if(!isfinite(dist) || !isfinite(speed) || dist<=1e-6f || dist>60 || speed<1)return 0;
    float alignment=((delta[0]*velocity[0]+delta[1]*velocity[1]+delta[2]*velocity[2])/(dist*speed)-.95f)/.05f;
    if(alignment<=0)return 0;
    float range=speed<5 ? 2.5f*(speed-1) : 10+50*(fminf(speed,150)-5)/145;
    if(range<=0)return 0;
    float t=fminf(1,dist/(range*alignment));
    int k=(int)(t*5);if(k>4)k=4;
    return fmaxf(0,1-.075f*k-.025f*k*k-(.5f+.25f*k)*(t-.2f*k));
}
#endif
