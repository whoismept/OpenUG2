#ifndef OPENUG2_HOST_FINISH_POLICY_H
#define OPENUG2_HOST_FINISH_POLICY_H
#include "ai.h"
#include "world.h"
typedef struct HostFinishPolicy {
    int (*can_finish)(void *); void *can_user;
    int (*rank)(void *, WRace *, AiRace *, int); void *rank_user;
    int (*override_place)(void *, int); void *override_user;
    void (*step)(void *); void *step_user;
} HostFinishPolicy;
static inline void host_finish_step(const HostFinishPolicy *p) {
    if (p->step) p->step(p->step_user);
}
static inline int host_finish_ready(const HostFinishPolicy *p) {
    return !p->can_finish || p->can_finish(p->can_user);
}
static inline int host_finish_place(const HostFinishPolicy *p, WRace *race, AiRace *drivers, int nai) {
    int place=1;
    if (p->rank) place=p->rank(p->rank_user,race,drivers,nai);
    else for(int k=0;k<nai;k++) {
        if(race->kind==N2_RACE_DRIFT) {
            const RaceDrift *d=&drivers[k].progress.drift;
            if(d->bank+d->chain>race->drift.bank)place++;
        } else if(drivers[k].progress.finished)place++;
    }
    return p->override_place ? p->override_place(p->override_user,place) : place;
}
#endif
