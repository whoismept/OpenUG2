#ifndef RACE_INTRO_HYDRAULICS_H
#define RACE_INTRO_HYDRAULICS_H
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INTRO_HYD_CARS 6
#define INTRO_HYD_EVENTS 128
typedef struct { float frame, value; unsigned char car, wheel, extend; } IntroHydEvent;
typedef struct { int count; IntroHydEvent event[INTRO_HYD_EVENTS]; } IntroHydTrack;
typedef struct { double phase; float corner[4], wheel[4], lift; } IntroHydCar;
typedef struct { int tick; IntroHydCar car[INTRO_HYD_CARS]; } IntroHydState;

static inline int intro_hyd_float(const char *s, float *value) {
    char *end; float n = strtof(s, &end);
    if (end == s || (*end && strcmp(end, "f")) || !isfinite(n)) return 0;
    *value = n; return 1;
}
/* Unknown or malformed rows do not affect the hydraulic track. */
static inline void intro_hyd_parse(IntroHydTrack *track, const char *text, size_t size) {
    track->count = 0;
    if (!text) return;
    for (size_t at = 0; at < size;) {
        size_t end = at;
        while (end < size && text[end] != '\n') end++;
        size_t len = end - at;
        if (len < 512 && !memchr(text + at, 0, len)) {
            char line[512], tag[32], frame[32], kind[64], car[32], wheel[32], value[32];
            memcpy(line, text + at, len); line[len] = 0;
            if (sscanf(line, "%31s %31s %63s %31s %31s %31s", tag, frame, kind, car, wheel, value) == 6 &&
                !strcmp(tag, "EVENT:") && (!strcmp(kind, "CAR_HYDRAULIC_BOUNCE") || !strcmp(kind, "CAR_HYDRAULIC_EXTEND"))) {
                static const char *names[] = {"CAR_WHEEL_FL", "CAR_WHEEL_FR", "CAR_WHEEL_RL", "CAR_WHEEL_RR"};
                int w = 0; while (w < 4 && strcmp(wheel, names[w])) w++;
                char *tail; long c = strtol(car, &tail, 10); float f, v;
                if (w < 4 && tail != car && !*tail && c >= 1 && c <= INTRO_HYD_CARS &&
                    intro_hyd_float(frame, &f) && f >= 0 && f < 18000 && intro_hyd_float(value, &v) &&
                    track->count < INTRO_HYD_EVENTS) {
                    IntroHydEvent *e = &track->event[track->count++];
                    e->frame = f; e->value = v; e->car = (unsigned char)(c-1); e->wheel = (unsigned char)w;
                    e->extend = !strcmp(kind, "CAR_HYDRAULIC_EXTEND");
                }
            }
        }
        at = end < size ? end + 1 : end;
    }
}
static inline float intro_hyd_sine(double phase) {
    unsigned angle = (unsigned)(int)trunc(fmod(phase * 10430.3779296875, 65536.0)) & 65535u;
    float x = angle * 9.58738019107841e-5f, sign = 1.f;
    if (x >= 4.71238899230957f) x -= 6.2831854820251465f;
    else if (x >= 1.5707963705062866f) { x -= 3.1415927410125732f; sign = -1.f; }
    float x2 = x*x;
    return sign*x*(1.f+x2*(-.1666666716f+x2*(.0083333338f+x2*(-.0001984127f+x2*.000002755732f))));
}
static inline void intro_hyd_sample(const IntroHydTrack *track, int tick, float value[INTRO_HYD_CARS][2][4]) {
    float latest[INTRO_HYD_CARS][2][4];
    memset(value, 0, sizeof(float)*INTRO_HYD_CARS*2*4);
    for (int c=0;c<INTRO_HYD_CARS;c++) for (int k=0;k<2;k++) for (int w=0;w<4;w++) latest[c][k][w]=-1;
    if (!track || tick < 0) return;
    for (int i=0;i<track->count && i<INTRO_HYD_EVENTS;i++) {
            const IntroHydEvent *e=&track->event[i];
            if (e->car >= INTRO_HYD_CARS || e->wheel >= 4 || e->extend > 1 ||
                !isfinite(e->frame) || e->frame < 0 || e->frame > tick*.5f || !isfinite(e->value)) continue;
            if (e->frame >= latest[e->car][e->extend][e->wheel]) {
                latest[e->car][e->extend][e->wheel]=e->frame;
                value[e->car][e->extend][e->wheel]=e->value;
            }
    }
}
static inline void intro_hyd_step(IntroHydState *state, const IntroHydTrack *track, int tick) {
    if (tick < 0) { memset(state, 0, sizeof *state); state->tick = -1; return; }
    if (state->tick < 0 || tick < state->tick) { memset(state, 0, sizeof *state); state->tick = -1; }
    while (state->tick < tick) {
        float value[INTRO_HYD_CARS][2][4];
        intro_hyd_sample(track, ++state->tick, value);
        for (int c=0;c<INTRO_HYD_CARS;c++) {
            IntroHydCar *h=&state->car[c]; h->lift=0;
            for (int w=0;w<4;w++) {
                float bounce=fminf(1,fmaxf(0,value[c][0][w]));
                float extension=fminf(1,fmaxf(0,value[c][1][w]));
                float target=.1f*bounce*fmaxf(0,intro_hyd_sine(h->phase))+.5f*extension;
                float rate=extension>0?2.f:.4f, delta=target-h->corner[w], step=rate*(1.f/60.f);
                h->corner[w]+=fminf(step,fmaxf(-step,delta));
                h->wheel[w]=fmaxf(0,h->corner[w]-.15f); h->lift+=h->corner[w];
            }
            h->lift*=.25f;
            h->phase+=(1.f/60.f)*4.;
        }
    }
}
static inline void intro_hyd_up(const IntroHydCar *state, const float wheel[4][16], float heading, float up[3]) {
    float along[3]={0}, across[3]={0};
    for (int k=0;k<4;k++) for (int c=0;c<3;c++) {
        float v=c==2?state->corner[k]:wheel[k][12+c];
        along[c]+=(k<2?v:-v); across[c]+=(k%2==0?v:-v);
    }
    float n[3]={along[1]*across[2]-along[2]*across[1], along[2]*across[0]-along[0]*across[2], along[0]*across[1]-along[1]*across[0]};
    float length=hypotf(hypotf(n[0],n[1]),n[2]);
    if (length<=0 || !isfinite(length)) return;
    if (n[2]<0) length=-length;
    float cs=cosf(heading), sn=sinf(heading);
    up[0]=(cs*n[0]-sn*n[1])/length; up[1]=(sn*n[0]+cs*n[1])/length; up[2]=n[2]/length;
}
#endif
