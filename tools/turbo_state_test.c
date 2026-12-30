/* turbo-state-test: who has a turbo, which recording it gets, and when it blows off. */
#include <assert.h>
#include <string.h>
#include "turbo_state.h"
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
    assert(turbo_reading(0, 0, 1, 1) == -5 && turbo_reading(0, 0, 0, 1) == -9 && turbo_reading(0, 0, 0, 0) == -5);
    assert(turbo_reading(1, 0, 1, 1) == 15 && turbo_reading(1, 3, 1, 1) == 30 && turbo_reading(2, 9, 1, 1) == 30);
    assert(turbo_dial_degrees(0) == -75 && turbo_dial_degrees(30) == 15 && turbo_dial_degrees(-30) == -165 && turbo_dial_degrees(99) == 45);
    /* the ticks measured in the drag gauge's art, from its needle's centre: degrees below level, that is 90 less from up */
    const float tick[][2] = {{0, 36.6f}, {10, 25.5f}, {20, 15.2f}, {30, 5.5f}};
    for (int i = 0; i < 4; i++) assert(fabsf(turbo_drag_degrees(tick[i][0]) - 90 - tick[i][1]) < .8f);
    puts("turbo-state-test: ok"); return 0;
}
