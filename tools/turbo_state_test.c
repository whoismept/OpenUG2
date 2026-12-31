/* turbo-state-test: who has a turbo, which recording it gets, when it blows off, and what its dial reads. */
#include <assert.h>
#include <string.h>
#include "turbo_boost.h"
#include "turbo_state.h"
#define NEAR(got, want) assert(fabsf((got) - (want)) < 1e-4f)
static void tick(TurboBoost *b, float rpm, float throttle, int limiter) { turbo_tick(b, 1 / 60.f, rpm, throttle, limiter, 800, 7000); }
int main(void) {
    const float none[9] = {0}, curve[9] = {0, 0, .02f, .05f, .08f, .10f, .09f, .085f, .08f};
    assert(!turbo_fitted(none, 9) && turbo_fitted(curve, 9));
    assert(turbo_blow(none, 9, 5000, 1000, 7000, 1) == 0 && turbo_blow(curve, 9, 1000, 1000, 7000, 1) == 0);
    assert(fabsf(turbo_blow(curve, 9, 4750, 1000, 7000, 1) - 1) < 1e-4f && fabsf(turbo_blow(curve, 9, 4750, 1000, 7000, .5f) - .5f) < 1e-4f);
    assert(turbo_blow(curve, 9, 99999, 1000, 7000, 1) < .81f && turbo_blow(curve, 9, 4750, 1000, 7000, -1) == 0 && turbo_blow(curve, 9, 4750, 7000, 7000, 1) == 0);
    char n[40]; turbo_bank_name(n, sizeof n, .15f, 0, 0); assert(!strcmp(n, "TURBO_SML1_0_MB.abk"));
    turbo_bank_name(n, sizeof n, .3f, 0, 2); assert(!strcmp(n, "TURBO_MED_1_MB.abk"));
    turbo_bank_name(n, sizeof n, .5f, 0, 9); assert(!strcmp(n, "TURBO_BIG_2_MB.abk")); turbo_bank_name(n, sizeof n, .5f, 1, -1); assert(!strcmp(n, "TURBO_TRUCK_0_MB.abk"));
    TurboState t = {0}; int off = 0;
    for (int i = 0; i < 120; i++) off += turbo_step(&t, 1, 1, 1 / 60.f);
    assert(!off && t.spin > .95f);
    for (int i = 0; i < 120; i++) off += turbo_step(&t, 0, 0, 1 / 60.f);
    assert(off == 1 && t.spin < .02f);                                         /* once for each lift */
    for (int i = 0; i < 10; i++) off += turbo_step(&t, 1, 1, 1 / 60.f);
    for (int i = 0; i < 60; i++) off += turbo_step(&t, 0, 0, 1 / 60.f);
    assert(off == 1);                                                          /* a short stab does not fill the pipe */
    TurboBoost b; turbo_init(&b, 0); tick(&b, 5000, 1, 0); tick(&b, 5000, 1, 0); assert(b.boost == 0 && b.state == 0);
    turbo_init(&b, .1f);
    tick(&b, 2350, 0, 0); NEAR(b.boost, -.0657895f); tick(&b, 7000, 0, 0); NEAR(b.boost, -.1315789f);
    tick(&b, 7000, 1, 0); assert(b.state == 1); NEAR(b.boost, -.1315789f);       /* the first step only opens it */
    for (int i = 0; i < 60; i++) tick(&b, 7000, 1, 0);
    NEAR(b.boost, .1f / .19f);
    tick(&b, 7000, 0, 1); assert(b.state == 1); NEAR(b.boost, .1f / .19f);       /* the limiter holds it */
    tick(&b, 5000, 0, 0); assert(b.state == 2); NEAR(b.lift, .1f / .19f);
    tick(&b, 5000, 0, 0); NEAR(b.boost, -.263158f);                              /* it falls past the vacuum, then rings */
    tick(&b, 5000, 0, 0); tick(&b, 5000, 0, 0); tick(&b, 5000, 0, 0); NEAR(b.boost, .063194f);
    for (int i = 0; i < 12; i++) tick(&b, 5000, 0, 0);
    assert(b.state == 0); tick(&b, 5000, 0, 0); NEAR(b.boost, -.1315789f);
    assert(turbo_dial_degrees(0) == -76 && fabsf(turbo_dial_degrees(.447f) + 23) < .5f && fabsf(turbo_dial_degrees(-.112f) + 89) < .5f);
    assert(turbo_drag_degrees(0) == 127 && turbo_drag_degrees(.5f) == 111.5f);
    puts("turbo-state-test: ok"); return 0;
}
