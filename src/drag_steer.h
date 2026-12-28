/* The drag race autopilot: the player picks a lane, this holds the wheel. The original steers for the player too; how is
 * this project's own (PROVENANCE DRAG-01). Pure pursuit of a point in the lane, turned into the raw steering input that
 * makes the real chassis' filter ask for that wheel angle. tools/drag_steer_test.c drives it. */
#ifndef OPENUG2_DRAG_STEER_H
#define OPENUG2_DRAG_STEER_H
#include "lateral.h"
#include <math.h>

/* The raw input whose keyboard curve gives this share of the steering limit. */
static inline float drag_steer_input(float share) {
    float want = fminf(1, fabsf(share)), lo = 0, hi = 1;
    for (int k = 0; k < 16; k++) { float mid = .5f * (lo + hi); if (lat_curve("I", mid) < want) lo = mid; else hi = mid; }
    return copysignf(.5f * (lo + hi), share);
}
/* `ahead`, `left`: the aim point from the car, metres; `speed` m/s; `yaw_rate` rad/s, left positive; `gain` the car's
 * steering gain. Returns -1..1, left positive. */
static inline float drag_steer(float ahead, float left, float speed, float yaw_rate, float wheelbase, float gain) {
    float d2 = ahead * ahead + left * left;
    if (d2 < 1 || ahead <= 0) return left < 0 ? -1 : 1;
    float bend = 2 * left / d2;
    float angle = atanf(wheelbase * bend) + .12f * (speed * bend - yaw_rate);   /* the second part damps the weave */
    float limit = lat_curve("Lk", speed) * .017453293f * (gain > .05f ? gain : 1);
    return drag_steer_input(angle / limit);
}
#endif
