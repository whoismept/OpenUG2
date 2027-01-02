#include "save_notice.h"
#include "data_path.h"
#include "gui_view.h"
#include "pause_menu_layout.h"
#include "ugui/ugui_gl.h"
#include <stdio.h>
#include <string.h>

static struct {
    GuiDialog dialog;
    GvDialog view;
    UgAssets assets;
    UgGL *gl;
    UgCanvas canvas;
    UgCtx ui;
    UgSkin skin;
    int initialized, assets_open, view_open, failed, usable;
    char success[256], failure[256], proceed[128];
} notice;

static unsigned le16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned le32(const unsigned char *p) { return le16(p) | le16(p + 2) << 16; }

/* The memory-card locale uses an ID/index table and UTF-16LE strings. */
static int locale_text(const unsigned char *b, size_t n, unsigned id, char *out, size_t cap, const char *profile) {
    const unsigned char *idx = NULL, *lang = NULL;
    size_t ilen = 0, llen = 0;
    for (size_t p = 0; p + 8 <= n;) {
        size_t len = le32(b + p + 4);
        if (len < 8 || len > n - p) return 0;
        if (!memcmp(b + p, "LOCI", 4)) { idx = b + p; ilen = len; }
        if (!memcmp(b + p, "LOCL", 4)) { lang = b + p; llen = len; }
        p += len;
    }
    if (!idx || !lang || ilen < 16 || llen < 16) return 0;
    unsigned count = le32(idx + 8), index = ~0u;
    if (count > (ilen - 16) / 4) return 0;
    for (unsigned i = 0; i < count; i++)
        if (le16(idx + 16 + 4 * i) == id) { index = le16(idx + 18 + 4 * i); break; }
    unsigned strings = le32(lang + 12);
    if (strings > (llen - 16) / 4 || index >= strings) return 0;
    size_t pos = le32(lang + 16 + 4 * index), used = 0;
    if (pos < 16 + strings * 4 || pos >= llen || (pos & 1)) return 0;
    while (pos + 2 <= llen) {
        unsigned c = le16(lang + pos); pos += 2;
        if (!c) { out[used] = 0; return used > 0; }
        if (c == '%' && pos + 2 <= llen && le16(lang + pos) == '1') {
            size_t len = strlen(profile); pos += 2;
            if (len >= cap - used) return 0;
            memcpy(out + used, profile, len); used += len; continue;
        }
        if (c >= 0xd800 && c <= 0xdfff) return 0;
        if (c < 0x80) { if (used + 1 >= cap) return 0; out[used++] = (char)c; }
        else if (c < 0x800) { if (used + 2 >= cap) return 0; out[used++] = (char)(0xc0 | c >> 6); out[used++] = (char)(0x80 | (c & 63)); }
        else { if (used + 3 >= cap) return 0; out[used++] = (char)(0xe0 | c >> 12); out[used++] = (char)(0x80 | ((c >> 6) & 63)); out[used++] = (char)(0x80 | (c & 63)); }
    }
    return 0;
}
static int load_locale(const char *root, const char *profile) {
    char path[1024]; unsigned char data[8192];
    if (snprintf(path, sizeof path, "%s/memcard/LOCALE_ENGLISH.loc", root) >= (int)sizeof path) return 0;
    FILE *f = n2_data_fopen(path, "rb"); if (!f) return 0;
    size_t n = fread(data, 1, sizeof data, f); int complete = !ferror(f) && feof(f); fclose(f);
    return complete && locale_text(data, n, 8, notice.success, sizeof notice.success, profile) &&
        locale_text(data, n, 9, notice.failure, sizeof notice.failure, profile) &&
        locale_text(data, n, 5, notice.proceed, sizeof notice.proceed, profile);
}
void save_notice_report(int ok, int automatic) {
    if (ok && automatic) return;
    if (notice.initialized && !notice.usable) { fprintf(stderr, "save notice: unavailable\n"); return; }
    if (ok && notice.dialog.open && notice.failed) return;
    if (!ok) notice.failed = 1;
    GdSpec spec; gd_spec(&spec, GD_NOTICE, NULL);
    spec.message = ok ? notice.success : notice.failure;
    spec.label_key[0] = 0; spec.label[0] = notice.proceed;
    gd_open(&notice.dialog, &spec);
    if (notice.view_open) { gv_dialog_close(&notice.view); notice.view_open = 0; }
}
int save_notice_active(void) { return notice.dialog.open; }
int save_notice_init(const char *root, const char *profile) {
    char status[256];
    if (notice.initialized) return notice.usable;
    notice.initialized = 1; ug_cv_init(&notice.canvas); ug_ctx_init(&notice.ui);
    int locale_ok = load_locale(root, profile ? profile : "");
    if (!locale_ok) fprintf(stderr, "save notice: locale unavailable\n");
    notice.assets.main_face = -1;
    notice.assets_open = ug_assets_open_ingame(&notice.assets, root, NULL, status, sizeof status);
    if (notice.assets_open) {
        ug_skin_resolve(&notice.skin, &notice.assets);
        notice.gl = ug_gl_create();
        if (notice.gl) ug_gl_set_texlib(notice.gl, &notice.assets.tex);
    }
    notice.usable = locale_ok && notice.assets_open && notice.gl && ug_assets_main_face(&notice.assets);
    if (!notice.usable && notice.dialog.open) memset(&notice.dialog, 0, sizeof notice.dialog);
    return notice.usable;
}
void save_notice_event(const SDL_Event *e, SDL_Window *window) {
    if (!notice.dialog.open) return;
    if (e->type == SDL_KEYDOWN && !e->key.repeat && (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_KP_ENTER || e->key.keysym.sym == SDLK_ESCAPE || e->key.keysym.sym == SDLK_BACKSPACE)) gd_input(&notice.dialog, GD_IN_ACCEPT);
    else if (e->type == SDL_CONTROLLERBUTTONDOWN && (e->cbutton.button == SDL_CONTROLLER_BUTTON_A || e->cbutton.button == SDL_CONTROLLER_BUTTON_B || e->cbutton.button == SDL_CONTROLLER_BUTTON_START)) gd_input(&notice.dialog, GD_IN_ACCEPT);
    else if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT && window) {
        int w, h; float x, y; SDL_GetWindowSize(window, &w, &h);
        if (w > 0 && h > 0) { pause_menu_to_virtual(pause_menu_transform(w, h), e->button.x, e->button.y, &x, &y); gd_pointer_click(&notice.dialog, x - 320, y - 240); }
    }
}
void save_notice_update(float seconds) {
    if (!notice.dialog.open) return;
    gd_update(&notice.dialog, seconds);
    if (gd_poll(&notice.dialog) != GD_RES_NONE) {
        notice.failed = 0;
        if (notice.view_open) { gv_dialog_close(&notice.view); notice.view_open = 0; }
        return;
    }
    if (!notice.view_open && notice.assets_open) {
        notice.view_open = gv_dialog_open(&notice.view, &notice.assets, &notice.dialog);
        if (!notice.view_open) { fprintf(stderr, "save notice: dialog unavailable\n"); notice.usable = 0; memset(&notice.dialog, 0, sizeof notice.dialog); notice.failed = 0; return; }
    }
    if (notice.view_open) gv_dialog_sync(&notice.view, &notice.dialog, seconds * 1000);
}
void save_notice_draw(int w, int h) {
    if (!notice.dialog.open || !notice.view_open || !notice.gl || w <= 0 || h <= 0) return;
    const UgFace *face = ug_text_face(); const UgSkin *old = ug_kit_skin(); UgSkin saved;
    if (old) saved = *old;
    ug_text_set_face(ug_assets_main_face(&notice.assets)); ug_kit_set_skin(&notice.skin);
    ug_cv_clear(&notice.canvas);
    if (gv_screen_draw(&notice.view.scr, &notice.ui, &notice.canvas) && ug_cv_visual_status(&notice.canvas) == UG_VIS_OK)
        ug_gl_render_overlay(notice.gl, &notice.canvas, w, h);
    ug_text_set_face(face); ug_kit_set_skin(old ? &saved : NULL);
}
void save_notice_destroy(void) {
    if (notice.view_open) gv_dialog_close(&notice.view);
    if (notice.gl) ug_gl_destroy(notice.gl);
    if (notice.assets_open) ug_assets_close(&notice.assets);
    ug_cv_free(&notice.canvas); memset(&notice, 0, sizeof notice);
}
