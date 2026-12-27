#ifndef OPENUG2_HOST_CAREER_START_H
#define OPENUG2_HOST_CAREER_START_H
#include "career.h"
#include "camera.h"
typedef struct HostCareerStart {
    void (*prepare)(const void *, Career *); const void *prepare_user;
    void (*report)(int, int);
} HostCareerStart;
static inline void host_career_start(const HostCareerStart *p, Career *career, const char *file,
                                     int career_on, int writable, int *saved) {
    if (p->prepare) p->prepare(p->prepare_user,career);
    if (!career_on || (!writable && !p->report)) return;
    if (writable) cam_mkdir_parents(file);
    int ok=writable && career_save(career,file);
    if (p->report) { p->report(ok,1); *saved=ok; }
    else *saved=1;
}
#endif
