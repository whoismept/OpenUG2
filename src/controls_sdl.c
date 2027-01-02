/* controls_sdl.c -- see controls_sdl.h. */
#include "controls_sdl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "controls_store.h"

#define AXIS_DEADZONE 0.15f
#define CX_TRIGGER_PRESS 8192

/* ---- devices --------------------------------------------------------------------------------------- */

static int hat_centidegrees(Uint8 h) {
    switch (h) {
    case SDL_HAT_UP: return 0;
    case SDL_HAT_RIGHTUP: return 4500;
    case SDL_HAT_RIGHT: return 9000;
    case SDL_HAT_RIGHTDOWN: return 13500;
    case SDL_HAT_DOWN: return 18000;
    case SDL_HAT_LEFTDOWN: return 22500;
    case SDL_HAT_LEFT: return 27000;
    case SDL_HAT_LEFTUP: return 31500;
    default: return -1;
    }
}

/* Binding index of a game-controller button/hat bind, or -1: a raw button < 16 or a single hat direction. */
static int std_index(SDL_GameControllerButtonBind b) {
    if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) return b.value.button >= 0 && b.value.button < CB_BIND_BUTTONS ? b.value.button : -1;
    if (b.bindType == SDL_CONTROLLER_BINDTYPE_HAT && b.value.hat.hat >= 0 && b.value.hat.hat < CB_BIND_POVS) {
        switch (b.value.hat.hat_mask) {
        case SDL_HAT_DOWN: return CB_BIND_BUTTONS + 4 * b.value.hat.hat + CB_DIR_DOWN;
        case SDL_HAT_UP: return CB_BIND_BUTTONS + 4 * b.value.hat.hat + CB_DIR_UP;
        case SDL_HAT_LEFT: return CB_BIND_BUTTONS + 4 * b.value.hat.hat + CB_DIR_LEFT;
        case SDL_HAT_RIGHT: return CB_BIND_BUTTONS + 4 * b.value.hat.hat + CB_DIR_RIGHT;
        default: break;
        }
    }
    return -1;
}

/* Fills the standard-layout tables of `info` from the controller mapping; std stays 0 unless A and the left stick X resolved. */
static void fill_std(CbPadInfo *info, SDL_GameController *gc, SDL_Joystick *j) {
    static const SDL_GameControllerButton btn[CB_STD_COUNT] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_INVALID, SDL_CONTROLLER_BUTTON_INVALID,
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT };
    info->std = 0;
    memset(info->std_ctl, -1, sizeof info->std_ctl);
    info->std_steer_axis = info->std_pedal_axis = -1;
    memset(info->std_trigger_axis, -1, sizeof info->std_trigger_axis);
    memset(info->vbtn_axis, -1, sizeof info->vbtn_axis);
    for (int e = 0; e < CB_STD_COUNT; e++)
        if (btn[e] != SDL_CONTROLLER_BUTTON_INVALID) info->std_ctl[e] = (int8_t)std_index(SDL_GameControllerGetBindForButton(gc, btn[e]));
    for (int k = 0; k < CB_VBTN_COUNT; k++) {            /* triggers: a button on some pads, an axis on most */
        SDL_GameControllerButtonBind b = SDL_GameControllerGetBindForAxis(gc, k ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        int e = k ? CB_STD_R2 : CB_STD_L2;
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_AXIS) {
            /* A mapping may name an axis this pad lacks; SDL would report it half pulled. */
            if (b.value.axis < 0 || b.value.axis >= SDL_JoystickNumAxes(j)) continue;
            if (SDL_JoystickNumAxes(j) <= CB_TRIGGER_SLOT) info->std_trigger_axis[k] = (int8_t)b.value.axis;
            if (SDL_JoystickNumButtons(j) <= CB_VBTN_FIRST && b.value.axis < 128) {   /* raw 14/15 must not exist */
                info->vbtn_axis[k] = (int8_t)b.value.axis;
                info->std_ctl[e] = (int8_t)(CB_VBTN_FIRST + k);
            }
        } else info->std_ctl[e] = (int8_t)std_index(b);
    }
    if (info->std_trigger_axis[0] < 0 || info->std_trigger_axis[1] < 0) memset(info->std_trigger_axis, -1, sizeof info->std_trigger_axis);
    SDL_GameControllerButtonBind sx = SDL_GameControllerGetBindForAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
    SDL_GameControllerButtonBind py = SDL_GameControllerGetBindForAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY);
    if (sx.bindType == SDL_CONTROLLER_BINDTYPE_AXIS && sx.value.axis >= 0 && sx.value.axis < CB_AXIS_COUNT) info->std_steer_axis = (int8_t)sx.value.axis;
    if (py.bindType == SDL_CONTROLLER_BINDTYPE_AXIS && py.value.axis >= 0 && py.value.axis < CB_AXIS_COUNT) info->std_pedal_axis = (int8_t)py.value.axis;
    if (info->std_ctl[CB_STD_SOUTH] >= 0 && info->std_steer_axis >= 0) { info->std = 1; return; }
    memset(info->std_ctl, -1, sizeof info->std_ctl);
    info->std_steer_axis = info->std_pedal_axis = -1;
    memset(info->std_trigger_axis, -1, sizeof info->std_trigger_axis);
    memset(info->vbtn_axis, -1, sizeof info->vbtn_axis);
}

static void open_pad(CxInput *c, int device_index, int slot) {
    if (!SDL_IsGameController(device_index)) {      /* HID oddities (system-control, media keys) enumerate as one-axis joysticks */
        SDL_Joystick *probe = SDL_JoystickOpen(device_index);
        int real = probe && SDL_JoystickNumAxes(probe) >= 2;
        if (probe) SDL_JoystickClose(probe);
        if (!real) return;
    }
    SDL_Joystick *j = SDL_JoystickOpen(device_index);
    if (!j) return;
    CbPad *p = &c->b.pad[slot];
    memset(p, 0, sizeof *p);
    c->joy[slot] = j;
    if (SDL_IsGameController(device_index)) c->gc[slot] = SDL_GameControllerOpen(device_index);
    SDL_JoystickGUID g = SDL_JoystickGetGUID(j);
    memcpy(p->guid, g.data, 16);
    p->info.vid = SDL_JoystickGetVendor(j);
    p->info.pid = SDL_JoystickGetProduct(j);
    p->info.buttons = SDL_JoystickNumButtons(j);
    int axes = SDL_JoystickNumAxes(j);
    for (int a = 0; a < axes && a < CB_AXIS_COUNT; a++) p->info.axes_mask |= 1u << a;   /* raw SDL indices (D3) */
    p->info.wheel = SDL_JoystickGetType(j) == SDL_JOYSTICK_TYPE_WHEEL;
    memcpy(p->dev.guid, p->guid, 16);
    if (c->gc[slot] && !p->info.wheel) fill_std(&p->info, c->gc[slot], j);
    cb_pad_defaults(&p->dev, &p->info);
    p->present = 1;
}

/* The retail default is MPH with the English language (SPEC 5.3); this engine has always shown KM/H, and profiles
 * written before the option existed hold the retail value unchosen. Until the first save with it, KM/H stands. */
#define UNITS_CHOSEN "OpenUG2_Units"

void cx_init(CxInput *c) {
    memset(c, 0, sizeof *c);
    cb_bindings_defaults(&c->b);
    int slot = 0;
    for (int i = 0, n = SDL_NumJoysticks(); i < n && slot < CB_MAX_PADS; i++) {
        open_pad(c, i, slot);
        if (c->b.pad[slot].present) slot++;
    }
    char path[1024];
    StRegStore s;
    int units_chosen = 0;
    if (st_default_config_path(path, sizeof path) == ST_OK && st_reg_open_ini(&s, path) == ST_OK) {
        units_chosen = st_reg_exists(&s, UNITS_CHOSEN);
        c->keyboard_writable = cs_kb_load(&s, &c->b.kb) || !st_reg_exists(&s, CS_KB_VALUE);
        st_reg_close(&s);
    }
    c->profile = (StProfile *)calloc(1, sizeof *c->profile);
    c->have_root = st_default_profile_root(c->profile_root, sizeof c->profile_root) == ST_OK;
    if (c->profile) {
        int lrc = c->have_root ? st_profile_load(c->profile_root, CS_PROFILE_NAME, c->profile) : ST_E_ARG;
        c->profile_writable = lrc == ST_OK;
        if (lrc != ST_OK) {
            /* Defaults stand in for the session, but the file is only ever created when it is genuinely absent:
             * a corrupt, incompatible or unreadable profile is preserved (its pad bindings are not saved). */
            c->profile_writable = c->have_root &&
                st_profile_status(c->profile_root, CS_PROFILE_NAME) == ST_E_NOTFOUND;
            memset(c->profile, 0, sizeof *c->profile);
            st_profile_defaults(c->profile, 0);
            snprintf(c->profile->name, sizeof c->profile->name, "%s", CS_PROFILE_NAME);
        }
        cs_pads_load(c->profile, &c->b);
        if (!units_chosen) c->profile->gameplay.speedo_units = 1;
    }
    c->ready = 1;
}

void cx_shutdown(CxInput *c) {
    for (int i = 0; i < CB_MAX_PADS; i++) {
        if (c->gc[i]) SDL_GameControllerClose(c->gc[i]);
        if (c->joy[i]) SDL_JoystickClose(c->joy[i]);
    }
    free(c->profile);
    memset(c, 0, sizeof *c);
}

int cx_save(CxInput *c) {
    int rc = 0;
    char path[1024];
    StRegStore s;
    int have_path = c->config_path[0] ? snprintf(path, sizeof path, "%s", c->config_path) < (int)sizeof path :
        st_default_config_path(path, sizeof path) == ST_OK;
    if (c->keyboard_writable && have_path && st_reg_open_ini(&s, path) == ST_OK) {
        if (cs_kb_save(&s, &c->b.kb) != ST_OK || st_reg_set_dword(&s, UNITS_CHOSEN, 1) != ST_OK) rc = -1;
        st_reg_close(&s);
    } else rc = -1;
    if (c->profile && c->have_root && c->profile_writable) {
        cs_pads_store(c->profile, &c->b);
        if (st_profile_save(c->profile_root, c->profile) != ST_OK) rc = -1;
    } else rc = -1;
    return rc;
}

int cx_profile(CxInput *c, const char *directory, int apply) {
    char root[512], config[512];
    if (directory) {
        if (snprintf(root, sizeof root, "%s", directory) >= (int)sizeof root ||
            snprintf(config, sizeof config, "%s/controls.ini", directory) >= (int)sizeof config) return 0;
    } else if (st_default_profile_root(root, sizeof root) != ST_OK ||
               st_default_config_path(config, sizeof config) != ST_OK) return 0;
#ifdef _WIN32
    DWORD attrs = GetFileAttributesA(config);
    int config_exists = attrs != INVALID_FILE_ATTRIBUTES;
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) return 0;
    if (attrs == INVALID_FILE_ATTRIBUTES && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) return 0;
    if (config_exists) {
        HANDLE h = CreateFileA(config, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                               FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h == INVALID_HANDLE_VALUE) return 0;
        BY_HANDLE_FILE_INFORMATION info;
        int ok = GetFileInformationByHandle(h, &info) && info.nNumberOfLinks == 1 &&
                 !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
        CloseHandle(h); if (!ok) return 0;
    }
#else
    struct stat info;
    int config_exists = lstat(config, &info) == 0;
    if (config_exists) {
        if (!S_ISREG(info.st_mode) || info.st_nlink != 1) return 0;
    } else if (errno != ENOENT) return 0;
#endif
    StProfile *next = calloc(1, sizeof *next);
    if (!next) return 0;
    int rc = st_profile_load(root, CS_PROFILE_NAME, next);
    if (rc == ST_E_NOTFOUND && st_profile_status(root, CS_PROFILE_NAME) == ST_E_NOTFOUND) {
        st_profile_defaults(next, 0); strcpy(next->name, CS_PROFILE_NAME); rc = ST_OK;
    }
    if (rc == ST_OK && strcmp(next->name, CS_PROFILE_NAME)) rc = ST_E_CORRUPT;
    CbBindings b; cb_bindings_defaults(&b);
    for (int i = 0; i < CB_MAX_PADS; i++) {
        b.pad[i] = c->b.pad[i];
        cb_pad_defaults(&b.pad[i].dev, &b.pad[i].info);
    }
    StRegStore s;
    int units_chosen = 0;
    if (rc == ST_OK) {
        rc = st_reg_open_ini(&s, config);
        if (rc == ST_OK) {
            units_chosen = st_reg_exists(&s, UNITS_CHOSEN);
            if (directory && config_exists && !st_reg_exists(&s, CS_KB_VALUE)) rc = ST_E_CORRUPT;
            if (!cs_kb_load(&s, &b.kb) && st_reg_exists(&s, CS_KB_VALUE)) rc = ST_E_CORRUPT;
            st_reg_close(&s);
        }
    }
    if (rc == ST_OK && apply) {
        if (!units_chosen) next->gameplay.speedo_units = 1;
        cs_pads_load(next, &b);
        free(c->profile); c->profile = next; next = NULL;
        c->b = b; strcpy(c->profile_root, root);
        snprintf(c->config_path, sizeof c->config_path, "%s", directory ? config : "");
        c->have_root = c->profile_writable = 1;
        c->keyboard_writable = 1;
    }
    free(next);
    return rc == ST_OK;
}

/* ---- names (D2) ---------------------------------------------------------------------------------------- */

static const char *key_name(void *user, int scancode) {
    (void)user;
    return SDL_GetScancodeName((SDL_Scancode)scancode);
}

/* SDL has no object names for raw joystick axes and hats. Where the device has a game-controller mapping the
 * controller's own axis name is used; otherwise there is no platform name and the cell shows "---". */
static const char *ctl_name(void *user, int pad, CbCtl ctl) {
    CxInput *c = (CxInput *)user;
    if (pad < 0 || pad >= CB_MAX_PADS || !c->gc[pad] || ctl.kind != CB_CTL_AXIS) return NULL;
    int slot = ctl.index / 4;
    if (slot >= CB_TRIGGER_SLOT && c->b.pad[pad].info.std && c->b.pad[pad].info.std_trigger_axis[0] >= 0)
        return SDL_GameControllerGetStringForAxis(slot == CB_TRIGGER_SLOT ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; a++) {
        SDL_GameControllerButtonBind b = SDL_GameControllerGetBindForAxis(c->gc[pad], (SDL_GameControllerAxis)a);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_AXIS && b.value.axis == slot)
            return SDL_GameControllerGetStringForAxis((SDL_GameControllerAxis)a);
    }
    return NULL;
}

void cx_platform(CxInput *c, CmPlatform *out) {
    out->user = c;
    out->key_name = key_name;
    out->ctl_name = ctl_name;
}

/* ---- sampling ------------------------------------------------------------------------------------------- */

/* Virtual button 14 + k (a trigger fed by an analog axis) of pad i is held. */
static int vbtn_down(const CxInput *c, int i, int k) {
    const CbPadInfo *in = &c->b.pad[i].info;
    return in->std && in->vbtn_axis[k] >= 0 && c->gc[i] && SDL_GameControllerGetAxis(c->gc[i], k ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT) > CX_TRIGGER_PRESS;
}

/* Travel of trigger k, 0 to full, whatever range or direction the raw axis has. */
static Sint16 trigger_value(const CxInput *c, int i, int k) {
    return c->gc[i] ? SDL_GameControllerGetAxis(c->gc[i], k ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT) : 0;
}

/* Keep record offsets stable; capture and driving share the mapped stick coordinates. */
static Sint16 axis_value(const CxInput *c, int i, int slot) {
    const CbPadInfo *in = &c->b.pad[i].info;
    if (in->std && c->gc[i]) {
        if (slot == in->std_steer_axis) return SDL_GameControllerGetAxis(c->gc[i], SDL_CONTROLLER_AXIS_LEFTX);
        if (slot == in->std_pedal_axis) return SDL_GameControllerGetAxis(c->gc[i], SDL_CONTROLLER_AXIS_RIGHTY);
    }
    return SDL_JoystickGetAxis(c->joy[i], slot);
}

void cx_sample(const CxInput *c, int i, CbPadSample *out) {
    memset(out, 0, sizeof *out);
    for (int p = 0; p < CB_BIND_POVS; p++) out->pov[p] = -1;
    if (i < 0 || i >= CB_MAX_PADS || !c->joy[i]) return;
    SDL_Joystick *j = c->joy[i];
    int nb = SDL_JoystickNumButtons(j), nh = SDL_JoystickNumHats(j), na = SDL_JoystickNumAxes(j);
    for (int b = 0; b < nb && b < CB_BIND_BUTTONS; b++) if (SDL_JoystickGetButton(j, b)) out->buttons |= 1u << b;
    for (int h = 0; h < nh && h < CB_BIND_POVS; h++) out->pov[h] = hat_centidegrees(SDL_JoystickGetHat(j, h));
    for (int a = 0; a < na && a < CB_AXIS_COUNT; a++) out->axis[a] = axis_value(c, i, a);
    const int8_t *raw = c->b.pad[i].info.std_trigger_axis;
    if (c->b.pad[i].info.std && raw[0] >= 0) for (int k = 0; k < 2; k++) {
        out->axis[raw[k]] = 0;                                     /* captured through the trigger slot instead */
        out->axis[CB_TRIGGER_SLOT + k] = trigger_value(c, i, k);
    }
    for (int k = 0; k < CB_VBTN_COUNT; k++) if (vbtn_down(c, i, k)) out->buttons |= 1u << (CB_VBTN_FIRST + k);
}

/* ---- driving queries -------------------------------------------------------------------------------------- */

static int pad_control_down(const CxInput *c, int i, int control) {
    SDL_Joystick *j = c->joy[i];
    if (!j) return 0;
    if (control >= CB_VBTN_FIRST && control < CB_VBTN_FIRST + CB_VBTN_COUNT && c->b.pad[i].info.std && c->b.pad[i].info.vbtn_axis[control - CB_VBTN_FIRST] >= 0)
        return vbtn_down(c, i, control - CB_VBTN_FIRST);
    if (control < CB_BIND_BUTTONS) return control < SDL_JoystickNumButtons(j) && SDL_JoystickGetButton(j, control);
    int p = (control - CB_BIND_BUTTONS) / 4, d = (control - CB_BIND_BUTTONS) % 4;
    if (p >= SDL_JoystickNumHats(j)) return 0;
    Uint8 h = SDL_JoystickGetHat(j, p);
    static const Uint8 mask[4] = { SDL_HAT_DOWN, SDL_HAT_UP, SDL_HAT_LEFT, SDL_HAT_RIGHT };
    return (h & mask[d]) != 0;
}

static int pad_action_down(const CxInput *c, int action, uint32_t mask) {
    for (int i = 0; i < CB_MAX_PADS; i++) {
        if (!c->b.pad[i].present || !(mask & CX_SRC_PAD(i))) continue;
        for (int k = 0; k < 32; k++)
            if (c->b.pad[i].dev.binding[k] == action && pad_control_down(c, i, k)) return 1;
    }
#ifdef CX_SRC_TOUCH
    if ((mask & CX_SRC_TOUCH) && action > 0 && action < 32 && (c->virt_held & (1u << action))) return 1;
#else
    if (action > 0 && action < 32 && (c->virt_held & (1u << action))) return 1;
#endif
    return 0;
}

int cx_action_down(const CxInput *c, const Uint8 *keys, int action) {
    return cx_action_down_src(c,keys,action,c->drive_sources?c->drive_sources:CX_SRC_ALL);
}

#if defined(N2_IOS) || defined(N2_ANDROID)
/* Controllers connected or removed after launch (SDL also sends ADDED for pads
 * present at startup, which are skipped because a slot already holds them). */
static void cx_hotplug(CxInput *c, const SDL_Event *e) {
    if (e->type == SDL_JOYDEVICEADDED) {
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(e->jdevice.which);
        for (int i = 0; i < CB_MAX_PADS; i++)
            if (c->joy[i] && SDL_JoystickInstanceID(c->joy[i]) == id) return;
        for (int i = 0; i < CB_MAX_PADS; i++) {
            if (c->joy[i]) continue;
            open_pad(c, e->jdevice.which, i);
            if (!c->b.pad[i].present) return;
            memset(c->hat_prev[i], 0, sizeof c->hat_prev[i]);
            if (c->profile) cs_pads_load(c->profile, &c->b);
            return;
        }
    } else if (e->type == SDL_JOYDEVICEREMOVED) {
        for (int i = 0; i < CB_MAX_PADS; i++) {
            if (!c->joy[i] || SDL_JoystickInstanceID(c->joy[i]) != e->jdevice.which) continue;
            if (c->gc[i]) SDL_GameControllerClose(c->gc[i]);
            SDL_JoystickClose(c->joy[i]);
            c->gc[i] = NULL; c->joy[i] = NULL;
            memset(&c->b.pad[i], 0, sizeof c->b.pad[i]);
            memset(c->hat_prev[i], 0, sizeof c->hat_prev[i]);
        }
    }
}
#endif


uint32_t cx_joy_edges(CxInput *c, const SDL_Event *e) {
    uint32_t out = c->virt_edge;
    c->virt_edge = 0;
    if (e->type == SDL_JOYBUTTONDOWN) {
        for (int i = 0; i < CB_MAX_PADS; i++) {
            if (!c->joy[i] || SDL_JoystickInstanceID(c->joy[i]) != e->jbutton.which) continue;
            int b = e->jbutton.button;
            if (b >= 0 && b < CB_BIND_BUTTONS) { int a = c->b.pad[i].dev.binding[b]; if (a > 0 && a < 32) out |= 1u << a; }
        }
    } else if (e->type == SDL_CONTROLLERAXISMOTION) {
        for (int i = 0; i < CB_MAX_PADS; i++) {
            if (!c->joy[i] || SDL_JoystickInstanceID(c->joy[i]) != e->caxis.which || !c->b.pad[i].info.std) continue;
            for (int k = 0; k < CB_VBTN_COUNT; k++) {
                if (c->b.pad[i].info.vbtn_axis[k] < 0 ||
                    e->caxis.axis != (k ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT)) continue;
                Uint8 now = e->caxis.value > CX_TRIGGER_PRESS;
                int fresh = now && !c->vbtn_prev[i][k];
                c->vbtn_prev[i][k] = now;
                int a = c->b.pad[i].dev.binding[CB_VBTN_FIRST + k];
                if (fresh && a > 0 && a < 32) out |= 1u << a;
            }
        }
    } else if (e->type == SDL_JOYHATMOTION) {
        static const Uint8 mask[4] = { SDL_HAT_DOWN, SDL_HAT_UP, SDL_HAT_LEFT, SDL_HAT_RIGHT };
        for (int i = 0; i < CB_MAX_PADS; i++) {
            if (!c->joy[i] || SDL_JoystickInstanceID(c->joy[i]) != e->jhat.which) continue;
            int h = e->jhat.hat;
            if (h < 0 || h >= CB_BIND_POVS) continue;
            Uint8 now = e->jhat.value, fresh = (Uint8)(now & ~c->hat_prev[i][h]);
            c->hat_prev[i][h] = now;
            for (int d = 0; d < 4; d++) {
                if (!(fresh & mask[d])) continue;
                int a = c->b.pad[i].dev.binding[CB_BIND_BUTTONS + 4 * h + d];
                if (a > 0 && a < 32) out |= 1u << a;
            }
        }
    }
#if defined(N2_IOS) || defined(N2_ANDROID)
    cx_hotplug(c, e);
#endif
    return out;
}

int cx_key_is(const CxInput *c, int scancode, int action) {
    if (c->drive_sources & CX_SRC_LEFT_KEYS) return action > 0 && cx_split_key(scancode,0)==action;
    int k[2];
    int n = cb_kb_keys(&c->b.kb, action, k);
    for (int i = 0; i < n; i++) if (k[i] == scancode) return 1;
    return 0;
}

int cx_key_bound(const CxInput *c, int scancode) {
    CbRow rows[CB_MAX_ROWS];
    int n = cb_rows(CB_CLASS_KEYBOARD, rows);
    for (int i = 0; i < n; i++) if (cx_key_is(c, scancode, rows[i].action)) return 1;
    return 0;
}

int cx_joy_button_is(const CxInput *c, SDL_JoystickID instance, int button, int action) {
    if (button < 0 || button >= CB_BIND_BUTTONS) return 0;
    for (int i = 0; i < CB_MAX_PADS; i++)
        if (c->joy[i] && SDL_JoystickInstanceID(c->joy[i]) == instance) return c->b.pad[i].dev.binding[button] == action;
    return 0;
}

static float axis_unit(const CxInput *c, int pad, int offset) {      /* -1..1 */
    const CbPadInfo *in = &c->b.pad[pad].info;
    if (offset >= 4 * CB_TRIGGER_SLOT && in->std && in->std_trigger_axis[0] >= 0)
        return (float)trigger_value(c, pad, offset / 4 - CB_TRIGGER_SLOT) / 32767.0f;
    int slot = offset / 4;
    if (!c->joy[pad] || slot >= SDL_JoystickNumAxes(c->joy[pad])) return 0.0f;
    float v = (float)axis_value(c, pad, slot) / 32768.0f;
    return v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
}
static float dead(float v) {
    float a = v < 0 ? -v : v;
    if (a <= AXIS_DEADZONE) return 0.0f;
    a = (a - AXIS_DEADZONE) / (1.0f - AXIS_DEADZONE);
    return v < 0 ? -a : a;
}

/* Pad axes. Steering: positive steering-axis output times its direction is right. Combined pedals: output
 * times the combined direction is brake when positive, throttle when negative (the capture stores the
 * direction that way, CONTROLS_SPEC 6.5). A separate pedal axis counts only past its rest side. */
static float pad_throttle(const CxInput *c, uint32_t mask) {
    float best = 0.0f;
    for (int i = 0; i < CB_MAX_PADS; i++) {
        const StInputDevice *d = &c->b.pad[i].dev;
        if (!c->b.pad[i].present || !(mask & CX_SRC_PAD(i))) continue;
        float t = 0.0f;
        if (d->combined_mode && d->assigned[CB_ROLE_COMBINED]) t = -dead(axis_unit(c, i, d->axis[CB_ROLE_COMBINED]) * (float)d->dir[CB_ROLE_COMBINED]);
        else {
            if (d->assigned[CB_ROLE_THROTTLE]) { float v = dead(axis_unit(c, i, d->axis[CB_ROLE_THROTTLE]) * (float)d->dir[CB_ROLE_THROTTLE]); if (v > 0) t += v; }
            if (d->assigned[CB_ROLE_BRAKE]) { float v = dead(axis_unit(c, i, d->axis[CB_ROLE_BRAKE]) * (float)d->dir[CB_ROLE_BRAKE]); if (v > 0) t -= v; }
        }
        if ((t < 0 ? -t : t) > (best < 0 ? -best : best)) best = t;
    }
    return best;
}

float cx_throttle_src(const CxInput *c, const Uint8 *keys, uint32_t mask) {
    if (cx_action_down_src(c, keys, CB_ACT_THROTTLE, mask)) return 1.0f;      /* throttle wins over brake */
    if (cx_action_down_src(c, keys, CB_ACT_BRAKE, mask)) return -1.0f;
    return pad_throttle(c, mask);
}

float cx_steer_src(const CxInput *c, const Uint8 *keys, uint32_t mask) {
    float s = (cx_action_down_src(c, keys, CB_ACT_STEER_LEFT, mask) ? 1.0f : 0.0f) - (cx_action_down_src(c, keys, CB_ACT_STEER_RIGHT, mask) ? 1.0f : 0.0f);
    if (s != 0.0f) return s;
    for (int i = 0; i < CB_MAX_PADS; i++) {
        const StInputDevice *d = &c->b.pad[i].dev;
        if (!c->b.pad[i].present || !(mask & CX_SRC_PAD(i)) || !d->assigned[CB_ROLE_STEER]) continue;
        float r = dead(axis_unit(c, i, d->axis[CB_ROLE_STEER]) * (float)d->dir[CB_ROLE_STEER]);
        if (r != 0.0f) return -r;                                    /* right is negative in the driving code */
    }
    return 0.0f;
}

float cx_throttle(const CxInput *c, const Uint8 *keys) {
    return cx_throttle_src(c,keys,c->drive_sources?c->drive_sources:CX_SRC_ALL);
}
float cx_steer(const CxInput *c, const Uint8 *keys) {
    return cx_steer_src(c,keys,c->drive_sources?c->drive_sources:CX_SRC_ALL);
}

/* Fixed split keys are a session policy, not a second persisted binding table. */
int cx_split_key(int key, int right) {
    if (right) {
        switch (key) {
        case SDL_SCANCODE_UP: return CB_ACT_THROTTLE;
        case SDL_SCANCODE_DOWN: return CB_ACT_BRAKE;
        case SDL_SCANCODE_LEFT: return CB_ACT_STEER_LEFT;
        case SDL_SCANCODE_RIGHT: return CB_ACT_STEER_RIGHT;
        case SDL_SCANCODE_RSHIFT: return CB_ACT_HANDBRAKE;
        case SDL_SCANCODE_INSERT: return CB_ACT_CAMERA;
        case SDL_SCANCODE_DELETE: return CB_ACT_LOOK_BACK;
        default: return 0;
        }
    }
    switch (key) {
    case SDL_SCANCODE_W: return CB_ACT_THROTTLE;
    case SDL_SCANCODE_S: return CB_ACT_BRAKE;
    case SDL_SCANCODE_A: return CB_ACT_STEER_LEFT;
    case SDL_SCANCODE_D: return CB_ACT_STEER_RIGHT;
    case SDL_SCANCODE_SPACE: return CB_ACT_HANDBRAKE;
    case SDL_SCANCODE_C: return CB_ACT_CAMERA;
    case SDL_SCANCODE_B: return CB_ACT_LOOK_BACK;
    case SDL_SCANCODE_ESCAPE: return CB_ACT_PAUSE;
    default: return 0;
    }
}

uint32_t cx_event_source(const CxInput *c, const SDL_Event *e) {
    SDL_JoystickID id;
    switch (e->type) {
    case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP: id=e->jbutton.which; break;
    case SDL_JOYHATMOTION: id=e->jhat.which; break;
    case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: id=e->cbutton.which; break;
    case SDL_JOYDEVICEREMOVED: id=e->jdevice.which; break;
    default: return e->type==SDL_KEYDOWN || e->type==SDL_KEYUP ? CX_SRC_KEYBOARD : 0;
    }
    for (int i=0;i<CB_MAX_PADS;i++)
        if (c->joy[i] && SDL_JoystickInstanceID(c->joy[i])==id) return CX_SRC_PAD(i);
    return 0;
}

int cx_action_down_src(const CxInput *c, const Uint8 *keys, int action, uint32_t mask) {
    if (action > 0 && keys && (mask & (CX_SRC_LEFT_KEYS|CX_SRC_RIGHT_KEYS)))
        for (int k=1;k<SDL_NUM_SCANCODES;k++)
            if (keys[k] && (((mask & CX_SRC_LEFT_KEYS) && cx_split_key(k,0)==action) ||
                            ((mask & CX_SRC_RIGHT_KEYS) && cx_split_key(k,1)==action))) return 1;
    if (mask & CX_SRC_KEYBOARD) {
        int k[2], n=cb_kb_keys(&c->b.kb, action, k);
        for (int i=0;i<n;i++) if (keys && k[i] > 0 && k[i] < SDL_NUM_SCANCODES && keys[k[i]]) return 1;
    }
    return pad_action_down(c, action, mask);
}
