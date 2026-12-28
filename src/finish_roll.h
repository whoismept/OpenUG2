/* The player's car after the finish line: it keeps to its side of the road and slows to a stop by itself while the result
 * shows. The original does this too; how fast it slows is this project's choice (PROVENANCE RACE-05).
 * tools/finish_roll_test.c drives it. */
#ifndef OPENUG2_FINISH_ROLL_H
#define OPENUG2_FINISH_ROLL_H
#include "ai.h"
#include <math.h>
#include <string.h>

#define FINISH_ROLL_COAST_S 1.2f   /* off the throttle, before the brakes */
typedef struct { int live, joined, stopped; float seconds, pedal, lane; AiDrive line; } FinishRoll;

/* Starts with the first tick past the line and ends with the race. */
static inline int finish_roll_active(FinishRoll *r, int wanted) {
    if (!wanted) memset(r, 0, sizeof *r);
    r->live = wanted;
    return wanted;
}
static inline void finish_roll_step(FinishRoll *r, const N2Path *path, const float pos[3], float heading, float mps,
                                    float error_limit, float dt) {
    r->seconds += dt;
    if (!r->joined) {
        r->joined = ai_drive_join(&r->line, path, pos, heading, error_limit > 12 ? error_limit : 12) ? 1 : -1;
        r->lane = r->joined > 0 ? ai_course_lateral(path, pos) : 0;
    }
    if (r->joined > 0) { ai_drive_step(&r->line, pos, heading, mps / PHYS_TICKRATE); r->line.stalled = 0; }
    if (mps < .6f && r->seconds > FINISH_ROLL_COAST_S) r->stopped = 1;
    r->pedal = r->stopped || r->seconds < FINISH_ROLL_COAST_S ? 0 : -.45f;
}
/* The point of its lane it steers for; 0 when there is no road left to follow: straight on then. */
static inline int finish_roll_aim(const FinishRoll *r, const float pos[3], float speed, float point[2]) {
    if (r->joined <= 0 || r->line.failed || r->line.finished) return 0;
    if (!r->line.loop && r->line.length - r->line.progress < 15) return 0;
    ai_drag_lane_point(&r->line, pos, speed, r->lane, point);
    return 1;
}
#endif
