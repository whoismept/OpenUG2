/* rival-engine-test: a rival's acceleration by speed out of its car's own data (src/rival_engine.h), on an invented car. */
#include <assert.h>
#include <stdio.h>
#include "../src/ai.h"
#include "../src/rival_engine.h"

static ShopPerformanceCar invented(float torque) {
    ShopPerformanceCar c; memset(&c, 0, sizeof c); DrvCar *d = &c.drive;
    d->mass = 1.3f; d->gear_count = 5; d->idle_rpm = 900; d->shift_rpm = 6500; d->max_rpm = 7000;
    static const float ratio[7] = { -3.2f, 0, 3.3f, 1.95f, 1.35f, 1.0f, .8f };
    for (int k = 0; k < 7; k++) d->ratio[k] = ratio[k];
    d->final_front = d->final_rear = 4.0f; d->theta_max[0] = d->theta_max[1] = 12; d->rear_share = 1; d->engine_inertia = .00025f;
    for (int k = 0; k < DRV_TORQUE_SAMPLES; k++) d->torque_primary[k] = d->torque[k] = torque;
    for (int k = 0; k < 4; k++) d->wheel_radius[k] = .31f;
    d->clutch_k = .04f; d->clutch_rate = 2; d->launch_fraction = .8f; d->engine_brake[0] = d->engine_brake[1] = d->engine_brake[2] = .12f;
    d->mu_peak[0] = d->mu_peak[1] = 1.1f; d->mu_slide[0] = d->mu_slide[1] = .95f;
    c.resistance.drag = .0004f; assert(!drv_car_finalize(d));
    return c;
}
int main(int argc, char **argv) {
    assert(rival_engine_tier(0) == 0 && rival_engine_tier(2) == 0 && rival_engine_tier(3) == 1 && rival_engine_tier(5) == 3 && rival_engine_tier(9) == 3);
    AiEngine none; assert(!rival_engine_build(&none, NULL) && none.bins == 0);
    /* the thrust factor gives the simple chassis exactly the acceleration asked for */
    AiEngine e = { .bins = 20, .top = 50 };
    for (int k = 0; k < 20; k++) e.accel[k] = 6 - .25f * k;
    PhysVehicle v = { 1, 1, 1, 1, 1, 1 };
    float pos[3] = {0}, vel[2] = {0}, heading = 0, speed = 0; int ticks = 0;
    for (; speed * PHYS_TICKRATE < 27.78f && ticks < 6000; ticks++) {
        v.accel = ai_engine_thrust(&e, speed, &PHYS_SURF_ROAD);
        phys_car_step(pos, vel, &heading, &speed, 1, 0, 0, &PHYS_SURF_ROAD, &v);
    }
    float want = 0; for (int k = 0; k < 11; k++) want += AI_ENGINE_STEP / e.accel[k];
    assert(fabsf(ticks / PHYS_TICKRATE - want) < .35f);
    for (int k = 0; k < 6000; k++) {
        v.accel = ai_engine_thrust(&e, speed, &PHYS_SURF_ROAD);
        phys_car_step(pos, vel, &heading, &speed, 1, 0, 0, &PHYS_SURF_ROAD, &v);
    }
    assert(speed * PHYS_TICKRATE > 46 && speed * PHYS_TICKRATE < 51);   /* and holds at its top speed */
    /* a car that turns by its tyres takes a bend at the root of grip times radius, and can turn on a street corner */
    PhysVehicle g = { 1, 1, 1, 1, 1, 1, .grip = 12 };
    for (float r = 10; r < 90; r += 20)
        assert(fabsf(phys_vehicle_corner_speed(&g, r) * PHYS_TICKRATE - sqrtf(12 * r * PHYS_SURF_ROAD.steer)) < .6f);
    float at[3] = {0}, go[2] = { 8 / PHYS_TICKRATE, 0 }, h = 0, sp = 8 / PHYS_TICKRATE;
    for (int k = 0; k < 60 * 3; k++) phys_stage1_chassis_step(at, go, &h, &sp, 1, 0, &PHYS_SURF_ROAD, &g);
    assert(h > 2.5f);
    AiCar car = { .engine = e }; assert(fabsf(ai_car_top_speed(&car) * PHYS_TICKRATE - 50) < 1e-3f);
    AiEngine weak, strong; ShopPerformanceCar w = invented(.18f), s = invented(.3f);
    if (rival_engine_build(&weak, &w) && rival_engine_build(&strong, &s)) {
        float tw = 0, ts = 0; for (int k = 0; k < 8; k++) { tw += AI_ENGINE_STEP / weak.accel[k]; ts += AI_ENGINE_STEP / strong.accel[k]; }
        assert(ts < tw && strong.top >= weak.top);
        printf("  invented cars: 0-72 km/h in %.1f and %.1f s\n", tw, ts);
    } else { puts("FAIL: the invented car does not drive"); return 1; }
    {   /* when a rival opens its bottle: a full one, on a straight with speed to gain, not far ahead of the player */
        Nitrous n; nitrous_fill(&n, 6);
        const int late = 60 * 60;
        assert(ai_nitrous_wanted(&n, 0, late, 30, 60, 0, 0, 3000) && ai_nitrous_wanted(&n, 0, late, 30, INFINITY, 0, NAN, NAN));
        assert(!ai_nitrous_wanted(&n, 0, late, 30, 38, 0, 0, 3000) && !ai_nitrous_wanted(&n, 0, late, 30, 60, .2f, 0, 3000));
        assert(!ai_nitrous_wanted(&n, 0, late, 30, 60, 0, 80, 3000) && !ai_nitrous_wanted(&n, 0, late, 5, 60, 0, 0, 3000));
        assert(!ai_nitrous_wanted(&n, 0, 60, 30, 60, 0, 0, 3000));
        n.left = 2; assert(!ai_nitrous_wanted(&n, 0, late, 30, 60, 0, 0, 3000) && ai_nitrous_wanted(&n, 0, late, 30, 60, 0, 0, 300));
        n.active = 1; assert(ai_nitrous_wanted(&n, 0, late, 30, 60, .2f, 0, 3000) && !ai_nitrous_wanted(&n, 0, late, 30, 31, 0, 0, 3000));
        nitrous_fill(&n, 0); assert(!ai_nitrous_wanted(&n, 0, late, 30, 60, 0, 0, 300));
        AiCar c = { .engine = e, .boosted = e }; c.boosted.top = 60; c.nos.active = 1;
        assert(fabsf(ai_car_top_speed(&c) * PHYS_TICKRATE - 60) < 1e-3f);
    }
    if (argc > 1) {   /* the player's own files */
        char path[1024]; snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", argv[1]);
        FILE *f = fopen(path, "rb"); if (!f) { puts("SKIP: no game data"); return 0; }
        fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); unsigned char *d = malloc((size_t)n);
        assert(d && fread(d, 1, (size_t)n, f) == (size_t)n); fclose(f);
        static ShopPriceBook b; shop_price_book(d, n, &b);
        static const char *const cars[] = { "240SX", "PEUGOT", "SUPRA", "SENTRA", "HUMMER" };
        for (int i = 0; i < 5; i++) {
            float last = 99;
            for (int tier = 0; tier < 4; tier += 3) {
                static ShopPerformanceSource src; ShopPerformanceCar fit; int level[SHOP_PERF_CATS]; AiEngine r;
                for (int c = 0; c < SHOP_PERF_CATS; c++) level[c] = tier;
                assert(shop_performance_source(&src, d, n, cars[i]) && shop_performance_read(&src, &b, level, 1, &fit) && rival_engine_build(&r, &fit));
                float t = 0; for (int k = 0; k < 11; k++) t += AI_ENGINE_STEP / r.accel[k];
                printf("  %s level %d: 0-100 km/h in %.1f s, top %.0f km/h, bottle %.1f s\n", cars[i], tier, t, r.top * 3.6f, fit.nitrous_capacity);
                assert(t > 2 && t < 20 && t < last && r.top > 35); last = t;
                if (tier) {
                    AiEngine flow; float quick = 0; assert(rival_engine_run(&flow, &fit, 1));
                    for (int k = 0; k < 11; k++) quick += AI_ENGINE_STEP / flow.accel[k];
                    printf("    with nitrous: %.1f s, top %.0f km/h\n", quick, flow.top * 3.6f);
                    assert(quick < t && flow.top >= r.top);
                }
                assert(tier ? fabsf(fit.nitrous_capacity - 6) < .01f && fit.nitrous_stage == 3 : fit.nitrous_capacity == 0);
            }
        }
        /* A rival leaves the line as the player does in the same car. The Corolla's weak engine once stalled in this run. */
        static const char *const both[] = { "COROLLA", "MIATA", "SUPRA", "350Z", "HUMMER" };
        for (int i = 0; i < 5; i++) {
            static ShopPerformanceSource src; static Stage1Drive s; ShopPerformanceCar fit; int stock[SHOP_PERF_CATS] = {0}; AiEngine r;
            assert(shop_performance_source(&src, d, n, both[i]) && shop_performance_read(&src, &b, stock, 1, &fit) && rival_engine_build(&r, &fit));
            assert(!stage1_drive_init(&s, &fit.drive, &fit.resistance, 0) && !stage3_drive_brakes(&s, &fit.brakes, 0, 0) &&
                !stage4_drive_lateral(&s, &fit.lateral, 1 / lat_inertia(fit.drive.mass, fit.lateral.dimensions), 0) &&
                !stage5_drive_contacts(&s, &fit.contacts, rival_engine_road, NULL) && !stage5_drive_body(&s, &fit.body, 1, 0, 0));
            float pos[3] = {0}, vel[2] = {0}, heading = 0, speed = 0, rival = 0, player = 0; PhysRideState ride; memset(&ride, 0, sizeof ride);
            s.session.phase = DRIVE_SESSION_ACTIVE; ride.contact_mask = 15;
            for (int k = -PHYS_TICKRATE; k < 30 * PHYS_TICKRATE && !(player > 0); k++) {
                stage1_drive_step(&s, pos, vel, &heading, &speed, k < 0 ? 0 : 1, 0, 0, &PHYS_SURF_ROAD, NULL, &ride);
                if (speed * PHYS_TICKRATE >= 11 * AI_ENGINE_STEP) player = (float)(k + 1) / PHYS_TICKRATE;
            }
            for (int k = 0; k < 11; k++) rival += AI_ENGINE_STEP / r.accel[k];
            printf("  %s to 99 km/h: player %.2f s, rival %.2f s\n", both[i], player, rival);
            assert(player > 0 && fabsf(rival - player) < .08f * player);
        }
        free(d);
    }
    puts("rival-engine-test: ok");
    return 0;
}
