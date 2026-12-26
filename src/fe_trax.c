#include "fe_trax.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

void ftx_open(FeTrax *t, StProfile *p) {
    memset(t, 0, sizeof *t);
    memcpy(t->entry, p->trax, sizeof t->entry);
    t->order = p->audio.trax_order != 0;
    t->shown = -1;
    t->profile = p;
}
int ftx_commit(const FeTrax *t, StProfile *p) {
    if (!memcmp(t->entry, p->trax, sizeof t->entry) && t->order == (p->audio.trax_order != 0)) return 0;
    memcpy(p->trax, t->entry, sizeof t->entry);
    p->audio.trax_order = t->order;
    return 1;
}
static void blink(FeTrax *t, int node) {
    if (t->scr && node >= 0) ug_scene_start_script(&t->scr->scene, node, ug_hash_upper("BLINK"));
}
void ftx_move(FeTrax *t, int dir) {
    int focus = t->focus + (dir < 0 ? -1 : 1);
    if (focus < 0 || focus >= ST_TRAX_COUNT) return;
    int oldrow = t->focus - t->top;
    if (t->grabbed) {
        StTraxEntry entry = t->entry[t->focus];
        t->entry[t->focus] = t->entry[focus];
        t->entry[focus] = entry;
    }
    t->focus = focus;
    if (focus < t->top) t->top = focus;
    if (focus >= t->top + FTX_ROWS) t->top = focus - FTX_ROWS + 1;
    if (t->grabbed) {
        int row = t->focus - t->top;
        if (t->scr && oldrow != row) {
            ug_scene_start_script(&t->scr->scene, t->box[oldrow], ug_hash_upper("UNGRAB"));
            ug_scene_start_script(&t->scr->scene, t->box[row], ug_hash_upper("GRAB"));
        }
        ftx_commit(t, t->profile);
    }
    blink(t, dir < 0 ? t->up : t->down);
}
void ftx_grab(FeTrax *t) {
    t->grabbed = !t->grabbed;
    if (t->scr) ug_scene_start_script(&t->scr->scene, t->box[t->focus - t->top],
                                      ug_hash_upper(t->grabbed ? "GRAB" : "UNGRAB"));
}
void ftx_mode(FeTrax *t, int dir) {
    t->entry[t->focus].mode = st_trax_mode_step(t->entry[t->focus].mode, dir);
    int row = t->focus - t->top;
    blink(t, dir < 0 ? t->left[row] : t->right[row]);
}
void ftx_order(FeTrax *t) { t->order = !t->order; }
int ftx_song(const FeTrax *t) {
    uint32_t track = t->entry[t->focus].track;
    return track < ST_TRAX_COUNT ? (int)track : -1;
}

static int near_node(const FeTrax *t, int node, float x, float y) {
    if (!t->scr || !t->scr->loaded || node < 0 || node >= t->scr->scene.n ||
        t->scr->scene.nodes[node].app_hidden) return 0;
    const UgNode *n = &t->scr->scene.nodes[node];
    return fabsf(x - n->we) <= 22 && fabsf(y - n->wf) <= 22;
}
int ftx_tap(FeTrax *t, float x, float y) {
    if (!t->scr || !t->scr->loaded) return 0;
    if (near_node(t, t->grab_caption, x, y)) { ftx_grab(t); return 1; }
    if (near_node(t, t->header_left, x, y) || near_node(t, t->header_right, x, y)) {
        ftx_order(t);
        blink(t, x < 0 ? t->header_left : t->header_right);
        return 1;
    }
    if (near_node(t, t->up, x, y)) { ftx_move(t, -1); return 1; }
    if (near_node(t, t->down, x, y)) { ftx_move(t, 1); return 1; }
    for (int i = 0; i < FTX_ROWS; i++) {

        float top = 80.0f * (float)i - 135.0f;
        if (x < -283 || x > 257 || y < top || y > top + 70) continue;
        int again = t->focus == t->top + i;
        int target = t->top + i;
        if (t->grabbed) {
            while (t->focus != target) ftx_move(t, t->focus < target ? 1 : -1);
        } else t->focus = target;
        if (near_node(t, t->left[i], x, y)) ftx_mode(t, -1);
        else if (near_node(t, t->right[i], x, y)) ftx_mode(t, 1);
        else if (again) return 2;
        return 1;
    }
    return 0;
}

int ftx_bind(FeTrax *t, GvScreen *s) {
    const UgScene *sc = &s->scene;
    int missing = 0;
#define FIND(field, hash) do { field = ug_scene_find_name(sc, (hash)); missing |= field < 0; } while (0)
    t->scr = s;
    t->shown = -1;
    for (int i = 0; i < FTX_ROWS; i++) {
        FIND(t->number[i], 0xe454e9a5u + (uint32_t)i);
        FIND(t->artist[i], 0x66646fc4u + (uint32_t)i);
        FIND(t->title[i], 0x2890c8afu + (uint32_t)i);
        FIND(t->album[i], 0x77bd189eu + (uint32_t)i);
        FIND(t->mode[i], 0xf3ebdc4eu + (uint32_t)i);
        FIND(t->box[i], 0xde635f7cu + (uint32_t)i);
        FIND(t->left[i], 0x7bcd6704u + (uint32_t)i);
        FIND(t->right[i], 0x7c51b6d7u + (uint32_t)i);
    }
    FIND(t->header, 0xca74a2fau);
    FIND(t->header_left, 0xcf6f0439u);
    FIND(t->header_right, 0xaba93d3fu);
    FIND(t->up, 0x444969fdu);
    FIND(t->down, 0x444969feu);
    FIND(t->tab, 0x3fbb7a4eu);
    FIND(t->rail, 0x688a1551u);
    t->grab_caption = ug_scene_find_name(sc, 0x00163bdbu);
#undef FIND
    if (s->handler < 0) s->handler = ug_scene_find_name(sc, 0xcd0dec7fu);
    if (missing) {
        snprintf(s->status, sizeof s->status, "%s: authored song rows unavailable", s->name);
        t->scr = NULL;
    }
    return !missing;
}
static void row_focus(FeTrax *t, int row, int on) {
    uint32_t script = ug_hash_upper(on ? "HIGHLIGHT" : "UNHIGHLIGHT");
    const int node[] = {t->number[row], t->artist[row], t->title[row], t->album[row], t->mode[row], t->box[row]};
    for (size_t i = 0; i < sizeof node / sizeof *node; i++) ug_scene_start_script(&t->scr->scene, node[i], script);
}
void ftx_sync(FeTrax *t, const ChyronSong *songs) {
    static const struct { uint32_t key; const char *text; } mode[] = {
        {0x9cce9f86u, "Off"}, {0x5278c50bu, "Menu"}, {0x5c1b351cu, "Racing"}, {0x9cce64c4u, "All"}};
    if (!t->scr || !t->scr->loaded) return;
    UgScene *sc = &t->scr->scene;
    const UgAssets *a = t->scr->assets;
    sc->nodes[t->header].text_override = t->order ? gv_text(a, 0xa9c9c8f7u, "Random") : gv_text(a, 0x4ca36b89u, "Sequential");
    for (int i = 0; i < FTX_ROWS; i++) {
        int index = t->top + i;
        const StTraxEntry *e = &t->entry[index];
        const ChyronSong *song = songs && e->track < CHYRON_SONGS ? &songs[e->track] : NULL;
        snprintf(t->number_text[i], sizeof t->number_text[i], "%02d", index + 1);
        sc->nodes[t->number[i]].text_override = t->number_text[i];
        snprintf(t->title_text[i], sizeof t->title_text[i], song ? "\"%s\"" : "%s", song ? song->text[0] : "");
        sc->nodes[t->title[i]].text_override = t->title_text[i];
        sc->nodes[t->artist[i]].text_override = song ? song->text[1] : "";
        sc->nodes[t->album[i]].text_override = song ? song->text[2] : "";
        int m = e->mode <= 3 ? (int)e->mode : 0;
        sc->nodes[t->mode[i]].text_override = gv_text(a, mode[m].key, mode[m].text);
    }
    int row = t->focus - t->top;
    if (row != t->shown && (t->scr->enter_done || t->scr->time_ms >= 320)) {
        if (t->shown >= 0) row_focus(t, t->shown, 0);
        row_focus(t, row, 1);
        t->shown = row;
    }

    sc->nodes[t->up].app_hidden = t->focus == 0;
    sc->nodes[t->down].app_hidden = t->focus == ST_TRAX_COUNT - 1;
    const UgNode *rail = &sc->nodes[t->rail];
    ug_scene_app_set_world_pos(sc, t->tab, sc->nodes[t->tab].we,
                               gl_scroll_tab_y(rail->wf, rail->obj->size[1], t->focus + 1, ST_TRAX_COUNT));
    ug_scene_relayout(sc);
}
