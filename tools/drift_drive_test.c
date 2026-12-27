/* drift_drive_test.c -- src/drift_drive.h on flat ground: hold a slide, leave it, swing it over, brake, take off. */
#include "drift_drive.h"
#include "drift_finish_policy.h"
#include "drift_fx.h"
#include <assert.h>
#include <stdio.h>

typedef struct { DriftDrive d; float pos[3], vel[2], head, speed, steer; } Car;
static Car start(float kmh) { Car c = {0}; c.vel[0] = c.speed = kmh / 3.6f / PHYS_TICKRATE; return c; }
static float drive(Car *c, float seconds, float throttle, float steer, int handbrake, const PhysRideState *ride) {
    float most = 0;
    for (int t = 0; t < (int)(seconds * PHYS_TICKRATE); t++) {
        c->steer = phys_steer_response(c->steer, steer);
        float side = drift_drive_step(&c->d, c->pos, c->vel, &c->head, &c->speed, throttle, c->steer, handbrake, NULL, NULL, ride);
        assert(isfinite(side) && isfinite(c->pos[0] + c->pos[1] + c->head + c->speed));
        most = fmaxf(most, fabsf(drift_drive_angle(c->vel, c->head)));
    }
    return most;
}
static float kmh(const Car *c) { return hypotf(c->vel[0], c->vel[1]) * PHYS_TICKRATE * 3.6f; }
static float angle(const Car *c) { return drift_drive_angle(c->vel, c->head) * 57.29578f; }

int main(void) {
    Car c = start(80);
    drive(&c, 1.5f, 1, 1, 0, NULL);
    assert(angle(&c) > 38 && angle(&c) < 50);             /* full steering and throttle: a slide, nose to the inside */
    float before = kmh(&c), way = atan2f(c.vel[1], c.vel[0]);
    drive(&c, 1, 1, 1, 0, NULL);
    assert(angle(&c) > 38 && angle(&c) < 50 && kmh(&c) > before - 12);   /* it lasts, and keeps most of its speed */
    float turned = remainderf(atan2f(c.vel[1], c.vel[0]) - way, 6.283185307f), radius = kmh(&c) / 3.6f / turned;
    assert(turned > 0 && radius > 20 && radius < 45);     /* round the corners of the drift courses */
    drive(&c, 1, 1, 0, 0, NULL);
    assert(fabsf(angle(&c)) < 4);                         /* hands off: straight again within a second */

    Car half = start(80), full = start(80);
    drive(&half, 1.5f, 1, .4f, 0, NULL); drive(&full, 1.5f, 1, 1, 0, NULL);
    assert(angle(&half) > 10 && angle(&half) < angle(&full) - 10);   /* the steering picks the angle */

    c = start(90); drive(&c, 1.5f, 1, 1, 0, NULL); drive(&c, 1.2f, 1, -1, 0, NULL);
    assert(angle(&c) < -35 && kmh(&c) > 60);              /* swung over to the other side */

    Car left = start(70), right = start(70);
    drive(&left, 2, 1, .7f, 0, NULL); drive(&right, 2, 1, -.7f, 0, NULL);
    assert(fabsf(left.pos[0] - right.pos[0]) < 1e-2f && fabsf(left.pos[1] + right.pos[1]) < 1e-2f);

    c = start(90); drive(&c, .5f, 0, 1, 1, NULL);
    assert(angle(&c) > 25 && kmh(&c) < 90 && kmh(&c) > 50);
    c = start(120); assert(drive(&c, 3, 1, 0, 0, NULL) < 1e-3f && kmh(&c) > 125);   /* straight ahead there is no slide */
    c = start(90); drive(&c, 2.4f, -1, 0, 0, NULL); assert(kmh(&c) < 8);
    drive(&c, 1, -1, 0, 0, NULL); assert(c.speed < 0);    /* then it reverses */
    c = start(0); drive(&c, 3, 1, 0, 0, NULL); assert(kmh(&c) > 40);

    PhysRideState air = {0}; c = start(80);
    drive(&c, 1, 1, 1, 0, &air); assert(fabsf(c.pos[1]) < 1e-4f && fabsf(kmh(&c) - 80) < .1f);   /* no tyres in the air */

    float slide = 0; for (int t = 0; t < 120; t++) slide = drift_rival_angle(slide, 1.4f, 14, .93f);
    float easy = 0; for (int t = 0; t < 120; t++) easy = drift_rival_angle(easy, 1.4f, 14, .78f);
    assert(slide > .3f && easy > .1f && easy < slide * .7f);
    for (int t = 0; t < 300; t++) slide = drift_rival_angle(slide, 0, 14, .93f);
    assert(slide < .01f && drift_rival_angle(0, -1, 14, 1) < 0);
    assert(drift_drive_wheels(.4f, 0) < -.7f && drift_drive_wheels(-.4f, 0) > .7f);   /* opposite lock */
    /* downhill: the scores to beat */
    float low = drift_target_score(2000, .78f, 4174, 0), high = drift_target_score(2000, .93f, 4174, 0);
    assert(low > 2000 * 20 && low < 2000 * 30 && high > 2000 * 65 && high < 2000 * 95);
    assert(drift_target_score(4000, .88f, 4174, 1) > 1.9f * drift_target_score(2000, .88f, 4174, 1));
    assert(drift_target_score(2000, .88f, 4174, 0) != drift_target_score(2000, .88f, 4174, 1));
    assert(drift_target_score(0, .9f, 1, 0) == 0 && drift_target_score(NAN, .9f, 1, 0) == 0 && drift_target_score(100, NAN, 1, 0) > 0);
    DriftTargets t = { 2, { 1000, 3000 } };
    assert(drift_target_now(&t, 1, .5f) == 1500 && drift_target_now(&t, 1, 2) == 3000 && drift_target_now(&t, 2, 1) == 0);
    /* smoke and marks: from the rear tyres, while it slides on the road */
    const N2WheelAttr wheel = { 1.3f, -1.2f, 1.5f, 1.4f }; const float up[3] = { 0, 0, 1 }, at[3] = { 10, 20, 3 }, wide[4] = { .2f, .2f, .25f, .25f };
    TyreFxInput fx; TmWheelIn mark[4]; float o[3], v[2] = { 15, 0 };
    drift_fx_inputs(at, 1.5707963f, up, v, .5f, 1, &wheel, .3f, wide, &fx, mark, o);
    assert(!fx.emit[0] && !fx.emit[1] && fx.emit[2] && fx.emit[3] && mark[0].masked && !mark[2].masked);
    assert(fabsf(fx.centre[2][0] - 9.3f) < 1e-3f && fabsf(fx.centre[2][1] - 18.8f) < 1e-3f && fabsf(fx.centre[2][2] - 3.3f) < 1e-3f);   /* left rear, nose along +y */
    assert(tm_lays(&mark[3]) && !tm_lays(&mark[1]) && mark[3].width == .25f && fabsf(mark[3].l[0] + 1) < 1e-3f);
    drift_fx_inputs(at, 0, up, v, .05f, 1, &wheel, .3f, wide, &fx, mark, o); assert(!fx.emit[2] && !tm_lays(&mark[2]));
    drift_fx_inputs(at, 0, up, v, .5f, 0, &wheel, .3f, wide, &fx, mark, o); assert(!fx.emit[2] && !tm_lays(&mark[2]));
    static TyreFx puff; puff.axle[1].count = 2;   /* a fresh puff goes along with the car, an old one stays */
    puff.axle[1].live[0].particle = (FlameParticle){ .left = 2, .life = 2 }; puff.axle[1].live[1].particle = (FlameParticle){ .left = .5f, .life = 2 };
    drift_fx_carry(&puff, v, .1f);
    assert(fabsf(puff.axle[1].live[0].particle.p[0] - .9f) < 1e-4f && puff.axle[1].live[1].particle.p[0] == 0);
    NitroFlame thin = { .count = 1 }; thin.emitter[0].def.rate = 1; thin.emitter[0].def.life = 4;
    drift_fx_effect(&thin); assert(thin.emitter[0].def.rate == 3.5f && thin.emitter[0].def.life == 2);
    WRace race = {0}; AiRace nobody[1]; t = (DriftTargets){ 3, { 1000, 3000, 2000 } };
    race.kind = N2_RACE_DRIFT; race.drift.bank = 1500; race.drift.chain = 1000;
    assert(drift_finish_rank(&t, &race, nobody, 0) == 2 && race.drift.bank == 2500 && !race.failed);   /* the running chain counts */
    race.drift.bank = 3500; assert(drift_finish_rank(&t, &race, nobody, 0) == 1);
    race.drift.bank = 0; assert(drift_finish_rank(&t, &race, nobody, 0) == 4 && drift_finish_rank(NULL, &race, nobody, 0) == 1);
    puts("drift_drive_test: PASS"); return 0;
}
