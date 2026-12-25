/* controls_sdl_test -- the SDL side of the Controls feature (src/controls_sdl.c) against an SDL virtual
 * joystick: device discovery and defaults, frame samples for the capture, the driving lookups, and
 * persistence across cx_shutdown/cx_init. Headless (joystick subsystem only). If this SDL has no virtual
 * joystick support the test skips. User directories are redirected to build/controls_sdl_tmp.
 * Exit code is nonzero if any check fails. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

#include <SDL.h>

#include "controls_sdl.h"
#include "controls_store.h"

static int g_checks, g_fail;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_fail++; \
    if (g_fail <= 60) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static int find_virtual(const CxInput *c) {
    for (int i = 0; i < CB_MAX_PADS; i++) {
        if (!c->joy[i]) continue;
        for (int di = 0; di < SDL_NumJoysticks(); di++)
            if (SDL_JoystickIsVirtual(di) && SDL_JoystickGetDeviceInstanceID(di) == SDL_JoystickInstanceID(c->joy[i])) return i;
    }
    return -1;
}

int main(void) {
    setenv("HOME", "build/controls_sdl_tmp", 1);
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("XDG_DATA_HOME");
    if (SDL_Init(SDL_INIT_JOYSTICK) != 0) { printf("controls_sdl_test: SKIP (%s)\n", SDL_GetError()); return 0; }
    int vi = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 12, 1);
    if (vi < 0) { printf("controls_sdl_test: SKIP (no virtual joystick: %s)\n", SDL_GetError()); SDL_Quit(); return 0; }
    if (system("rm -rf build/controls_sdl_tmp")) return 1;

    CxInput *c = (CxInput *)calloc(1, sizeof *c);
    cx_init(c);
    int vp = find_virtual(c);                       /* the machine may have real devices too: find ours */
    CHECK(vp >= 0 && c->b.pad[vp].present, "the virtual pad is among the pads");
    if (vp < 0) { printf("controls_sdl_test: %d checks, %d failed\n", g_checks, g_fail); return 1; }
    for (int i = 0; i < CB_MAX_PADS; i++) if (i != vp) c->b.pad[i].present = 0;   /* other devices must not colour the lookups */
    CHECK(c->b.pad[vp].info.buttons == 12 && c->b.pad[vp].info.axes_mask == 0x3F && !c->b.pad[vp].info.wheel, "pad info: buttons %d mask %x",
          c->b.pad[vp].info.buttons, c->b.pad[vp].info.axes_mask);
    const StInputDevice *d = &c->b.pad[vp].dev;

    /* Mapped trigger and stick controls must follow the controller mapping. */
    CHECK(d->axis[CB_ROLE_COMBINED] == 12, "mapped right stick Y is the pedal axis");
    CHECK(d->binding[15] == CB_ACT_SHIFT_UP, "mapped right trigger shifts up");
    SDL_Event trigger;
    memset(&trigger, 0, sizeof trigger);
    trigger.type = SDL_JOYAXISMOTION;
    trigger.jaxis.which = SDL_JoystickInstanceID(c->joy[vp]);
    trigger.jaxis.axis = 5; trigger.jaxis.value = 30000;
    CHECK(cx_joy_edges(c, &trigger) == (1u << CB_ACT_SHIFT_UP), "trigger press produces a shift edge");
    CHECK(cx_joy_edges(c, &trigger) == 0, "held trigger does not repeat");
    trigger.jaxis.value = 0;
    CHECK(cx_joy_edges(c, &trigger) == 0, "trigger release produces no edge");
    trigger.jaxis.value = 30000;
    CHECK(cx_joy_edges(c, &trigger) == (1u << CB_ACT_SHIFT_UP), "second press produces one edge");
    trigger.jaxis.value = 0; (void)cx_joy_edges(c, &trigger);
    trigger.jaxis.axis = 3; trigger.jaxis.value = 30000;
    CHECK(cx_joy_edges(c, &trigger) == 0, "stick movement produces no trigger edge");

    CHECK(c->b.pad[vp].info.std && d->binding[c->b.pad[vp].info.std_ctl[CB_STD_SOUTH]] == CB_ACT_BRAKE,
          "mapped south button is brake");
    SDL_JoystickSetVirtualAxis(c->joy[vp], 5, 32767);
    SDL_JoystickUpdate();
    CbPadSample mapped_sample;
    cx_sample(c, vp, &mapped_sample);
    CHECK(cx_action_down(c, NULL, CB_ACT_SHIFT_UP) && (mapped_sample.buttons & (1u << 15)), "trigger remains held in samples");
    SDL_JoystickSetVirtualAxis(c->joy[vp], 5, 0);
    SDL_JoystickUpdate();
    CHECK(!cx_action_down(c, NULL, CB_ACT_SHIFT_UP), "released trigger is not held");
    CbPadInfo wheel = c->b.pad[vp].info;
    StInputDevice wheel_defaults = {0};
    wheel.wheel = 1;
    cb_pad_defaults(&wheel_defaults, &wheel);
    CHECK(wheel_defaults.binding[0] == CB_ACT_BRAKE && !wheel_defaults.assigned[CB_ROLE_COMBINED], "wheel keeps raw defaults");
    c->b.pad[vp].info.std = 0;
    cb_pad_defaults(&c->b.pad[vp].dev, &c->b.pad[vp].info);
    CHECK(d->binding[0] == CB_ACT_BRAKE && d->binding[1] == CB_ACT_THROTTLE && d->binding[2] == CB_ACT_LOOK_BACK, "raw button defaults");
    CHECK(d->assigned[0] && d->axis[CB_ROLE_COMBINED] == 20 && d->assigned[3] && d->combined_mode, "raw six-axis defaults");

    /* names: no platform name for a raw axis without a controller mapping -> NULL */
    CmPlatform plat;
    cx_platform(c, &plat);
    CHECK(plat.key_name(plat.user, SDL_SCANCODE_W) && !strcmp(plat.key_name(plat.user, SDL_SCANCODE_W), "W"), "SDL key name");
    CbCtl axis = { CB_CTL_AXIS, 0 };
    (void)plat.ctl_name(plat.user, vp, axis);        /* must not crash whatever the mapping says */

    /* samples and lookups */
    SDL_Joystick *j = c->joy[vp];
    SDL_JoystickSetVirtualButton(j, 1, 1);          /* bound to Throttle */
    SDL_JoystickUpdate();
    CbPadSample s;
    cx_sample(c, vp, &s);
    CHECK((s.buttons & 2) && s.pov[0] == -1, "sample: button 1 down, hat centred");
    CHECK(cx_action_down(c, NULL, CB_ACT_THROTTLE) && !cx_action_down(c, NULL, CB_ACT_BRAKE), "pad button -> Throttle");
    CHECK(cx_throttle(c, NULL) == 1.0f, "digital throttle");
    SDL_JoystickSetVirtualButton(j, 1, 0);
    SDL_JoystickSetVirtualHat(j, 0, SDL_HAT_LEFT);  /* Steering (Left) on every POV left */
    SDL_JoystickUpdate();
    cx_sample(c, vp, &s);
    CHECK(s.pov[0] == 27000, "hat left is 27000 centidegrees");
    CHECK(cx_steer(c, NULL) == 1.0f, "POV left steers left (+1)");
    SDL_JoystickSetVirtualHat(j, 0, SDL_HAT_RIGHTUP);
    SDL_JoystickUpdate();
    cx_sample(c, vp, &s);
    CHECK(s.pov[0] == 4500 && cb_pov_direction(s.pov[0]) == CB_DIR_RIGHT, "a diagonal reads as right");
    CHECK(cx_steer(c, NULL) == -1.0f, "POV right steers right (-1)");
    SDL_JoystickSetVirtualHat(j, 0, SDL_HAT_CENTERED);
    /* axes: steering X with direction +1: positive = right */
    SDL_JoystickSetVirtualAxis(j, 0, 32767);
    SDL_JoystickUpdate();
    CHECK(cx_steer(c, NULL) < -0.99f, "X full right steers -1");
    SDL_JoystickSetVirtualAxis(j, 0, -32768);
    SDL_JoystickUpdate();
    CHECK(cx_steer(c, NULL) > 0.99f, "X full left steers +1");
    SDL_JoystickSetVirtualAxis(j, 0, 1000);
    SDL_JoystickUpdate();
    CHECK(cx_steer(c, NULL) == 0.0f, "inside the dead zone");
    /* combined pedals on Rz, direction +1: negative output = throttle */
    SDL_JoystickSetVirtualAxis(j, 5, -32768);
    SDL_JoystickUpdate();
    CHECK(cx_throttle(c, NULL) > 0.99f, "combined axis pushed negative: throttle");
    SDL_JoystickSetVirtualAxis(j, 5, 32767);
    SDL_JoystickUpdate();
    CHECK(cx_throttle(c, NULL) < -0.99f, "combined axis pushed positive: brake");
    SDL_JoystickSetVirtualAxis(j, 5, 0);
    SDL_JoystickSetVirtualAxis(j, 0, 0);
    SDL_JoystickUpdate();
    /* keyboard table */
    Uint8 keys[SDL_NUM_SCANCODES];
    memset(keys, 0, sizeof keys);
    keys[SDL_SCANCODE_W] = 1;
    CHECK(cx_action_down(c, keys, CB_ACT_THROTTLE) && cx_throttle(c, keys) == 1.0f, "W is the Throttle secondary");
    keys[SDL_SCANCODE_W] = 0;
    keys[SDL_SCANCODE_DOWN] = 1; keys[SDL_SCANCODE_LEFT] = 1;
    CHECK(cx_throttle(c, keys) == -1.0f && cx_steer(c, keys) == 1.0f, "Down brakes, Left steers left");
    CHECK(cx_key_is(c, SDL_SCANCODE_ESCAPE, CB_ACT_PAUSE) && cx_key_is(c, SDL_SCANCODE_P, CB_ACT_PAUSE) && !cx_key_is(c, SDL_SCANCODE_Q, CB_ACT_PAUSE),
          "Pause is Escape and P");
    CHECK(cx_key_bound(c, SDL_SCANCODE_K) && cx_key_bound(c, SDL_SCANCODE_PERIOD) && !cx_key_bound(c, SDL_SCANCODE_G), "developer keys: K and . are bound, G is not");
    CHECK(cx_joy_button_is(c, SDL_JoystickInstanceID(j), 1, CB_ACT_THROTTLE) && !cx_joy_button_is(c, SDL_JoystickInstanceID(j), 1, CB_ACT_PAUSE), "button event lookup");

    /* rebind, save, restart */
    cb_kb_capture(&c->b.kb, CB_ACT_NITROUS, 0, SDL_SCANCODE_N);
    cb_pad_assign_control(&c->b.pad[vp].dev, CB_ACT_NITROUS, 0, 9);
    for (int i = 0; i < CB_MAX_PADS; i++) if (c->joy[i] && i != vp) c->b.pad[i].present = 0;
    CHECK(cx_save(c) == 0, "save");
    cx_shutdown(c);
    memset(c, 0, sizeof *c);
    cx_init(c);
    vp = find_virtual(c);
    CHECK(vp >= 0, "the pad is found again");
    if (vp < 0) vp = 0;
    CHECK(cx_key_is(c, SDL_SCANCODE_N, CB_ACT_NITROUS) && !cx_key_is(c, SDL_SCANCODE_LALT, CB_ACT_NITROUS), "keyboard binding survives a restart");
    CHECK(c->b.pad[vp].present && c->b.pad[vp].dev.binding[9] == CB_ACT_NITROUS && c->b.pad[vp].dev.binding[8] == CB_ACT_HYD_PRESSURE, "pad record survives a restart");

    /* review 1: the controls store and a longer-lived store on the same INI (the graphics store) must not
     * overwrite each other's values */
    char cfg[1024];
    StRegStore gs, fs;
    CHECK(st_default_config_path(cfg, sizeof cfg) == ST_OK && st_reg_open_ini(&gs, cfg) == ST_OK, "open the long-lived store first");
    cb_kb_capture(&c->b.kb, CB_ACT_CAMERA, 0, SDL_SCANCODE_Y);
    CHECK(cx_save(c) == 0, "controls save after the other store was opened");
    CHECK(st_reg_set_dword(&gs, "TestGraphicsValue", 7) == ST_OK, "the older store writes afterwards (display Back)");
    st_reg_close(&gs);
    CbBindings *lb = (CbBindings *)calloc(1, sizeof *lb);
    cb_bindings_defaults(lb);
    uint32_t gv = 0;
    CHECK(st_reg_open_ini(&fs, cfg) == ST_OK && cs_kb_load(&fs, &lb->kb) && st_reg_get_dword(&fs, "TestGraphicsValue", &gv) && gv == 7,
          "both stores' values are in the file");
    st_reg_close(&fs);
    CHECK(cx_key_is(c, SDL_SCANCODE_Y, CB_ACT_CAMERA), "camera key in memory");
    int kk[2];
    CHECK(cb_kb_keys(&lb->kb, CB_ACT_CAMERA, kk) >= 1 && kk[0] == SDL_SCANCODE_Y, "the keyboard binding survived the older store's write");
    CHECK(cb_kb_keys(&lb->kb, CB_ACT_NITROUS, kk) >= 1 && kk[0] == SDL_SCANCODE_N, "the earlier binding survived too");
    free(lb);

    /* review 2: a profile that exists but cannot be loaded is never overwritten; an absent one is created */
    char ppath[1100];
    snprintf(ppath, sizeof ppath, "%s/OPENUG2/OPENUG2", c->profile_root);
    cx_shutdown(c);
    memset(c, 0, sizeof *c);
    {
        FILE *pf = fopen(ppath, "wb");
        CHECK(pf != NULL, "profile file path");
        if (pf) { fwrite("not a profile file at all, kept as is", 1, 37, pf); fclose(pf); }
    }
    cx_init(c);
    CHECK(!c->profile_writable, "a corrupt profile is not writable");
    cb_kb_capture(&c->b.kb, CB_ACT_HUD, 0, SDL_SCANCODE_U);
    CHECK(cx_save(c) != 0, "pad bindings could not be saved");
    {
        char buf[64] = { 0 };
        FILE *pf = fopen(ppath, "rb");
        size_t n = pf ? fread(buf, 1, sizeof buf, pf) : 0;
        if (pf) fclose(pf);
        CHECK(n == 37 && !memcmp(buf, "not a profile file at all, kept as is", 37), "the corrupt profile's bytes are unchanged");
    }
    StRegStore ks;
    CbBindings *kb2 = (CbBindings *)calloc(1, sizeof *kb2);
    cb_bindings_defaults(kb2);
    CHECK(st_reg_open_ini(&ks, cfg) == ST_OK && cs_kb_load(&ks, &kb2->kb) && cb_kb_keys(&kb2->kb, CB_ACT_HUD, kk) >= 1 && kk[0] == SDL_SCANCODE_U,
          "the keyboard bindings are still saved");
    st_reg_close(&ks);
    free(kb2);
    cx_shutdown(c);
    memset(c, 0, sizeof *c);
    CHECK(remove(ppath) == 0, "remove the garbage profile");
    cx_init(c);
    CHECK(c->profile_writable, "an absent profile may be created");
    CHECK(cx_save(c) == 0, "and is created by a save");
    {
        FILE *pf = fopen(ppath, "rb");
        CHECK(pf != NULL, "profile file now exists");
        if (pf) fclose(pf);
    }
    vp = find_virtual(c);
    if (vp < 0) vp = 0;
    j = c->joy[vp];

#ifndef _WIN32
    /* A transient directory read failure must not turn an existing profile into a new one. */
    c->profile->career_difficulty = 1;
    CHECK(cx_save(c) == 0, "save non-default profile before permission failure");
    char pdir[1100];
    snprintf(pdir, sizeof pdir, "%s/OPENUG2", c->profile_root);
    static unsigned char before[ST_PROFILE_FILE_SIZE], after[ST_PROFILE_FILE_SIZE];
    FILE *pf = fopen(ppath, "rb");
    CHECK(pf && fread(before, 1, ST_PROFILE_FILE_SIZE, pf) == ST_PROFILE_FILE_SIZE,
          "snapshot the valid profile bytes");
    if (pf) fclose(pf);
    cx_shutdown(c);
    CHECK(chmod(pdir, 0300) == 0, "temporarily deny directory enumeration");
    cx_init(c);
    int writable = c->profile_writable;
    int status = st_profile_status(c->profile_root, CS_PROFILE_NAME);
    CHECK(chmod(pdir, 0700) == 0, "restore profile directory access");
    CHECK(!writable && status == ST_E_IO, "unreadable existing profile must not be writable or absent");
    cb_kb_capture(&c->b.kb, CB_ACT_HUD, 0, SDL_SCANCODE_I);
    CHECK(cx_save(c) != 0, "save reports unavailable profile after access returns");
    pf = fopen(ppath, "rb");
    CHECK(pf && fread(after, 1, ST_PROFILE_FILE_SIZE, pf) == ST_PROFILE_FILE_SIZE &&
          !memcmp(before, after, ST_PROFILE_FILE_SIZE), "valid profile bytes survive the failed load");
    if (pf) fclose(pf);
    cb_bindings_defaults(&c->b);
    CHECK(st_reg_open_ini(&ks, cfg) == ST_OK && cs_kb_load(&ks, &c->b.kb) &&
          cb_kb_keys(&c->b.kb, CB_ACT_HUD, kk) >= 1 && kk[0] == SDL_SCANCODE_I,
          "keyboard save remains independent of profile failure");
    st_reg_close(&ks);
    cx_shutdown(c);
    cx_init(c);
    CHECK(c->profile->career_difficulty == 1, "non-default career value survives restart");
    vp = find_virtual(c);
    if (vp < 0) vp = 0;
    j = c->joy[vp];
#endif

    /* review 3: pad presses of once-per-press actions, one edge per press */
    cb_pad_assign_control(&c->b.pad[vp].dev, CB_ACT_CAMERA, 0, 4);
    cb_pad_assign_control(&c->b.pad[vp].dev, CB_ACT_SHIFT_UP, 0, 5);
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_JOYBUTTONDOWN; ev.jbutton.which = SDL_JoystickInstanceID(j); ev.jbutton.button = 4;
    CHECK(cx_joy_edges(c, &ev) == (1u << CB_ACT_CAMERA), "camera button press: one camera edge");
    ev.type = SDL_JOYBUTTONUP;
    CHECK(cx_joy_edges(c, &ev) == 0, "release: nothing");
    ev.type = SDL_JOYBUTTONDOWN;
    CHECK(cx_joy_edges(c, &ev) == (1u << CB_ACT_CAMERA), "repress: another edge");
    ev.jbutton.button = 5;
    CHECK(cx_joy_edges(c, &ev) == (1u << CB_ACT_SHIFT_UP), "shift up button");
    ev.jbutton.which = SDL_JoystickInstanceID(j) + 1000;
    CHECK(cx_joy_edges(c, &ev) == 0, "another device's button: nothing");
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_JOYHATMOTION; ev.jhat.which = SDL_JoystickInstanceID(j); ev.jhat.hat = 0;
    c->b.pad[vp].dev.binding[CB_BIND_BUTTONS + CB_DIR_LEFT] = CB_ACT_STEER_LEFT;
    c->b.pad[vp].dev.binding[CB_BIND_BUTTONS + CB_DIR_RIGHT] = CB_ACT_STEER_RIGHT;
    c->b.pad[vp].dev.binding[CB_BIND_BUTTONS + CB_DIR_UP] = CB_ACT_CAMERA;
    ev.jhat.value = SDL_HAT_UP;
    CHECK(cx_joy_edges(c, &ev) == (1u << CB_ACT_CAMERA), "POV up pressed: one edge");
    CHECK(cx_joy_edges(c, &ev) == 0, "POV still held: no repeat");
    ev.jhat.value = SDL_HAT_RIGHTUP;
    CHECK(cx_joy_edges(c, &ev) == (1u << CB_ACT_STEER_RIGHT), "adding a direction: only the new one is an edge");
    ev.jhat.value = SDL_HAT_CENTERED;
    CHECK(cx_joy_edges(c, &ev) == 0, "POV released: nothing");
    ev.jhat.value = SDL_HAT_UP;
    CHECK(cx_joy_edges(c, &ev) == (1u << CB_ACT_CAMERA), "POV repressed: another edge");
    ev.jhat.value = SDL_HAT_LEFT;
    CHECK(cx_joy_edges(c, &ev) == (1u << CB_ACT_STEER_LEFT), "POV left: the steering action (lane change in drag)");

    /* review 4: a key bound to Camera or a drag shift is not an overlay key */
    CHECK(!cx_key_bound(c, SDL_SCANCODE_1), "1 is free by default");
    cb_kb_capture(&c->b.kb, CB_ACT_CAMERA, 0, SDL_SCANCODE_1);
    CHECK(cx_key_bound(c, SDL_SCANCODE_1) && cx_key_is(c, SDL_SCANCODE_1, CB_ACT_CAMERA), "1 bound to Camera is reported bound");
    cb_kb_capture(&c->b.kb, CB_ACT_SHIFT_UP, 0, SDL_SCANCODE_1);
    CHECK(cx_key_bound(c, SDL_SCANCODE_1) && cx_key_is(c, SDL_SCANCODE_1, CB_ACT_SHIFT_UP), "1 bound to Shift Up is reported bound");
    cx_shutdown(c);
    SDL_JoystickDetachVirtual(vi);
    int wi = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_WHEEL, 2, 8, 1);
    CHECK(wi >= 0, "virtual wheel attached");
    if (wi >= 0) {
        cx_init(c);
        int wp = find_virtual(c);
        CHECK(wp >= 0 && c->b.pad[wp].info.wheel && !c->b.pad[wp].info.std &&
              c->b.pad[wp].dev.axis[CB_ROLE_COMBINED] == 4 && c->b.pad[wp].dev.assigned[CB_ROLE_COMBINED],
              "virtual wheel retains its Y-axis pedal default");
        cx_shutdown(c);
        SDL_JoystickDetachVirtual(wi);
    }
    free(c);
    SDL_Quit();
    printf("controls_sdl_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
