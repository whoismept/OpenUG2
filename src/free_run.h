/* Quick Race Free Run: wait for the host's transactional asset switches. */
#ifndef OPENUG2_FREE_RUN_H
#define OPENUG2_FREE_RUN_H
#include "world.h"

typedef enum { FR_OFF, FR_TRACK, FR_CAR, FR_DRIVING, FR_RETURN_TRACK, FR_RETURN_CAR, FR_RECOVERY } FrState;
typedef enum { FR_NONE, FR_SWITCH_TRACK, FR_SWITCH_CAR, FR_ENTER, FR_RETURNED, FR_FAILED, FR_RETURN_FAILED } FrAction;
typedef struct {
    FrState state;
    int target_track, home_track, car, career, requested, car_filter;
    float home_pos[3], home_heading;
} FreeRun;
static int free_run_waiting(const FreeRun *f) {
    return f->state != FR_OFF && f->state != FR_DRIVING;
}

static int free_run_selected_car(const int *cars, int count, int selected, int current) {
    return selected >= 0 && selected < count ? cars[selected] : current;
}
static void free_run_begin(FreeRun *f, int track, int home_track, int car, int filter, int *career,
                           const float pos[3], float heading) {
    f->state = FR_TRACK; f->target_track = track; f->home_track = home_track;
    f->car = car; f->car_filter = filter; f->career = *career; *career = 0; f->requested = 0;
    for (int i = 0; i < 3; i++) f->home_pos[i] = pos[i];
    f->home_heading = heading;
}
static void free_run_restore_career(const FreeRun *f, int *career) {
    if (f->state == FR_OFF) *career = f->career;
}
static void free_run_return(FreeRun *f) { f->state = FR_RETURN_TRACK; f->requested = 0; }
/* Requests arrive after the frame's physics work has been scheduled. */
static void free_run_hold_frame(int *placed, int *steps) {
    *placed = 1; *steps = 0;
}
/* Switch requests are consumed by the ordinary host. Once drained, verify the
   active asset: the host retains the old one if a load fails. */
static FrAction free_run_step(FreeRun *f, int track, int car, int pending_track,
                              int pending_car, int busy, int valid) {
    int returning = f->state == FR_RETURN_TRACK || f->state == FR_RETURN_CAR;
    if (f->state == FR_OFF || f->state == FR_DRIVING || f->state == FR_RECOVERY) return FR_NONE;
    if (pending_track >= 0 || pending_car >= 0 || busy) return FR_NONE;
    if (!valid || f->car < 0 || (returning ? f->home_track : f->target_track) < 0) {
        f->state = returning ? FR_RECOVERY : FR_OFF; return returning ? FR_RETURN_FAILED : FR_FAILED;
    }
    if (f->state == FR_TRACK || f->state == FR_RETURN_TRACK) {
        int want = returning ? f->home_track : f->target_track;
        if (track != want) {
            if (f->requested) { f->state = returning ? FR_RECOVERY : FR_OFF; return returning ? FR_RETURN_FAILED : FR_FAILED; }
            f->requested = 1; return FR_SWITCH_TRACK;
        }
        f->state = returning ? FR_RETURN_CAR : FR_CAR; f->requested = 0;
    }
    if (car != f->car) {
        if (f->requested) { f->state = returning ? FR_RECOVERY : FR_OFF; return returning ? FR_RETURN_FAILED : FR_FAILED; }
        f->requested = 1; return FR_SWITCH_CAR;
    }
    f->requested = 0;
    if (returning) { f->state = FR_OFF; return FR_RETURNED; }
    f->state = FR_DRIVING; return FR_ENTER;
}
/* End any old event even when the requested assets later fail to load. */
static void free_run_stop(World *world, int *ai_race, int *prepare, int *race_state,
                          int *timer, float *speed, float vel[2], int *ride_ready, int *sim_reset) {
    world_race_stop(world); world_set_mode(world, MODE_FREEROAM, -1);
    *ai_race = *prepare = *timer = *ride_ready = 0; *race_state = 1;
    *speed = vel[0] = vel[1] = 0; *sim_reset = 1;
}
/* The same world and race variables used by the normal roaming host. */
static int free_run_enter(World *world, int *ai_race, int *prepare, int *race_state,
                          int *timer, float *speed, float vel[2], int *ride_ready,
                          int *sim_reset) {
    if (!world || !world->city.navopen || !world->city.adjstart) return 0;
    free_run_stop(world, ai_race, prepare, race_state, timer, speed, vel, ride_ready, sim_reset);
    return 1;
}
#endif
