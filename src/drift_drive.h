/* The car in a drift event: it hangs in a slide the driver holds with throttle and steering.
 *
 * PROVENANCE[DRIFT-01]: this project's own model and numbers, chosen for the feel on the game's drift courses (corners of
 * 23 to 40 m). It is not the original's handling. The steering picks the slide angle, the tyres give a side force that
 * peaks early and falls off slowly, and the engine pushes along the nose, so a slide on the throttle keeps its speed.
 * Header-only; tools/drift_drive_test.c drives it. */
#ifndef OPENUG2_DRIFT_DRIVE_H
#define OPENUG2_DRIFT_DRIVE_H
#include "physics.h"
#include <math.h>

typedef struct { float yaw; int live; } DriftDrive;   /* yaw rate in rad/s; live while the model has the car */

#define DD_SIDE_FORCE   11.0f    /* most the tyres give across the car, m/s^2 */
#define DD_ENGINE       1.50f    /* thrust in a slide against the ordinary car */
#define DD_ANGLE_POWER  0.785f   /* slide angle of full steering on the throttle: 45 degrees */
#define DD_ANGLE_COAST  0.52f    /* ... off it: 30 */
#define DD_ANGLE_BRAKE  0.70f    /* ... braking: 40 */
#define DD_ANGLE_HAND   1.05f    /* ... with the handbrake: 60 */
#define DD_FOLLOW       3.2f     /* how fast the car swings to that angle, 1/s */
#define DD_SWING        9.0f     /* how fast the swing itself builds up, 1/s */
#define DD_YAW_MAX      3.4f     /* rad/s */
#define DD_SLOW         3.0f     /* below this many m/s the ordinary car drives; over DD_FAST the slide is complete */
#define DD_FAST         9.0f

/* Angle from the way the car travels to where its nose points, positive with the nose to the left. */
static inline float drift_drive_angle(const float vel[2], float heading) {
    return hypotf(vel[0], vel[1]) > 1e-4f ? remainderf(heading - atan2f(vel[1], vel[0]), 6.283185307f) : 0;
}
/* Steering to show on the front wheels: they point the way the car travels, a little more by the driver's hand. */
static inline float drift_drive_wheels(float angle, float steer) {
    return fmaxf(-1.2f, fminf(1.2f, .4f * steer - angle / .5f));
}
/* A rival drives its line on grip; the slide it shows and scores with grows with the side acceleration of its corner and
 * with its skill (0.7 to 1 in the career's drift events), and lasts a little into the next straight. */
static inline float drift_rival_angle(float now, float yaw, float pace, float skill) {
    float share = fmaxf(.30f, fminf(1, 1 - 3.2f * (1 - skill))), most = .50f * share;
    float want = pace > 8 ? fmaxf(-most, fminf(most, .030f * yaw * pace * share)) : 0;
    float rate = fabsf(want) > fabsf(now) || want * now < 0 ? 5.0f : 2.5f;
    return now + (want - now) * fminf(1, rate / PHYS_TICKRATE);
}
static inline float drift_drive_step(DriftDrive *d, float pos[3], float vel[2], float *heading, float *speed,
                                     float throttle, float steer, int handbrake, const PhysSurface *sf,
                                     const PhysVehicle *vh, const PhysRideState *ride) {
    const float dt = 1.0f / PHYS_TICKRATE;
    float v[2] = { vel[0] * PHYS_TICKRATE, vel[1] * PHYS_TICKRATE };
    float pace = hypotf(v[0], v[1]), slide = drift_drive_angle(vel, *heading);
    if ((ride && !ride->contact_mask) || pace < DD_SLOW || fabsf(slide) > 1.75f || !isfinite(pace + *heading)) {
        float before = *heading, side = phys_drive_step(pos, vel, heading, speed, throttle, steer, handbrake, sf, vh, ride);
        d->yaw = (*heading - before) * PHYS_TICKRATE; d->live = 0;
        return side;
    }
    if (!sf) sf = &PHYS_SURF_ROAD;
    static const PhysVehicle neutral = { 1, 1, 1, 1, 1, 1 };
    if (!vh) vh = &neutral;
    d->live = 1;
    float full = fminf(1, (pace - DD_SLOW) / (DD_FAST - DD_SLOW));
    float grip = fminf(1, fmaxf(.2f, (1 - sf->lat) / (1 - PHYS_GRIP)));
    int against = ride && !handbrake && throttle > 0 &&   /* pushing into a wall: it holds the car sideways, not the tyres */
        ride->wall_normal[0] * cosf(*heading) + ride->wall_normal[1] * sinf(*heading) < 0;
    if (against) grip *= .15f;
    float nose[2] = { cosf(*heading), sinf(*heading) }, left[2] = { -nose[1], nose[0] };
    float ahead = v[0]*nose[0] + v[1]*nose[1], across = v[0]*left[0] + v[1]*left[1];
    /* the side force against the slide: a peak near 15 degrees, a tenth less at 50 */
    float side = -sinf(1.4f * atanf(8 * atan2f(across, fmaxf(.5f, fabsf(ahead))))) * DD_SIDE_FORCE * grip * (2.5f - 1.5f * full);
    if (handbrake) side *= .55f;
    if (fabsf(side) * dt > fabsf(across)) side = -across / dt;
    float push = 0;
    if (handbrake) push = -copysignf(3.0f, ahead);
    else if (throttle > 0) push = PHYS_ACCEL * PHYS_TICKRATE * PHYS_TICKRATE * g_phys_tune.accel * throttle * sf->accel * vh->accel *
        (1.15f - .55f * pace / (PHYS_MAXSPD * PHYS_TICKRATE)) * (1 + (DD_ENGINE - 1) * fminf(1, fabsf(slide) / .35f));
    v[0] += (nose[0]*push + left[0]*side) * dt; v[1] += (nose[1]*push + left[1]*side) * dt;
    if (!handbrake && throttle < 0) {   /* the brakes work along the way of travel */
        float now = hypotf(v[0], v[1]), keep = now > 0 ? fmaxf(0, 1 + 9.0f * g_phys_tune.brake * vh->brake * throttle * dt / now) : 0;
        v[0] *= keep; v[1] *= keep;
    }
    v[0] *= sf->drag; v[1] *= sf->drag;
    float top = g_phys_tune.top_kmh / 3.6f * sf->topfrac, now = hypotf(v[0], v[1]);
    if (now > top) { float keep = fmaxf(top, now - 10 * dt) / now; v[0] *= keep; v[1] *= keep; now *= keep; }
    float turn = now > .01f ? remainderf(atan2f(v[1], v[0]) - atan2f(vel[1], vel[0]), 6.283185307f) * PHYS_TICKRATE : 0;
    float most = handbrake ? DD_ANGLE_HAND : throttle > 0 ? DD_ANGLE_POWER : throttle < 0 ? DD_ANGLE_BRAKE : DD_ANGLE_COAST;
    float want = fmaxf(-1, fminf(1, steer)) * most * full;
    float swing = turn + DD_FOLLOW * g_phys_tune.turn * vh->steer * sf->steer * (want - slide);
    d->yaw += (swing - d->yaw) * fminf(1, DD_SWING * dt);
    d->yaw = fmaxf(-DD_YAW_MAX, fminf(DD_YAW_MAX, d->yaw));
    *heading += d->yaw * dt;
    vel[0] = v[0] * dt; vel[1] = v[1] * dt;
    pos[0] += vel[0]; pos[1] += vel[1];
    *speed = vel[0]*cosf(*heading) + vel[1]*sinf(*heading);
    return fabsf(vel[0]*sinf(*heading) - vel[1]*cosf(*heading));
}
#endif
