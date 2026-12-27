#include "split_view.h"
#include <math.h>
#include <stddef.h>

int sv_layout(int views, int w, int h, SvRect out[2]) {
    if (w <= 0 || h <= 0 || !out) return 0;
    if (views <= 1 || h < 2) { out[0] = (SvRect){0,0,w,h}; return 1; }
    out[0] = (SvRect){0,0,w,h/2};
    out[1] = (SvRect){0,h-h/2,w,h/2};
    return 2;
}
int sv_inside_next(const float pos[3], const float velocity[2], const float center[2], float radius) {
    if (!pos || !velocity || !center || !isfinite(radius) || radius <= 0) return 0;
    float x=pos[0]+velocity[0]-center[0], y=pos[1]+velocity[1]-center[1];
    return isfinite(x) && isfinite(y) && hypotf(x,y) <= radius;
}
int sv_course_covered(const float *xy, int count, const float center[2], float radius) {
    if (!xy || count < 2) return 0;
    for (int i=0;i<count;i++) {
        float pos[3]={xy[2*(size_t)i],xy[2*(size_t)i+1],0};
        if (!sv_inside_next(pos,(const float[2]){0,0},center,radius)) return 0;
    }
    return 1;
}
void sv_results_init(SvResults *r) {
    *r=(SvResults){{-1,-1},{0,0}};
}
void sv_results_step(SvResults *r, int tick, const int finished[2], int others) {
    for (int i=0;i<2;i++) if (finished[i] && r->tick[i]<0) {
        r->tick[i]=tick;
        r->place[i]=1+others+(r->tick[1-i]>=0);
    }
}
int sv_results_done(const SvResults *r) { return r->tick[0]>=0 && r->tick[1]>=0; }
int sv_results_expired(const SvResults *r, int tick, int delay) {
    int last=r->tick[0]>r->tick[1]?r->tick[0]:r->tick[1];
    return sv_results_done(r) && tick>=last && tick-last>=delay;
}
