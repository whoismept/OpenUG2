/* Provisional distance-based drift policy. Numeric tuning is inferred. */
#ifndef OPENUG2_RACE_RULES_H
#define OPENUG2_RACE_RULES_H
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { RR_FAIL_INVALID_RULES=4 };
#define RR_MAX_CARS 6
#define RR_LEGACY_TICK_HZ 60.0f
#define RR_DRIFT_MIN_KMH 35.0f
#define RR_DRIFT_MIN_ANGLE_DEG 10.0f
#define RR_DRIFT_MAX_ANGLE_DEG 80.0f
#define RR_DRIFT_POINTS_PER_METRE 100.0f
#define RR_DRIFT_LEVEL_POINTS 1000.0f
#define RR_DRIFT_MAX_MULTIPLIER 5
#define RR_DRIFT_BANK_SECONDS 1.0f
#define RR_SCORE_LIMIT 1000000000.0f
/* Inputs: velocity in m/s, distance in metres, time in seconds. */
typedef struct {
    float bank,chain,quiet,angle;
    float raw_chain;
} RrDrift;
/* Shared by the independently linked world and AI users of race.h. */
static inline int rr_drift_valid(const RrDrift *d) {
    return d && isfinite(d->bank) && d->bank>=0 && d->bank<=RR_SCORE_LIMIT &&
        isfinite(d->chain) && d->chain>=0 && d->chain<=RR_SCORE_LIMIT &&
        isfinite(d->raw_chain) && d->raw_chain>=0 && d->raw_chain<=RR_SCORE_LIMIT &&
        isfinite(d->quiet) && d->quiet>=0 && d->quiet<=RR_DRIFT_BANK_SECONDS &&
        isfinite(d->angle);
}
static inline void rr_drift_bank(RrDrift *d) {
    if(!rr_drift_valid(d))return;
    d->bank=fminf(RR_SCORE_LIMIT,d->bank+d->chain);
    d->chain=d->raw_chain=d->quiet=0;
}
static inline void rr_drift_step(RrDrift *d,const float velocity[2],float heading,
        float metres,int grounded,int collision,float dt) {
    if(!rr_drift_valid(d) || !velocity || !isfinite(heading) || !isfinite(metres) || metres<0 ||
       !isfinite(velocity[0]) || !isfinite(velocity[1]) || !isfinite(dt) || dt<=0)return;
    float forward=velocity[0]*cosf(heading)+velocity[1]*sinf(heading);
    float side=-velocity[0]*sinf(heading)+velocity[1]*cosf(heading);
    float angle=fabsf(atan2f(side,forward))*57.295779513f;d->angle=angle;
    if(collision) {
        d->chain=d->raw_chain=d->quiet=0;return;
    }
    if(grounded && forward>0 && hypotf(velocity[0],velocity[1])*3.6f>RR_DRIFT_MIN_KMH &&
       angle>RR_DRIFT_MIN_ANGLE_DEG && angle<RR_DRIFT_MAX_ANGLE_DEG && metres>0) {
        /* Piecewise integration makes multiplier crossings independent of tick size. */
        float add=metres*sinf(angle*.01745329252f)*RR_DRIFT_POINTS_PER_METRE;
        add=fminf(RR_SCORE_LIMIT,add);
        while(add>0 && d->raw_chain<RR_SCORE_LIMIT) {
            int level=1+(int)fminf(RR_DRIFT_MAX_MULTIPLIER-1,
                                 d->raw_chain/RR_DRIFT_LEVEL_POINTS);
            float boundary=level<RR_DRIFT_MAX_MULTIPLIER?level*RR_DRIFT_LEVEL_POINTS:RR_SCORE_LIMIT;
            float part=fminf(add,boundary-d->raw_chain);
            if(part<=0)break;
            d->raw_chain=fminf(RR_SCORE_LIMIT,d->raw_chain+part);
            d->chain=fminf(RR_SCORE_LIMIT,d->chain+part*level);add-=part;
        }
        d->quiet=0;
    } else {
        d->quiet=fminf(RR_DRIFT_BANK_SECONDS,d->quiet+dt);
        if(d->quiet>=RR_DRIFT_BANK_SECONDS-1e-6f)rr_drift_bank(d);
    }
}
/* Competition ranks: equal points share a rank, never use road position. */
int rr_points_place(const float *points,int count,int player);

/* Bank a finish snapshot once and rank only points. Invalid input returns 0
 * without mutating any entrant. Call only when racing has ended. */
int rr_drift_finish(RrDrift *const *entrants,int count,int player);
#ifdef __cplusplus
}
#endif
#endif
