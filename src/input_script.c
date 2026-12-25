#include "input_script.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int error(char *err, size_t n, const char *msg) {
    if (err && n) snprintf(err, n, "%s", msg);
    return 0;
}
static int token(InputScript *s, char *tok) {
    if (s->n == IS_MAX_ITEMS || *tok < '0' || *tok > '9') return 0;
    errno = 0;
    char *end;
    long frame = strtol(tok, &end, 10);
    if (errno || frame == LONG_MAX || *end != ':' || (s->n && frame < s->item[s->n - 1].frame)) return 0;
    char *p = end + 1;
    IsItem it = {0}; it.frame = frame;
    if (!strcmp(p, "quit")) it.kind = IS_QUIT;
    else if (!strncmp(p, "key=", 4)) {
        char *name = p + 4;
        for (char *q = name; *q; q++) if (*q == '_') *q = ' ';
        it.kind = IS_KEY; it.a = !strcmp(name, "Comma") ? SDLK_COMMA : SDL_GetKeyFromName(name);
        if (it.a == SDLK_UNKNOWN) return 0;
        it.scancode = !strcmp(name, "Comma") ? SDL_SCANCODE_COMMA : SDL_GetScancodeFromName(name);
        if (!it.scancode) it.scancode = SDL_GetScancodeFromKey(it.a);
        if (!it.scancode) return 0;
    } else if (!strncmp(p, "pad=", 4)) {
        it.kind = IS_PAD; it.a = SDL_GameControllerGetButtonFromString(p + 4);
        if (it.a == SDL_CONTROLLER_BUTTON_INVALID) return 0;
    } else if (!strncmp(p, "click=", 6)) {
        char extra;
        it.kind = IS_CLICK;
        if (sscanf(p + 6, "%f:%f%c", &it.x, &it.y, &extra) != 2 || !isfinite(it.x) || !isfinite(it.y) ||
            it.x < 0 || it.x > 1 || it.y < 0 || it.y > 1) return 0;
    } else return 0;
    s->item[s->n++] = it;
    return 1;
}
int is_parse(InputScript *s, const char *spec, char *err, size_t n) {
    memset(s, 0, sizeof *s); s->polled_frame = -1;
    if (err && n) *err = 0;
    if (!spec || !*spec) return error(err, n, "empty script");
    char *buf = NULL;
    size_t len;
    if (*spec == '@') {
        FILE *f = fopen(spec + 1, "rb");
        if (!f) return error(err, n, "cannot open script file");
        long size = -1;
        if (!fseek(f, 0, SEEK_END)) size = ftell(f);
        if (size < 0 || size > 65536 || fseek(f, 0, SEEK_SET)) { fclose(f); return error(err, n, "invalid script file size"); }
        len = (size_t)size; buf = malloc(len + 1);
        if (!buf) { fclose(f); return error(err, n, "out of memory"); }
        size_t got = fread(buf, 1, len, f);
        int failed = ferror(f); fclose(f);
        if (got != len || failed || memchr(buf, 0, len)) { free(buf); return error(err, n, "invalid script file"); }
        buf[len] = 0;
    } else {
        len = strlen(spec);
        if (len > 65536) return error(err, n, "script too long");
        buf = malloc(len + 1);
        if (!buf) return error(err, n, "out of memory");
        memcpy(buf, spec, len + 1);
    }
    char *p = buf;
    int ok = 1;
    while (*p) {
        if (*p == '#') { while (*p && *p != '\n') p++; continue; }
        if (strchr(", \t\r\n", *p)) { p++; continue; }
        char *start = p;
        while (*p && !strchr(", \t\r\n#", *p)) p++;
        char sep = *p;
        if (*p) *p++ = 0;
        if (!token(s, start)) { ok = 0; break; }
        if (sep == '#') while (*p && *p != '\n') p++;
    }
    free(buf);
    if (!ok || !s->n) { s->n = 0; return error(err, n, "bad script command, order or limit"); }
    return 1;
}
static void emit(const IsItem *it, int up, SDL_Event *out, int *n, int max, int w, int h) {
    SDL_Event e; memset(&e, 0, sizeof e);
    if (it->kind == IS_KEY) {
        e.type = up ? SDL_KEYUP : SDL_KEYDOWN;
        e.key.state = up ? SDL_RELEASED : SDL_PRESSED;
        e.key.keysym.sym = it->a; e.key.keysym.scancode = (SDL_Scancode)it->scancode;
    } else if (it->kind == IS_PAD) {
        e.type = up ? SDL_CONTROLLERBUTTONUP : SDL_CONTROLLERBUTTONDOWN;
        e.cbutton.button = (Uint8)it->a; e.cbutton.state = up ? SDL_RELEASED : SDL_PRESSED;
    } else if (it->kind == IS_CLICK) {
        int x = (int)(it->x * (w > 0 ? w - 1 : 0)), y = (int)(it->y * (h > 0 ? h - 1 : 0));
        if (!up && *n < max) {
            e.type = SDL_MOUSEMOTION; e.motion.x = x; e.motion.y = y;
            out[(*n)++] = e; memset(&e, 0, sizeof e);
        }
        e.type = up ? SDL_MOUSEBUTTONUP : SDL_MOUSEBUTTONDOWN;
        e.button.button = SDL_BUTTON_LEFT; e.button.state = up ? SDL_RELEASED : SDL_PRESSED;
        e.button.clicks = 1; e.button.x = x; e.button.y = y;
    } else return;
    if (*n < max) out[(*n)++] = e;
}
int is_events(const InputScript *s, long frame, SDL_Event *out, int max, int w, int h) {
    int n = 0;
    if (!s || !out || max <= 0 || frame < 0) return 0;
    for (int i = 0; i < s->n; i++)
        if (s->item[i].frame + 1 == frame) emit(&s->item[i], 1, out, &n, max, w, h);
    for (int i = 0; i < s->n; i++)
        if (s->item[i].frame == frame) emit(&s->item[i], 0, out, &n, max, w, h);
    return n;
}
int is_quit(const InputScript *s, long frame) {
    for (int i = 0; s && i < s->n; i++)
        if (s->item[i].kind == IS_QUIT && frame >= s->item[i].frame) return 1;
    return 0;
}
int is_poll(InputScript *s, long frame, SDL_Event *e, SDL_Window *win) {
    if (!s) return SDL_PollEvent(e);
    if (s->polled_frame != frame) {
        int w = 640, h = 480;
        if (win) SDL_GetWindowSize(win, &w, &h);
        s->polled_frame = frame; s->next = 0;
        s->nevents = is_events(s, frame, s->events, IS_MAX_EVENTS, w, h);
        if (is_quit(s, frame)) {
            memset(e, 0, sizeof *e); e->type = SDL_QUIT;
            return 1;
        }
    }
    if (s->next < s->nevents) { *e = s->events[s->next++]; return 1; }
    return SDL_PollEvent(e);
}
const Uint8 *is_keyboard(InputScript *s, long frame, const Uint8 *live) {
    if (!s) return live;
    memcpy(s->keys, live, sizeof s->keys);
    for (int i = 0; i < s->n; i++)
        if (s->item[i].kind == IS_KEY && s->item[i].frame == frame) s->keys[s->item[i].scancode] = 1;
    return s->keys;
}
