/* Split times: how far ahead or behind the player is at each part of a lap, against what the Split Time option names.
   Pure; tools/split_times_test.c drives it. PROVENANCE[HUD-20]. */
#ifndef OPENUG2_SPLIT_TIMES_H
#define OPENUG2_SPLIT_TIMES_H
#include <math.h>
#include <string.h>

enum { SPLIT_LEADER, SPLIT_RECORD, SPLIT_BEST, SPLIT_LAST, SPLIT_OFF };   /* as the profile stores it */
#define SPLIT_CARS 8
#define SPLIT_PARTS 3        /* choice: a lap's; a course driven once has twice as many */
#define SPLIT_MARKS 128
typedef struct {
    int parts, passed[SPLIT_CARS], waiting;     /* waiting: the mark the player led at, + 1 */
    float at[SPLIT_CARS][SPLIT_MARKS];          /* race time at each mark */
    float lap_start, best[2 * SPLIT_PARTS], last[2 * SPLIT_PARTS], best_lap; int laps;
} SplitTimes;

static inline void split_start(SplitTimes *s, int laps) {
    memset(s, 0, sizeof *s);
    s->parts = laps > 1 ? SPLIT_PARTS : 2 * SPLIT_PARTS;
}
/* One tick. `done[k]`: laps driven, with the part of the present one; the player first, below 0 for a car that is out.
 * `record`: the course's best lap in seconds, 0 without. Returns 1 when there is a split to show: seconds behind, or
 * less than 0 ahead. */
static inline int split_step(SplitTimes *s, int against, const float *done, int cars, float now, float record, float *gap) {
    int show = 0;
    if (cars > SPLIT_CARS) cars = SPLIT_CARS;
    if (s->parts < 1) return 0;
    for (int k = cars - 1; k >= 0; k--) {        /* the player last: the others' times are in by then */
        while (s->passed[k] < SPLIT_MARKS && done[k] * (float)s->parts >= (float)(s->passed[k] + 1) - 1e-4f) {
            int mark = s->passed[k]++, part = mark % s->parts;
            s->at[k][mark] = now;
            if (k) {
                if (against == SPLIT_LEADER && s->waiting == mark + 1) { *gap = s->at[0][mark] - now; s->waiting = 0; show = 1; }
                continue;
            }
            float lap = now - s->lap_start, first = INFINITY;
            show = 0; s->waiting = 0;
            if (against == SPLIT_LEADER) {
                for (int j = 1; j < cars; j++) if (s->passed[j] > mark) first = fminf(first, s->at[j][mark]);
                if (isfinite(first)) { *gap = now - first; show = 1; }
                else if (cars > 1) s->waiting = mark + 1;
            } else if (against == SPLIT_RECORD) { if (part == s->parts - 1 && record > 0) { *gap = lap - record; show = 1; } }
            else if (against == SPLIT_BEST || against == SPLIT_LAST) {
                if (s->laps) { *gap = lap - (against == SPLIT_BEST ? s->best : s->last)[part]; show = 1; }
            }
            s->last[part] = lap;                  /* the parts still ahead keep the last lap's time until they are driven */
            if (part == s->parts - 1) {
                if (!s->laps || lap < s->best_lap) { memcpy(s->best, s->last, sizeof s->best); s->best_lap = lap; }
                s->laps++; s->lap_start = now;
            }
        }
    }
    return show;
}
#endif
