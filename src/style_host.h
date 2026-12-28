/* The style awards of ordinary races, run once per simulation tick: which of the player's moves count, when, and what
 * they have earned. Points, limits and thresholds are the player's own style records, the detectors for slides, drafting,
 * J-turns and spins style_points.h's; the lap, section, near-miss and contact rules here are this project's
 * (PROVENANCE STYLE-02). Head Start and gained places stay in style_race.h. Pure; tools/style_host_test.c drives it. */
#ifndef OPENUG2_STYLE_HOST_H
#define OPENUG2_STYLE_HOST_H
#include "style_points.h"

enum { STYLE_ROW_TRAFFIC_HIT = 16, STYLE_ROW_LEAD_LAP, STYLE_ROW_CLEAN_SECTION, STYLE_ROW_CLEAN_LAP, STYLE_ROW_AVOIDED = 21,
       STYLE_ROW_SPIN, STYLE_ROW_BEST_LAP, STYLE_ROW_JTURN = 25, STYLE_ROW_POWER_SLIDE = 34, STYLE_ROW_HANG_TIME,
       STYLE_ROW_DRAFTING, STYLE_ROW_REVERSE };
#define STYLE_HOST_CARS 16
#define STYLE_NEAR_GAP_M 1.1f       /* body to body, passing */
#define STYLE_NEAR_CLOSING 14.0f    /* m/s of closing speed that makes a pass a near miss */
#define STYLE_SECTIONS 3            /* a lap's, or a sprint's six */

/* The player's tick. Speeds m/s, angles radians; `forward` and `side` are the velocity in the car's own frame. */
typedef struct {
    unsigned mode; int running, event; double elapsed; float dt;
    float speed, forward, side, yaw_rate, heading; int wheels;
    int wall, vehicle, traffic;             /* touched this tick: a wall, any car, a traffic car */
    int lap, laps, gate, gates, position;   /* gate: the next one */
    float half_length, half_width;
} StyleTick;
/* A car near the player, in the player's frame: metres ahead and to the left, closing speed, its own half sizes. */
typedef struct { int id, rival; float ahead, left, closing, half_length, half_width, draft; } StyleNear;
typedef struct {
    StyleState row[STYLE_ROW_COUNT]; StyleSpin spin; int armed;
    int event, active, banked, serial, show_row, show_score, show_multiplier, show_live;
    int lap, section, passed, dirty_lap, dirty_section; double elapsed, lap_start, best_lap, touch, traffic_touch;
    struct { int id; float ahead; double missed; } seen[STYLE_HOST_CARS];
} StyleHost;

static inline void style_host_show(StyleHost *s, int row, StyleEvent e) {
    if (!e.phase) return;
    if (e.delta && (e.delta < 0 || s->banked <= INT_MAX - e.delta)) s->banked = s->banked + e.delta > 0 ? s->banked + e.delta : 0;
    if (e.phase == STYLE_EV_CRASH) { if (s->show_row == row) { s->show_row = 0; s->show_live = 0; s->serial++; } return; }
    /* a move being held does not push out a finished award of the same moment; a finished one always shows */
    if (e.phase == STYLE_EV_UPDATE && s->show_row != row) return;
    s->show_row = row; s->show_score = e.score; s->show_multiplier = e.multiplier > 0 ? e.multiplier : 1;
    s->show_live = e.phase == STYLE_EV_SHOW || e.phase == STYLE_EV_UPDATE; s->serial++;
}
static inline void style_host_award(StyleHost *s, const StyleConfig *c, unsigned mode, int row) {
    const StyleRow *r = style_config_row(c, row, mode);
    if (r) style_host_show(s, row, style_immediate(&s->row[row], r, 1));
}
static inline void style_host_hold(StyleHost *s, const StyleConfig *c, const StyleTick *t, int row, float factor, int crash) {
    const StyleRow *r = style_config_row(c, row, t->mode);
    if (r) style_host_show(s, row, style_timed_step(&s->row[row], r, t->elapsed, t->dt, factor > 0, factor, crash, 0));
}

static inline void style_host_step(StyleHost *s, const StyleConfig *c, const StyleTick *t, const StyleNear *cars, int count) {
    if (!t->running || !isfinite(t->elapsed) || !(t->dt > 0)) { if (!t->running && !t->event) memset(s, 0, sizeof *s); return; }
    if (!s->active || s->event != t->event || t->elapsed < s->elapsed) {
        memset(s, 0, sizeof *s);
        s->active = 1; s->event = t->event; s->lap = t->lap; s->lap_start = t->elapsed; s->touch = s->traffic_touch = -10; s->passed = t->gate;
        for (int k = 0; k < STYLE_HOST_CARS; k++) s->seen[k].id = -1;
    }
    s->elapsed = t->elapsed;
    int crash = t->wall || t->vehicle, free = t->elapsed - s->touch > .5;
    if (crash) { s->touch = t->elapsed; s->dirty_lap = s->dirty_section = 1; }
    if (t->traffic) {
        if (t->elapsed - s->traffic_touch > 1.5) style_host_award(s, c, t->mode, STYLE_ROW_TRAFFIC_HIT);
        s->traffic_touch = t->elapsed;
    }
    /* moves that last */
    float slip = t->forward > 1 ? atan2f(t->side, t->forward) : 0, draft = 0;
    for (int k = 0; k < count; k++) if (cars[k].rival) draft = fmaxf(draft, cars[k].draft);
    style_host_hold(s, c, t, STYLE_ROW_POWER_SLIDE, style_powerslide_factor(1, t->speed, slip, t->wheels), crash);
    style_host_hold(s, c, t, STYLE_ROW_HANG_TIME, t->wheels == 0 && t->speed > 8 ? 1 : 0, crash);
    style_host_hold(s, c, t, STYLE_ROW_DRAFTING, style_drafting_factor(1, t->speed, draft), crash);
    style_host_hold(s, c, t, STYLE_ROW_REVERSE, style_reverse(1, t->forward) ? 1 : 0, crash);
    if (style_jturn_step(&s->armed, 1, t->wheels, t->elapsed - s->touch, t->forward, t->speed)) style_host_award(s, c, t->mode, STYLE_ROW_JTURN);
    if (style_spin_step(&s->spin, 1, t->wheels, t->yaw_rate, t->heading)) style_host_award(s, c, t->mode, STYLE_ROW_SPIN);
    /* a traffic car passed close by and fast, and still untouched half a second later */
    for (int k = 0; k < count; k++) {
        if (cars[k].rival) continue;
        int slot = -1;
        for (int j = 0; j < STYLE_HOST_CARS; j++) if (s->seen[j].id == cars[k].id) slot = j;
        for (int j = 0; j < STYLE_HOST_CARS && slot < 0; j++) if (s->seen[j].id < 0 || fabsf(s->seen[j].ahead) > 60) {
            slot = j; s->seen[j].id = cars[k].id; s->seen[j].ahead = cars[k].ahead; s->seen[j].missed = 0;
        }
        if (slot < 0) continue;
        float gap = fabsf(cars[k].left) - t->half_width - cars[k].half_width;
        if (s->seen[slot].ahead > 0 && cars[k].ahead <= 0 && gap > 0 && gap < STYLE_NEAR_GAP_M && cars[k].closing > STYLE_NEAR_CLOSING && free)
            s->seen[slot].missed = t->elapsed;
        s->seen[slot].ahead = cars[k].ahead;
        if (s->seen[slot].missed > 0 && t->elapsed - s->seen[slot].missed > .5) {
            if (s->touch < s->seen[slot].missed) style_host_award(s, c, t->mode, STYLE_ROW_AVOIDED);
            s->seen[slot].missed = 0;
        }
    }
    /* sections and laps */
    if (t->gate != s->passed && t->gates > 1) {
        s->passed = t->gate; s->section++;
        int every = t->laps > 1 ? (t->gates + STYLE_SECTIONS - 1) / STYLE_SECTIONS : (t->gates + 2 * STYLE_SECTIONS - 1) / (2 * STYLE_SECTIONS);
        if (s->section >= (every > 1 ? every : 1)) {
            if (s->dirty_section) style_chain_reset(&s->row[STYLE_ROW_CLEAN_SECTION]);
            else style_host_award(s, c, t->mode, STYLE_ROW_CLEAN_SECTION);
            s->section = 0; s->dirty_section = 0;
        }
    }
    if (t->lap > s->lap) {
        double seconds = t->elapsed - s->lap_start;
        if (t->position == 1) style_host_award(s, c, t->mode, STYLE_ROW_LEAD_LAP);
        if (s->best_lap > 0 && seconds < s->best_lap) style_host_award(s, c, t->mode, STYLE_ROW_BEST_LAP);
        if (s->dirty_lap) style_chain_reset(&s->row[STYLE_ROW_CLEAN_LAP]);
        else style_host_award(s, c, t->mode, STYLE_ROW_CLEAN_LAP);
        if (s->best_lap <= 0 || seconds < s->best_lap) s->best_lap = seconds;
        s->lap = t->lap; s->lap_start = t->elapsed; s->dirty_lap = 0;
    }
}
#endif
