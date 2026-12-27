#ifndef OPENUG2_SPLIT_RESULT_POLICY_H
#define OPENUG2_SPLIT_RESULT_POLICY_H
#include "local_player.h"
static inline int split_can_finish(void *user) {
    LocalPlayer *p=user; return !p->active || sv_results_done(&p->results);
}
static inline int split_override_place(void *user,int place) {
    LocalPlayer *p=user; return p->active ? p->results.place[0] : place;
}
static inline int split_results_expired(void *user,int timer,int limit) {
    LocalPlayer *p=user; return p->active ? sv_results_expired(&p->results,timer,limit) : timer>limit;
}
#endif
