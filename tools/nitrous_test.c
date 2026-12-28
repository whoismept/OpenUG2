/* nitrous-test: the bottle (src/nitrous.h) and what its flow and an over-revved engine do to the torque. No game data. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/nitrous.h"
#include "../src/drivetrain.h"

static int near(double a, double b, double e) { return fabs(a - b) <= e; }
int main(void) {
    const float dt = 1 / 60.0f;
    Nitrous n; nitrous_fill(&n, 2);
    assert(n.left == 2 && nitrous_level(&n) == 1 && !n.active);
    int ticks = 0; while (nitrous_step(&n, 1, 0, dt)) ticks++;
    assert(ticks >= 118 && ticks <= 121 && !n.active);              /* two seconds of flow */
    assert(!nitrous_step(&n, 1, 0, dt));                            /* empty: holding on does not sputter */
    for (int k = 0; k < 60 * 45; k++) nitrous_step(&n, 0, 0, dt);   /* half the refill time */
    assert(near(nitrous_level(&n), .5, .02));
    assert(!nitrous_step(&n, 0, 400, dt) && near(n.left, 2, .02));  /* 400 style points are a second; never past full */
    float before = n.left; nitrous_step(&n, 1, 400, dt); assert(n.left < before);   /* paid out once */
    nitrous_step(&n, 1, 0, dt); assert(n.points == 0);              /* the next race counts from zero */
    nitrous_fill(&n, 0); assert(!nitrous_step(&n, 1, 999, dt) && nitrous_level(&n) == 0);
    nitrous_fill(&n, NAN); assert(n.capacity == 0);

    DrvCar car; memset(&car, 0, sizeof car);
    car.idle_rpm = 1000; car.shift_rpm = 6000; car.max_rpm = 7000;
    for (int k = 0; k < DRV_TORQUE_SAMPLES; k++) car.torque[k] = .2f;
    DrvTune t; drv_tune_default(&t);
    double plain = drv_engine_torque_at(&car, &t, 2, 0, 6000, 1);
    assert(near(plain, .2, 1e-6) && t.nitrous_stage == 0 && t.over_rev == 0);
    t.nitrous_stage = 1; t.nitrous_scale = .5f;
    assert(near(drv_engine_torque_at(&car, &t, 2, 0, 6000, 1), .2 + .7 * .5, 1e-6));   /* the last sample at the shift rpm */
    assert(near(drv_engine_torque_at(&car, &t, 2, 0, 1000, 1), .2 + .3 * .5, 1e-6));
    t.nitrous_stage = 3;
    assert(near(drv_engine_torque_at(&car, &t, 2, 0, 6000, 1), .2 + .7 * .5 * 1.7, 1e-6));
    assert(near(drv_engine_torque_at(&car, &t, 2, 0, 6000, 0), 0, 1e-6));              /* no throttle, no push */
    assert(drv_nitrous_factor(0) == 1 && drv_nitrous_factor(1) == 1 && drv_nitrous_factor(2) == 1.4);
    t.nitrous_stage = 0; t.over_rev = .6f;
    assert(near(drv_engine_torque_at(&car, &t, 2, 0, 6000, 1), .2, 1e-6));
    t.over_rev = 1; assert(near(drv_engine_torque_at(&car, &t, 2, 0, 6000, 1), .05, 1e-6));
    puts("nitrous-test: ok");
    return 0;
}
