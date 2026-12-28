/* drag-steer-test: the lane-holding steering (src/drag_steer.h). No game data. */
#include <assert.h>
#include <stdio.h>
#include "../src/drag_steer.h"

int main(void) {
    for (float s = -1; s <= 1.001f; s += .1f) {   /* the curve undone */
        float back = lat_curve("I", drag_steer_input(s));
        assert(fabsf(back - s) < .01f || (fabsf(s) < .035f));
    }
    assert(fabsf(drag_steer(30, 0, 40, 0, 2.5f, 1)) < .01f);
    float left = drag_steer(30, 2, 40, 0, 2.5f, 1), right = drag_steer(30, -2, 40, 0, 2.5f, 1);
    assert(left > 0 && fabsf(left + right) < .01f);
    assert(drag_steer(30, 2, 40, .4f, 2.5f, 1) < left);            /* already turning that way */
    assert(drag_steer(-5, 1, 40, 0, 2.5f, 1) == 1 && drag_steer(-5, -1, 40, 0, 2.5f, 1) == -1);
    /* a car that turns as asked settles into a lane 3.5 m over, at town and at top speed */
    for (float v = 12; v < 75; v += 20) {
        float y = 0, heading = 0, yaw = 0, over = 0;
        for (int k = 0; k < 60 * 12; k++) {
            float look = fminf(45, 9 + v * .7f), dy = 3.5f - y, c = cosf(heading), s = sinf(heading);
            float steer = drag_steer(c * look + s * dy, c * dy - s * look, v, yaw, 2.5f, 1);
            float angle = lat_curve("I", steer) * lat_curve("Lk", v) * .017453293f;
            yaw += (v * tanf(angle) / 2.5f - yaw) * .12f;            /* the body follows its wheels with some lag */
            heading += yaw / 60; y += v * sinf(heading) / 60; over = fmaxf(over, y);
        }
        assert(fabsf(y - 3.5f) < .1f && fabsf(heading) < .02f && over < 4.4f);
    }
    puts("drag-steer-test: ok");
    return 0;
}
