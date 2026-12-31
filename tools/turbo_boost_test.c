/* The live pressure and both dial scales. */
#include <assert.h>
#include <stdio.h>
#include "turbo_boost.h"
#include "turbo_state.h"
#define NEAR(got, want) assert(fabsf((got) - (want)) < 1e-4f)
static void tick(TurboBoost *b, float rpm, float throttle, int limiter) {
    turbo_tick(b, 1 / 60.f, rpm, throttle, limiter, 800, 7000);
}
int main(void) {
    TurboBoost b;
    turbo_init(&b, 0); tick(&b, 5000, 1, 0); tick(&b, 5000, 1, 0);
    assert(b.boost == 0 && b.state == 0);
    turbo_init(&b, .1f);
    tick(&b, 2350, 0, 0); NEAR(b.boost, -.0657895f); tick(&b, 7000, 0, 0); NEAR(b.boost, -.1315789f);
    tick(&b, 7000, 1, 0); assert(b.state == 1); NEAR(b.boost, -.1315789f);
    for (int i = 0; i < 60; i++) tick(&b, 7000, 1, 0);
    NEAR(b.boost, .1f / .19f);
    tick(&b, 7000, 0, 1); assert(b.state == 1); NEAR(b.boost, .1f / .19f);
    tick(&b, 5000, 0, 0); assert(b.state == 2); NEAR(b.lift, .1f / .19f);
    tick(&b, 5000, 0, 0); NEAR(b.boost, -.263158f);
    tick(&b, 5000, 0, 0); tick(&b, 5000, 0, 0); tick(&b, 5000, 0, 0); NEAR(b.boost, .063194f);
    for (int i = 0; i < 12; i++) tick(&b, 5000, 0, 0);
    assert(b.state == 0); tick(&b, 5000, 0, 0); NEAR(b.boost, -.1315789f);

    /* Stock Lancer: M = .085, zero, vacuum and full pressure. */
    turbo_init(&b, .085f); NEAR(b.boost, 0);
    NEAR(turbo_needle_degrees(b.boost, 1, 0), -76); NEAR(turbo_needle_degrees(b.boost, 1, 1), 127);
    tick(&b, 7000, 0, 0); NEAR(b.boost, -(.085f / .19f) * .25f);
    NEAR(turbo_needle_degrees(b.boost, 1, 0), -89.19737f);
    NEAR(turbo_needle_degrees(b.boost, 1, 1), 130.4671f);
    tick(&b, 7000, 1, 0);
    for (int i = 0; i < 60; i++) tick(&b, 7000, 1, 0);
    NEAR(b.boost, .085f / .19f);
    NEAR(turbo_needle_degrees(b.boost, 1, 0), -23.21053f);
    NEAR(turbo_needle_degrees(b.boost, 1, 1), 113.13158f);

    /* The other drivetrain keeps the existing scale, including its clamps. */
    const float legacy[] = {-100, -9, -5, 0, 15, 30, 100};
    for (unsigned i = 0; i < sizeof legacy / sizeof legacy[0]; i++) {
        NEAR(turbo_needle_degrees(legacy[i], 0, 0), turbo_dial_degrees(legacy[i]));
        NEAR(turbo_needle_degrees(legacy[i], 0, 1), turbo_drag_degrees(legacy[i]));
    }
    NEAR(turbo_needle_degrees(turbo_reading(1, 0, 1, 1), 0, 0), -30);
    NEAR(turbo_needle_degrees(turbo_reading(1, 0, 1, 1), 0, 1), 110.75f);
    puts("turbo-boost-test: ok"); return 0;
}
