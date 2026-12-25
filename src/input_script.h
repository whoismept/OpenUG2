/* Optional frame-based input for repeatable tests. Project syntax:
 * F:key=NAME, F:pad=BUTTON, F:click=X:Y, F:quit; commas or whitespace
 * separate commands. @FILE reads a script; # starts a comment to end of line.
 * Keys and buttons are one-frame taps. Click coordinates are window fractions.
 * Frames are nonnegative, ordered, and start at zero on the main loop.
 * Physical input remains active. Zero-initialize before use. */
#ifndef INPUT_SCRIPT_H
#define INPUT_SCRIPT_H
#include <SDL.h>
#define IS_MAX_ITEMS 512
#define IS_MAX_EVENTS (IS_MAX_ITEMS * 3)
enum { IS_KEY, IS_PAD, IS_CLICK, IS_QUIT };
typedef struct IsItem {
    long frame;
    int kind, a, scancode;
    float x, y;
} IsItem;
typedef struct InputScript {
    int n;
    IsItem item[IS_MAX_ITEMS];
    SDL_Event events[IS_MAX_EVENTS];
    int nevents, next;
    long polled_frame;
    Uint8 keys[SDL_NUM_SCANCODES];
} InputScript;
int is_parse(InputScript *, const char *spec_or_at_file, char *err, size_t n);
int is_events(const InputScript *, long frame, SDL_Event *, int max, int w, int h);
int is_quit(const InputScript *, long frame);
/* Script events first, then the ordinary event queue; NULL preserves normal polling. */
int is_poll(InputScript *, long frame, SDL_Event *, SDL_Window *);
/* The live keyboard plus scripted taps; NULL returns live unchanged. */
const Uint8 *is_keyboard(InputScript *, long frame, const Uint8 *live);
#endif
