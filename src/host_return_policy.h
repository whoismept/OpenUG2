#ifndef OPENUG2_HOST_RETURN_POLICY_H
#define OPENUG2_HOST_RETURN_POLICY_H
typedef struct HostReturnPolicy {
    int (*expired)(void *, int, int); void *expired_user;
    int (*blocked)(void *); void *blocked_user;
} HostReturnPolicy;
static inline int host_return_ready(const HostReturnPolicy *p, int timer, int limit) {
    int expired = p->expired ? p->expired(p->expired_user,timer,limit) : timer > limit;
    return expired && (!p->blocked || !p->blocked(p->blocked_user));
}
#endif
