/* controls_sdl.h -- the SDL side of the Controls feature: the joysticks the game has opened with their
 * default or persisted bindings, platform key/axis names for the screen, per-frame joystick samples for the
 * capture, persistence, and the binding lookups the driving code uses instead of fixed keys
 * (CONTROLS_SPEC 8 "Game input", decisions D2-D6). The pure model is controls_bind.h. */
#ifndef OPENUG2_CONTROLS_SDL_H
#define OPENUG2_CONTROLS_SDL_H

#include <SDL.h>

#include "controls_bind.h"
#include "controls_menu.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CxInput {
    CbBindings b;                      /* what the game queries and the Controls screen edits */
    uint32_t virt_held;                /* touch overlay: bit a holds action a */
    uint32_t virt_edge;                /* touch press edges, consumed by the next event query */
    SDL_Joystick *joy[CB_MAX_PADS];
    SDL_GameController *gc[CB_MAX_PADS];   /* mapped axes and platform names */
    StProfile *profile;                /* carries the joystick device records (heap) */
    char profile_root[512];
    char config_path[512];             /* empty: legacy machine keyboard store */
    int have_root;
    int profile_writable;              /* the profile file is absent (to be created) or was loaded: only then may it be written */
    int keyboard_writable;
    Uint8 hat_prev[CB_MAX_PADS][CB_BIND_POVS];   /* last hat state per pad, for press edges */
    Uint8 vbtn_prev[CB_MAX_PADS][CB_VBTN_COUNT];
    uint32_t axis_moved[CB_MAX_PADS];  /* bit a: raw axis a has moved since the pad was opened */
    Uint8 pressed[CB_MAX_PADS];        /* a button or hat that can be bound has been used since then */
    int ready;
    uint32_t drive_sources;            /* session-only routing; zero keeps all existing sources */
} CxInput;

/* Opens the joysticks, applies the defaults, then the persisted keyboard table and device records. The SDL
 * controller subsystem must be initialised. Never fails: without a store the defaults stay. */
void cx_init(CxInput *c);
void cx_shutdown(CxInput *c);
/* Writes the keyboard table (INI store) and the device records (profile OPENUG2). 0 on success. */
int cx_save(CxInput *c);
/* directory NULL uses legacy paths. Validate first; apply=0 only checks files. */
int cx_profile(CxInput *c, const char *directory, int apply);
/* Platform names for the screen (decision D2). */
void cx_platform(CxInput *c, CmPlatform *out);
/* One frame of pad `i` for the capture. */
void cx_sample(const CxInput *c, int i, CbPadSample *out);

/* Session input sources. Split keyboards use fixed, disjoint driving keys; the
 * stored bindings remain untouched. Pad indices are the opened joystick slots. */
#define CX_SRC_KEYBOARD (1u << 0)
#define CX_SRC_PAD(i) (1u << (1 + (i)))
#define CX_SRC_TOUCH (1u << 29)
#define CX_SRC_ALL (CX_SRC_KEYBOARD | CX_SRC_TOUCH | ((1u << (1 + CB_MAX_PADS)) - 2u))
#define CX_SRC_LEFT_KEYS (1u << 30)
#define CX_SRC_RIGHT_KEYS (1u << 31)
int cx_split_key(int scancode, int right);
/* Somebody can play with pad `i`: a recognised controller, a wheel, or a plain joystick that has given input. */
int cx_pad_playable(const CxInput *c, int i);
uint32_t cx_event_source(const CxInput *c, const SDL_Event *event);
int cx_action_down_src(const CxInput *c, const Uint8 *keys, int action, uint32_t mask);
float cx_throttle_src(const CxInput *c, const Uint8 *keys, uint32_t mask);
float cx_steer_src(const CxInput *c, const Uint8 *keys, uint32_t mask);

/* ---- driving queries ---- */
/* The action is held on the keyboard (`keys` = SDL_GetKeyboardState) or any pad (a bound button or POV). */
int cx_action_down(const CxInput *c, const Uint8 *keys, int action);
/* A key-down event's scancode belongs to the action. */
int cx_key_is(const CxInput *c, int scancode, int action);
/* The key is bound to one of the actions of the Controls screen; developer hot keys stand back for it. */
int cx_key_bound(const CxInput *c, int scancode);
/* A joystick button-down event belongs to the action. */
int cx_joy_button_is(const CxInput *c, SDL_JoystickID instance, int button, int action);
/* Bit `a` (actions are < 32) is set when this joystick event newly pressed a control bound to action `a`: a
 * button-down, a new hat direction, or a mapped controller trigger press. Raw joystick axis events,
 * releases and held controls give 0. Use it for actions the host performs once per press; call it once per event. */
uint32_t cx_joy_edges(CxInput *c, const SDL_Event *e);
/* Throttle +1 .. brake -1, steering +1 left .. -1 right; the digital actions win, the pad axes fill in. */
float cx_throttle(const CxInput *c, const Uint8 *keys);
float cx_steer(const CxInput *c, const Uint8 *keys);

#ifdef __cplusplus
}
#endif
#endif
