#ifndef OPENUG2_POSTRACE_RETURN_POLICY_H
#define OPENUG2_POSTRACE_RETURN_POLICY_H
#include "postrace.h"
typedef struct PostRaceReturnPolicy {
    PostRace **postrace; const char *root; int enabled; const PostRaceInfo *info; const int *paused;
} PostRaceReturnPolicy;
static inline int postrace_return_blocked(void *user) {
    PostRaceReturnPolicy *p=user;
    return *p->paused || pr_hold(p->postrace,p->root,p->enabled,p->info);
}
#endif
