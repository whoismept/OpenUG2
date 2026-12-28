/* style-host-test: the race's style awards (src/style_host.h) with invented records. No game data. */
#include <assert.h>
#include <stdio.h>
#include "../src/style_host.h"

static StyleConfig config(void) {
    StyleConfig c = {0}; c.valid = 1;
    for (int k = 0; k < STYLE_ROW_COUNT; k++) c.row[k] = (StyleRow){ .id = (unsigned char)k, .group = (unsigned char)k, .modes = 0x49, .rate = 100, .max_multiplier = 1,
        .multiplier_step = 1, .scale = 1, .crash_scale = 1, .flags = {255, 255, 0, 0} };
    for (int k = STYLE_ROW_POWER_SLIDE; k <= STYLE_ROW_REVERSE; k++) { c.row[k].timed = 1; c.row[k].rate = 120; c.row[k].minimum = 50; c.row[k].delay = .1f; c.row[k].grace = .3f; }
    c.row[STYLE_ROW_TRAFFIC_HIT].rate = -50; c.row[STYLE_ROW_TRAFFIC_HIT].minimum = -30;
    c.row[STYLE_ROW_CLEAN_SECTION].max_multiplier = 3;
    return c;
}
static StyleTick still(void) {
    return (StyleTick){ .mode = 1, .running = 1, .event = 7, .dt = 1 / 60.0f, .speed = 40, .forward = 40, .wheels = 4, .lap = 1, .laps = 3, .gate = 1, .gates = 6,
        .position = 2, .half_length = 2.2f, .half_width = .9f };
}
static void run(StyleHost *s, const StyleConfig *c, StyleTick *t, int ticks) { for (int k = 0; k < ticks; k++) { t->elapsed += t->dt; style_host_step(s, c, t, NULL, 0); } }

int main(void) {
    StyleConfig c = config(); StyleHost s = {0}; StyleTick t = still();
    run(&s, &c, &t, 120); assert(s.banked == 0 && s.serial == 0);          /* driving straight earns nothing */
    t.side = 12; run(&s, &c, &t, 60); assert(s.show_row == STYLE_ROW_POWER_SLIDE && s.show_live && s.banked == 0 && s.show_score > 50);
    t.side = 0; run(&s, &c, &t, 30); int slide = s.banked; assert(slide > 60 && slide < 90 && !s.show_live);
    t.side = 12; run(&s, &c, &t, 60); t.wall = 1; run(&s, &c, &t, 1); t.wall = 0; t.side = 0; run(&s, &c, &t, 60);
    assert(s.banked == slide);                                             /* a crash loses the running slide */
    t.wheels = 0; run(&s, &c, &t, 60); t.wheels = 4; run(&s, &c, &t, 30); assert(s.show_row == STYLE_ROW_HANG_TIME && s.banked > slide + 90);
    int before = s.banked;
    /* sections: six gates a lap, three sections; the first was touched, the next two are clean and chain */
    t.gate = 2; run(&s, &c, &t, 1); t.gate = 3; run(&s, &c, &t, 1); assert(s.banked == before);
    t.gate = 4; run(&s, &c, &t, 1); t.gate = 5; run(&s, &c, &t, 1); assert(s.show_row == STYLE_ROW_CLEAN_SECTION && s.banked == before + 100);
    t.gate = 0; run(&s, &c, &t, 1); t.gate = 1; t.lap = 2; run(&s, &c, &t, 1);
    assert(s.banked == before + 100 + 200);                                /* and the lap was not clean, nor led */
    before = s.banked; t.position = 1; run(&s, &c, &t, 30); t.lap = 3; run(&s, &c, &t, 1);
    assert(s.banked == before + 300);                                      /* led, faster, clean */
    /* traffic: a close pass counts once half a second later, a hit costs, a wide pass is nothing */
    before = s.banked;
    for (int kind = 0; kind < 3; kind++) {
        StyleNear car = { .id = kind, .ahead = 30, .left = kind == 1 ? 6 : 2.4f, .closing = 30, .half_length = 2.2f, .half_width = .9f };
        for (int k = 0; k < 120; k++) {
            t.elapsed += t.dt; car.ahead -= 30 * t.dt; t.traffic = t.vehicle = kind == 2 && k == 60;
            style_host_step(&s, &c, &t, &car, 1);
        }
        t.traffic = t.vehicle = 0;
        assert(s.banked == before + 100 - (kind == 2 ? 50 : 0)); 
    }
    /* drafting behind a rival; the bank never goes below nothing; another event starts over */
    before = s.banked; StyleNear lead = { .id = 9, .rival = 1, .ahead = 12, .draft = .9f };
    for (int k = 0; k < 90; k++) { t.elapsed += t.dt; style_host_step(&s, &c, &t, &lead, 1); }
    run(&s, &c, &t, 30); assert(s.banked > before + 100 && s.show_row == STYLE_ROW_DRAFTING);
    t.event = 8; t.elapsed = 0; run(&s, &c, &t, 1); assert(s.banked == 0 && s.event == 8);
    t.traffic = 1; run(&s, &c, &t, 1); assert(s.banked == 0);
    t.mode = 4; t.side = 12; t.traffic = 0; run(&s, &c, &t, 200); assert(s.banked == 0);   /* records of other modes do not count */
    puts("style-host-test: ok");
    return 0;
}
