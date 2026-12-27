#ifndef OPENUG2_HOST_ACTOR_PRESENCE_H
#define OPENUG2_HOST_ACTOR_PRESENCE_H
#include "ai.h"
typedef struct HostActorPresence {
    int (*livefn)(const void *, int, int, int, const AiTraffic *);
    const void *live_user;
    int (*recordedfn)(const void *, int, int);
    const void *recorded_user;
    int freeze_live_visibility;
} HostActorPresence;
static inline int host_draw_actor_present(const HostActorPresence *p, int k, int racing, int racers, const AiTraffic *routes) {
    int live = p->livefn ? p->livefn(p->live_user, k, racing, racers, routes) : ai_actor_present(k, racing, racers, routes);
    return p->recordedfn ? p->recordedfn(p->recorded_user, k, live) : live;
}
#endif
