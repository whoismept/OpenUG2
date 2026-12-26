/* Exercise the menu and the same Free Run transition used by the host. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "main_menu.h"
#include "free_run.h"
#include "career.h"
#include "player_motion.h"
#include "rhi.h"

RhiResult rhi_cmd_clear_main(const float color[4], float depth) {
    (void)color; (void)depth; assert(!"headless menu drew a frame"); return RHI_OK;
}
static MmAction tick(MainMenu *m) { return main_menu_update(m, .2f); }
static void key(MainMenu *m, int k) { main_menu_key(m, k); }
static void menu_test(void) {
    MmTrack tracks[6] = {{4001,1,1000,1,1,0,{""}},{4002,2,1000,1,1,0,{""}},
                         {4003,5,1000,1,1,0,{""}},{4004,3,1000,1,1,0,{""}},
                         {4005,4,1000,1,1,0,{""}},{4006,6,1000,1,1,0,{""}}};
    MmCar car = { .name = "CAR" };
    for (int mode = 0; mode < 6; mode++) {
        MainMenu *m = main_menu_create("build/scratch/no-menu-assets"); assert(m);
        MmRace race = {0}; main_menu_set_race(m, &race);
        main_menu_set_quick_race(m, tracks, 6, &car, 1, 0);
        main_menu_open(m, MM_MAIN, 0);
        key(m, MM_RIGHT); key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_QR_MODE);
        for (int i = 0; i < mode; i++) key(m, MM_RIGHT);
        key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_QR_MODE_OPT);
        key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_QR_TRACK);
        key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_QR_TRACK_OPT);
        key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_QR_CAR);
        key(m, MM_ACCEPT); assert(tick(m) == MM_QUICK_RACE);
        assert(main_menu_track(m) == 4001 + mode && !main_menu_is_open(m));
        main_menu_destroy(m);
    }
    for (int saved = 0; saved < 2; saved++) {
        MainMenu *m = main_menu_create("build/scratch/no-menu-assets"); assert(m);
        main_menu_set_quick_race(m, tracks, 6, &car, 1, 0); main_menu_open(m, MM_MAIN, saved);
        key(m, MM_RIGHT); key(m, MM_ACCEPT);
        for (int i = 0; i < 6; i++) key(m, MM_RIGHT);
        key(m, MM_ACCEPT); assert(tick(m) == MM_FREE_RUN);
        main_menu_free_run_result(m, 1); main_menu_destroy(m);
    }
    MainMenu *m = main_menu_create("build/scratch/no-menu-assets"); assert(m);
    main_menu_open(m, MM_MAIN, 0); key(m, MM_RIGHT); key(m, MM_ACCEPT);
    assert(main_menu_screen(m) == MM_QR_MODE); key(m, MM_ACCEPT);
    assert(tick(m) == MM_FREE_RUN && main_menu_is_open(m));
    key(m, MM_BACK); assert(main_menu_screen(m) == MM_QR_MODE && tick(m) == MM_NONE);
    main_menu_free_run_result(m, 0); key(m, MM_ACCEPT); assert(tick(m) == MM_FREE_RUN);
    main_menu_free_run_result(m, 1); assert(!main_menu_is_open(m));
    main_menu_open(m, MM_MAIN, 0); key(m, MM_RIGHT); key(m, MM_ACCEPT); key(m, MM_ACCEPT);
    assert(tick(m) == MM_FREE_RUN); main_menu_destroy(m);
}
static void selected_car_test(void) {
    MmTrack track = {4001, 1, 1000, 1, 1, 0, {""}};
    MmCar cars[2] = {{ .name = "FIRST", .career = 1, .custom = 1 },
                     { .name = "SECOND", .career = 1, .custom = 1 }};
    MainMenu *m = main_menu_create("build/scratch/no-menu-assets"); assert(m);
    main_menu_set_quick_race(m, &track, 1, cars, 2, 0);
    main_menu_open(m, MM_MAIN, 0);
    key(m, MM_RIGHT); key(m, MM_ACCEPT); key(m, MM_ACCEPT);
    key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_QR_CAR);
    key(m, MM_RIGHT); assert(main_menu_quick_car(m) == 1);
    for (int i = 0; i < MM_CAR_FILTERS; i++) {
        int filter = main_menu_car_filter(m);
        assert(main_menu_quick_car_filter(m) == filter);
        key(m, MM_DOWN);
    }
    key(m, MM_BACK); key(m, MM_BACK);
    assert(main_menu_screen(m) == MM_QR_MODE);
    assert(main_menu_quick_car(m) == 1);
    assert(main_menu_quick_car_filter(m) == MM_CARS_MINE);
    main_menu_destroy(m);
}
static void flow_test(int career_enabled) {
    Career career, before; career_new(&career);
    if (career_enabled) {
        career.money = 4123;
        assert(career_grant(&career, "CEV/TEST"));
        assert(career_grant(&career, "CAR/TEST"));
        assert(career_save(&career, "build/scratch/free-run-career.sav"));
        career_new(&career); assert(career_load(&career, "build/scratch/free-run-career.sav") > 0);
    }
    before = career;
    float pos[3] = {1,2,3}; FreeRun f = {0}; int enabled = career_enabled;
    free_run_begin(&f, 4, 2, 7, MM_CARS_CAREER, &enabled, pos, 1.25f); assert(!enabled);
    assert(free_run_waiting(&f));
    assert(free_run_step(&f, 2, 8, -1, 7, 0, 1) == FR_NONE);
    assert(free_run_step(&f, 2, 7, -1, -1, 1, 1) == FR_NONE);
    assert(free_run_step(&f, 2, 7, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 2, 7, 4, -1, 0, 1) == FR_NONE);
    assert(free_run_step(&f, 4, 7, -1, -1, 0, 1) == FR_ENTER);
    assert(!free_run_waiting(&f));
    World w; memset(&w, 0, sizeof w); char open[2] = {0,0}; int adj[3] = {0,0,0};
    w.city.navopen = open; w.city.adjstart = adj; w.city.nnav = 2;
    w.city.race.active = 1; w.city.mode = MODE_RACE_EVENT; w.city.active_ev = 0;
    int ai = 1, prepare = 1, state = 0, timer = 99, ready = 1, reset = 0;
    float speed = 42, vel[2] = {3,4};
    World invalid; memset(&invalid, 0, sizeof invalid);
    assert(!free_run_enter(&invalid, &ai, &prepare, &state, &timer, &speed, vel, &ready, &reset));
    assert(ai && prepare && !state && timer == 99);
    assert(free_run_enter(&w, &ai, &prepare, &state, &timer, &speed, vel, &ready, &reset));
    assert(!w.city.race.active && w.city.mode == MODE_FREEROAM && w.city.active_ev == -1);
    assert(open[0] && open[1] && !ai && !prepare && state == 1 && !timer && !speed && !vel[0] && !vel[1] && !ready && reset);
    assert(free_run_enter(&w, &ai, &prepare, &state, &timer, &speed, vel, &ready, &reset));
    assert(!memcmp(&career, &before, sizeof career));
    free_run_return(&f); assert(free_run_waiting(&f));
    assert(free_run_step(&f, 4, 7, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 2, 7, -1, -1, 0, 1) == FR_RETURNED);
    free_run_restore_career(&f, &enabled); assert(enabled == career_enabled);
    assert(!free_run_waiting(&f));
    assert(!memcmp(&career, &before, sizeof career) && f.home_pos[2] == 3 && f.home_heading == 1.25f);
}
static void failures_test(void) {
    FreeRun f = {0}; int career = 1; float pos[3] = {0};
    World w; memset(&w, 0, sizeof w); char open[1] = {0}; int adj[2] = {0,0};
    w.city.navopen = open; w.city.adjstart = adj; w.city.nnav = 1; w.city.race.active = 1;
    int ai = 1, prep = 1, state = 0, timer = 2, ready = 1, reset = 0; float speed = 1, vel[2] = {1,1};
    free_run_stop(&w, &ai, &prep, &state, &timer, &speed, vel, &ready, &reset);
    assert(!w.city.race.active && !ai && !prep && state == 1 && !timer);
    free_run_begin(&f, -1, 2, 3, MM_CARS_CAREER, &career, pos, 0);
    assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_FAILED && !career);
    free_run_return(&f); assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_RETURNED);
    free_run_restore_career(&f, &career); assert(career);
    free_run_begin(&f, 4, 2, 3, MM_CARS_CAREER, &career, pos, 0);
    assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_FAILED);
    free_run_return(&f); assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_RETURNED);
    free_run_restore_career(&f, &career); assert(career);
    free_run_begin(&f, 4, 2, 3, MM_CARS_CAREER, &career, pos, 0);
    assert(free_run_step(&f, 2, 8, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 4, 8, -1, -1, 0, 1) == FR_SWITCH_CAR);
    assert(free_run_step(&f, 4, 8, -1, -1, 0, 1) == FR_FAILED);
    free_run_return(&f); assert(free_run_step(&f, 4, 8, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 4, 8, -1, -1, 0, 1) == FR_RETURN_FAILED);
    free_run_restore_career(&f, &career); assert(!career && f.state == FR_RECOVERY && f.home_track == 2 && f.car == 3);
    assert(free_run_waiting(&f));
    assert(free_run_step(&f, 4, 8, -1, -1, 0, 1) == FR_NONE);
    free_run_return(&f); assert(free_run_step(&f, 4, 8, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 2, 8, -1, -1, 0, 1) == FR_SWITCH_CAR);
    assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_RETURNED);
    free_run_restore_career(&f, &career); assert(career);
    free_run_begin(&f, 4, 2, 3, MM_CARS_CAREER, &career, pos, 0);
    assert(free_run_step(&f, 2, 8, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 4, 8, -1, -1, 0, 1) == FR_SWITCH_CAR);
    assert(free_run_step(&f, 4, 8, -1, 3, 0, 1) == FR_NONE);
    assert(free_run_step(&f, 4, 3, -1, -1, 1, 1) == FR_NONE);
    assert(free_run_step(&f, 4, 3, -1, -1, 0, 1) == FR_ENTER);
    free_run_return(&f); assert(free_run_step(&f, 4, 3, -1, -1, 0, 1) == FR_SWITCH_TRACK);
    assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_RETURNED);
    free_run_restore_career(&f, &career); assert(career);
    free_run_begin(&f, 4, 2, -1, MM_CARS_CAREER, &career, pos, 0);
    assert(free_run_step(&f, 2, 3, -1, -1, 0, 0) == FR_FAILED);
}
static void selected_setup_test(void) {
    int indices[] = {7, 3}, enabled = 1; float pos[3] = {0};
    for (int filter = 0; filter < MM_CAR_FILTERS; filter++) {
        FreeRun f = {0};
        int chosen = free_run_selected_car(indices, 2, 1, 7);
        assert(chosen == 3 && free_run_selected_car(indices, 2, -1, 7) == 7);
        free_run_begin(&f, 4, 2, chosen, filter, &enabled, pos, 0);
        assert(f.car == 3 && f.car_filter == filter);
        assert(free_run_step(&f, 2, 7, -1, 3, 0, 1) == FR_NONE);
        assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_SWITCH_TRACK);
        assert(free_run_step(&f, 4, 3, -1, -1, 0, 1) == FR_ENTER);
        free_run_return(&f);
        assert(free_run_step(&f, 4, 3, -1, -1, 0, 1) == FR_SWITCH_TRACK);
        assert(free_run_step(&f, 2, 3, -1, -1, 0, 1) == FR_RETURNED);
        assert(f.car == 3 && f.car_filter == filter);
        free_run_restore_career(&f, &enabled);
    }
}
static void scheduled_frame_test(void) {
    PlayerMotion motion = {0};
    int placed = 0, steps = 2, advanced = 0;
    assert(player_motion_tick(&motion, 1, 0, 0)); /* an old drive is coasting */
    free_run_hold_frame(&placed, &steps);
    for (int i = 0; i < steps; i++) advanced++;
    assert(!advanced && !player_motion_tick(&motion, 1, placed, 0));
    assert(!player_motion_tick(&motion, 1, 0, 0));
    assert(player_motion_tick(&motion, 1, 0, 1)); /* ordinary first pedal */
}
int main(void) { menu_test(); selected_car_test(); flow_test(0); flow_test(1); failures_test(); selected_setup_test(); scheduled_frame_test(); puts("Free Run menu and host transitions: ok"); return 0; }
