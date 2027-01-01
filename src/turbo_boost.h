/* The pressure of a turbo, which the boost dial shows: vacuum off the throttle, a spool under it, and a ringing fall when it
   shuts. Zero or less of second-curve torque means no turbo. Pure; tools/turbo_boost_test.c drives it. PROVENANCE[HUD-23]. */
#ifndef OPENUG2_TURBO_BOOST_H
#define OPENUG2_TURBO_BOOST_H
#include <math.h>

typedef struct {
    float M;                          /* the second torque curve's best, set once */
    float boost, lift, timer, peak;   /* boost is signed: about -0.25 to 1 times M/.19 */
    int   state;                      /* 0 vacuum, 1 spool, 2 blow-off */
} TurboBoost;

/* The game's sine: a 16-bit phase folded into +-pi/2, then four terms. */
static inline float turbo_sin16(double phase) {
    unsigned angle = (unsigned)(int)trunc(fmod(phase * 10430.3779296875, 65536.0)) & 65535u;
    float x = angle * 9.58738019107841e-5f, sign = 1.f;
    if (x >= 4.71238899230957f) x -= 6.2831854820251465f;
    else if (x >= 1.5707963705062866f) { x -= 3.1415927410125732f; sign = -1.f; }
    float x2 = x * x;
    return sign * x * (1.f + x2 * (-.1666666716f + x2 * (.0083333338f + x2 * (-.0001984127f + x2 * .000002755732f))));
}
static inline void turbo_init(TurboBoost *t, float max_torque) {
    *t = (TurboBoost){0};
    t->M = max_torque > 0.0f ? max_torque : 0.0f;
}
/* One call per physics substep, after the rev limiter. `throttle` already carries the shift and clutch cut. */
static inline void turbo_tick(TurboBoost *t, float dt, float rpm, float throttle, int limiter, float idle, float max) {
    if (!(t->M > 0.0f) || dt == 0.0f) return;
    const float u = limiter ? 0.0f : throttle;
    const float hi = t->M / 0.19f, vac = -(0.25f * hi), span = max - idle;
    if (t->state == 0) {
        if (u >= 0.3f) { t->state = 1; return; }
        t->boost = vac * fminf(1.0f, 2.0f * (rpm - idle) / span);
    } else if (t->state == 1) {
        if (u < 0.3f) {
            if (limiter) return;
            t->state = 2; t->timer = dt; t->lift = t->boost; return;
        }
        t->boost = fminf(hi, t->boost + (rpm - idle) / span * fminf(1.0f, u) * 2.0f * dt);
    } else {
        float b = t->timer + 1.1f;
        float s = turbo_sin16(b * b * b * b * 6.5f + 1.5707964f);
        float r = vac + t->lift / hi / t->timer * 0.015f * s;
        r = fminf(t->lift, fmaxf(r, 2.0f * vac));
        int done = 0;
        if (t->peak == 0.0f) t->peak = r;
        else if ((r > t->boost && r < t->peak) || (r < t->boost && r > t->peak)) {
            if (fabsf(t->boost - t->peak) < 0.15f) done = 1;
            else t->peak = t->boost;
        }
        t->timer += dt; t->boost = r;
        if (done || t->timer > 0.5f) { t->state = 0; t->peak = 0.0f; }
    }
}
#endif
