/* split-times-test: gaps at the parts of a lap against the leader, the record, the best and the last lap. */
#include <assert.h>
#include <stdio.h>
#include "split_times.h"
static int near(float a, float b) { return fabsf(a - b) < .05f; }
/* The player laps in `lap[i]` seconds, the rival always in 30. Collects the splits. */
static int drive(int against, const float *lap, int laps, float record, float *out) {
    SplitTimes s; split_start(&s, laps); int n = 0, at = 0; float base = 0;
    for (int t = 1; t < 60 * 200; t++) {
        float now = t / 60.f, done[2];
        while (at < laps && now >= base + lap[at]) base += lap[at++];
        done[0] = at < laps ? at + (now - base) / lap[at] : laps; done[1] = fminf(laps, now / 30);
        float gap; if (split_step(&s, against, done, 2, now, record, &gap)) out[n++] = gap;
    }
    return n;
}
int main(void) {
    float g[64]; const float slow[] = {33, 33}, quick[] = {27, 27}, mixed[] = {30, 27, 33};
    assert(drive(SPLIT_LEADER, slow, 2, 0, g) == 6 && near(g[0], 1) && near(g[2], 3) && near(g[5], 6));
    assert(drive(SPLIT_LEADER, quick, 2, 0, g) == 6 && near(g[0], -1) && near(g[5], -6));   /* told when the next car comes by */
    assert(drive(SPLIT_RECORD, mixed, 3, 29, g) == 3 && near(g[0], 1) && near(g[1], -2) && near(g[2], 4));
    assert(drive(SPLIT_RECORD, mixed, 3, 0, g) == 0 && drive(SPLIT_OFF, mixed, 3, 29, g) == 0);
    assert(drive(SPLIT_BEST, mixed, 3, 0, g) == 6 && near(g[0], -1) && near(g[2], -3) && near(g[3], 2) && near(g[5], 6));
    assert(drive(SPLIT_LAST, mixed, 3, 0, g) == 6 && near(g[2], -3) && near(g[5], 6));
    assert(drive(SPLIT_LEADER, slow, 1, 0, g) == 6);                                         /* a course driven once */
    SplitTimes s = {0}; float done[1] = {1}, gap; assert(!split_step(&s, SPLIT_LEADER, done, 1, 1, 0, &gap));
    split_start(&s, 90); done[0] = 90; split_step(&s, SPLIT_LEADER, done, 1, 1, 0, &gap); assert(s.passed[0] == SPLIT_MARKS);
    puts("split-times-test: ok"); return 0;
}
