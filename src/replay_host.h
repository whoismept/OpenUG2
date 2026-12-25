/* replay_host.h - records the cars of a race and shows them again from the pause menu.
 * Playback only supplies poses to draw; the paused race itself never changes. */
#ifndef OPENUG2_REPLAY_HOST_H
#define OPENUG2_REPLAY_HOST_H
#include <SDL.h>
/* The shared asset parser is inherited through the car/physics declarations.
 * Keep its existing indentation diagnostics out of this presentation adapter. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include "ai.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "drive_presentation.h"
#include "replay_screen.h"
typedef struct ReplayHost ReplayHost;
typedef struct {
    AiCar *player; DrivePresentation *body;     /* the player's pose; body is filled when it was recorded */
    AiCar *cars; int count;                     /* the other cars, in the caller's slots */
    int braking, nitrous, lights;               /* the player's */
} ReplayPose;
ReplayHost *rh_create(const char *data_root);
void rh_destroy(ReplayHost *h);
/* One tick of a running race. event identifies the race; a lower tick or another event starts a new recording. */
void rh_record(ReplayHost *h, int event, int tick, int lap, const ReplayPose *pose, const char *present);
void rh_forget(ReplayHost *h);
int rh_available(const ReplayHost *h);
int rh_open(ReplayHost *h, int laps, int from_start);   /* from the last marker, or from the first */
void rh_close(ReplayHost *h);
int rh_is_open(const ReplayHost *h);
int rh_playing(const ReplayHost *h);
int rh_actor_count(const ReplayHost *h, int live_count);
int rh_present(const ReplayHost *h, int actor, int live_present);
void rh_event(ReplayHost *h, const SDL_Event *e, SDL_Window *win);
ReplayAction rh_take_action(ReplayHost *h);     /* RS_CAMERA and RS_EXIT are the caller's; the rest is done here */
/* Advances the clock. Returns whether the picture moved; *jumped is set after a seek. */
int rh_update(ReplayHost *h, double seconds, int *jumped);
/* Fills the poses to draw now, or, with ahead, those of the tick being approached (for the camera). The records in
 * pose must hold live values: only what was recorded is replaced. */
int rh_pose(ReplayHost *h, int ahead, ReplayPose *pose);
float rh_alpha(const ReplayHost *h);
void rh_draw(ReplayHost *h, int w, int hgt);
#endif
