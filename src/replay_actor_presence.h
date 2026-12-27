#ifndef OPENUG2_REPLAY_ACTOR_PRESENCE_H
#define OPENUG2_REPLAY_ACTOR_PRESENCE_H
#include "replay_host.h"
static inline int replay_actor_present(const void *user, int k, int live) {
    return rh_present((const ReplayHost *)user, k, live);
}
#endif
