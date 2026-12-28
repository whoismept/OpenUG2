/* finish-roll-test: the car after the finish line (src/finish_roll.h) on an invented straight and a loop. No game data. */
#include <assert.h>
#include <stdio.h>
#include "../src/finish_roll.h"

int main(void) {
    float straight[] = { 0,0, 100,0, 200,0, 300,0, 400,0 }, ring[2 * 41];
    for (int k = 0; k <= 40; k++) { float a = 6.2831853f * (float)(k % 40) / 40; ring[2*k] = 150 * sinf(a); ring[2*k+1] = 150 - 150 * cosf(a); }
    N2Path open = { .xy = straight, .n = 5 }, loop = { .xy = ring, .n = 41 };
    for (int way = 0; way < 2; way++) {
        const N2Path *path = way ? &loop : &open;
        FinishRoll r = {0}; float pos[3] = { way ? 0 : 50, 3, 0 }, heading = 0, v = 50, aim[2]; int ticks = 0, aimed = 0;
        for (; ticks < 60 * 20 && !r.stopped; ticks++) {
            assert(finish_roll_active(&r, 1));
            finish_roll_step(&r, path, pos, heading, v, 20, 1 / PHYS_TICKRATE);
            assert(r.joined == 1);
            if (ticks < 60) assert(r.pedal == 0);                         /* first it coasts */
            if (finish_roll_aim(&r, pos, v / PHYS_TICKRATE, aim)) {
                aimed++; float want = atan2f(aim[1] - pos[1], aim[0] - pos[0]);
                heading += .15f * atan2f(sinf(want - heading), cosf(want - heading));
            }
            if (r.pedal < 0) v = fmaxf(0, v - 7 / PHYS_TICKRATE);
            pos[0] += cosf(heading) * v / PHYS_TICKRATE; pos[1] += sinf(heading) * v / PHYS_TICKRATE;
        }
        assert(r.stopped && r.pedal == 0 && aimed > 100);
        if (way) assert(fabsf(hypotf(pos[0], pos[1] - 150) - 147) < 1.5f);   /* still 3 m inside the ring */
        else assert(fabsf(pos[1] - 3) < .3f && pos[0] < 400);
        assert(!finish_roll_active(&r, 0) && !r.stopped && r.seconds == 0);   /* the next race starts clean */
    }
    FinishRoll lost = {0}; float far[3] = { 200, 500, 0 }, aim[2];
    finish_roll_active(&lost, 1); finish_roll_step(&lost, &open, far, 1, 30, 12, 1 / PHYS_TICKRATE);
    assert(!finish_roll_aim(&lost, far, .5f, aim));                       /* no road near: straight on */
    puts("finish-roll-test: ok");
    return 0;
}
