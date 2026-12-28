/* fall-guard-test: a car that drops out of the world goes back to where it stood; jumps and hills do not. */
#include <assert.h>
#include <stdio.h>
#include "fall_guard.h"
int main(void) {
    FallGuard g = {0}; FallPose p; float pos[3] = {0, 0, 14}; const float dt = 1 / 60.f;
    pos[2] = -100; assert(!fall_guard_step(&g, pos, 0, 0, 1, dt, &p)); pos[2] = 14;   /* nowhere to go back to yet */
    for (int i = 0; i < 300; i++) { pos[0] = i * .5f; assert(!fall_guard_step(&g, pos, 1, 1, 0, dt, &p)); }
    float edge = pos[0];
    for (int i = 0; i < 60; i++) { pos[2] = 14 - i * .5f; assert(!fall_guard_step(&g, pos, 1, 0, 0, dt, &p)); }      /* a long drop with ground below */
    pos[2] = 7; assert(!fall_guard_step(&g, pos, 1, 0, 1, dt, &p));
    pos[2] = 5; assert(fall_guard_step(&g, pos, 1, 0, 1, dt, &p));
    assert(p.pos[2] == 14 && p.heading == 1 && p.pos[0] < edge - 29 && p.pos[0] > edge - 65);   /* one to two seconds back */
    assert(!fall_guard_step(&g, p.pos, 1, 0, 0, dt, &p));
    puts("fall-guard-test: ok"); return 0;
}
