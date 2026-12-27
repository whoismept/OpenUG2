/* The scores to beat in a downhill drift event, which the player drives alone.
 *
 * PROVENANCE[DRIFT-02]: the event record names the rivals and their skill, although none of them is on the road. How the
 * original turns that into a score is not known: points per metre by skill, with a little of each rival's own, are this
 * project's choice (a run without a mistake earns about 260 a metre). tools/drift_drive_test.c drives it. */
#ifndef OPENUG2_DRIFT_TARGETS_H
#define OPENUG2_DRIFT_TARGETS_H
#include "race_rules.h"
#include <math.h>
#include <stdint.h>

typedef struct { int n; float score[RR_MAX_CARS - 1]; } DriftTargets;

static inline float drift_target_score(float metres, float skill, uint32_t event, int rival) {
    if (!(metres > 0) || !isfinite(metres)) return 0;
    float good = fminf(1.3f, fmaxf(0, ((isfinite(skill) ? skill : .88f) - .78f) / .15f));
    uint32_t h = (event * 2654435761u) ^ ((uint32_t)(rival + 1) * 40503u); h ^= h >> 13; h *= 2246822519u; h ^= h >> 16;
    float own = .85f + .30f * (float)(h % 1001u) / 1000.0f;
    return floorf(metres * (25 + 55 * good) * own / 10) * 10;
}
/* What a rival has by the part of the course the player has done, so that the places mean something on the way. */
static inline float drift_target_now(const DriftTargets *t, int k, float done) {
    return k < 0 || k >= t->n ? 0 : t->score[k] * fminf(1, fmaxf(0, done));
}
#endif
