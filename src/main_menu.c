/* main_menu.c -- see main_menu.h. Built on the same view code as the pause menu and the shops
 * (gui_view.c): a screen is a loaded package, its icon carousel is bound by the authored object names
 * and the state machine (gui_carousel.c) is written into it; the authored scripts animate. */
#include "main_menu.h"
#include "gui_view.h"
#include "gui_carousel.h"
#include "gui_dialog.h"
#include "ugui/ugui_gl.h"
#include "ugui/ugui_assets.h"
#include "ugui/ugui_scene.h"
#include "ugui/ugui_ui.h"
#include "rhi_gl_state.h"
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
typedef enum { DO_NONE, DO_CAREER, DO_RESUME, DO_NEW, DO_OPTIONS } MmDo;
typedef struct { const char *icon; uint32_t key; const char *en; MmDo act; } MmEntry;

/* The main menu in the order of the PC build (SPEC 6.4 / 15.9). Career and Options work; the engine has no
   mode for the others yet. */
static const MmEntry main_entries[] = {
    { "MAIN_ICON_CAREER",        K_CAREER,    "Career",          DO_CAREER },
    { "MAIN_ICON_QUICK_RACE",    0x24909FD7u, "Quick Race",      DO_NONE },
    { "MAIN_ICON_GO_ONLINE",     0x7B63FF85u, "Online",          DO_NONE },
    { "MAIN_ICON_LAN",           0x84E79DFFu, "Online LAN",      DO_NONE },
    { "MAIN_ICON_CUSTOMIZE_CAR", 0xA53039A3u, "Customize",       DO_NONE },
    { "MAIN_ICON_PROFILE_MANAG", 0xBCB18F38u, "Profile Manager", DO_NONE },
    { "MAIN_ICON_OPTIONS",       0xED1F0B2Cu, "Options",         DO_OPTIONS },
};
/* The career screen. Load Career needs profiles, which the engine does not keep. */
static const MmEntry career_resume = { "MAIN_ICON_CAREER", K_RESUME, "Resume Career", DO_RESUME };
static const MmEntry career_new_e  = { "MAIN_ICON_NEW_CAREER", K_NEW, "Start New Career", DO_NEW };
static const MmEntry career_load   = { "MAIN_ICON_LOAD_CAREER", K_LOAD, "Load Career", DO_NONE };

enum { DLG_NONE, DLG_QUIT, DLG_OVERWRITE };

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
    GvCarousel cv;
    GuiCarousel car;
    MmEntry entry[GC_MAX];
    int n;
    char label[GC_MAX][48];
    unsigned move_serial; int move_dir;
    GuiDialog dlg; int dlg_kind;
    GvDialog dlg_v; int dlg_loaded, dlg_failed, dlg_dimmed;
    MmAction pending;
    char status[256];
};

static void drop_bar(MainMenu *m) { if (m->bar.loaded) gv_screen_free(&m->bar); }
static void load_bar(MainMenu *m) {
    if (m->bar.loaded || !m->assets_open || !m->compatible || m->shown == MM_SPLASH) return;
    if (!gv_screen_load(&m->bar, &m->assets, HB_PACKAGE)) { drop_bar(m); return; }
    static const uint32_t keys[3] = { K_QUIT_GAME, K_CONTINUE, K_BACK };
    static const char *const fallback[3] = { "Quit Game", "Continue", "Back" };
    for (int i = 0; i < 6; i++) {
        /* the main menu has nothing to go back to; the option screens show Quit Game and Back (SPEC_GUI 7) */
        int on = i == 0 || (i == 1 && m->shown != MM_OPTIONS) || (i == 2 && m->shown != MM_MAIN);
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
    for (int i = 0; i < 3; i++) {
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
    for (int i = 0; i < 3 && m->bar.loaded; i++) gv_set_hidden(&m->bar, hb_glow[i], i != hover);
}

static void drop_dialog(MainMenu *m) {
    if (m->dlg_loaded) gv_dialog_close(&m->dlg_v);
    m->dlg_loaded = 0;
    if (m->dlg_dimmed) { if (m->scr.loaded) gv_screen_dim(&m->scr, 0); m->dlg_dimmed = 0; }
}
/* A Yes / No question in GenericDialog_SMALL, focus on No. */
static void open_dialog(MainMenu *m, int kind) {
    GdSpec spec; gd_spec(&spec, GD_DEFAULTS, NULL);
    spec.message_key = kind == DLG_QUIT ? K_ASK_QUIT : K_ASK_OVER;
    spec.message = kind == DLG_QUIT ? "Are you sure you want to quit?" : "Overwrite Existing Save Game?";
    gd_open(&m->dlg, &spec);
    m->dlg_kind = kind;
    m->dlg_failed = 0;
}

static void drop_screen(MainMenu *m) {
    if (m->scr.loaded) gv_screen_free(&m->scr);
    m->visual = 0;
}

static void build_entries(MainMenu *m, MmScreen s) {
    m->n = 0;
    if (s == MM_MAIN) {
        for (size_t i = 0; i < sizeof main_entries / sizeof *main_entries && m->n < GC_MAX; i++) m->entry[m->n++] = main_entries[i];
    } else if (s == MM_CAREER) {
        if (m->saved) m->entry[m->n++] = career_resume;
        m->entry[m->n++] = career_new_e;
        m->entry[m->n++] = career_load;
    }
}

static void load_screen(MainMenu *m, MmScreen s, int focus) {
    drop_screen(m);
    drop_bar(m);
    m->shown = s;
    build_entries(m, s);
    if (!m->assets_open || !m->compatible) return;
    if (s == MM_OPTIONS) { m->visual = 1; return; }   /* the host draws the option screens; only the bar is here */
    const char *name = s == MM_SPLASH ? "UG_LS_Splash.fng" : s == MM_MAIN ? "UI_Main.fng" : "UI_StartCareer.fng";
    int ok = gv_screen_load(&m->scr, &m->assets, name);
    if (ok && s == MM_SPLASH) {
        gv_set_text(&m->scr, N_PRESS, gv_text(&m->assets, K_PRESS_ENTER, "Press Enter Key"));
        gv_set_hidden(&m->scr, N_LICENSED, 1);
        int g = ug_scene_find_guid(&m->scr.scene, G_PRESS_GROUP);
        if (g >= 0) ug_scene_start_script(&m->scr.scene, g, S_FADE_IN);
    } else if (ok) {
        gc_init(&m->car, GC_RAIL_HUB);
        gc_enable_fade(&m->car, 1);
        ok = gv_carousel_bind(&m->cv, &m->scr, &m->car);
        if (ok) {
            int disabled[GC_MAX] = { 0 };
            for (int i = 0; i < m->n; i++) disabled[i] = m->entry[i].act == DO_NONE;
            gc_set_entries(&m->car, m->n, disabled);
            if (focus >= 0 && focus < m->n && !disabled[focus]) gc_snap_to(&m->car, focus);
            for (int k = m->n; k < m->cv.nslots; k++) m->scr.scene.nodes[m->cv.slot[k]].app_hidden = 1;
            gv_set_hidden(&m->scr, N_HELP, 1);
            gv_set_hidden(&m->scr, N_HELP_KEY, 1);
            gv_set_hidden(&m->scr, N_PLAYER, 1);
            gv_set_hidden(&m->scr, N_CASH, 1);
        }
    }
    m->visual = ok;
    if (!ok) {
        snprintf(m->status, sizeof m->status, "%s", m->scr.status);
        fprintf(stderr, "main menu: %s; screen not drawn (no native fallback)\n", m->status);
        if (m->scr.loaded) gv_screen_free(&m->scr);
    }
}

MainMenu *main_menu_create(const char *dataroot) {
    MainMenu *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    ug_cv_init(&m->canvas);
    ug_ctx_init(&m->ui);
    m->assets.main_face = -1;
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
    m->saved = saved_career;
    m->pending = MM_NONE;
    m->dlg.open = 0;
    m->ui_ms = 0;
    load_screen(m, first, 0);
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
}
const char *main_menu_status(const MainMenu *m) { return m ? m->status : "main menu unavailable"; }

int main_menu_dialog_open(const MainMenu *m) { return main_menu_is_open(m) && m->dlg.open; }
void main_menu_options_done(MainMenu *m) {
    if (!main_menu_is_open(m) || m->shown != MM_OPTIONS) return;
    int f = 0;
    for (size_t i = 0; i < sizeof main_entries / sizeof *main_entries; i++) if (main_entries[i].act == DO_OPTIONS) f = (int)i;
    load_screen(m, MM_MAIN, f);
}

static int focused(const MainMenu *m) { return m->car.cur >= 0 && m->car.cur < m->n ? m->car.cur : -1; }

static void finish(MainMenu *m, MmAction a) {
    main_menu_close(m);
    m->pending = a;
}

void main_menu_key(MainMenu *m, int key) {
    if (!main_menu_is_open(m)) return;
    if (m->dlg.open) {   /* the confirmation owns the keys while it is up */
        static const GdInput map[6] = { GD_IN_LEFT, GD_IN_RIGHT, GD_IN_UP, GD_IN_DOWN, GD_IN_ACCEPT, GD_IN_BACK };
        if (key >= 0 && key < 6) gd_input(&m->dlg, map[key]);
        return;
    }
    if (m->shown == MM_OPTIONS) return;   /* the option screens take the keys */
    if (m->shown == MM_SPLASH) {
        if (key == MM_ACCEPT) load_screen(m, MM_MAIN, 0);
        else if (key == MM_BACK) open_dialog(m, DLG_QUIT);
        return;
    }
    if (key == MM_LEFT || key == MM_RIGHT) {
        int dir = key == MM_RIGHT ? 1 : -1;
        if (gc_step(&m->car, dir)) { m->move_serial++; m->move_dir = dir; }
        return;
    }
    if (key == MM_BACK) {
        if (m->shown == MM_CAREER) load_screen(m, MM_MAIN, 0);
        else open_dialog(m, DLG_QUIT);
        return;
    }
    if (key != MM_ACCEPT) return;
    int f = focused(m);
    if (f < 0) return;
    switch (m->entry[f].act) {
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
    if (m->dlg.open) { if (click) gd_pointer_click(&m->dlg, x - 320.0f, y - 240.0f); return click; }
    if (m->shown == MM_SPLASH) { if (click) main_menu_key(m, MM_ACCEPT); return click; }
    int b = bar_button_at(m, x, y);
    if (m->bar.loaded) bar_glow(m, b);
    if (!click || b < 0) return 0;
    if (b == 0) open_dialog(m, DLG_QUIT);
    else if (m->shown == MM_OPTIONS) m->pending = MM_OPTIONS_BACK;
    else main_menu_key(m, b == 1 ? MM_ACCEPT : MM_BACK);
    return 1;
}

MmAction main_menu_update(MainMenu *m, float seconds) {
    if (!m) return MM_NONE;
    MmAction done = m->pending; m->pending = MM_NONE;
    if (!m->open) return done;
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
        if (kind == DLG_QUIT) { finish(m, MM_QUIT); return done; }
        if (kind == DLG_OVERWRITE) { finish(m, MM_NEW_CAREER); return done; }
    }
    if (!m->visual || (!m->scr.loaded && m->shown != MM_OPTIONS)) return done;
    if (m->scr.loaded) gv_screen_update(&m->scr, ms);
    load_bar(m);
    if (m->bar.loaded) gv_screen_update(&m->bar, ms);
    if (m->shown == MM_SPLASH || m->shown == MM_OPTIONS) return done;
    gc_update(&m->car, seconds);
    GvEntry e[GC_MAX];
    for (int i = 0; i < m->n; i++) {
        e[i].tex = gv_texture_named(&m->assets, m->entry[i].icon);
        snprintf(m->label[i], sizeof m->label[i], "%s", gv_text(&m->assets, m->entry[i].key, m->entry[i].en));
        e[i].label = m->label[i];
    }
    const char *header = m->shown == MM_MAIN ? gv_text(&m->assets, K_MAIN_MENU, "Main Menu") : gv_text(&m->assets, K_CAREER, "Career");
    gv_carousel_apply(&m->cv, &m->car, e, m->n, header, m->move_serial, m->move_dir);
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
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        ug_gl_render_overlay(m->gl, &m->canvas, width, height);
    }
    ug_text_set_face(face);
    ug_kit_set_skin(old ? &saved : NULL);
}
