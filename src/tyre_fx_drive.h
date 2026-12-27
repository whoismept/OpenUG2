/* Read-only adapter for the host's published wheel state. */
#ifndef TYRE_FX_DRIVE_H
#define TYRE_FX_DRIVE_H
#include "tyre_fx.h"
#include "drive_stage1.h"
#include <math.h>
#include <string.h>
static inline void tyre_fx_drive_step(TyreFx *fx, const Stage1Drive *s, int active, float dt)
{
    TyreFxInput in = {0};
    const CtPose *p = &s->contact_pose;
    memcpy(in.axes[0], p->axes.forward, sizeof in.axes[0]);
    memcpy(in.axes[1], p->axes.lateral, sizeof in.axes[1]);
    memcpy(in.axes[2], p->axes.up, sizeof in.axes[2]);
    for (int i = 0; i < 4; i++) {
        const CtWheel *w = &s->contacts.wheel[i];
        const DrvWheel *dw = &s->drivetrain.wheel[i];
        float lateral = 0;
        for (int a = 0; a < 3; a++) {
            int b = (a + 1) % 3, c = (a + 2) % 3;
            float velocity = p->velocity[a] + p->omega[b] * w->arm[c] - p->omega[c] * w->arm[b];
            float axis = cosf(s->wheel_angle[i]) * p->axes.lateral[a] - sinf(s->wheel_angle[i]) * p->axes.forward[a];
            lateral += velocity * axis;
        }
        /* A narrow host policy: only the contact model's default road. */
        in.emit[i] = s->contact_ready && s->prepared && w->contact &&
            w->surface == CT_SURFACE_ID_DEFAULT && !dw->gripping && hypotf(dw->slip_speed, lateral) > 1.0f;
        memcpy(in.centre[i], w->centre, sizeof in.centre[i]);
    }
    tyre_fx_step(fx, &in, active, dt);
}
#endif
