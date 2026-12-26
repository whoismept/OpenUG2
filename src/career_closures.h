#ifndef OPENUG2_CAREER_CLOSURES_H
#define OPENUG2_CAREER_CLOSURES_H

/* Project policy: use the named stage group during career free roam.
 * Stage five and play outside a career leave the city open. */
static inline int career_closure_event(int active, int race, int stage) {
    return active && race < 0 && stage >= 0 && stage <= 4 ? -2 - stage : -1;
}
#endif
