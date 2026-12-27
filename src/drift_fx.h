/* Tyre smoke and tyre marks of a sliding car whose physics has no wheels of its own (drift events).
 * Header-only; tools/drift_drive_test.c drives it. */
#ifndef OPENUG2_DRIFT_FX_H
#define OPENUG2_DRIFT_FX_H
#include "tyre_smoke.h"
#include "tire_marks.h"
#include "contact.h"
#include "nfsu2.h"
#include <math.h>

#define DRIFT_FX_ANGLE 0.14f   /* slides over 8 degrees show */
#define DRIFT_FX_PACE  4.0f    /* m/s */

/* pos: on the road under the car; vel in m/s; slide: the nose against the travel; radius of a tyre. Rear wheels only,
 * and the front ones too in a very wide slide. */
static inline void drift_fx_inputs(const float pos[3], float heading, const float up[3], const float vel[2], float slide,
                                   int road, const N2WheelAttr *wheel, float radius, const float width[4],
                                   SmokeWheel smoke[4], TmWheelIn mark[4], float origin[3]) {
    float along = cosf(heading) * up[0] + sinf(heading) * up[1], f[3] = { cosf(heading), sinf(heading), 0 };
    for (int k = 0; k < 3; k++) f[k] -= along * up[k];
    float n = sqrtf(f[0]*f[0] + f[1]*f[1] + f[2]*f[2]); if (n < 1e-4f) n = 1;
    for (int k = 0; k < 3; k++) f[k] /= n;
    const float l[3] = { up[1]*f[2] - up[2]*f[1], up[2]*f[0] - up[0]*f[2], up[0]*f[1] - up[1]*f[0] };
    int slides = road && isfinite(slide) && fabsf(slide) > DRIFT_FX_ANGLE && hypotf(vel[0], vel[1]) > DRIFT_FX_PACE;
    for (int k = 0; k < 3; k++) origin[k] = pos[k];
    for (int i = 0; i < 4; i++) {
        float ax = i < 2 ? wheel->front_axle : wheel->rear_axle, ay = (i < 2 ? wheel->front_track : wheel->rear_track) * (i & 1 ? -.5f : .5f);
        for (int k = 0; k < 3; k++) smoke[i].at[k] = pos[k] + f[k]*ax + l[k]*ay;
        float hard = fminf(1, (fabsf(slide) - .5f * DRIFT_FX_ANGLE) / .45f) * fminf(1, hypotf(vel[0], vel[1]) / 11);
        smoke[i].strength = !slides ? 0 : i >= 2 ? hard : fabsf(slide) > .6f ? .35f * hard : 0;
        TmWheelIn *m = &mark[i];
        *m = (TmWheelIn){ .contact = 1, .masked = !(slides && (i >= 2 || fabsf(slide) > .6f)), .sliding = 1, .N = 3.5f,
                          .surface = CT_SURFACE_ID_DEFAULT, .width = width[i] };
        m->u = 1 + 2 * fminf(1, fabsf(slide));
        m->U[0] = vel[0]; m->U[1] = vel[1];
        for (int k = 0; k < 3; k++) { m->C[k] = smoke[i].at[k] + up[k]*radius; m->l[k] = l[k]; }
    }
}
#endif
