/* Puts the player's car back on the road when it has fallen through a hole in the world: the original's roads have
   places without ground beside them. PROVENANCE[RACE-06]. Pure; tools/fall_guard_test.c drives it. */
#ifndef OPENUG2_FALL_GUARD_H
#define OPENUG2_FALL_GUARD_H
#include <string.h>

#define FALL_KEEP_S 1.0f     /* choices: a place a second is kept, and the one before the last is gone back to */
#define FALL_DEPTH_M 8.0f
typedef struct { float pos[3], heading; } FallPose;
typedef struct { FallPose kept[2]; int n; float since; } FallGuard;

/* Each frame. `grounded`: all four wheels stand. `void_below`: in the air with no ground anywhere under it. Returns 1 and the
 * place to go back to once it is well below the last one it stood at. */
static inline int fall_guard_step(FallGuard *g, const float pos[3], float heading, int grounded, int void_below, float dt, FallPose *back) {
    if (g->n && void_below && pos[2] < g->kept[0].pos[2] - FALL_DEPTH_M) {
        *back = g->kept[g->n - 1];
        g->kept[0] = *back; g->n = 1; g->since = 0;
        return 1;
    }
    g->since += dt;
    if (!grounded || (g->n && g->since < FALL_KEEP_S)) return 0;
    g->kept[1] = g->kept[0]; memcpy(g->kept[0].pos, pos, sizeof g->kept[0].pos); g->kept[0].heading = heading;
    if (g->n < 2) g->n++;
    g->since = 0;
    return 0;
}
#endif
