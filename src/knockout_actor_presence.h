#ifndef OPENUG2_KNOCKOUT_ACTOR_PRESENCE_H
#define OPENUG2_KNOCKOUT_ACTOR_PRESENCE_H
#include "lap_knockout_host.h"
#include "host_result_caption.h"
typedef char host_knockout_failure_code_matches[((int)HOST_FAIL_KNOCKOUT == LAP_KNOCKOUT_FAILED) ? 1 : -1];
static inline int knockout_actor_present(const void *user, int k, int racing, int racers, const AiTraffic *routes) {
    return lap_knockout_actor_present((const LapKnockout *)user, k, racing, racers, routes);
}
#endif
