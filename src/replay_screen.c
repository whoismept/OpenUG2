#include "replay_screen.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int find(ReplayScreen *s, const char *name) { return ug_scene_find_name(&s->view.scene, ug_hash_upper(name)); }
static void script(ReplayScreen *s, int node, const char *name) { if (node >= 0) ug_scene_start_script(&s->view.scene, node, ug_hash_upper(name)); }
/* The handler broadcasts visibility messages to the authored scripts. */
static void show(ReplayScreen *s, int on) { s->hidden = !on; ug_scene_post(&s->view.scene, on ? 0x89bd6a34u : 0x79639a7bu, 0); }
int replay_screen_open(ReplayScreen *s, const UgAssets *assets) {
    static const char *names[] = {"SKIP_BACK", "REPLAY_PLAY", "REPLAY_SLOW", "SKIP_FORWARD", "REPLAY_MOVE_CAMERA", "REPLAY_EXIT", "REPLAY_HIDE", "REPLAY_PAUSE"};
    if (!s) return 0;
    memset(s, 0, sizeof *s); s->armed = -1;
    if (!gv_screen_load(&s->view, assets, "UI_ReplayControl.fng")) return 0;
    for (int i = 0; i < 8; i++) { s->button[i] = find(s, names[i]); if (s->button[i] < 0) goto fail; }
    s->time = find(s, "CurrentLapTime"); s->lap = find(s, "LapNumber"); s->laps = find(s, "NumberLaps");
    s->cursor = find(s, "REPLAY_CURRENT"); s->backing = find(s, "ScrollBar_Backing"); s->fill = find(s, "ScrollBar_fill");
    if (s->time < 0 || s->lap < 0 || s->laps < 0 || s->cursor < 0 || s->backing < 0 || s->fill < 0) goto fail;
    for (int i = 0; i < REPLAY_SCREEN_MARKERS; i++) { char name[32]; snprintf(name, sizeof name, "REPLAY_TIME_%d", i + 1); s->marker[i] = find(s, name); }
    s->view.scene.hide_hint_text = 0;       /* the lap and time texts are content here, not hints */
    show(s, 1);
    script(s, s->button[1], "HIGHLIGHT"); script(s, s->button[7], "HIGHLIGHT");
    /* The authored START and Select captions are suppressed on this screen. */
    for (int i = 0; i < s->view.scene.n; i++) { UgNode *n = &s->view.scene.nodes[i]; if (n->obj->text && (!strcmp(n->obj->text, "START") || !strcmp(n->obj->text, "Select"))) n->app_hidden = 1; }
    return 1;
fail:
    gv_screen_free(&s->view); return 0;
}
void replay_screen_close(ReplayScreen *s) { if (s) { gv_screen_free(&s->view); memset(s, 0, sizeof *s); } }
void replay_screen_reveal(ReplayScreen *s) { if (s && s->hidden) show(s, 1); }
ReplayAction replay_screen_input(ReplayScreen *s, ReplayInput in) {
    static const ReplayAction actions[] = { RS_BACK, RS_PLAY_PAUSE, RS_SLOW, RS_FORWARD, RS_CAMERA, RS_EXIT, RS_HIDE };
    if (!s || (unsigned)in >= sizeof actions / sizeof *actions) return RS_NONE;
    if (in == RS_KEY_HIDE) show(s, s->hidden); else replay_screen_reveal(s);
    if (in == RS_KEY_BACK || in == RS_KEY_FORWARD || in == RS_KEY_CAMERA)      /* Feedback on momentary controls. */
        script(s, s->button[in == RS_KEY_BACK ? 0 : in == RS_KEY_FORWARD ? 3 : 4], "BLINK_TO_SHOW");
    return actions[in];
}
ReplayAction replay_screen_key(ReplayScreen *s, int key) {
    switch (key) { case '[': return replay_screen_input(s, RS_KEY_BACK); case '\r': case '\n': case 0x40000058: return replay_screen_input(s, RS_KEY_ACTIVATE); case ',': return replay_screen_input(s, RS_KEY_SLOW); case ']': return replay_screen_input(s, RS_KEY_FORWARD); case 'c': case 'C': return replay_screen_input(s, RS_KEY_CAMERA); case 27: return replay_screen_input(s, RS_KEY_EXIT); case 'p': case 'P': return replay_screen_input(s, RS_KEY_HIDE); default: if (s) replay_screen_reveal(s); return RS_NONE; }
}
static int hit(ReplayScreen *s, float x, float y) {
    if (!s->view.loaded) return -1;
    for (int i = 0; i < 7; i++) { UgNode *n = &s->view.scene.nodes[s->button[i]]; float w = i == 6 ? 40 : 24; if (fabsf(x - n->we) <= w && fabsf(y - n->wf) <= 24) return i; }
    return -1;
}
void replay_screen_pointer_press(ReplayScreen *s, float x, float y) { if (!s) return; if (s->hidden) { show(s, 1); s->armed = -1; } else s->armed = hit(s, x, y); }
ReplayAction replay_screen_pointer_release(ReplayScreen *s, float x, float y) { int i; if (!s) return RS_NONE; i = s->armed; s->armed = -1; return i >= 0 && hit(s, x, y) == i ? replay_screen_input(s, (ReplayInput)i) : RS_NONE; }
static float fraction(double x, double start, double end) { double f = end > start ? (x - start) / (end - start) : 0; if (!(f >= 0)) f = 0; if (f > 1) f = 1; return (float)f; }
void replay_screen_slow(ReplayScreen *s, int slow) {
    if (!s || s->slow == slow) return;
    s->slow = slow; script(s, s->button[2], slow ? "HIGHLIGHT" : "SHOW");
}
void replay_screen_sync(ReplayScreen *s, int playing, unsigned lap, unsigned laps, double start, double end, double current, const double *markers, size_t count, float dt_ms) {
    UgScene *sc; double elapsed; unsigned long cs; float left, width, y;
    if (!s || !s->view.loaded) return;
    s->playing = !!playing; sc = &s->view.scene;
    gv_screen_update(&s->view, dt_ms);
    sc->nodes[s->button[1]].app_hidden = s->hidden || s->playing; sc->nodes[s->button[7]].app_hidden = s->hidden || !s->playing;
    elapsed = current - start; if (!(elapsed >= 0)) elapsed = 0; if (elapsed > 359999.99) elapsed = 359999.99;
    cs = (unsigned long)(elapsed * 100.0); snprintf(s->time_text, sizeof s->time_text, "%02lu:%02lu.%02lu", cs / 6000, cs / 100 % 60, cs % 100);
    snprintf(s->lap_text, sizeof s->lap_text, "%u", lap); snprintf(s->laps_text, sizeof s->laps_text, "/%u", laps);
    sc->nodes[s->time].text_override = s->time_text; sc->nodes[s->lap].text_override = s->lap_text; sc->nodes[s->laps].text_override = s->laps_text;
    width = fabsf(sc->nodes[s->backing].obj->size[0]); left = sc->nodes[s->backing].we - width / 2; y = sc->nodes[s->backing].wf;
    { float filled = width * fraction(current, start, end);
      ug_scene_app_set_size(sc, s->fill, filled, fabsf(sc->nodes[s->fill].obj->size[1]));
      ug_scene_app_set_world_pos(sc, s->fill, left + filled / 2, y); }
    ug_scene_app_set_world_pos(sc, s->cursor, left + width * fraction(current, start, end), y);
    for (int i = 0; i < REPLAY_SCREEN_MARKERS; i++) if (s->marker[i] >= 0) { int show = markers && (size_t)i < count; sc->nodes[s->marker[i]].app_hidden = !show; if (show) ug_scene_app_set_world_pos(sc, s->marker[i], left + width * fraction(markers[i], start, end), y); }
    ug_scene_relayout(sc);
    /* The layout leaves a frame corner at x 333, past the 640-unit canvas; a wide window would show it. */
    for (int i = 0; i < sc->n; i++) { UgNode *n = &sc->nodes[i]; if (n->obj->type == 1 && fabsf(n->we) - fabsf(n->obj->size[0]) / 2 >= 320) n->app_hidden = 1; }
}
