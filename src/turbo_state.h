/* Which turbo a car has and how hard it blows. A car has one when the second torque curve of its record is not flat, as
   stock (seven cars) or by an upgrade. Pure; tools/turbo_state_test.c drives it. PROVENANCE[ENV-SOUND-01]. */
#ifndef OPENUG2_TURBO_STATE_H
#define OPENUG2_TURBO_STATE_H
#include <math.h>
#include <stdio.h>

/* 0..1: the second curve's share of its own best at this engine speed, on this much throttle. */
static inline float turbo_blow(const float *second, int n, float rpm, float idle, float max, float throttle) {
    float best = 0; for (int i = 0; i < n; i++) best = fmaxf(best, second[i]);
    if (!(best > 0) || n < 2 || !(max > idle)) return 0;
    float at = fmaxf(0, fminf(1, (rpm - idle) / (max - idle))) * (float)(n - 1);
    int i = (int)at; if (i > n - 2) i = n - 2;
    return fmaxf(0, fminf(1, (second[i] + (second[i + 1] - second[i]) * (at - (float)i)) / best * fmaxf(0, fminf(1, throttle))));
}
static inline int turbo_fitted(const float *second, int n) { for (int i = 0; i < n; i++) if (second[i] > 0) return 1; return 0; }
/* The recording, by the engine's own peak torque and the upgrade level. Choice: the game's table is not in its data. */
static inline void turbo_bank_name(char *out, size_t cap, float torque, int truck, int level) {
    const char *size = truck ? "TRUCK" : torque < .19f ? "SML1" : torque < .25f ? "SML2" : torque < .36f ? "MED" : "BIG";
    snprintf(out, cap, "TURBO_%s_%d_MB.abk", size, level < 2 ? 0 : level > 2 ? 2 : 1);
}
/* The turbine's speed follows `blow`, up in half a second and down in a quarter. Returns 1 when the throttle shut on a full
 * pipe and the valve lets it off. */
typedef struct { float spin; int armed; } TurboState;
static inline int turbo_step(TurboState *t, float blow, float throttle, float dt) {
    t->spin += (blow - t->spin) * fminf(1, dt / (blow > t->spin ? .5f : .25f));
    if (t->spin > .45f && throttle > .5f) t->armed = 1;
    if (t->armed && throttle < .1f) { t->armed = 0; return 1; }
    if (t->spin < .1f) t->armed = 0;
    return 0;
}

/* Where the needle points, clockwise from up in degrees, for the pressure of turbo_boost.h: on the round dial and on the arc of
 * the drag gauge. PROVENANCE[HUD-23]. */
static inline float turbo_dial_degrees(float boost) { return -76 + 118 * boost; }
static inline float turbo_drag_degrees(float boost) { return 127 - 31 * boost; }
#endif
