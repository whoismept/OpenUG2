#include "postrace.h"
#include "gui_view.h"
#include "pause_menu_layout.h"
#include "ugui/ugui_gl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct PostRace {
    UgAssets assets;
    UgSkin skin;
    UgGL *gl;
    UgCanvas canvas;
    UgCtx ui;
    GvScreen result;
    PostRaceInfo info;
    unsigned serial;
    int open, ready, cursor, relative;
    char places[PR_MAX_CARS][16], times[PR_MAX_CARS][32];
};

void pr_sample(PostRaceInfo *p, const PostRaceSample *s) {
    if (!p || !s) return;
    if (s->phase == 0) {
        unsigned serial = p->serial + (p->phase != 0 || !p->serial);
        memset(p, 0, sizeof *p);
        p->serial = serial;
        return;
    }
    if (p->complete || (s->phase != 1 && s->phase != 2)) return;
    p->phase = s->phase;
    p->timed = s->timed;
    p->count = s->count < 0 ? 1 : s->count >= PR_MAX_CARS ? PR_MAX_CARS : s->count + 1;
    snprintf(p->standing[0].name, sizeof p->standing[0].name, "%s", s->name[0] && *s->name[0] ? s->name[0] : "Player");
    snprintf(p->standing[0].car, sizeof p->standing[0].car, "%s", s->car ? s->car : "");
    for (int k = 1; k < p->count; k++) {
        PostRaceStanding *r = &p->standing[k];
        if (s->name[k] && *s->name[k]) snprintf(r->name, sizeof r->name, "%s", s->name[k]);
        else snprintf(r->name, sizeof r->name, "Opponent %d", k);
        /* At the drift finish all scores are final, including cars still on track. */
        if (!s->timed && s->phase == 2 && !s->failed && r->status != PR_STAND_OUT &&
            (r->status == PR_STAND_FINISHED || !s->out[k-1])) {
            r->place = 1;
            for (int j = 0; j < p->count; j++)
                if (s->points[j] > s->points[k]) r->place++;
            r->status = PR_STAND_FINISHED;
            continue;
        }
        if (r->status != PR_STAND_RUNNING) continue;
        if (s->out[k-1]) r->status = PR_STAND_OUT;
        else if (s->finished[k-1]) {
            r->status = PR_STAND_FINISHED;
            r->seconds = s->seconds;
            if (s->timed) r->place = ++p->finishers;
        }
    }
    if (s->phase == 2) {
        PostRaceStanding *r = &p->standing[0];
        r->status = s->failed ? PR_STAND_OUT : PR_STAND_FINISHED;
        r->place = s->failed ? 0 : s->place;
        r->seconds = s->seconds;
        p->complete = 1;
    }
}

static int node(PostRace *p, const char *name) {
    return ug_scene_find_name(&p->result.scene, ug_hash_upper(name));
}
static int bind_text(PostRace *p, const char *name, const char *value) {
    int at = node(p, name);
    if (at < 0) return 0;
    UgNode *n = &p->result.scene.nodes[at];
    n->text_override = value;
    n->app_hidden = value && !*value;
    return 1;
}
static void format_time(char out[32], double seconds) {
    out[0] = 0;
    if (!isfinite(seconds) || seconds <= 0 || seconds >= 360000) return;
    unsigned c = (unsigned)floor(seconds * 100 + 1e-6);
    snprintf(out, 32, "%u:%02u.%02u", c/6000, c/100%60, c%100);
}

/* Only authored headings and supplied values are shown; sample entrants,
 * disconnected messages, restart and controller tokens have no role here. */
static int bind_results(PostRace *p, const PostRaceInfo *info) {
    p->info = *info;
    if (info->count < 1 || info->count > PR_MAX_CARS) return 0;
    for (int i = 0; i < p->result.scene.n; i++) {
        UgNode *n = &p->result.scene.nodes[i];
        if (n->obj->is_text || (n->obj->flags & UG_OF_CONSOLE)) n->app_hidden = 1;
    }
    const char *headings[] = { "HEADER_TEXT", "Header_Text_1", "Header_Text_2", "Header_Text_3" };
    for (unsigned i = 0; i < sizeof headings / sizeof headings[0]; i++) {
        int at = node(p, headings[i]);
        if (at >= 0) p->result.scene.nodes[at].app_hidden = 0;
    }
    int order[PR_MAX_CARS];
    for (int i = 0; i < info->count; i++) {
        order[i] = i;
        p->info.standing[i].name[31] = 0;
        p->info.standing[i].car[63] = 0;
    }
    for (int i = 1; i < info->count; i++) {
        int v = order[i], j = i;
        int place = p->info.standing[v].place;
        while (j > 0 && place > 0 &&
               (!p->info.standing[order[j-1]].place || p->info.standing[order[j-1]].place > place)) {
            order[j] = order[j-1]; j--;
        }
        order[j] = v;
    }
    const char *prefix[] = { "player_data_", "ranking_data_", "car_data_", "time_data_" };
    for (int row = 0; row < PR_MAX_CARS; row++) {
        const PostRaceStanding *r = row < info->count ? &p->info.standing[order[row]] : NULL;
        p->places[row][0] = p->times[row][0] = 0;
        if (r) {
            if (r->place > 0) snprintf(p->places[row], 16, "%d", r->place);
            /* The rank column is one digit wide. Put the failure label in the time column. */
            if (r->status == PR_STAND_OUT) snprintf(p->times[row], 32, "DNF");
            else if (info->timed && r->status == PR_STAND_FINISHED) format_time(p->times[row], r->seconds);
        }
        const char *values[] = { r ? r->name : "", p->places[row], r ? r->car : "", p->times[row] };
        for (int col = 0; col < 4; col++) {
            char name[40]; snprintf(name, sizeof name, "%s%d", prefix[col], row+1);
            if (!bind_text(p, name, values[col])) return 0;
        }
    }
    /* Continue is our single action, at the authored Next position. */
    if (!bind_text(p, "next", "Continue")) return 0;
    /* Permit the selected caption without changing the parsed package. Other
     * console objects remain hidden by the view mask above. */
    p->result.scene.console_strip = 1;
    p->result.scene.hide_hint_text = 0;
    return 1;
}

static void close_results(PostRace *p) {
    if (!p || !p->open) return;
    p->open = 0;
    SDL_ShowCursor(p->cursor);
    SDL_SetRelativeMouseMode(p->relative ? SDL_TRUE : SDL_FALSE);
}
int pr_is_open(const PostRace *p) { return p && p->open; }
int pr_hold(PostRace **slot, const char *root, int enabled, const PostRaceInfo *info) {
    if (!enabled || !info || !info->complete || !slot) return 0;
    PostRace *p = *slot;
    if (!p) {
        p = calloc(1, sizeof *p);
        if (!p) return 0;
        *slot = p;
        ug_cv_init(&p->canvas); ug_ctx_init(&p->ui);
        char status[256];
        p->ready = ug_assets_open_postrace(&p->assets, root, NULL, status, sizeof status) &&
                   ug_assets_main_face(&p->assets) != NULL;
        if (p->ready) {
            ug_skin_resolve(&p->skin, &p->assets);
            p->gl = ug_gl_create();
            if (p->gl) ug_gl_set_texlib(p->gl, &p->assets.tex);
            else p->ready = 0;
        }
    }
    if (p->serial == info->serial || !p->ready) return p->open;
    p->serial = info->serial;
    gv_screen_free(&p->result);
    if (!gv_screen_load(&p->result, &p->assets, "UI_PostRaceResults.fng") || !bind_results(p, info)) return 0;
    gv_screen_update(&p->result, 0);
    if (!gv_screen_ready(&p->result)) return 0;
    p->cursor = SDL_ShowCursor(SDL_QUERY);
    p->relative = SDL_GetRelativeMouseMode();
    SDL_ShowCursor(SDL_ENABLE); SDL_SetRelativeMouseMode(SDL_FALSE);
    p->open = 1;
    return 1;
}

static int continue_hit(float x, float y) {
    return x >= 430 && x <= 625 && y >= 385 && y <= 445;
}
void pr_event(PostRace *p, const SDL_Event *e, SDL_Window *win) {
    if (!pr_is_open(p) || !e) return;
    if (e->type == SDL_KEYDOWN && !e->key.repeat &&
        (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_KP_ENTER || e->key.keysym.sym == SDLK_ESCAPE)) close_results(p);
    else if (e->type == SDL_CONTROLLERBUTTONDOWN &&
             (e->cbutton.button == SDL_CONTROLLER_BUTTON_A || e->cbutton.button == SDL_CONTROLLER_BUTTON_B)) close_results(p);
    else if (e->type == SDL_FINGERUP || (e->type == SDL_MOUSEBUTTONUP && e->button.button == SDL_BUTTON_LEFT && win)) {
        float x, y;
        int w = 640, h = 480;
        if (win) SDL_GetWindowSize(win, &w, &h);
        if (w <= 0 || h <= 0) return;
        float px = e->type == SDL_FINGERUP ? e->tfinger.x*w : e->button.x;
        float py = e->type == SDL_FINGERUP ? e->tfinger.y*h : e->button.y;
        pause_menu_to_virtual(pause_menu_transform(w, h), px, py, &x, &y);
        if (continue_hit(x, y)) close_results(p);
    }
}
void pr_update(PostRace *p, float seconds) {
    if (!pr_is_open(p)) return;
    gv_screen_update(&p->result, isfinite(seconds) && seconds > 0 ? fminf(seconds, .1f)*1000 : 0);
    int at = node(p, "next");
    if (at >= 0) {
        float alpha = 255;
        ug_scene_app_write(&p->result.scene, at, UG_P_COLOR+3, 1, &alpha);
    }
}
void pr_draw(PostRace *p, int w, int h) {
    if (!pr_is_open(p) || !p->gl || w <= 0 || h <= 0) return;
    const UgFace *face = ug_text_face();
    const UgSkin *skin = ug_kit_skin(); UgSkin saved;
    if (skin) saved = *skin;
    ug_text_set_face(ug_assets_main_face(&p->assets)); ug_kit_set_skin(&p->skin);
    ug_cv_clear(&p->canvas);
    if (gv_screen_draw(&p->result, &p->ui, &p->canvas)) ug_gl_render_overlay(p->gl, &p->canvas, w, h);
    else close_results(p);
    ug_text_set_face(face); ug_kit_set_skin(skin ? &saved : NULL);
}
void pr_destroy(PostRace *p) {
    if (!p) return;
    close_results(p);
    gv_screen_free(&p->result); ug_gl_destroy(p->gl);
    ug_assets_close(&p->assets); ug_cv_free(&p->canvas); free(p);
}
