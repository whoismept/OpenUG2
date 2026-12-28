/* How fast a rival's own car accelerates: its engine, gearbox, weight, tyres and upgrades run flat out through the
 * drivetrain the player's car uses, once, and kept as acceleration by speed. The rivals themselves stay on the simple
 * chassis; only its thrust follows this. PROVENANCE[RACE-04]. Pure; tools/rival_engine_test.c drives it. */
#ifndef OPENUG2_RIVAL_ENGINE_H
#define OPENUG2_RIVAL_ENGINE_H
#include "ai.h"
#include "shop_performance.h"

/* The standing start on a level road, automatic shifts, to the speed it no longer passes. Returns 0 and leaves `out`
 * empty when the car's data does not drive. `nitrous`: with the bottle flowing all the way. */
static int rival_engine_run(AiEngine *out, const ShopPerformanceCar *car, int nitrous) {
    static Stage1Drive s;   /* several kilobytes of dial state */
    memset(out, 0, sizeof *out);
    if (!car || stage1_drive_init(&s, &car->drive, &car->resistance, 0)) return 0;
    if (nitrous) { s.drivetrain.tune.nitrous_stage = car->nitrous_stage; s.drivetrain.tune.nitrous_scale = car->nitrous_scale; }
    float pos[3] = {0}, vel[2] = {0}, heading = 0, speed = 0, reached[AI_ENGINE_BINS + 1] = {0};
    PhysRideState ride; memset(&ride, 0, sizeof ride); ride.contact_mask = 15;
    int bin = 0, since = 0, tick = 0;
    for (; tick < 90 * PHYS_TICKRATE && bin < AI_ENGINE_BINS && since < 6 * PHYS_TICKRATE; tick++, since++) {
        stage1_drive_step(&s, pos, vel, &heading, &speed, 1, 0, 0, &PHYS_SURF_ROAD, NULL, &ride);
        float v = speed * PHYS_TICKRATE;
        if (!isfinite(v)) return 0;
        out->top = fmaxf(out->top, v);
        while (bin < AI_ENGINE_BINS && v >= (float)(bin + 1) * AI_ENGINE_STEP) {
            reached[++bin] = (float)(tick + 1) / PHYS_TICKRATE; since = 0;
        }
    }
    /* A shift inside a bin only makes that bin slower, so no speed is ever a place to get stuck. */
    for (int k = 0; k < bin; k++)
        out->accel[k] = AI_ENGINE_STEP / fmaxf(reached[k + 1] - reached[k], 1.0f / PHYS_TICKRATE);
    out->bins = bin;
    return bin > 3;
}
static int rival_engine_build(AiEngine *out, const ShopPerformanceCar *car) { return rival_engine_run(out, car, 0); }
/* How hard it can turn, m/s^2: its tyres' peak. (The player's stock 240SX, 1.7 by its record, was measured holding 14
 * at 207 km/h without sliding.) Drivers plan their bends at .95 of the speed this gives. */
static inline float rival_engine_grip(const ShopPerformanceCar *car) {
    return 9.81f * .5f * (car->drive.mu_peak[0] + car->drive.mu_peak[1]);
}
/* The upgrade level of a career rival: stock cars in the first two stages, then one level more in each. */
static inline int rival_engine_tier(int stage) { return stage < 3 ? 0 : stage > 5 ? 3 : stage - 2; }
#endif
