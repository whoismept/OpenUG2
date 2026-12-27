#ifndef OPENUG2_KNOCKOUT_FINISH_STEP_H
#define OPENUG2_KNOCKOUT_FINISH_STEP_H
#include "lap_knockout_host.h"
typedef struct KnockoutFinishStep {
    LapKnockout *knockout; WRace *race; const float *carpos; AiCar *cars; AiRace *drivers;
    const int *ai_race; int *state, *place, *timer;
} KnockoutFinishStep;
static inline void knockout_finish_step(void *user) {
    KnockoutFinishStep *p=user;
    if (*p->ai_race && *p->state==1 && p->race->active && p->knockout->count) {
        int place=lap_knockout_step(p->knockout,p->race,p->carpos,p->cars,p->drivers);
        if(place) { *p->place=place; *p->state=2; *p->timer=0; }
    }
}
#endif
