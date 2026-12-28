/* The nitrous bottle: how much it holds, when it flows and what fills it again. PROVENANCE[NOS-01].
 * What the flow does to the engine is drivetrain.c's (S1-3.3.2). Pure; tools/nitrous_test.c drives it. */
#ifndef OPENUG2_NITROUS_H
#define OPENUG2_NITROUS_H
#include <math.h>

/* Choices: a full bottle's number in the car records is read as seconds of flow; style points and time refill it. */
#define NITROUS_POINTS_PER_SECOND 400.0f   /* style points that buy a second of flow */
#define NITROUS_IDLE_REFILL_S 90.0f        /* an empty bottle is full again after this long without them */
#define NITROUS_LIGHT_S .25f               /* an empty bottle lights again only with this much in it */
typedef struct { float capacity, left; int active, points; } Nitrous;   /* seconds; `points` the style score already paid out */

/* A bottle of this size, full: a new race, another car or another upgrade. */
static inline void nitrous_fill(Nitrous *n, float capacity) {
    *n = (Nitrous){ .capacity = isfinite(capacity) && capacity > 0 ? capacity : 0 };
    n->left = n->capacity;
}
/* One tick. `wanted`: the button is held, on the throttle, where nitrous is allowed. `points`: the race's style score
 * so far; it starts again from zero with the next race. Returns whether it flows. */
static inline int nitrous_step(Nitrous *n, int wanted, int points, float dt) {
    if (!(n->capacity > 0) || !(dt > 0)) { n->active = 0; return 0; }
    if (points < n->points) n->points = points;
    n->left += (float)(points - n->points) / NITROUS_POINTS_PER_SECOND;
    n->points = points;
    n->active = wanted && n->left > (n->active ? 0 : fminf(NITROUS_LIGHT_S, .5f * n->capacity));
    n->left += n->active ? -dt : n->capacity * dt / NITROUS_IDLE_REFILL_S;
    n->left = fmaxf(0, fminf(n->capacity, n->left));
    return n->active;
}
static inline float nitrous_level(const Nitrous *n) { return n->capacity > 0 ? n->left / n->capacity : 0; }
#endif
