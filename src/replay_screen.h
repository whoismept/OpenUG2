#ifndef OPENUG2_REPLAY_SCREEN_H
#define OPENUG2_REPLAY_SCREEN_H
#include "gui_view.h"
#define REPLAY_SCREEN_MARKERS 10
typedef enum ReplayAction { RS_NONE, RS_BACK, RS_PLAY_PAUSE, RS_SLOW, RS_FORWARD, RS_CAMERA, RS_EXIT, RS_HIDE } ReplayAction;
typedef enum ReplayInput { RS_KEY_BACK, RS_KEY_ACTIVATE, RS_KEY_SLOW, RS_KEY_FORWARD, RS_KEY_CAMERA, RS_KEY_EXIT, RS_KEY_HIDE } ReplayInput;
typedef struct ReplayScreen {
    GvScreen view;
    int button[8], time, lap, laps, cursor, backing, fill, marker[REPLAY_SCREEN_MARKERS];
    int hidden, playing, slow, armed;
    char time_text[32], lap_text[16], laps_text[16];
} ReplayScreen;
int replay_screen_open(ReplayScreen *s, const UgAssets *assets);
void replay_screen_close(ReplayScreen *s);
/* Gamepad inputs: left trigger, A, Start, right trigger, Y, B, X, in enum order. */
ReplayAction replay_screen_input(ReplayScreen *s, ReplayInput input);
ReplayAction replay_screen_key(ReplayScreen *s, int key); /* ASCII keys and the SDL-compatible keypad Enter key value. */
void replay_screen_pointer_press(ReplayScreen *s, float x, float y);
ReplayAction replay_screen_pointer_release(ReplayScreen *s, float x, float y);
void replay_screen_reveal(ReplayScreen *s);
void replay_screen_slow(ReplayScreen *s, int slow);
/* Times and marker positions are seconds on the same timeline; marker list may be truncated. */
void replay_screen_sync(ReplayScreen *s, int playing, unsigned lap, unsigned laps, double start, double end, double current, const double *markers, size_t count, float dt_ms);
#endif
