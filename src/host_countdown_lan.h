#ifndef HOST_COUNTDOWN_LAN_H
#define HOST_COUNTDOWN_LAN_H
#include "lan_race.h"
static inline int host_countdown_lan_ready(void *user, int *timer, int countdown) {
    return ng_go((NetRace *)user, timer, countdown);
}
#endif
