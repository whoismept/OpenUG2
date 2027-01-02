/* controls_sdl_test -- the SDL side of the Controls feature (src/controls_sdl.c) against an SDL virtual
 * joystick: device discovery and defaults, frame samples for the capture, the driving lookups, and
 * persistence across cx_shutdown/cx_init. Headless (controller and joystick subsystems only). If this SDL has no virtual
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

/* A layout with pedals on the right stick and shifting on the triggers, as an older profile can hold. */
static void stick_pedals(CbPad *p) {
    StInputDevice *d = &p->dev;
    d->assigned[CB_ROLE_THROTTLE] = d->assigned[CB_ROLE_BRAKE] = 0;
    d->axis[CB_ROLE_COMBINED] = 4 * p->info.std_pedal_axis;
    d->dir[CB_ROLE_COMBINED] = 1;
    d->assigned[CB_ROLE_COMBINED] = d->combined_mode = 1;
    d->binding[CB_VBTN_FIRST] = CB_ACT_SHIFT_DOWN;
    d->binding[CB_VBTN_FIRST + 1] = CB_ACT_SHIFT_UP;
}

static float pulled(CxInput *c, int pad, int axis, int value) {
    SDL_JoystickSetVirtualAxis(c->joy[pad], axis, (Sint16)value);
    SDL_GameControllerUpdate();
    for (SDL_Event e; SDL_PollEvent(&e);) (void)cx_joy_edges(c, &e);
    return cx_throttle(c, NULL);
}

/* Binds an action in the Controls menu by moving one raw axis from `rest` to `value` within a frame. */
static void capture(CxInput *c, int pad, int action, int axis, int rest, int value) {
    CbPadCapture pc;
    CbPadSample s;
    CbPad *p = &c->b.pad[pad];
    (void)pulled(c, pad, axis, rest);
    cb_pad_capture_begin(&pc);
    cx_sample(c, pad, &s);
    (void)cb_pad_capture_mapped(&p->dev, &p->info, &pc, action, 0, &s);
    (void)pulled(c, pad, axis, value);
    cx_sample(c, pad, &s);
    CHECK(cb_pad_capture_mapped(&p->dev, &p->info, &pc, action, 0, &s) == 1, "action %d captured", action);
    (void)pulled(c, pad, axis, rest);
}

/* Triggers as pedals: lt/rt are the raw axes, pulled at lfull/rfull, and released at rest. */
static void trigger_tests(CxInput *c, int p, int lt, int lfull, int rt, int rfull, int rest) {
    StInputDevice *d = &c->b.pad[p].dev;
    CHECK(cx_throttle(c, NULL) == 0.0f, "released triggers do not drive");
    float half = pulled(c, p, rt, rest + (rfull - rest) / 2);
    CHECK(half > 0.3f && half < 0.5f, "half the right trigger: %.2f", half);
    CHECK(pulled(c, p, rt, rfull) > 0.99f, "right trigger accelerates");
    if (lt != rt) CHECK(pulled(c, p, lt, lfull) == 0.0f, "both triggers cancel out");
    (void)pulled(c, p, rt, rest);
    CHECK(pulled(c, p, lt, lfull) < -0.99f, "left trigger brakes");
    CHECK(pulled(c, p, lt, rest) == 0.0f, "released again");

    capture(c, p, CB_ACT_NITROUS, lt, rest, lfull);
    CHECK(pulled(c, p, lt, lfull) == 0.0f && cx_action_down(c, NULL, CB_ACT_NITROUS), "a trigger bound to nitrous no longer brakes");
    (void)pulled(c, p, lt, rest);
    CHECK(pulled(c, p, rt, rfull) > 0.99f, "the other trigger still accelerates");
    (void)pulled(c, p, rt, rest);
    capture(c, p, CB_ACT_THROTTLE, rt, rest, rfull);
    CHECK(pulled(c, p, lt, lfull) == 0.0f, "binding the throttle again does not bring the brake back");
    (void)pulled(c, p, lt, rest);
    capture(c, p, CB_ACT_BRAKE, lt, rest, lfull);
    CHECK(pulled(c, p, lt, lfull) < -0.99f && !cx_action_down(c, NULL, CB_ACT_NITROUS), "and back to the brake, by its travel");
    (void)pulled(c, p, lt, rest);
    CHECK(pulled(c, p, rt, rfull) > 0.99f && !d->binding[CB_VBTN_FIRST] && !d->binding[CB_VBTN_FIRST + 1], "both pedals again");
    (void)pulled(c, p, rt, rest);
}

/* One capture from a list of frames; returns the frame that bound something, -1 = none. */
static int capture_frames(StInputDevice *d, const CbPadInfo *info, int action, const CbPadSample *f, int n) {
    CbPadCapture pc;
    cb_pad_capture_begin(&pc);
    for (int i = 0; i < n; i++) if (cb_pad_capture_mapped(d, info, &pc, action, 0, &f[i])) return i;
    return -1;
}

/* Rebinding in the Controls menu on the default layout; rt is slot 7. Button 7 is a raw button some pads press with it. */
static void rebind_tests(const CbPad *pad) {
    CbPadInfo unnamed = pad->info, *info = &unnamed;
    for (int e = 0; e < CB_STD_COUNT; e++) if (unnamed.std_ctl[e] == 7) unnamed.std_ctl[e] = -1;   /* not in the mapping */
    StInputDevice d = {0};
    CbPadSample rest = {0}, a = {0}, light = {0}, full = {0}, stick = {0}, slow[60];
    for (int p = 0; p < CB_BIND_POVS; p++) rest.pov[p] = -1;
    a = light = full = stick = rest;
    a.buttons = 1;
    light.axis[7] = 600; light.buttons = 1u << 7;
    full.axis[7] = 32767; full.buttons = (1u << 7) | (1u << 15);
    stick.axis[info->std_pedal_axis] = -32768;
    CbPadSample press_a[] = { rest, a }, pull[] = { rest, light, full }, push[] = { rest, stick };

    cb_pad_defaults(&d, info);
    CHECK(capture_frames(&d, info, CB_ACT_NITROUS, pull, 3) == 1 && d.binding[7] == CB_ACT_NITROUS && !d.assigned[CB_ROLE_THROTTLE] &&
          d.assigned[CB_ROLE_BRAKE], "the trigger's raw button takes nitrous and ends the pedal");
    CHECK(capture_frames(&d, info, CB_ACT_THROTTLE, press_a, 2) == 1 && d.binding[7] == CB_ACT_NITROUS && d.binding[0] == CB_ACT_THROTTLE,
          "the throttle on a button leaves the trigger's nitrous alone");
    CHECK(capture_frames(&d, info, CB_ACT_THROTTLE, pull, 3) == 2 && !d.binding[7] && d.assigned[CB_ROLE_THROTTLE] &&
          d.axis[CB_ROLE_THROTTLE] == 28, "the throttle back on the trigger is the axis, not its button");

    cb_pad_defaults(&d, info);
    CbPadSample both = full, touch = light;         /* X together with the trigger */
    both.buttons |= 1u << info->std_ctl[CB_STD_WEST];
    touch.buttons = 1u << info->std_ctl[CB_STD_WEST];
    CbPadSample pull_x[] = { rest, both }, x_touch[] = { rest, touch };
    CHECK(capture_frames(&d, info, CB_ACT_THROTTLE, pull_x, 2) == 1 && d.binding[info->std_ctl[CB_STD_WEST]] == CB_ACT_ENTER_RACE,
          "a button pressed by chance keeps its action");
    CHECK(capture_frames(&d, info, CB_ACT_NITROUS, x_touch, 2) == 1 && d.assigned[CB_ROLE_THROTTLE], "a touched trigger keeps its pedal");

    cb_pad_defaults(&d, info);
    cb_pad_assign_axis(&d, CB_ACT_THROTTLE, info->std_trigger_axis[1], 1);
    CHECK(capture_frames(&d, info, CB_ACT_NITROUS, pull, 3) == 1 && !d.assigned[CB_ROLE_THROTTLE], "a raw trigger pedal of an older profile ends too");
    cb_pad_defaults(&d, info);
    cb_pad_assign_axis(&d, CB_ACT_BRAKE, info->std_trigger_axis[1], 1);
    CHECK(capture_frames(&d, info, CB_ACT_THROTTLE, pull, 3) == 2 && d.assigned[CB_ROLE_THROTTLE] && !d.assigned[CB_ROLE_BRAKE],
          "an older brake on the same trigger makes way");

    cb_pad_defaults(&d, info);
    for (int i = 0; i < 60; i++) { slow[i] = rest; slow[i].axis[7] = i < 41 ? i * 799 : 0; }
    d.assigned[CB_ROLE_THROTTLE] = 0;
    CHECK(capture_frames(&d, info, CB_ACT_THROTTLE, slow, 60) == 11 && d.dir[CB_ROLE_THROTTLE] == 1, "a slow pull is bound by its travel");

    cb_pad_defaults(&d, info);
    CHECK(capture_frames(&d, info, CB_ACT_THROTTLE, push, 2) == 1 && d.axis[CB_ROLE_THROTTLE] == 4 * info->std_pedal_axis &&
          d.assigned[CB_ROLE_BRAKE] && d.axis[CB_ROLE_BRAKE] == 24, "the throttle on a stick leaves the brake on its trigger");
    CbPad old = *pad;
    stick_pedals(&old);
    CHECK(capture_frames(&old.dev, info, CB_ACT_THROTTLE, pull, 3) == 2 && old.dev.assigned[CB_ROLE_BRAKE] &&
          old.dev.axis[CB_ROLE_BRAKE] == 4 * info->std_pedal_axis && old.dev.dir[CB_ROLE_BRAKE] == 1, "the brake stays on the shared stick");
}

/* A mapping whose triggers name axes the pad does not have. */
static void missing_axis_test(CxInput *c) {
    int vi = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 11, 1);
    char guid[33], mapping[512];
    SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(vi), guid, sizeof guid);
    snprintf(mapping, sizeof mapping, "%s,Missing axes,a:b0,b:b1,leftx:a0,righty:a3,lefttrigger:a20,righttrigger:a21,", guid);
    CHECK(SDL_GameControllerAddMapping(mapping) >= 0, "install mapping: %s", SDL_GetError());
    cx_init(c);
    int p = find_virtual(c);
    CHECK(p >= 0, "pad with missing axes opened");
    if (p >= 0) {
        CbPadSample s;
        cb_pad_defaults(&c->b.pad[p].dev, &c->b.pad[p].info);
        cx_sample(c, p, &s);
        CHECK(cx_throttle_src(c, NULL, CX_SRC_PAD(p)) == 0 && !s.buttons, "missing triggers are not held");
        CHECK(c->b.pad[p].dev.binding[1] == CB_ACT_THROTTLE, "and leave the gas on a button");
    }
    cx_shutdown(c);
    SDL_JoystickDetachVirtual(vi);
}

/* Real SDL mapping and event translation, including paired joystick/controller events. */
static void mapped_frame(CxInput *c, int pad, int axis, Sint16 value, uint32_t expected,
                         int left, int right) {
    CHECK(SDL_JoystickSetVirtualAxis(c->joy[pad], axis, value) == 0, "set mapped axis");
    SDL_GameControllerUpdate();
    SDL_Event e;
    uint32_t edges = 0;
    int counts[2] = {0, 0}, raw_events = 0, mapped_events = 0;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_JOYAXISMOTION && e.jaxis.which == SDL_JoystickInstanceID(c->joy[pad])) raw_events++;
        if (e.type == SDL_CONTROLLERAXISMOTION && e.caxis.which == SDL_JoystickInstanceID(c->joy[pad])) mapped_events++;
        uint32_t got = cx_joy_edges(c, &e);
        if (got & (1u << CB_ACT_SHIFT_DOWN)) counts[0]++;
        if (got & (1u << CB_ACT_SHIFT_UP)) counts[1]++;
        edges |= got;
        CHECK(cx_joy_edges(c, &e) == 0, "repeated axis event has no second edge");
        if (e.type == SDL_JOYAXISMOTION) CHECK(got == 0, "raw axis event has no mapped edge");
    }
    if (expected) CHECK(raw_events && mapped_events, "press delivers both joystick and controller events");
    CHECK(edges == expected && counts[0] <= 1 && counts[1] <= 1,
          "mapped edges: got %x (%d/%d), expected %x", edges, counts[0], counts[1], expected);
    CbPadSample sample;
    cx_sample(c, pad, &sample);
    CHECK(cx_action_down(c, NULL, CB_ACT_SHIFT_DOWN) == left &&
          !!(sample.buttons & (1u << 14)) == left, "mapped left trigger held/sample = %d", left);
    CHECK(cx_action_down(c, NULL, CB_ACT_SHIFT_UP) == right &&
          !!(sample.buttons & (1u << 15)) == right, "mapped right trigger held/sample = %d", right);
}

static void mapped_tests(CxInput *c) {
    missing_axis_test(c);
    static const char *maps[] = {
        "leftx:a0~,righty:a3~,lefttrigger:a4~,righttrigger:a5~",
        "leftx:+a0,righty:-a3,lefttrigger:-a2,righttrigger:+a2"
    };
    for (int m = 0; m < 2; m++) {
        int vi = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 12, 1);
        CHECK(vi >= 0, "mapping test virtual controller attached");
        if (vi < 0) return;
        char guid[33], mapping[512];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(vi), guid, sizeof guid);
        snprintf(mapping, sizeof mapping, "%s,Mapped test,a:b0,%s,", guid, maps[m]);
        CHECK(SDL_GameControllerAddMapping(mapping) >= 0, "install mapping %d: %s", m, SDL_GetError());
        cx_init(c);
        int p = find_virtual(c);
        CHECK(p >= 0 && c->gc[p] && c->b.pad[p].info.std, "mapped controller opened");
        if (p < 0) { cx_shutdown(c); SDL_JoystickDetachVirtual(vi); continue; }
        for (int i = 0; i < CB_MAX_PADS; i++) if (i != p) c->b.pad[i].present = 0;
        cb_pad_defaults(&c->b.pad[p].dev, &c->b.pad[p].info);
        /* SDL initialises full-range virtual triggers at -32768. Reversed rest is +32767. */
        SDL_JoystickSetVirtualAxis(c->joy[p], 4, m ? 0 : 32767);
        SDL_JoystickSetVirtualAxis(c->joy[p], 5, m ? 0 : 32767);
        SDL_GameControllerUpdate();
        SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
        /* Trigger pedals saved by an older version hold raw axes and directions. */
        StInputDevice now = c->b.pad[p].dev, *dev = &c->b.pad[p].dev;
        if (!m) { cb_pad_assign_axis(dev, CB_ACT_THROTTLE, 5, -1); cb_pad_assign_axis(dev, CB_ACT_BRAKE, 4, -1); }
        else { cb_pad_assign_axis(dev, CB_ACT_THROTTLE, 2, 1); cb_pad_assign_axis(dev, CB_ACT_BRAKE, 2, -1); }
        for (int k = 4; k < 6; k++) (void)pulled(c, p, k, 0);      /* the rest position above was set unseen */
        for (int k = 4; k < 6; k++) (void)pulled(c, p, k, m ? 0 : 32767);
        CHECK(pulled(c, p, m ? 2 : 5, m ? 32767 : -32768) > 0.99f, "an older profile accelerates as before");
        (void)pulled(c, p, m ? 2 : 5, m ? 0 : 32767);
        CHECK(pulled(c, p, m ? 2 : 4, -32768) < -0.99f, "and brakes");
        (void)pulled(c, p, m ? 2 : 4, m ? 0 : 32767);
        *dev = now;
        if (!m) trigger_tests(c, p, 4, -32768, 5, -32768, 32767);
        else trigger_tests(c, p, 2, -32768, 2, 32767, 0);
        SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
        memset(c->vbtn_prev, 0, sizeof c->vbtn_prev);
        stick_pedals(&c->b.pad[p]);
        if (!m) {
            mapped_frame(c, p, 5, 32767, 0, 0, 0);
            mapped_frame(c, p, 5, -32768, 1u << CB_ACT_SHIFT_UP, 0, 1);
            mapped_frame(c, p, 5, -32768, 0, 0, 1);
            mapped_frame(c, p, 5, 32767, 0, 0, 0);
            mapped_frame(c, p, 4, -32768, 1u << CB_ACT_SHIFT_DOWN, 1, 0);
            mapped_frame(c, p, 4, 32767, 0, 0, 0);
            mapped_frame(c, p, 5, -32768, 1u << CB_ACT_SHIFT_UP, 0, 1);
            mapped_frame(c, p, 5, 32767, 0, 0, 0);
        } else {
            mapped_frame(c, p, 2, 0, 0, 0, 0);
            mapped_frame(c, p, 2, -32768, 1u << CB_ACT_SHIFT_DOWN, 1, 0);
            mapped_frame(c, p, 2, -20000, 0, 1, 0);
            mapped_frame(c, p, 2, 0, 0, 0, 0);
            mapped_frame(c, p, 2, 32767, 1u << CB_ACT_SHIFT_UP, 0, 1);
            mapped_frame(c, p, 2, -32768, 1u << CB_ACT_SHIFT_DOWN, 1, 0);
            mapped_frame(c, p, 2, 0, 0, 0, 0);
        }
        /* Capture and driving must read the same mapped stick coordinates. */
        mapped_frame(c, p, 0, 32767, 0, 0, 0);
        CbPadSample sample;
        cx_sample(c, p, &sample);
        CHECK(sample.axis[0] == SDL_GameControllerGetAxis(c->gc[p], SDL_CONTROLLER_AXIS_LEFTX),
              "steering sample uses mapped axis");
        CHECK(m ? cx_steer(c, NULL) < -0.99f : cx_steer(c, NULL) > 0.99f, "mapped steering direction");
        mapped_frame(c, p, 3, m ? -32768 : 32767, 0, 0, 0);
        cx_sample(c, p, &sample);
        CHECK(sample.axis[3] == SDL_GameControllerGetAxis(c->gc[p], SDL_CONTROLLER_AXIS_RIGHTY),
              "pedal sample uses mapped axis");
        CHECK(m ? cx_throttle(c, NULL) < -0.99f : cx_throttle(c, NULL) > 0.99f, "mapped pedal direction");
        mapped_frame(c, p, 0, m ? 0 : -32768, 0, 0, 0);
        CHECK(m ? cx_steer(c, NULL) > 0.99f : cx_steer(c, NULL) < -0.99f, "other end of mapped steering");
        mapped_frame(c, p, 3, m ? 0 : -32768, 0, 0, 0);
        CHECK(m ? cx_throttle(c, NULL) > 0.99f : cx_throttle(c, NULL) < -0.99f, "other end of mapped pedal");
        if (m) {
            mapped_frame(c, p, 0, -32768, 0, 0, 0);
            CHECK(cx_steer(c, NULL) == 0.0f, "unused steering half is neutral");
            mapped_frame(c, p, 3, 32767, 0, 0, 0);
            CHECK(cx_throttle(c, NULL) == 0.0f, "unused pedal half is neutral");
        }
        cx_shutdown(c);
        SDL_JoystickDetachVirtual(vi);
    }
}

int main(void) {
    setenv("HOME", "build/controls_sdl_tmp", 1);
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("XDG_DATA_HOME");
    if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0) { printf("controls_sdl_test: SKIP (%s)\n", SDL_GetError()); return 0; }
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
    const int8_t *ctl = c->b.pad[vp].info.std_ctl;
    CHECK(!d->combined_mode && d->assigned[CB_ROLE_THROTTLE] && d->axis[CB_ROLE_THROTTLE] == 28 && d->assigned[CB_ROLE_BRAKE] &&
          d->axis[CB_ROLE_BRAKE] == 24 && !d->binding[14] && !d->binding[15], "the triggers are the pedals");
    CHECK(d->binding[ctl[CB_STD_SOUTH]] == CB_ACT_NITROUS && d->binding[ctl[CB_STD_EAST]] == CB_ACT_HANDBRAKE &&
          d->binding[ctl[CB_STD_WEST]] == CB_ACT_ENTER_RACE && d->binding[ctl[CB_STD_NORTH]] == CB_ACT_CAMERA &&
          d->binding[ctl[CB_STD_L1]] == CB_ACT_SHIFT_DOWN && d->binding[ctl[CB_STD_R1]] == CB_ACT_SHIFT_UP &&
          d->binding[ctl[CB_STD_BACK]] == CB_ACT_READ_SMS, "button defaults of a mapped pad");
    CbPadInfo plain = c->b.pad[vp].info;            /* a pad without triggers still needs a gas button */
    StInputDevice plain_defaults = {0};
    plain.std_ctl[CB_STD_L2] = plain.std_ctl[CB_STD_R2] = plain.std_trigger_axis[0] = plain.std_trigger_axis[1] = -1;
    plain.vbtn_axis[0] = plain.vbtn_axis[1] = -1;
    cb_pad_defaults(&plain_defaults, &plain);
    CHECK(plain_defaults.binding[ctl[CB_STD_EAST]] == CB_ACT_THROTTLE && plain_defaults.binding[ctl[CB_STD_SOUTH]] == CB_ACT_BRAKE &&
          plain_defaults.binding[ctl[CB_STD_WEST]] == CB_ACT_ENTER_RACE && plain_defaults.assigned[CB_ROLE_COMBINED], "defaults without triggers");
    rebind_tests(&c->b.pad[vp]);
    stick_pedals(&c->b.pad[vp]);
    SDL_Event trigger;
    memset(&trigger, 0, sizeof trigger);
    trigger.type = SDL_CONTROLLERAXISMOTION;
    trigger.caxis.which = SDL_JoystickInstanceID(c->joy[vp]);
    trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT; trigger.caxis.value = 30000;
    CHECK(cx_joy_edges(c, &trigger) == (1u << CB_ACT_SHIFT_UP), "trigger press produces a shift edge");
    CHECK(cx_joy_edges(c, &trigger) == 0, "held trigger does not repeat");
    trigger.caxis.value = 0;
    CHECK(cx_joy_edges(c, &trigger) == 0, "trigger release produces no edge");
    trigger.caxis.value = 30000;
    CHECK(cx_joy_edges(c, &trigger) == (1u << CB_ACT_SHIFT_UP), "second press produces one edge");
    trigger.caxis.value = 0; (void)cx_joy_edges(c, &trigger);
    trigger.caxis.axis = 3; trigger.caxis.value = 30000;
    CHECK(cx_joy_edges(c, &trigger) == 0, "stick movement produces no trigger edge");

    SDL_JoystickSetVirtualAxis(c->joy[vp], 5, 32767);
    SDL_JoystickUpdate();
    CbPadSample mapped_sample;
    cx_sample(c, vp, &mapped_sample);
    CHECK(cx_action_down(c, NULL, CB_ACT_SHIFT_UP) && (mapped_sample.buttons & (1u << 15)), "trigger remains held in samples");
    SDL_JoystickSetVirtualAxis(c->joy[vp], 5, -32768);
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

    CHECK(c->profile->player[0].transmission==0,"transmission defaults to automatic");
    c->profile->player[0].transmission=1;
    CHECK(cx_save(c)==0,"save manual transmission with existing profile format");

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
    CHECK(c->profile->player[0].transmission==1,"manual transmission survives controls save and restart");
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
    c->profile->player[0].transmission=1;
    CHECK(cx_save(c)!=0,"transmission save preserves a corrupt profile");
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
    mapped_tests(c);
    free(c);
    SDL_Quit();
    printf("controls_sdl_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
