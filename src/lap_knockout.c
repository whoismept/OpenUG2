#include "lap_knockout.h"
#include <math.h>
#include <string.h>

int lap_knockout_init(LapKnockout *r, int count) {
    if (!r) return 0;
    memset(r, 0, sizeof *r);
    if (count < 2 || count > LAP_KNOCKOUT_MAX_CARS) return 0;
    r->count = r->remaining = count;
    for (int k = 0; k < count; k++) r->alive[k] = 1;
    return 1;
}
int lap_knockout_lap(LapKnockout *r, int lap, const float *progress) {
    if (!r || !progress || r->count < 2 || r->count > LAP_KNOCKOUT_MAX_CARS ||
        r->remaining <= 1 || lap <= r->last_lap) return -1;
    int last = -1;
    for (int k = 0; k < r->count; k++) if (r->alive[k]) {
        if (!isfinite(progress[k]) || progress[k] < 0) return -1;
        if (last < 0 || progress[k] <= progress[last]) last = k;
    }
    if (last < 0) return -1;
    r->last_lap = lap;
    r->alive[last] = 0;
    r->place[last] = r->remaining--;
    if (r->remaining == 1)
        for (int k = 0; k < r->count; k++) if (r->alive[k]) r->place[k] = 1;
    return last;
}
int lap_knockout_place(const LapKnockout *r, int entrant, const float *progress) {
    if (!r || !progress || entrant < 0 || entrant >= r->count ||
        r->count > LAP_KNOCKOUT_MAX_CARS) return 0;
    if (r->place[entrant]) return r->place[entrant];
    int place = 1;
    for (int k = 0; k < r->count; k++) if (r->alive[k] &&
        (progress[k] > progress[entrant] ||
         (progress[k] == progress[entrant] && k < entrant))) place++;
    return place;
}
