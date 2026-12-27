#ifndef LAP_KNOCKOUT_HOST_H
#define LAP_KNOCKOUT_HOST_H
#include "lap_knockout.h"
#include "ai.h"
#include "world.h"

/* A fresh field owns its state. Non-Circuit launches clear any earlier KO. */
static inline void lap_knockout_prepare(LapKnockout *ko, int enabled,
        WRace *player, AiRace *drivers, int rivals) {
    *ko = (LapKnockout){0};
    if (!enabled || player->kind != N2_RACE_CIRCUIT ||
        !lap_knockout_init(ko, rivals + 1)) return;
    player->maxlaps = rivals;
    for (int k = 0; k < rivals; k++) drivers[k].progress.maxlaps = rivals;
}
static inline int lap_knockout_actor_present(const LapKnockout *ko,
        int k, int racing, int racers, const AiTraffic *routes) {
    if (racing && ko->count && k >= 0 && k < racers && !ko->alive[k + 1]) return 0;
    return ai_actor_present(k, racing, racers, routes);
}
static inline void lap_knockout_sample(const LapKnockout *ko, const WRace *player,
        const float pos[3], const AiCar *cars, const AiRace *drivers, float *progress) {
    progress[0] = world_race_progress_value(player, pos[0], pos[1]);
    for (int k = 1; k < ko->count; k++)
        progress[k] = world_race_progress_value(&drivers[k-1].progress,
                                               cars[k-1].pos[0], cars[k-1].pos[1]);
}
/* Called after the whole field's progress update, before ordinary finish logic. */
static inline int lap_knockout_step(LapKnockout *ko, WRace *player,
        const float pos[3], AiCar *cars, AiRace *drivers) {
    if (!ko->count) return 0;
    int lap = 0;
    float progress[LAP_KNOCKOUT_MAX_CARS];
    lap_knockout_sample(ko, player, pos, cars, drivers, progress);
    for (int k = 0; k < ko->count; k++) if (ko->alive[k]) {
        const WRace *r = k ? &drivers[k-1].progress : player;
        int completed = r->finished ? r->maxlaps : r->lap - 1;
        if (completed > lap) lap = completed;
    }
    int gone = lap_knockout_lap(ko, lap, progress);
    if (gone > 0) {
        AiRace *d = &drivers[gone-1]; AiCar *c = &cars[gone-1];
        d->eliminated = 1;
        c->spd = c->vel[0] = c->vel[1] = c->target_speed = 0;
        c->braking = 1;
    }
    if (!ko->alive[0] || ko->remaining == 1) {
        player->finished = 1;
        player->failed = ko->alive[0] ? 0 : LAP_KNOCKOUT_FAILED;
        return ko->place[0];
    }
    return 0;
}
#endif
