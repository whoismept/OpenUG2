/* main_menu.c -- see main_menu.h. Built on the same view code as the pause menu and the shops
 * (gui_view.c): a screen is a loaded package, its icon carousel is bound by the authored object names
 * and the state machine (gui_carousel.c) is written into it; the authored scripts animate. */
#include "main_menu.h"
#include "gui_nav.h"
#include "gui_view.h"
#include "gui_carousel.h"
#include "gui_dialog.h"
#include "options_menu.h"
#include "race.h"
#include "ugui/ugui_gl.h"
#include "ugui/ugui_assets.h"
#include "ugui/ugui_scene.h"
#include "ugui/ugui_ui.h"
#include "rhi.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Authored object names (case-insensitive name hashes). */
#define N_PLAYER      0xEB406FECu    /* "PLAYER NAME" (UI_Main, UI_StartCareer) */
#define N_CASH        0xEB3A688Au    /* "$999999999" */
#define N_HELP        0x00169268u    /* "Help" and its button token: no help screen here */
#define N_HELP_KEY    0xA314F2BAu
#define N_PRESS       0xC4DF3FF2u    /* UG_LS_Splash: "Please press START to begin" */
#define N_LICENSED    0x4B98C4B9u    /* its "Licensed by Some Company" placeholder line */
#define G_PRESS_GROUP 0x000D0B44u    /* the group holding the prompt; Init leaves it at alpha 0 */
#define S_FADE_IN     0x5B0D9106u

/* Language keys. */
#define K_PRESS_ENTER 0x1F182080u    /* "Press Enter Key" */
#define K_MAIN_MENU   0x1398F642u    /* "Main Menu" */
#define K_CAREER      0x5E7E1192u    /* "Career" */
#define K_RESUME      0xE072DB21u    /* "Resume Career" */
#define K_NEW         0x97B1DCDAu    /* "Start New Career" */
#define K_LOAD        0x2CD70470u    /* "Load Career" */
#define K_ASK_QUIT    0x9DE6B485u    /* "Are you sure you want to quit?" */
#define K_ASK_OVER    0x4E20C880u    /* "Overwrite Existing Save Game?" */
#define K_BACK        0x001335F0u
#define K_CONTINUE    0x9F1B2C7Au
#define K_QUIT_GAME   0x1C101778u

/* UI_PC_Help_Bar.fng, as under the shop screens: ICON_1..3 with their labels are Quit Game, Continue,
   Back. */
#define HB_PACKAGE    "UI_PC_Help_Bar.fng"
#define HB_CASH       0xEB3A688Au
#define HB_PLAYER     0xEB406FECu
static const uint32_t hb_icon[6] = { 0x62376D18u, 0x62376D19u, 0x62376D1Au, 0x62376D1Bu, 0x62376D1Cu, 0x62376D1Du };
static const uint32_t hb_text[6] = { 0xB8A7C6CCu, 0xB8A7C6CDu, 0xB8A7C6CEu, 0xB8A7C6CFu, 0xB8A7C6D0u, 0xB8A7C6D1u };
static const uint32_t hb_glow[6] = { 0xE0AE8220u, 0xA444D16Eu, 0xA444D16Fu, 0xA444D171u, 0xA444D170u, 0xA444D172u };

/* One carousel entry: its icon (stored texture name), label and what it does. */
typedef enum { DO_NONE, DO_CAREER, DO_RESUME, DO_NEW, DO_OPTIONS, DO_QUICK, DO_CUSTOMIZE, DO_PROFILES, DO_SELECT, DO_CREATE, DO_DELETE, DO_FREE } MmDo;
typedef struct { const char *icon; uint32_t key; const char *en; MmDo act; } MmEntry;

/* Career, Quick Race, Customize, Profile Manager and Options work; other modes stay disabled. */
static const MmEntry main_entries[] = {
    { "MAIN_ICON_CAREER",        K_CAREER,    "Career",          DO_CAREER },
    { "MAIN_ICON_QUICK_RACE",    0x24909FD7u, "Quick Race",      DO_QUICK },
    { "MAIN_ICON_GO_ONLINE",     0x7B63FF85u, "Online",          DO_NONE },
    { "MAIN_ICON_LAN",           0x84E79DFFu, "Online LAN",      DO_NONE },
    { "MAIN_ICON_CUSTOMIZE_CAR", 0xA53039A3u, "Customize",       DO_CUSTOMIZE },
    { "MAIN_ICON_PROFILE_MANAG", 0xBCB18F38u, "Profile Manager", DO_PROFILES },
    { "MAIN_ICON_OPTIONS",       0xED1F0B2Cu, "Options",         DO_OPTIONS },
};
/* Load Career shares the profile chooser. */
static const MmEntry career_resume = { "MAIN_ICON_CAREER", K_RESUME, "Resume Career", DO_RESUME };
static const MmEntry career_new_e  = { "MAIN_ICON_NEW_CAREER", K_NEW, "Start New Career", DO_NEW };
static const MmEntry career_load   = { "MAIN_ICON_LOAD_CAREER", K_LOAD, "Load Career", DO_SELECT };

/* Customize: the shops, in shop.h's order, with their icons and names. */
static const MmEntry cust_shop[] = {
    { "SHOP_ICON_BODY",        0x0B9253E9u, "Body Shop",            DO_CUSTOMIZE },
    { "SHOP_ICON_INTERIORS",   0x1CBFA047u, "Car Specialties Shop", DO_CUSTOMIZE },
    { "SHOP_ICON_GRAPHIC",     0x373DAD1Au, "Graphics Shop",        DO_CUSTOMIZE },
    { "SHOP_ICON_PERFORMANCE", 0x35B4E6B3u, "Performance Shop",     DO_CUSTOMIZE },
};
#define K_CUST_CAR    0x61032CE5u    /* "Customize Car Select" */
#define K_CUST        0x059710BDu    /* "Customize Car" */

/* Quick Race modes: icon, "Race Mode" label and race.h's kind. */
static const struct { const char *icon; uint32_t key; const char *en; int kind; } qr_mode[] = {
    { "MODE_ICON_CIRCUIT",         0x268D063Cu, "Circuit",  1 },
    { "MODE_ICON_SPRINT",          0x9EC5F82Fu, "Sprint",   2 },
    { "MODE_ICON_STREET_CROSS",    0x0FDA6758u, "Street X", 5 },
    { "MODE_ICON_DRAG",            0x35102EDFu, "Drag",     3 },
    { "MODE_ICON_DRIFT",           0x3A10A7C2u, "Drift",    4 },
    { "MODE_ICON_U_RACING_LEAGUE", 0xC786C4E7u, "Underground Racing League", 6 },
    { "MODE_ICON_FREE_RUN",       0x6F2421B7u, "Free Run", -1 },
};
#define QR_MODES ((int)(sizeof qr_mode / sizeof qr_mode[0]))
#define K_QR_MODE     0x679CE5E6u    /* "Quick Race Mode Select" */
#define K_QR_TRACK    0x6AF70496u    /* "Quick Race Track Select" */
#define K_QR_CAR      0x6563A4D7u    /* "Quick Race Car Select" */
/* UI_QRTrackSelect */
#define N_TR_MASTER   0x1CF6F873u    /* the carousel's master slot, its caption and its pool of slots */
#define N_TR_TITLE    0xF601F2D4u
#define N_TR_SLOT     0xF5FF3DBCu
#define N_TR_MAP      0x90FE80F3u    /* the 261 x 261 map picture (Track4000_map) */
#define N_TR_DEBUG    0x53C956C4u    /* "Track Number DEBUG" */
#define N_TR_TYPE     0x15E1351Bu    /* values of Race Type, Distance and Best Lap */
#define N_TR_LENGTH   0x080C9DAAu
#define N_TR_BEST     0x0555EECAu
/* UI_QRCarSelect; its bars are the car lot's */
#define N_QC_LOGO     0xB05DD708u
#define N_QC_BADGE    0x3E01AD1Du
#define N_QC_NAME     0xEE61D7D3u    /* "DEFAULT STRING" line */
#define N_QC_MODE     0xA9205BD8u    /* Race Mode value */
#define N_QC_CUSTOM   0xA936C3A2u    /* "Customize" and its console button: it is on the main menu here */
#define N_QC_CUSTOM_B 0x89782734u
#define N_QC_ACCEPT   0xAB9F2841u
#define N_QC_FILTER   0x3E81DE59u    /* "Filter type goes here" between its two arrows */
#define N_QC_FILTER_L 0xCF6F0439u
#define N_QC_FILTER_R 0xABA93D3Fu
#define K_DELETE      0x4100ADA8u    /* "Delete" */
#define K_ASK_DELETE  0x367161F5u    /* "Would you like to delete this customized car?" */
static const struct { uint32_t key; const char *en; } car_filter[MM_CAR_FILTERS] = {
    { 0xE798A2F7u, "Stock Cars" }, { 0xE7AB43D3u, "My Cars" }, { 0x8D0DAFECu, "Career Cars" } };
#define S_SHOW        0x001CA7C0u

enum { DLG_NONE, DLG_QUIT, DLG_OVERWRITE, DLG_DELETE, DLG_PROFILE_DELETE, DLG_ERROR };

struct MainMenu {
    UgAssets assets;
    UgSkin skin;
    UgGL *gl;
    UgCanvas canvas;
    UgCtx ui;
    int assets_open, compatible;
    float ui_ms;
    int open;
    MmScreen shown;
    int saved;                    /* a career is saved */
    GvScreen scr;
    GvScreen bar;
    int bar_hover;
    int visual;
    int pointer_wait;             /* wait for the new screen to be updated */
    GvCarousel cv;
    GuiCarousel car;
    MmEntry entry[GC_MAX];
    int n;
    char label[GC_MAX][48];
    unsigned move_serial; int move_dir;
    GuiDialog dlg; int dlg_kind;
    GvDialog dlg_v; int dlg_loaded, dlg_failed, dlg_dimmed;
    MmAction pending;
    FeProfile *profiles;
    int profile_operation, profile_selected, key_focus, nkeys, key_nodes[96];
    char edit_name[ST_NAME_MAX + 1], question[160];
    /* Quick Race */
    const MmTrack *tracks; int ntracks;
    const MmCar *cars; int ncars;
    int mode;                     /* index into qr_mode */
    int track, shown_track;       /* index into tracks; the one whose map is up */
    int qcar;
    int pick[256], npick, at;     /* the cars of the filter in use, and qcar's place among them */
    int filter[2], cust;          /* Quick Race's and Customize's filter (-1 not chosen yet); the one in use */
    int shop;                     /* Customize: the shop last chosen */
    int list[256], nlist, off;    /* the mode's tracks, and the carousel's window over them */
    int launching;
    MmRace *race;                 /* lent by the host */
    OptionsMenu opt; GvList opt_v;
    OmHostRow row[4];
    float bars[3][3];
    char length[32];
    char status[256];
};

static int can_delete(const MainMenu *m) { return m->shown == MM_CUST_CAR && m->filter[1] == MM_CARS_MINE; }
static void drop_bar(MainMenu *m) { if (m->bar.loaded) gv_screen_free(&m->bar); }
static void load_bar(MainMenu *m) {
    if (m->bar.loaded || !m->assets_open || !m->compatible || m->shown == MM_SPLASH) return;
    if (!gv_screen_load(&m->bar, &m->assets, HB_PACKAGE)) { drop_bar(m); return; }
    static const uint32_t keys[5] = { K_QUIT_GAME, K_CONTINUE, K_BACK, 0, K_DELETE };   /* the fourth lies over the car's name */
    static const char *const fallback[5] = { "Quit Game", "Continue", "Back", "", "Delete" };
    for (int i = 0; i < 6; i++) {
        /* the main menu has nothing to go back to; the option screens show Quit Game and Back (SPEC_GUI 7) */
        int on = i == 0 || (i == 1 && m->shown != MM_OPTIONS) || (i == 2 && m->shown != MM_MAIN) || (i == 4 && can_delete(m));
        if (on) gv_set_text(&m->bar, hb_text[i], gv_text(&m->assets, keys[i], fallback[i]));
        gv_set_hidden(&m->bar, hb_icon[i], !on); gv_set_hidden(&m->bar, hb_text[i], !on);
        gv_set_hidden(&m->bar, hb_glow[i], 1);
    }
    gv_set_hidden(&m->bar, HB_PLAYER, 1);
    gv_set_hidden(&m->bar, HB_CASH, 1);
    m->bar_hover = -1;
    m->bar.scene.hide_hint_text = 0;   /* PC button labels, not console hints */
}
static int bar_button_at(const MainMenu *m, float x, float y) {
    if (!m->bar.loaded) return -1;
    for (int i = 0; i < 5; i++) {
        int n = ug_scene_find_name(&m->bar.scene, hb_icon[i]);
        if (n < 0 || !m->bar.scene.nodes[n].visible || m->bar.scene.nodes[n].app_hidden) continue;
        float cx = m->bar.scene.nodes[n].we + 320.0f, cy = m->bar.scene.nodes[n].wf + 240.0f;
        if (fabsf(x - cx) <= 72.0f && fabsf(y - cy) <= 12.0f) return i;
    }
    return -1;
}
static void bar_glow(MainMenu *m, int hover) {
    if (hover == m->bar_hover) return;
    m->bar_hover = hover;
    for (int i = 0; i < 5 && m->bar.loaded; i++) gv_set_hidden(&m->bar, hb_glow[i], i != hover);
}

static void drop_dialog(MainMenu *m) {
    if (m->dlg_loaded) gv_dialog_close(&m->dlg_v);
    m->dlg_loaded = 0;
    if (m->dlg_dimmed && m->scr.loaded) {
        gv_screen_dim(&m->scr, 0);
        int r = ug_scene_find_name(&m->scr.scene, 0xABA93D3Fu);   /* the car screens' DIM hides this filter arrow for good */
        if (r >= 0) ug_scene_start_script(&m->scr.scene, r, 0x03D8EABCu);   /* its own UNDIM */
    }
    m->dlg_dimmed = 0;
}
/* A Yes / No question in GenericDialog_SMALL, focus on No. */
static void open_dialog(MainMenu *m, int kind) {
    GdSpec spec; gd_spec(&spec, GD_DEFAULTS, NULL);
    spec.message_key = kind == DLG_QUIT ? K_ASK_QUIT : kind == DLG_DELETE ? K_ASK_DELETE : K_ASK_OVER;
    spec.message = kind == DLG_QUIT ? "Are you sure you want to quit?" : kind == DLG_DELETE ? "Would you like to delete this customized car?" : "Overwrite Existing Save Game?";
    if (kind == DLG_PROFILE_DELETE || kind == DLG_ERROR) {
        if (kind == DLG_ERROR) gd_spec(&spec, GD_NOTICE, NULL);
        spec.message_key = 0; spec.message = m->question;
    }
    gd_open(&m->dlg, &spec);
    m->dlg_kind = kind;
    m->dlg_failed = 0;
}

static void drop_screen(MainMenu *m) {
    if (m->scr.loaded) gv_screen_free(&m->scr);
    m->visual = 0;
    m->nkeys = m->key_focus = 0;
}

static const char *qr_track_name(const MainMenu *m, int track);

static void build_entries(MainMenu *m, MmScreen s) {
    m->n = 0;
    if (s == MM_MAIN) {
        for (size_t i = 0; i < sizeof main_entries / sizeof *main_entries && m->n < GC_MAX; i++) m->entry[m->n++] = main_entries[i];
    } else if (s == MM_CAREER) {
        if (m->saved) m->entry[m->n++] = career_resume;
        m->entry[m->n++] = career_new_e;
        m->entry[m->n++] = career_load;
    } else if (s == MM_PROFILE) {
        m->entry[m->n++] = (MmEntry){ "MAIN_ICON_PROFILE_MANAG", 0, "Create", DO_CREATE };
        m->entry[m->n++] = (MmEntry){ "MAIN_ICON_LOAD_CAREER", K_LOAD, "Load", DO_SELECT };
        m->entry[m->n++] = (MmEntry){ "MAIN_ICON_PROFILE_MANAG", 0, "Delete", DO_DELETE };
    } else if (s == MM_PROFILE_PICK && m->profiles) {
        int first = m->profile_selected / GC_MAX * GC_MAX;
        for (int i = first; i < m->profiles->count && m->n < GC_MAX; i++)
            m->entry[m->n++] = (MmEntry){ "MAIN_ICON_PROFILE_MANAG", 0, m->profiles->names[i], DO_SELECT };
    } else if (s == MM_CUST_SHOP) {
        for (size_t i = 0; i < sizeof cust_shop / sizeof *cust_shop; i++) m->entry[m->n++] = cust_shop[i];
    } else if (s == MM_QR_MODE) {
        for (int k = 0; k < QR_MODES; k++) {   /* a mode none of whose tracks is installed cannot be chosen */
            int any = qr_mode[k].kind < 0;
            for (int i = 0; i < m->ntracks && !any; i++) any = m->ncars > 0 && mm_track_eligible(m->tracks[i].kind, qr_mode[k].kind, qr_track_name(m, i));
            m->entry[m->n++] = (MmEntry){ qr_mode[k].icon, qr_mode[k].key, qr_mode[k].en,
                                         any ? (qr_mode[k].kind < 0 ? DO_FREE : DO_QUICK) : DO_NONE };
        }
    }
}

/* ---- Quick Race ---- */
static const OmText t_count[MM_MAX_LAPS] = { {0,"1"}, {0,"2"}, {0,"3"}, {0,"4"}, {0,"5"}, {0,"6"}, {0,"7"}, {0,"8"}, {0,"9"}, {0,"10"} };
static const OmText t_skill[3] = { { 0x1A84D5E7u, "Easy" }, { 0x632B8DA7u, "Medium" }, { 0xDBBCF37Cu, "Hard" } };
static const OmText t_onoff[2] = { { OM_KEY_OFF, "Off" }, { OM_KEY_ON, "On" } };
static const OmText t_way[2] = { { 0x9E4C4648u, "Forward" }, { 0x22F254AFu, "Reverse" } };
static const OmText t_level[4] = { { 0x001A076Fu, "None" }, { OM_KEY_LOW, "Low" }, { 0x632B8DA7u, "Medium" }, { OM_KEY_HIGH, "High" } };
/* The settings the engine has for screen `s`; 0 when there is nothing to ask and the screen is passed over. */
static int qr_rows(MainMenu *m, MmScreen s) {
    int n = 0;
    MmRace *r = m->race;
    if (!r) return 0;
    if (s == MM_QR_MODE_OPT) {
        int url = qr_mode[m->mode].kind == N2_RACE_URL;
        m->row[n++] = (OmHostRow){ 0x3384A679u, "Opponents", t_count, url ? 5 : 3, &r->opponents[url] };
        m->row[n++] = (OmHostRow){ 0x4D156786u, "Difficulty", t_skill, 3, &r->difficulty };
        m->row[n++] = (OmHostRow){ 0x8B8E913Au, "Catch Up", t_onoff, 2, &r->catch_up };
    } else if (s == MM_QR_TRACK_OPT && m->track < m->ntracks) {
        int knockout = m->tracks[m->track].kind == N2_RACE_CIRCUIT;
        if (m->tracks[m->track].circuit && !(knockout && r->lap_knockout)) m->row[n++] = (OmHostRow){ 0x0018B36Fu, "Laps", t_count, MM_MAX_LAPS, &r->laps };
        if (m->tracks[m->track].reverse) m->row[n++] = (OmHostRow){ 0xA88FFEB4u, "Track Direction", t_way, 2, &r->reverse };
        if (m->tracks[m->track].traffic) m->row[n++] = (OmHostRow){ 0xEB9DFC09u, "Traffic Level", t_level, 4, &r->traffic };
        if (knockout) m->row[n++] = (OmHostRow){ 0x7FD73849u, "Lap KO", t_onoff, 2, &r->lap_knockout };
    }
    if (s == MM_QR_TRACK_OPT && m->track < m->ntracks && m->tracks[m->track].kind==N2_RACE_STREETX)
        m->row[n++] = (OmHostRow){ 0, "Players", t_count, 2, &r->local_players };
    return n;
}
static int qr_options(const MainMenu *m) { return m->shown == MM_QR_MODE_OPT || m->shown == MM_QR_TRACK_OPT; }
static const char *qr_track_name(const MainMenu *m, int track);
static int cars_available(const MainMenu *m) { return m->cars && m->ncars > 0; }
static int car_screen(const MainMenu *m) { return m->shown == MM_QR_CAR || m->shown == MM_CUST_CAR; }
static int qr_available(const MainMenu *m) {
#ifdef MM_HAS_FREE_RUN
    return m->cars && m->ncars > 0;
#else
    return m->tracks && m->ntracks > 0 && m->cars && m->ncars > 0;
#endif
}
static void qr_list(MainMenu *m) {
    m->nlist = 0;
    for (int i = 0; i < m->ntracks && m->nlist < (int)(sizeof m->list / sizeof m->list[0]); i++)
        if (mm_track_eligible(m->tracks[i].kind, qr_mode[m->mode].kind, qr_track_name(m, i))) m->list[m->nlist++] = i;   /* the few without a name are test tracks */
}
static int qr_pos(const MainMenu *m) { return m->off + m->car.cur; }   /* focused place in the list */
/* The carousel has ten slots: they show the part of the list around place `pos`. */
static void qr_window(MainMenu *m, int pos) {
    int n = m->nlist < GC_MAX ? m->nlist : GC_MAX;
    m->off = pos - n / 2;
    if (m->off > m->nlist - n) m->off = m->nlist - n;
    if (m->off < 0) m->off = 0;
    gc_set_entries(&m->car, n, NULL);
    gc_snap_to(&m->car, pos - m->off);
}
static const char *qr_track_name(const MainMenu *m, int track) {
    if (!m->assets_open) return "Track";   /* headless menu input remains usable */
    char key[24]; snprintf(key, sizeof key, "TRACK_NAME_%d", m->tracks[track].id);
    return gv_text(&m->assets, ug_hash_upper(key), "");
}
/* Library index + 1 of a track's own map, loaded from its file the first time; 0 when it has none. */
static int qr_map(MainMenu *m, int track) {
    char name[24]; snprintf(name, sizeof name, "TRACKMAP%d", m->tracks[track].id);
    int t = gv_texture_named(&m->assets, name);
    if (!t) {
        char rel[40]; snprintf(rel, sizeof rel, "TRACKS/%s.BIN", name);
        if (ug_assets_add_textures(&m->assets, rel)) t = gv_texture_named(&m->assets, name);
        const UgTexture *tx = t ? &m->assets.tex.t[t - 1] : NULL;
        uint8_t *px = t ? (uint8_t *)ug_texlib_pixels(&m->assets.tex, t - 1) : NULL;
        size_t n = px ? (size_t)tx->w * (size_t)tx->h : 0, k = 0;
        while (k < n && !px[4 * k + 3]) k++;
        if (k == n) for (k = 0; k < n; k++) px[4 * k + 3] = 255;   /* the maps are opaque pictures stored with an all-zero alpha */
    }
    return t;
}
static void show_text(MainMenu *m, uint32_t name, const char *text) {   /* lines whose Init leaves them faint */
    gv_set_text(&m->scr, name, text);
    int n = ug_scene_find_name(&m->scr.scene, name);
    if (n >= 0) { float white[4] = { 255, 255, 255, 255 }; ug_scene_app_write(&m->scr.scene, n, UG_P_COLOR, 4, white); }
}

/* ---- the car screens' filters ---- */
static int car_in(const MainMenu *m, int car, int filter) {
    const MmCar *c = &m->cars[car];
    return filter == MM_CARS_MINE ? c->custom : filter == MM_CARS_CAREER ? c->career && !m->cust : !m->cust || !c->custom;
}
static int cars_filter(MainMenu *m, int filter) {   /* 0 and nothing changed when it has no cars */
    int n = 0, at = 0;
    for (int i = 0; i < m->ncars && n < (int)(sizeof m->pick / sizeof m->pick[0]); i++)
        if (car_in(m, i, filter)) { if (i == m->qcar) at = n; m->pick[n++] = i; }
    if (!n) return 0;
    m->npick = n; m->at = at; m->qcar = m->pick[at];
    m->filter[m->cust] = filter;
    return 1;
}
/* Enters a car screen on the current car, in the filter used before while that still has it. */
static void cars_open(MainMenu *m, int customize) {
    static const int order[3] = { MM_CARS_MINE, MM_CARS_CAREER, MM_CARS_STOCK };
    m->cust = customize;
    int f = m->filter[customize];
    if (f >= 0 && car_in(m, m->qcar, f) && cars_filter(m, f)) return;
    for (int k = 0; k < 3; k++) if (car_in(m, m->qcar, order[k]) && cars_filter(m, order[k])) return;
}

static void load_screen(MainMenu *m, MmScreen s, int focus) {
    drop_screen(m);
    drop_bar(m);
    if (m->shown == MM_PROFILE_NAME && s != MM_PROFILE_NAME) SDL_StopTextInput();
    m->shown = s;
    m->pointer_wait = 1;
    build_entries(m, s);
    /* Keep keyboard/pad navigation live when authored art is missing. */
    gc_init(&m->car, GC_RAIL_HUB);
    int disabled_logic[GC_MAX] = {0};
    for (int i = 0; i < m->n; i++) {
        disabled_logic[i] = m->entry[i].act == DO_NONE ||
            (m->entry[i].act == DO_CUSTOMIZE && !cars_available(m));
#ifdef MM_HAS_PROFILES
#ifndef MM_HAS_FREE_RUN
        disabled_logic[i] |= (m->entry[i].act == DO_QUICK && !qr_available(m));
#endif
        disabled_logic[i] |= (m->entry[i].act == DO_PROFILES || m->entry[i].act == DO_SELECT) && !m->profiles;
#endif
    }
    gc_set_entries(&m->car, m->n, disabled_logic);
#if defined(MM_HAS_PROFILES) && !defined(MM_HAS_FREE_RUN)
    if (focus >= 0 && focus < m->n) gc_snap_to(&m->car, focus);
#else
    if (focus >= 0 && focus < m->n && !disabled_logic[focus]) gc_snap_to(&m->car, focus);
#endif
#ifdef MM_HAS_FREE_RUN
    if (s == MM_QR_TRACK) qr_window(m, focus);
    if (s == MM_QR_MODE_OPT || s == MM_QR_TRACK_OPT)
        om_open_host(&m->opt, s == MM_QR_MODE_OPT ? OM_SCREEN_QR_MODE : OM_SCREEN_QR_TRACK, m->row, qr_rows(m, s));
#endif
    if (s == MM_QR_CAR || s == MM_CUST_CAR) cars_open(m, s == MM_CUST_CAR);
    if (!m->assets_open || !m->compatible) return;
    if (s == MM_OPTIONS) { m->visual = 1; return; }   /* the host draws the option screens; only the bar is here */
    const char *name = s == MM_SPLASH ? "UG_LS_Splash.fng" : s == MM_MAIN ? "UI_Main.fng" :
                       s == MM_QR_MODE ? "UI_QRModeSelect.fng" : s == MM_QR_TRACK ? "UI_QRTrackSelect.fng" :
                       s == MM_QR_CAR || s == MM_CUST_CAR ? "UI_QRCarSelect.fng" : s == MM_CUST_SHOP ? "UI_ChooseCustomizeCategory.fng" :
                       s == MM_PROFILE_NAME ? "UI_VirtualKeyboard.fng" :
                       s == MM_PROFILE || s == MM_PROFILE_PICK ? "UI_ProfileManager.fng" :
                       s == MM_QR_MODE_OPT ? "UI_QRModeOptions.fng" : s == MM_QR_TRACK_OPT ? "UI_QRTrackOptions.fng" : "UI_StartCareer.fng";
    int ok = gv_screen_load(&m->scr, &m->assets, name);
    if (ok && s == MM_PROFILE_NAME) {
        m->nkeys = 0; m->key_focus = 0;
        for (int i = 0; i < m->scr.scene.n && m->nkeys < 96; i++) {
            const UgFngObject *o = m->scr.scene.nodes[i].obj;
            if (o->type == UG_OBJ_TEXT && o->parent_guid == 0x1130e && o->text)
                m->key_nodes[m->nkeys++] = i;
        }
        ok = m->nkeys > 0 && ug_scene_find_name(&m->scr.scene, 0x5dfa6642u) >= 0;
    } else if (ok && s == MM_SPLASH) {
        gv_set_text(&m->scr, N_PRESS, gv_text(&m->assets, K_PRESS_ENTER, "Press Enter Key"));
        gv_set_hidden(&m->scr, N_LICENSED, 1);
        int g = ug_scene_find_guid(&m->scr.scene, G_PRESS_GROUP);
        if (g >= 0) ug_scene_start_script(&m->scr.scene, g, S_FADE_IN);
    } else if (ok && s == MM_QR_TRACK) {
        gc_init(&m->car, GC_RAIL_HUB);
        gc_enable_fade(&m->car, 1);
        ok = gv_carousel_bind_pool(&m->cv, &m->scr, &m->car, N_TR_MASTER, N_TR_TITLE, N_TR_SLOT);
        for (int i = 0; ok && i < m->scr.scene.n; i++)   /* the pool holds more slots than the carousel uses */
            if (m->scr.scene.nodes[i].obj->name_hash == N_TR_SLOT) m->scr.scene.nodes[i].app_hidden = 1;
        if (ok) qr_window(m, focus);
        gv_set_hidden(&m->scr, N_TR_DEBUG, 1);
        int box = ug_scene_find_guid(&m->scr.scene, 937702);   /* a loose black box over the button bar */
        if (box >= 0) m->scr.scene.nodes[box].app_hidden = 1;
        m->shown_track = -1;
    } else if (ok && (s == MM_QR_MODE_OPT || s == MM_QR_TRACK_OPT)) {
        om_open_host(&m->opt, s == MM_QR_MODE_OPT ? OM_SCREEN_QR_MODE : OM_SCREEN_QR_TRACK, m->row, qr_rows(m, s));
        ok = gv_list_bind(&m->opt_v, &m->scr, &m->opt);
    } else if (ok && (s == MM_QR_CAR || s == MM_CUST_CAR)) {   /* one car at a time between the two arrows */
        gv_set_hidden(&m->scr, N_QC_BADGE, 1);
        gv_set_hidden(&m->scr, 0x687FDA31u, 1);          /* empty icon backing and its highlight */
        gv_set_hidden(&m->scr, 0xDF422345u, 1);
        gv_set_hidden(&m->scr, N_QC_CUSTOM, 1);
        gv_set_hidden(&m->scr, N_QC_CUSTOM_B, 1);
        gv_set_hidden(&m->scr, N_QC_ACCEPT, 1);
        gv_set_hidden(&m->scr, 0xD999B6E7u, 1);          /* a second filter text, above the screen */
        int mode = ug_scene_find_guid(&m->scr.scene, 925526);   /* the Race Mode box */
        if (mode >= 0 && s == MM_CUST_CAR) m->scr.scene.nodes[mode].app_hidden = 1;
        else if (mode >= 0) ug_scene_start_script(&m->scr.scene, mode, S_FADE_IN);
        int line = ug_scene_find_name(&m->scr.scene, N_QC_NAME);
        if (line >= 0) ug_scene_start_script(&m->scr.scene, line, S_SHOW);
        memset(m->bars, 0, sizeof m->bars);
    } else if (ok) {
        gc_init(&m->car, GC_RAIL_HUB);
        gc_enable_fade(&m->car, 1);
        ok = gv_carousel_bind(&m->cv, &m->scr, &m->car);
        if (ok) {
            int disabled[GC_MAX] = { 0 };
            for (int i = 0; i < m->n; i++) disabled[i] = disabled_logic[i];
            gc_set_entries(&m->car, m->n, disabled);
            if (focus >= 0 && focus < m->n && !disabled[focus]) gc_snap_to(&m->car, focus);
            for (int k = m->n; k < m->cv.nslots; k++) m->scr.scene.nodes[m->cv.slot[k]].app_hidden = 1;
            gv_set_hidden(&m->scr, N_HELP, 1);
            gv_set_hidden(&m->scr, N_HELP_KEY, 1);
            gv_set_hidden(&m->scr, N_PLAYER, 1);
            gv_set_hidden(&m->scr, N_CASH, 1);
        }
    }
    if (ok && s >= MM_QR_TRACK) {
        static const uint32_t unused[4] = { N_HELP, N_HELP_KEY, N_PLAYER, N_CASH };
        for (int i = 0; i < 4; i++) gv_set_hidden(&m->scr, unused[i], 1);
    }
    m->visual = ok;
    if (!ok) {
        snprintf(m->status, sizeof m->status, "%s", m->scr.status);
        fprintf(stderr, "main menu: %s; screen not drawn (no native fallback)\n", m->status);
        drop_screen(m);
    }
}

MainMenu *main_menu_create(const char *dataroot) {
    MainMenu *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    ug_cv_init(&m->canvas);
    ug_ctx_init(&m->ui);
    m->assets.main_face = -1;
    m->filter[0] = m->filter[1] = -1;
    m->assets_open = ug_assets_open_ingame(&m->assets, dataroot, NULL, m->status, sizeof m->status);
    if (m->assets_open) {
        ug_skin_resolve(&m->skin, &m->assets);
        const UgFace *face = ug_assets_main_face(&m->assets);
        m->compatible = face && face->tex > 0;
        if (m->compatible) {
            m->gl = ug_gl_create();
            if (m->gl) ug_gl_set_texlib(m->gl, &m->assets.tex);
        } else snprintf(m->status, sizeof m->status, "the frontend font is unavailable");
    }
    if (!m->compatible || !m->gl) fprintf(stderr, "main menu: authored screens unavailable (%s)\n", m->status);
    return m;
}

void main_menu_destroy(MainMenu *m) {
    if (!m) return;
    drop_dialog(m);
    drop_screen(m);
    drop_bar(m);
    ug_gl_destroy(m->gl);
    ug_cv_free(&m->canvas);
    ug_assets_close(&m->assets);
    free(m);
}

int main_menu_available(const MainMenu *m) { return m && m->assets_open && m->compatible && m->gl; }

void main_menu_open(MainMenu *m, MmScreen first, int saved_career) {
    if (!m) return;
    m->open = 1;
    m->launching = 0;
    m->saved = saved_career;
    m->pending = MM_NONE;
    m->dlg.open = 0;
    m->ui_ms = 0;
    int focus = 0;
    if (first == MM_CUST_CAR || first == MM_CUST_SHOP) {   /* back from a shop */
        if (!cars_available(m)) first = MM_MAIN; else if (first == MM_CUST_SHOP) focus = m->shop;
    } else if (first >= MM_QR_TRACK) {   /* back from a race: its track again */
        first = MM_QR_TRACK;
        if (qr_available(m)) qr_list(m); else m->nlist = 0;
        for (int i = 0; i < m->nlist; i++) if (m->list[i] == m->track) focus = i;
        if (!m->nlist) first = MM_MAIN;
    }
    else if (first == MM_OPTIONS) first = MM_MAIN;      /* opened from the main menu only */
    load_screen(m, first, focus);
}
int main_menu_is_open(const MainMenu *m) { return m && m->open; }
int main_menu_screen(const MainMenu *m) { return main_menu_is_open(m) ? (int)m->shown : -1; }
void main_menu_close(MainMenu *m) {
    if (!m) return;
    drop_dialog(m);
    m->dlg.open = 0;
    drop_screen(m);
    drop_bar(m);
    m->open = 0;
    SDL_StopTextInput();
}
void main_menu_free_run_result(MainMenu *m, int success) {
    if (!m) return;
    m->launching = 0;
    if (success) main_menu_close(m);
    else load_screen(m, MM_QR_MODE, QR_MODES - 1);
}
const char *main_menu_status(const MainMenu *m) { return m ? m->status : "main menu unavailable"; }

int main_menu_dialog_open(const MainMenu *m) { return main_menu_is_open(m) && m->dlg.open; }
void main_menu_options_done(MainMenu *m) {
    if (!main_menu_is_open(m) || m->shown != MM_OPTIONS) return;
    int f = 0;
    for (size_t i = 0; i < sizeof main_entries / sizeof *main_entries; i++) if (main_entries[i].act == DO_OPTIONS) f = (int)i;
    load_screen(m, MM_MAIN, f);
}

void main_menu_set_quick_race(MainMenu *m, const MmTrack *tracks, int ntracks, const MmCar *cars, int ncars, int car) {
    if (!m) return;
    m->tracks = tracks; m->ntracks = tracks ? ntracks : 0;
    m->cars = cars; m->ncars = cars ? ncars : 0;
    m->qcar = car >= 0 && car < m->ncars ? car : 0;
}
void main_menu_set_race(MainMenu *m, MmRace *race) { if (m) m->race = race; }
int main_menu_car(const MainMenu *m) { return main_menu_is_open(m) && (car_screen(m) || m->shown == MM_CUST_SHOP) ? m->qcar : -1; }
int main_menu_track(const MainMenu *m) { return m && m->track >= 0 && m->track < m->ntracks ? m->tracks[m->track].id : 0; }

static int focused(const MainMenu *m) { return m->car.cur >= 0 && m->car.cur < m->n ? m->car.cur : -1; }

int main_menu_quick_car(const MainMenu *m) { return m && m->qcar >= 0 && m->qcar < m->ncars ? m->qcar : -1; }
int main_menu_quick_car_filter(const MainMenu *m) { return m && m->filter[0] >= 0 ? m->filter[0] : MM_CARS_CAREER; }
int main_menu_car_filter(const MainMenu *m) { return m && m->filter[m->cust] >= 0 ? m->filter[m->cust] : MM_CARS_CAREER; }
void main_menu_cars_changed(MainMenu *m) {
    if (!main_menu_is_open(m) || !car_screen(m)) return;
    if (!cars_filter(m, m->filter[m->cust])) { m->filter[m->cust] = -1; cars_open(m, m->cust); }   /* it was the last one */
    drop_bar(m);
}
int main_menu_shop(const MainMenu *m) { return !m ? -1 : !m->open ? m->shop : m->shown == MM_CUST_SHOP ? focused(m) : -1; }

static void to_track(MainMenu *m) {   /* the track list, on the chosen track */
    int at = 0;
    for (int i = 0; i < m->nlist; i++) if (m->list[i] == m->track) at = i;
    load_screen(m, MM_QR_TRACK, at);
}

static void finish(MainMenu *m, MmAction a) {
    main_menu_close(m);
    m->pending = a;
}

void main_menu_set_profiles(MainMenu *m, FeProfile *p) { if (m) m->profiles = p; }
const char *main_menu_profile_name(const MainMenu *m) { return m ? m->edit_name : ""; }
void main_menu_profile_result(MainMenu *m, int ok, int saved) {
    if (!m) return;
    m->saved = saved;
    if (ok) { SDL_StopTextInput(); load_screen(m, MM_PROFILE, 0); }
    else {
        snprintf(m->question, sizeof m->question, "Unable to change profile. Check the name and save files. Active and Player profiles are retained.");
        open_dialog(m, DLG_ERROR);
    }
}
void main_menu_text(MainMenu *m, const char *text) {
    if (!main_menu_is_open(m) || m->shown != MM_PROFILE_NAME || m->dlg.open || !text) return;
    size_t n = strlen(m->edit_name), add = strlen(text);
    for (size_t i = 0; i < add; i++) if ((unsigned char)text[i] < 32 || (unsigned char)text[i] > 126) return;
    if (add <= ST_NAME_MAX - n) memcpy(m->edit_name + n, text, add + 1);
}
void main_menu_erase(MainMenu *m) {
    if (main_menu_is_open(m) && m->shown == MM_PROFILE_NAME && !m->dlg.open) {
        size_t n = strlen(m->edit_name); if (n) m->edit_name[n - 1] = 0;
    }
}
static void profile_pick(MainMenu *m, int operation) {
    if (!m->profiles || !fep_refresh(m->profiles) || !m->profiles->count) return;
    m->profile_operation = operation; m->profile_selected = 0;
    load_screen(m, MM_PROFILE_PICK, 0);
}
void main_menu_key(MainMenu *m, int key) {
    if (!main_menu_is_open(m) || m->launching) return;
    if (m->dlg.open) {   /* the confirmation owns the keys while it is up */
        if (key == MM_TEXT_ACCEPT) key = MM_ACCEPT;
        static const GdInput map[6] = { GD_IN_LEFT, GD_IN_RIGHT, GD_IN_UP, GD_IN_DOWN, GD_IN_ACCEPT, GD_IN_BACK };
        if (key >= 0 && key < 6) gd_input(&m->dlg, map[key]);
        return;
    }
    if (m->shown == MM_PROFILE_NAME) {
        if (key == MM_TEXT_ACCEPT) { m->pending = MM_PROFILE_CREATE; return; }
        if (key == MM_BACK) { SDL_StopTextInput(); load_screen(m, MM_PROFILE, 0); }
        else if (key == MM_ACCEPT) {
            const char *label = m->nkeys && m->visual ? m->scr.scene.nodes[m->key_nodes[m->key_focus]].obj->text : "DONE";
            if (!strcmp(label, "DONE")) m->pending = MM_PROFILE_CREATE;
            else if (!strcmp(label, "BACK")) main_menu_erase(m);
            else if (!strcmp(label, "SPACE")) main_menu_text(m, " ");
            else if (strlen(label) == 1) main_menu_text(m, label);
        } else if (m->nkeys && key >= MM_LEFT && key <= MM_DOWN) {
            int step = key == MM_RIGHT ? 1 : key == MM_LEFT ? -1 : key == MM_DOWN ? 10 : -10;
            m->key_focus = (m->key_focus + step % m->nkeys + m->nkeys) % m->nkeys;
        }
        return;
    }
    if (m->shown == MM_PROFILE_PICK) {
        if (key == MM_BACK) load_screen(m, MM_PROFILE, 0);
        else if (key == MM_ACCEPT) {
            strcpy(m->edit_name, m->profiles->names[m->profile_selected]);
            if (m->profile_operation == DO_DELETE) {
                snprintf(m->question, sizeof m->question, "Delete the profile named %s?", m->edit_name);
                open_dialog(m, DLG_PROFILE_DELETE);
            } else m->pending = MM_PROFILE_LOAD;
        } else if (key >= MM_LEFT && key <= MM_DOWN) {
            int step = key == MM_RIGHT || key == MM_DOWN ? 1 : -1;
            m->profile_selected = (m->profile_selected + step + m->profiles->count) % m->profiles->count;
            load_screen(m, MM_PROFILE_PICK, m->profile_selected % GC_MAX);
        }
        return;
    }
    if (m->shown == MM_PROFILE && key == MM_BACK) { load_screen(m, MM_MAIN, 5); return; }
    if (m->shown == MM_OPTIONS) return;   /* the option screens take the keys */
    if (m->shown == MM_SPLASH) {
        if (key == MM_ACCEPT) { gui_nav_notify(GUI_NAV_ACCEPT); load_screen(m, MM_MAIN, 0); }
        else if (key == MM_BACK) open_dialog(m, DLG_QUIT);
        return;
    }
    if (qr_options(m) && key != MM_ACCEPT && key != MM_BACK) {
        om_input(&m->opt, key == MM_LEFT ? OM_IN_LEFT : key == MM_RIGHT ? OM_IN_RIGHT : key == MM_UP ? OM_IN_UP : OM_IN_DOWN);
        return;
    }
    if (key == MM_LEFT || key == MM_RIGHT) {
        int dir = key == MM_RIGHT ? 1 : -1;
        if (car_screen(m)) {
            if (m->at + dir >= 0 && m->at + dir < m->npick) {
                m->qcar = m->pick[m->at += dir];
                m->pointer_wait = 1;
                gui_nav_notify(GUI_NAV_MOVE);
            }
            return;
        }
        if (m->shown == MM_QR_TRACK) qr_window(m, qr_pos(m));   /* keep the focus amid the ten slots */
        if (gc_step(&m->car, dir)) { m->move_serial++; m->move_dir = dir; }
        return;
    }
    if (car_screen(m) && (key == MM_UP || key == MM_DOWN)) {   /* the next filter that has cars */
        for (int k = 1; k < MM_CAR_FILTERS; k++) {
            if (cars_filter(m, (m->filter[m->cust] + (key == MM_DOWN ? k : MM_CAR_FILTERS - k)) % MM_CAR_FILTERS)) {
                gui_nav_notify(GUI_NAV_MOVE);
                break;
            }
        }
        drop_bar(m);
        return;
    }
    if (key == MM_DELETE) {
        if (can_delete(m)) { gui_nav_notify(GUI_NAV_ACCEPT); open_dialog(m, DLG_DELETE); }
        else gui_nav_notify(GUI_NAV_REFUSED);
        return;
    }
    if (key == MM_BACK) {
        gui_nav_notify(GUI_NAV_BACK);
        if (m->shown == MM_CAREER) load_screen(m, MM_MAIN, 0);
        else if (m->shown == MM_CUST_SHOP) load_screen(m, MM_CUST_CAR, 0);
        else if (m->shown == MM_CUST_CAR) load_screen(m, MM_MAIN, 4);
        else if (m->shown == MM_QR_MODE) load_screen(m, MM_MAIN, 1);
        else if (m->shown == MM_QR_MODE_OPT || (m->shown == MM_QR_TRACK && !m->race)) load_screen(m, MM_QR_MODE, m->mode);
        else if (m->shown == MM_QR_TRACK) load_screen(m, MM_QR_MODE_OPT, 0);
        else if (m->shown == MM_QR_CAR && qr_rows(m, MM_QR_TRACK_OPT)) load_screen(m, MM_QR_TRACK_OPT, 0);
        else if (m->shown == MM_QR_TRACK_OPT || m->shown == MM_QR_CAR) to_track(m);
        else open_dialog(m, DLG_QUIT);
        return;
    }
    if (key != MM_ACCEPT) return;
    int selected = focused(m);
    if ((m->shown == MM_MAIN || m->shown == MM_CAREER || m->shown == MM_QR_MODE) &&
        selected >= 0 && (m->entry[selected].act == DO_NONE ||
        (m->shown == MM_QR_MODE && m->entry[selected].act == DO_QUICK && !qr_available(m)))) {   /* Free Run needs no race */
        gui_nav_notify(GUI_NAV_REFUSED); return;
    }
    gui_nav_notify(GUI_NAV_ACCEPT);
    if (m->shown == MM_QR_TRACK) {
        if (qr_pos(m) >= m->nlist) return;
        m->track = m->list[qr_pos(m)];
        load_screen(m, qr_rows(m, MM_QR_TRACK_OPT) ? MM_QR_TRACK_OPT : MM_QR_CAR, 0);
        return;
    }
    if (m->shown == MM_QR_MODE_OPT) { to_track(m); return; }
    if (m->shown == MM_QR_TRACK_OPT) { load_screen(m, MM_QR_CAR, 0); return; }
    if (m->shown == MM_QR_CAR) { finish(m, MM_QUICK_RACE); return; }
    if (m->shown == MM_CUST_CAR) { load_screen(m, MM_CUST_SHOP, m->shop); return; }
    int f = focused(m);
    if (f < 0) return;
    if (m->shown == MM_QR_MODE) {
        if (m->entry[f].act == DO_FREE) { m->launching = 1; m->pending = MM_FREE_RUN; return; }
        if (m->entry[f].act != DO_QUICK) return;
        m->mode = f; qr_list(m);
        if (!m->nlist) return;
        if (m->race) load_screen(m, MM_QR_MODE_OPT, 0); else to_track(m);
        return;
    }
    if (m->shown == MM_CUST_SHOP) { m->shop = f; finish(m, MM_CUSTOMIZE); return; }
    switch (m->entry[f].act) {
    case DO_PROFILES: load_screen(m, MM_PROFILE, 0); break;
    case DO_SELECT: profile_pick(m, DO_SELECT); break;
    case DO_DELETE: profile_pick(m, DO_DELETE); break;
    case DO_CREATE:
        m->edit_name[0] = 0; load_screen(m, MM_PROFILE_NAME, 0); SDL_StartTextInput(); break;
    case DO_CUSTOMIZE: if (cars_available(m)) load_screen(m, MM_CUST_CAR, 0); break;
    case DO_QUICK: load_screen(m, MM_QR_MODE, m->mode); break;
    case DO_CAREER: load_screen(m, MM_CAREER, 0); break;
    case DO_OPTIONS: load_screen(m, MM_OPTIONS, 0); m->pending = MM_OPEN_OPTIONS; break;
    case DO_RESUME: finish(m, MM_RESUME_CAREER); break;
    case DO_NEW:
        if (m->saved) open_dialog(m, DLG_OVERWRITE);
        else finish(m, MM_NEW_CAREER);
        break;
    default: break;
    }
}

int main_menu_pointer(MainMenu *m, float x, float y, int click) {
    if (!main_menu_is_open(m)) return 0;
    if (m->launching) return 1;
    if (m->dlg.open) { if (click) gd_pointer_click(&m->dlg, x - 320.0f, y - 240.0f); return click; }
    if (m->shown == MM_SPLASH) { if (click) main_menu_key(m, MM_ACCEPT); return click; }
    if (m->shown == MM_PROFILE_NAME && m->visual && click) {
        for (int i = 0; i < m->nkeys; i++) {
            UgNode *n = &m->scr.scene.nodes[m->key_nodes[i]];
            if (fabsf(x - 320.0f - n->we) < 20 && fabsf(y - 240.0f - n->wf) < 14) {
                m->key_focus = i; main_menu_key(m, MM_ACCEPT); return 1;
            }
        }
    }
    int b = bar_button_at(m, x, y);
    if (m->bar.loaded) bar_glow(m, b);
    if (click && m->pointer_wait) return 1;
    if (click && b < 0 && car_screen(m)) {               /* the filter's arrows */
        static const uint32_t arrow[2] = { N_QC_FILTER_L, N_QC_FILTER_R };
        for (int k = 0; k < 2; k++) {
            int n = ug_scene_find_name(&m->scr.scene, arrow[k]);
            if (n < 0 || m->scr.scene.nodes[n].app_hidden) continue;
            if (fabsf(x - 320.0f - m->scr.scene.nodes[n].we) <= 14.0f && fabsf(y - 240.0f - m->scr.scene.nodes[n].wf) <= 14.0f) { main_menu_key(m, k ? MM_DOWN : MM_UP); return 1; }
        }
    }
    if (click && b < 0 && qr_options(m)) { om_pointer_click(&m->opt, x - 320.0f, y - 240.0f); return 1; }
    if (!click) return 0;
    if (b >= 0) {
        if (b == 0) open_dialog(m, DLG_QUIT);
        else if (m->shown == MM_OPTIONS) m->pending = MM_OPTIONS_BACK;
        else main_menu_key(m, b == 1 ? (m->shown == MM_PROFILE_NAME ? MM_TEXT_ACCEPT : MM_ACCEPT) : b == 4 ? MM_DELETE : MM_BACK);
        return 1;
    }
    if (m->shown == MM_OPTIONS || qr_options(m)) return 0;
    if (!m->visual || !m->scr.loaded || !m->scr.draw_ok) return 1;
    if (!car_screen(m) && gc_tweening(&m->car)) return 1;
    x -= 320.0f; y -= 240.0f;
    int arrow = 0;
    for (int dir = -1; dir <= 1; dir += 2) {
        int node = ug_scene_find_name(&m->scr.scene, ug_hash_upper(dir < 0 ? "ScrollBar_Arrow_1" : "ScrollBar_Arrow_2"));
        if (gv_image_hit(&m->scr, node, x, y)) { arrow = dir; break; }
    }
    int pos = car_screen(m) ? m->at : m->shown == MM_QR_TRACK ? qr_pos(m) : m->car.cur;
    int count = car_screen(m) ? m->npick : m->shown == MM_QR_TRACK ? m->nlist : m->car.n;
    if (arrow) {
        if ((arrow < 0 && pos > 0) || (arrow > 0 && pos + 1 < count))
            main_menu_key(m, arrow < 0 ? MM_LEFT : MM_RIGHT);
        return 1;
    }
    if (car_screen(m)) {
        int logo = ug_scene_find_name(&m->scr.scene, N_QC_LOGO);
        if (count > 0 && gv_image_hit(&m->scr, logo, x, y)) main_menu_key(m, MM_ACCEPT);
        return 1;
    }
    if (!m->cv.bound) return 1;
    for (int i = 0; i < m->car.n && i < m->cv.nslots; i++) {
        if (m->car.disabled[i] || !gv_image_hit(&m->scr, m->cv.slot[i], x, y)) continue;
        if (i == m->car.cur) main_menu_key(m, MM_ACCEPT);
        else main_menu_key(m, i < m->car.cur ? MM_LEFT : MM_RIGHT);
        return 1;
    }
    return 1;
}

MmAction main_menu_update(MainMenu *m, float seconds) {
    if (!m) return MM_NONE;
    MmAction done = m->pending; m->pending = MM_NONE;
    if (!m->open) return done;
    m->pointer_wait = 0;
    float ms = seconds > 0 ? seconds * 1000.0f : 0.0f;
    m->ui_ms += ms;
    m->ui.time_ms = m->ui_ms;
    /* the confirmation runs over the screen, which it dims */
    gd_update(&m->dlg, seconds);
    if (m->dlg.open) {
        if (!m->dlg_loaded && !m->dlg_failed) {
            if (m->assets_open && m->compatible && gv_dialog_open(&m->dlg_v, &m->assets, &m->dlg)) m->dlg_loaded = 1;
            else { m->dlg_failed = 1; fprintf(stderr, "main menu: dialog unavailable: %s\n", m->dlg_v.scr.status); }
        }
        if (m->dlg_loaded) gv_dialog_sync(&m->dlg_v, &m->dlg, ms);
        if (!m->dlg_dimmed && m->scr.loaded) { gv_screen_dim(&m->scr, 1); m->dlg_dimmed = 1; }
    } else if (m->dlg_loaded || m->dlg_dimmed) drop_dialog(m);
    if (gd_poll(&m->dlg) == GD_RES_FIRST) {
        int kind = m->dlg_kind; m->dlg_kind = DLG_NONE;
        if (kind == DLG_PROFILE_DELETE) { m->pending = MM_PROFILE_DELETE; return done; }
        if (kind == DLG_QUIT) { finish(m, MM_QUIT); return done; }
        if (kind == DLG_OVERWRITE) { finish(m, MM_NEW_CAREER); return done; }
        if (kind == DLG_DELETE && can_delete(m)) m->pending = MM_DELETE_CAR;
    }
    if (!m->visual || (!m->scr.loaded && m->shown != MM_OPTIONS)) return done;
    if (m->scr.loaded) gv_screen_update(&m->scr, ms);
    load_bar(m);
    if (m->bar.loaded) gv_screen_update(&m->bar, ms);
    if (m->shown == MM_SPLASH || m->shown == MM_OPTIONS) return done;
    if (qr_options(m)) {
        int focus = om_focus(&m->opt);
        int *value = focus >= 0 && focus < m->opt.nrows && m->opt.rows[focus].host
                   ? m->opt.rows[focus].host->value : NULL;
        int n = qr_rows(m, m->shown);
        if (n != m->opt.nrows) {
            om_open_host(&m->opt, OM_SCREEN_QR_TRACK, m->row, n);
            for (int i = 0; i < n; i++) if (m->row[i].value == value) m->opt.list.focus = i;
            gv_list_bind(&m->opt_v, &m->scr, &m->opt);
        }
        gv_list_sync(&m->opt_v, &m->opt, ms); return done;
    }
    if (car_screen(m)) {
        const MmCar *c = &m->cars[m->qcar];
        char logo[32], up[9]; size_t k = 0;
        for (; c->name[k] && k < 8; k++) up[k] = (char)(c->name[k] >= 'a' && c->name[k] <= 'z' ? c->name[k] - 32 : c->name[k]);
        up[k] = 0; snprintf(logo, sizeof logo, "SECONDARY_LOGO_%s", up);
        int ln = ug_scene_find_name(&m->scr.scene, N_QC_LOGO);
        if (ln >= 0) m->scr.scene.nodes[ln].tex_override = gv_texture_named(&m->assets, logo);
        if (c->has_stat) gv_stat_bars(&m->scr, m->bars, c->stat);
        gv_set_text(&m->scr, 0x42ADB44Cu, m->shown == MM_CUST_CAR ? gv_text(&m->assets, K_CUST_CAR, "Customize Car Select") : gv_text(&m->assets, K_QR_CAR, "Quick Race Car Select"));
        gv_set_text(&m->scr, N_QC_MODE, gv_text(&m->assets, qr_mode[m->mode].key, qr_mode[m->mode].en));
        show_text(m, N_QC_NAME, c->name);
        int f = m->filter[m->cust], others = 0;
        for (int k = 0; k < MM_CAR_FILTERS; k++) for (int i = 0; k != f && i < m->ncars && !others; i++) others = car_in(m, i, k);
        gv_set_text(&m->scr, N_QC_FILTER, gv_text(&m->assets, car_filter[f].key, car_filter[f].en));
        gv_set_hidden(&m->scr, N_QC_FILTER_L, !others); gv_set_hidden(&m->scr, N_QC_FILTER_R, !others);
        GuiCarousel all; gc_init(&all, GC_RAIL_HUB); all.n = m->npick; all.cur = m->at;   /* the rail over the filter's cars */
        gv_carousel_rail(&m->scr, &all);
        ug_scene_relayout(&m->scr.scene);
        return done;
    }
    if (m->shown == MM_PROFILE_NAME) {
        gv_set_text(&m->scr, 0x42adb44cu, "Create Profile");
        show_text(m, 0x5dfa6642u, m->edit_name);
        for (int i = 0; i < m->nkeys; i++) {
            float color[4] = {255, i == m->key_focus ? 200 : 255, i == m->key_focus ? 0 : 255, 255};
            ug_scene_app_write(&m->scr.scene, m->key_nodes[i], UG_P_COLOR, 4, color);
        }
        return done;
    }
    gc_update(&m->car, seconds);
    GvEntry e[GC_MAX];
    if (m->shown == MM_QR_TRACK) {
        for (int i = 0; i < m->car.n; i++) {
            e[i].tex = gv_texture_named(&m->assets, qr_mode[m->mode].icon);
            snprintf(m->label[i], sizeof m->label[i], "%s", qr_track_name(m, m->list[m->off + i]));
            e[i].label = m->label[i];
        }
        gv_carousel_apply(&m->cv, &m->car, e, m->car.n, gv_text(&m->assets, K_QR_TRACK, "Quick Race Track Select"), m->move_serial, m->move_dir);
        GuiCarousel all = m->car; all.n = m->nlist; all.cur = qr_pos(m);
        gv_carousel_rail(&m->scr, &all);
        int track = m->list[qr_pos(m)];
        if (track != m->shown_track) {
            m->shown_track = track;
            int node = ug_scene_find_name(&m->scr.scene, N_TR_MAP), t = qr_map(m, track);
            if (node >= 0) { m->scr.scene.nodes[node].tex_override = t; m->scr.scene.nodes[node].app_hidden = !t; }
            snprintf(m->length, sizeof m->length, "%.1f %s", m->tracks[track].metres / 1000.0, gv_text(&m->assets, 0xB5D640B1u, "km"));
            gv_set_text(&m->scr, N_TR_TYPE, gv_text(&m->assets, qr_mode[m->mode].key, qr_mode[m->mode].en));
            gv_set_text(&m->scr, N_TR_LENGTH, m->length);
            const char *best = m->tracks[track].best[m->race && m->race->reverse && m->tracks[track].reverse];   /* of the direction last chosen */
            gv_set_text(&m->scr, N_TR_BEST, best[0] ? best : "--");
        }
        ug_scene_relayout(&m->scr.scene);
        return done;
    }
    for (int i = 0; i < m->n; i++) {
        e[i].tex = gv_texture_named(&m->assets, m->entry[i].icon);
        snprintf(m->label[i], sizeof m->label[i], "%s", gv_text(&m->assets, m->entry[i].key, m->entry[i].en));
        e[i].label = m->label[i];
    }
    const char *header = m->shown == MM_CUST_SHOP ? gv_text(&m->assets, K_CUST, "Customize Car") : m->shown == MM_QR_MODE ? gv_text(&m->assets, K_QR_MODE, "Quick Race Mode Select") : m->shown == MM_MAIN ? gv_text(&m->assets, K_MAIN_MENU, "Main Menu") : gv_text(&m->assets, K_CAREER, "Career");
    if (m->shown == MM_PROFILE || m->shown == MM_PROFILE_PICK) header = "Profile Manager";
    gv_carousel_apply(&m->cv, &m->car, e, m->n, header, m->move_serial, m->move_dir);
    if (m->profiles && (m->shown == MM_MAIN || m->shown == MM_CAREER || m->shown == MM_PROFILE)) {
        gv_set_hidden(&m->scr, N_PLAYER, 0); show_text(m, N_PLAYER, m->profiles->active);
    }
    return done;
}

void main_menu_draw(MainMenu *m, int width, int height) {
    if (!main_menu_is_open(m) || !m->gl || !m->visual || (!m->scr.loaded && m->shown != MM_OPTIONS) || width <= 0 || height <= 0) return;
    const UgFace *face = ug_text_face();
    const UgSkin *old = ug_kit_skin();
    UgSkin saved;
    if (old) saved = *old;
    ug_text_set_face(ug_assets_main_face(&m->assets));
    ug_kit_set_skin(&m->skin);
    ug_cv_clear(&m->canvas);
    if (m->bar.loaded && !gv_screen_draw(&m->bar, &m->ui, &m->canvas)) {   /* the bar under the screen */
        fprintf(stderr, "main menu: help bar: %s\n", m->bar.status);
        drop_bar(m);
        ug_cv_clear(&m->canvas);
    }
    int drew = m->shown == MM_OPTIONS || gv_screen_draw(&m->scr, &m->ui, &m->canvas);
    if (drew && m->dlg_loaded && m->dlg.open && !gv_screen_draw(&m->dlg_v.scr, &m->ui, &m->canvas)) {
        fprintf(stderr, "main menu: dialog: %s\n", m->dlg_v.scr.status);
        drop_dialog(m); m->dlg_failed = 1;
    }
    if (!drew) {
        snprintf(m->status, sizeof m->status, "%s", m->scr.status);
        fprintf(stderr, "main menu: %s\n", m->status);
        m->visual = 0;
    } else if (ug_cv_visual_status(&m->canvas) == UG_VIS_OK) {
        if (m->shown == MM_SPLASH) {   /* the title picture fills the 4:3 screen; the rest of a wider window is black */
            static const float black[4] = { 0, 0, 0, 1 };
            rhi_cmd_clear_main(black, 1.0f);
        }
        ug_gl_render_overlay(m->gl, &m->canvas, width, height);
    }
    ug_text_set_face(face);
    ug_kit_set_skin(old ? &saved : NULL);
}
