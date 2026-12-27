#ifndef HOST_COUNTDOWN_H
#define HOST_COUNTDOWN_H

typedef struct {
    int (*hold)(void *, int);
    void *hold_user;
    int (*ready)(void *, int *, int);
    void *ready_user;
} HostCountdown;

static inline int host_countdown_step(HostCountdown *c, int *timer, int eligible, int countdown) {
    int held = c->hold && c->hold(c->hold_user, eligible);
    if (!held) ++*timer;
    if (!eligible || held) return 0;
    return c->ready ? c->ready(c->ready_user, timer, countdown) : *timer >= countdown;
}
#endif
