#ifndef HOST_COUNTDOWN_INTRO_H
#define HOST_COUNTDOWN_INTRO_H
#include "race_intro.h"
#include "world.h"
typedef struct {
    RaceIntro *intro;
    const int *ai_race;
    const WRace *race;
} HostCountdownIntro;
static inline int host_countdown_intro_hold(void *user, int eligible) {
    HostCountdownIntro *c = user;
    race_intro_retain(c->intro, eligible && *c->ai_race && c->race->active);
    return race_intro_step(c->intro);
}
#endif
