#include "replay_host.h"
#include "pause_menu_layout.h"
#include "replay.h"
#include "ugui/ugui_gl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TICKS PHYS_TICKRATE
struct ReplayHost {
    const char *root;
    Replay rec;
    ReplayFrame frame;
    int event, tick, lap, laps, actors, open, ready, jumped, last_input, attempted;
    double markers[REPLAY_SCREEN_MARKERS]; size_t nmarkers;
    float side;                 /* handedness of the recorded body axes */
    PhysClock clock;
    ReplayAction action;
    ReplayScreen screen; UgAssets assets; UgCtx ui; UgCanvas canvas; UgSkin skin; UgGL *gl;
};

ReplayHost *rh_create(const char *root) {
    ReplayHost *h = calloc(1, sizeof *h);
    if (h) { h->root = root; h->event = -1; }
    return h;
}
static void close_assets(ReplayHost *h) {
    if (!h->ready) return;
    if (h->gl) ug_gl_destroy(h->gl);
    h->gl = NULL;
    ug_assets_close(&h->assets); ug_cv_free(&h->canvas); h->ready = 0;
}
void rh_destroy(ReplayHost *h) {
    if (!h) return;
    replay_free(&h->rec); replay_screen_close(&h->screen); close_assets(h);
    free(h);
}
void rh_forget(ReplayHost *h) { if (h && !h->open) { replay_free(&h->rec); h->event = -1; h->attempted = 0; } }

static float dot(const float *a, const float *b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }
static int16_t tenths(float metres) { float v = metres * 10000; if (isnan(v)) return 0; return (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v); }
/* level axes of a car facing along heading and pitch: up, and left */
static void level(float heading, float pitch, float up[3], float left[3]) {
    up[0] = -sinf(pitch) * cosf(heading); up[1] = -sinf(pitch) * sinf(heading); up[2] = cosf(pitch);
    left[0] = -sinf(heading); left[1] = cosf(heading); left[2] = 0;
}
static ReplayCar from_car(const AiCar *c, int present) {
    ReplayCar r = { .heading = c->head, .pitch = c->ride.pitch, .roll = c->ride.roll, .steer = c->steer, .speed = c->spd,
        .spin = fmodf(c->wheel_angle, 6.2831853f), .ride_z = c->ride.z, .body_roll = tenths(c->ride.body_roll),
        .flags = (uint8_t)((present ? REPLAY_PRESENT : 0) | (c->braking ? REPLAY_BRAKING : 0) | (c->ride_ready ? REPLAY_RIDE : 0)) };
    memcpy(r.pos, c->pos, sizeof r.pos);
    for (int k = 0; k < 4; k++) r.travel[k] = tenths(c->ride.compression[k]);
    return r;
}
static void to_car(const ReplayCar *r, AiCar *c) {
    memcpy(c->pos, r->pos, sizeof c->pos);
    if (!(r->flags & REPLAY_PRESENT)) c->pos[2] -= 1000;     /* not in the race at that moment */
    c->ride_ready = !!(r->flags & REPLAY_RIDE);
    c->head = r->heading; c->spd = r->speed; c->steer = r->steer; c->wheel_angle = r->spin;
    c->wheel_steer[0] = c->wheel_steer[1] = r->steer; c->braking = !!(r->flags & REPLAY_BRAKING);
    c->vel[0] = cosf(r->heading) * r->speed; c->vel[1] = sinf(r->heading) * r->speed;
    c->ride.pitch = r->pitch; c->ride.roll = r->roll; c->ride.z = r->ride_z; c->ride.body_roll = r->body_roll / 10000.f;
    for (int k = 0; k < 4; k++) c->ride.compression[k] = r->travel[k] / 10000.f;
}
static ReplayCar from_body(const DrivePresentation *d, float *side) {
    ReplayCar r = {0}; float up[3], left[3]; const float *f = d->axes.forward;
    if (!d->valid) return r;
    r.flags = REPLAY_PRESENT;
    r.heading = atan2f(f[1], f[0]); r.pitch = asinf(fmaxf(-1, fminf(1, f[2])));
    level(r.heading, r.pitch, up, left);
    const float *l = d->axes.lateral, *u = d->axes.up;
    float cross[3] = { l[1]*u[2]-l[2]*u[1], l[2]*u[0]-l[0]*u[2], l[0]*u[1]-l[1]*u[0] };
    *side = dot(f, cross) < 0 ? -1.f : 1.f;
    r.roll = atan2f(dot(d->axes.lateral, up), dot(d->axes.up, up));
    memcpy(r.pos, d->origin, sizeof r.pos);
    r.steer = d->steer[0]; r.spin = (float)fmod(d->phase[0], 6.283185307179586);
    for (int k = 0; k < 4; k++) r.travel[k] = tenths(d->travel[k]);
    return r;
}
static void to_body(const ReplayCar *r, float side, DrivePresentation *d) {
    float up[3], left[3], c = cosf(r->roll), s = sinf(r->roll);
    if (!(r->flags & REPLAY_PRESENT)) { d->valid = 0; return; }
    if (!d->valid) return;
    level(r->heading, r->pitch, up, left);
    d->axes.forward[0] = cosf(r->pitch) * cosf(r->heading); d->axes.forward[1] = cosf(r->pitch) * sinf(r->heading); d->axes.forward[2] = sinf(r->pitch);
    for (int k = 0; k < 3; k++) {
        d->axes.lateral[k] = c * side * left[k] + s * up[k];
        d->axes.up[k] = c * up[k] - s * side * left[k];
        d->origin[k] = r->pos[k];
    }
    for (int k = 0; k < 4; k++) {
        float travel = r->travel[k] / 10000.f;
        d->hub[k][2] += travel - d->travel[k]; d->travel[k] = travel;
        d->steer[k] = k < 2 ? r->steer : 0; d->phase[k] = r->spin;
    }
}

/* record 0: the player's body, 1: the player as a car, 2..: the others */
void rh_record(ReplayHost *h, int event, int tick, int lap, const ReplayPose *p, const char *present) {
    if (!h || h->open || !p || !p->player || !p->body || p->count < 0 || (p->count && (!p->cars || !present))) return;
    unsigned cars = 2u + (unsigned)p->count;
    if (cars > REPLAY_MAX_CARS) cars = REPLAY_MAX_CARS;
    if (h->attempted && event == h->event && tick == h->tick) return;
    if (!h->attempted || event != h->event || tick < h->tick) {
        replay_free(&h->rec);
        h->event = event; h->lap = lap; h->actors = 0; h->attempted = 1;
        if (!replay_init(&h->rec, REPLAY_FIVE_MINUTES, REPLAY_MAX_CARS)) { fprintf(stderr, "replay: no memory for a recording\n"); h->tick = tick; return; }
    }
    h->tick = tick;
    if ((int)cars - 2 > h->actors) h->actors = (int)cars - 2;
    if (!h->rec.data) return;
    memset(&h->frame, 0, sizeof h->frame);
    h->frame.time = tick / (double)TICKS; h->frame.race_state = (uint32_t)lap; h->frame.lap_marker = lap != h->lap;
    h->lap = lap;
    h->frame.cars[0] = from_body(p->body, &h->side);
    h->frame.cars[1] = from_car(p->player, 1);
    h->frame.cars[1].flags = (uint8_t)(h->frame.cars[1].flags | (p->braking ? REPLAY_BRAKING : 0) | (p->nitrous ? REPLAY_NITROUS : 0) | (p->lights ? REPLAY_LIGHTS : 0));
    for (unsigned k = 2; k < cars; k++) h->frame.cars[k] = from_car(&p->cars[k - 2], present[k - 2]);
    replay_push(&h->rec, &h->frame);
}
int rh_available(const ReplayHost *h) { return h && replay_count(&h->rec) >= 2; }
int rh_is_open(const ReplayHost *h) { return h && h->open; }
int rh_playing(const ReplayHost *h) { return rh_is_open(h) && h->rec.playing; }
int rh_actor_count(const ReplayHost *h, int live_count) { return rh_is_open(h) ? h->actors : live_count; }
int rh_present(const ReplayHost *h, int actor, int live_present) {
    if (!rh_is_open(h)) return live_present;
    return actor >= 0 && actor < (int)h->rec.cars - 2 && (h->frame.cars[actor + 2].flags & REPLAY_PRESENT);
}

static void begin_playback(ReplayHost *h, int laps, int from_start) {
    double from=0, to=0;
    replay_range(&h->rec, &from, &to); replay_play(&h->rec, 0); h->rec.slow = 0;
    replay_seek(&h->rec, from_start ? from : to);
    if (!from_start && !replay_skip_back(&h->rec)) replay_seek(&h->rec, from);    /* Start near the paused moment. */
    h->nmarkers = 0;
    size_t total = replay_markers(&h->rec, NULL, 0);
    double *all = total ? malloc(total * sizeof *all) : NULL;
    if (all) {
        size_t step = (total + REPLAY_SCREEN_MARKERS - 1) / REPLAY_SCREEN_MARKERS;
        replay_markers(&h->rec, all, total);
        for (size_t i = 0; i < total && h->nmarkers < REPLAY_SCREEN_MARKERS; i += step)
            h->markers[h->nmarkers++] = all[i];
        free(all);
    }
    h->laps = laps; h->clock = (PhysClock){0}; h->action = RS_NONE; h->open = h->jumped = 1; h->last_input = 0;
    printf("replay: opened, %.2f s recorded, %zu ticks, %u cars, %zu bytes\n", to - from, replay_count(&h->rec), h->rec.cars, replay_bytes(&h->rec));
    replay_play(&h->rec, 1);
}

int rh_open(ReplayHost *h, int laps, int from_start) {
    if (!rh_available(h)) return 0;
    if (!h->ready) {
        char status[256];
        ug_cv_init(&h->canvas); ug_ctx_init(&h->ui); h->ready = 1;
        if (!ug_assets_open_ingame(&h->assets, h->root, NULL, status, sizeof status)) { fprintf(stderr, "replay: %s\n", status); close_assets(h); return 0; }
        ug_skin_resolve(&h->skin, &h->assets);
        h->gl = ug_gl_create(); if (h->gl) ug_gl_set_texlib(h->gl, &h->assets.tex);
    }
    if (!h->gl || !ug_assets_main_face(&h->assets)) { close_assets(h); return 0; }
    replay_screen_close(&h->screen);
    if (!replay_screen_open(&h->screen, &h->assets)) { fprintf(stderr, "replay: control screen unavailable\n"); return 0; }
    begin_playback(h, laps, from_start);
    return 1;
}
void rh_close(ReplayHost *h) {
    if (!h || !h->open) return;
    replay_play(&h->rec, 0); replay_screen_close(&h->screen); h->open = 0; printf("replay: closed\n");
}
static void act(ReplayHost *h, ReplayAction a) {
    switch (a) {
    case RS_BACK: h->jumped |= replay_skip_back(&h->rec); break;
    case RS_FORWARD: h->jumped |= replay_skip_forward(&h->rec); break;
    case RS_PLAY_PAUSE: replay_play(&h->rec, !h->rec.playing); break;
    case RS_SLOW: replay_slow(&h->rec, !h->rec.slow); break;
    case RS_CAMERA: h->jumped = 1; h->action = a; break;
    case RS_EXIT: h->action = a; break;
    default: return;
    }
    if (a == RS_BACK || a == RS_FORWARD || a == RS_PLAY_PAUSE || a == RS_SLOW) h->clock = (PhysClock){0};
    if (a != RS_CAMERA && a != RS_EXIT) printf("replay: action %d at %.2f s, playing %d slow %d\n", (int)a, h->rec.cursor / (double)TICKS, h->rec.playing, h->rec.slow);
}
static int canvas_point(SDL_Window *win, float px, float py, int normal, float *x, float *y) {
    int w = 0, hgt = 0;
    if (!win) return 0;
    SDL_GetWindowSize(win, &w, &hgt);
    if (w <= 0 || hgt <= 0) return 0;
    pause_menu_to_virtual(pause_menu_transform(w, hgt), normal ? px * w : px, normal ? py * hgt : py, x, y);
    *x -= 320; *y -= 240;
    return 1;
}
void rh_event(ReplayHost *h, const SDL_Event *e, SDL_Window *win) {
    float x, y; int down = 0;
    if (!rh_is_open(h)) return;
    switch (e->type) {
    case SDL_KEYDOWN: if (!e->key.repeat) act(h, replay_screen_key(&h->screen, e->key.keysym.sym)); break;
    case SDL_MOUSEBUTTONDOWN: down = 1; /* fall through */
    case SDL_MOUSEBUTTONUP:
        if (e->button.which == SDL_TOUCH_MOUSEID || e->button.button != SDL_BUTTON_LEFT || !canvas_point(win, (float)e->button.x, (float)e->button.y, 0, &x, &y)) break;
        if (down) replay_screen_pointer_press(&h->screen, x, y); else act(h, replay_screen_pointer_release(&h->screen, x, y));
        break;
    case SDL_FINGERDOWN: down = 1; /* fall through */
    case SDL_FINGERUP:
        if (!canvas_point(win, e->tfinger.x, e->tfinger.y, 1, &x, &y)) break;
        if (down) replay_screen_pointer_press(&h->screen, x, y); else act(h, replay_screen_pointer_release(&h->screen, x, y));
        break;
    case SDL_CONTROLLERBUTTONDOWN: {
        static const struct { int button; ReplayInput in; } map[] = { { SDL_CONTROLLER_BUTTON_A, RS_KEY_ACTIVATE },
            { SDL_CONTROLLER_BUTTON_B, RS_KEY_EXIT }, { SDL_CONTROLLER_BUTTON_START, RS_KEY_SLOW }, { SDL_CONTROLLER_BUTTON_X, RS_KEY_HIDE },
            { SDL_CONTROLLER_BUTTON_Y, RS_KEY_CAMERA } };
        for (size_t i = 0; i < sizeof map / sizeof *map; i++) if (map[i].button == e->cbutton.button) act(h, replay_screen_input(&h->screen, map[i].in));
        break; }
    case SDL_CONTROLLERAXISMOTION: {
        int axis = e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 1 : e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT ? 2 : 0;
        if (!axis) break;
        if (e->caxis.value > 16000 && !(h->last_input & axis)) { h->last_input |= axis; act(h, replay_screen_input(&h->screen, axis == 1 ? RS_KEY_BACK : RS_KEY_FORWARD)); }
        else if (e->caxis.value < 8000) h->last_input &= ~axis;
        break; }
    default: break;
    }
}
ReplayAction rh_take_action(ReplayHost *h) { ReplayAction a = h ? h->action : RS_NONE; if (h) h->action = RS_NONE; return a; }

int rh_update(ReplayHost *h, double seconds, int *jumped) {
    size_t before; double from = 0, to = 0; int was;
    *jumped = 0;
    if (!rh_is_open(h)) return 0;
    if (!isfinite(seconds) || seconds < 0) seconds = 0;
    seconds = fmin(seconds, 8.0 / TICKS);
    *jumped = h->jumped; h->jumped = 0;
    before = h->rec.cursor; was = h->rec.playing;
    if (h->rec.playing) replay_advance(&h->rec, (unsigned)phys_clock_steps(&h->clock, seconds));
    else h->clock = (PhysClock){0};
    if (was && !h->rec.playing) { h->clock.remainder = 0; replay_screen_reveal(&h->screen); }   /* the end pauses and shows the controls */
    replay_range(&h->rec, &from, &to); replay_sample(&h->rec, 0, &h->frame);
    replay_screen_slow(&h->screen, h->rec.slow && h->rec.playing);
    replay_screen_sync(&h->screen, h->rec.playing, h->frame.race_state, (unsigned)h->laps,
                       from, to, h->frame.time, h->markers, h->nmarkers, (float)(seconds * 1000));
    return h->rec.cursor != before;
}
float rh_alpha(const ReplayHost *h) { return h ? replay_fraction(&h->rec, (float)(h->clock.remainder * TICKS)) : 0; }
int rh_pose(ReplayHost *h, int ahead, ReplayPose *p) {
    if (!rh_is_open(h) || !p || !p->player || p->count < 0 || (p->count && !p->cars) || !replay_sample(&h->rec, ahead ? 1 : rh_alpha(h), &h->frame)) return 0;
    const ReplayCar *r = h->frame.cars; float a[2] = { r[1].pos[0], r[1].pos[1] };
    if (p->body) to_body(&r[0], h->side, p->body);
    to_car(&r[1], p->player);
    p->braking = !!(r[1].flags & REPLAY_BRAKING); p->nitrous = !!(r[1].flags & REPLAY_NITROUS); p->lights = !!(r[1].flags & REPLAY_LIGHTS);
    for (int k = 0; k < p->count && k + 2 < (int)h->rec.cars; k++) to_car(&r[k + 2], &p->cars[k]);
    if (ahead && replay_sample(&h->rec, 0, &h->frame)) {    /* the camera wants the real direction of travel */
        float vx = a[0] - h->frame.cars[1].pos[0], vy = a[1] - h->frame.cars[1].pos[1];
        if (vx * vx + vy * vy < 9 && vx * vx + vy * vy > 0) { p->player->vel[0] = vx; p->player->vel[1] = vy; }
    }
    return 1;
}
void rh_draw(ReplayHost *h, int w, int hgt) {
    const UgFace *old = ug_text_face(); const UgSkin *skin = ug_kit_skin(); UgSkin saved;
    if (!rh_is_open(h) || w <= 0 || hgt <= 0) return;
    if (skin) saved = *skin;
    ug_text_set_face(ug_assets_main_face(&h->assets)); ug_kit_set_skin(&h->skin); ug_cv_clear(&h->canvas);
    if (gv_screen_draw(&h->screen.view, &h->ui, &h->canvas)) ug_gl_render_overlay(h->gl, &h->canvas, w, hgt);
    ug_text_set_face(old); ug_kit_set_skin(skin ? &saved : NULL);
}
