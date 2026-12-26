/* touch_controls.c -- see touch_controls.h. */
#include "touch_controls.h"

#include <math.h>
#include <string.h>

#define TC_MOUSE_ID ((int64_t)-1)
#define TC_AXIS_HIDE 16383          /* more than 50% of full deflection */

/* Positions and radii in logical points. Positive y is from the top;
 * negative y is from the bottom. Anchor 1 measures x from the right. */
typedef struct { int anchor; float dx, y, r; int action; } TcSpec;
static const TcSpec TC_SPEC[TC_COUNT] = {
    [TC_STEER_L]    = { 0, 44, -44, 28, CB_ACT_STEER_LEFT },
    [TC_STEER_R]    = { 0, 108, -44, 28, CB_ACT_STEER_RIGHT },
    [TC_GAS]        = { 1, 44, -44, 28, CB_ACT_THROTTLE },
    [TC_BRAKE]      = { 1, 108, -44, 28, CB_ACT_BRAKE },
    [TC_NOS]        = { 1, 44, -108, 22, CB_ACT_NITROUS },
    [TC_HANDBRAKE]  = { 1, 108, -108, 22, CB_ACT_HANDBRAKE },
    [TC_CAMERA]     = { 0, 92, 30, 22, CB_ACT_CAMERA },
    [TC_PAUSE]      = { 0, 40, 30, 22, CB_ACT_PAUSE },
    [TC_SHIFT_UP]   = { 1, 44, -164, 22, CB_ACT_SHIFT_UP },
    [TC_SHIFT_DOWN] = { 1, 108, -164, 22, CB_ACT_SHIFT_DOWN },
    [TC_ENTER_RACE] = { 1, 44, -220, 22, CB_ACT_ENTER_RACE },
};

void tc_init(TouchControls *t, int enabled, int start_active, int accept_mouse_touch) {
    memset(t, 0, sizeof *t);
    t->enabled = enabled ? 1 : 0;
    t->active = (t->enabled && start_active) ? 1 : 0;
    t->accept_mouse = accept_mouse_touch ? 1 : 0;
    t->aspect = 16.0f / 9.0f;
}

void tc_set_window_size(TouchControls *t, int w, int h) { t->win_w = w; t->win_h = h; }

void tc_layout(const TouchControls *t, int btn, float *cx, float *cy, float *r) {
    float W = (t && t->aspect > 0.0f) ? t->aspect : 16.0f / 9.0f;
    float height = t && t->win_h > 0 ? (float)t->win_h : 480.0f;
    if (btn < 0 || btn >= TC_COUNT) { if (cx) *cx = 0; if (cy) *cy = 0; if (r) *r = 0; return; }
    const TcSpec *s = &TC_SPEC[btn];
    float x = s->anchor == 1 ? W - s->dx / height : s->dx / height;
    if (cx) *cx = x;
    if (cy) *cy = s->y < 0 ? 1.0f + s->y / height : s->y / height;
    if (r) *r = s->r / height;
}

static int tc_btn_enabled(const TouchControls *t, int b) {
    if (b == TC_SHIFT_UP || b == TC_SHIFT_DOWN) return (t->ctx & (TC_CTX_DRAG | TC_CTX_MANUAL)) != 0;
    if (b == TC_ENTER_RACE) return (t->ctx & (TC_CTX_OUTRUN | TC_CTX_SHOP)) != 0;
    return 1;
}

int tc_visible(const TouchControls *t) { return t->enabled && (t->active || (t->ctx & TC_CTX_SHOP)) && !t->suppressed; }

const char *tc_button_label(const TouchControls *t,int b) {
    return t && b == TC_ENTER_RACE && (t->ctx & TC_CTX_SHOP) ? "ENTER" : NULL;
}

static void tc_release_all(TouchControls *t) { memset(t->touch, 0, sizeof t->touch); t->tap_max = 0; t->tap_spoiled = 1; t->menu_finger = 0; }

/* Number of touches over a button. */
static int tc_count(const TouchControls *t, int b) {
    int n = 0;
    for (int i = 0; i < TC_MAX_TOUCHES; i++) if (t->touch[i].used && t->touch[i].btn == b) n++;
    return n;
}

void tc_set_frame(TouchControls *t, int suppressed, unsigned ctx, float aspect) {
    if (suppressed && !t->suppressed) tc_release_all(t);
    t->suppressed = suppressed ? 1 : 0;
    if (ctx != t->ctx) {
        t->ctx = ctx;
        for (int i = 0; i < TC_MAX_TOUCHES; i++)
            if (t->touch[i].used && t->touch[i].btn >= 0 && !tc_btn_enabled(t, t->touch[i].btn)) t->touch[i].btn = -1;
    }
    if (aspect > 0.0f) t->aspect = aspect;
}

/* The enabled button whose circle holds the point (height units); nearest centre wins. */
static int tc_hit(const TouchControls *t, float x, float y) {
    int best = -1;
    float bd = 1e9f;
    for (int b = 0; b < TC_COUNT; b++) {
        if (!tc_btn_enabled(t, b)) continue;
        float cx, cy, r;
        tc_layout(t, b, &cx, &cy, &r);
        float d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
        if (d <= r * r && d < bd) { bd = d; best = b; }
    }
    return best;
}

static TcTouch *tc_find(TouchControls *t, int64_t id) {
    for (int i = 0; i < TC_MAX_TOUCHES; i++) if (t->touch[i].used && t->touch[i].id == id) return &t->touch[i];
    return NULL;
}

/* Press-edge bit for a button that just gained its first touch. */
static uint32_t tc_edge_bit(int b) {
    switch (b) {
    case TC_CAMERA: case TC_STEER_L: case TC_STEER_R: case TC_SHIFT_UP: case TC_SHIFT_DOWN: case TC_ENTER_RACE:
        return 1u << TC_SPEC[b].action;
    default: return 0;
    }
}

/* Moves a touch onto button `nb`; returns the press edge, if any. */
static uint32_t tc_move_to(TouchControls *t, TcTouch *tt, int nb) {
    if (tt->btn == nb) return 0;
    int first = nb >= 0 && tc_count(t, nb) == 0;
    tt->btn = nb;
    return first ? tc_edge_bit(nb) : 0;
}

static int tc_touches(const TouchControls *t) {
    int n = 0;
    for (int i = 0; i < TC_MAX_TOUCHES; i++) n += t->touch[i].used != 0;
    return n;
}

static uint32_t tc_down(TouchControls *t, int64_t id, float nx, float ny, uint32_t ms) {
    int was_visible = tc_visible(t);
    t->active = 1;
    if (t->suppressed) return 0;
    TcTouch *tt = tc_find(t, id);
    if (!tt) {
        for (int i = 0; i < TC_MAX_TOUCHES; i++) if (!t->touch[i].used) { tt = &t->touch[i]; break; }
        if (!tt) return 0;
        if (tc_touches(t) == 0) { t->tap_t0 = ms; t->tap_max = 0; t->tap_spoiled = 0; }
        tt->used = 1; tt->id = id; tt->btn = -1;
        tt->sx = nx * t->aspect; tt->sy = ny;
    }
    int hit = tc_hit(t, nx * t->aspect, ny);
    int n = tc_touches(t);
    if (n > t->tap_max) t->tap_max = n;
    if ((was_visible && hit >= 0) || id == TC_MOUSE_ID || n > 2 || ms - t->tap_t0 > TC_TAP_MS) t->tap_spoiled = 1;
    return tc_move_to(t, tt, hit);
}

static uint32_t tc_motion(TouchControls *t, int64_t id, float nx, float ny) {
    TcTouch *tt = tc_find(t, id);
    if (!tt || t->suppressed) return 0;
    float dx = nx * t->aspect - tt->sx, dy = ny - tt->sy;
    if (dx * dx + dy * dy > TC_TAP_SLOP * TC_TAP_SLOP) t->tap_spoiled = 1;
    return tc_move_to(t, tt, tc_hit(t, nx * t->aspect, ny));
}

static uint32_t tc_up(TouchControls *t, int64_t id, float nx, float ny, uint32_t ms) {
    TcTouch *tt = tc_find(t, id);
    if (!tt) return 0;
    uint32_t edge = 0;
    int b = tt->btn;
    if (b == TC_PAUSE && tc_hit(t, nx * t->aspect, ny) == TC_PAUSE && tc_count(t, TC_PAUSE) == 1)
        edge = 1u << CB_ACT_PAUSE;
    memset(tt, 0, sizeof *tt);
    if (tc_touches(t) == 0) {
        if (!t->suppressed && !t->tap_spoiled && t->tap_max == 2 && ms - t->tap_t0 <= TC_TAP_MS)
            edge |= 1u << CB_ACT_PAUSE;
        t->tap_max = 0; t->tap_spoiled = 1;
    }
    return edge;
}

/* Mouse position to 0..1; 0 when the window size is unknown. */
static int tc_mouse_norm(const TouchControls *t, Uint32 window_id, int mx, int my, float *nx, float *ny) {
    int w = 0, h = 0;
    SDL_Window *win = window_id ? SDL_GetWindowFromID(window_id) : NULL;
    if (!win) win = SDL_GetMouseFocus();
    if (win) SDL_GetWindowSize(win, &w, &h);
    if (w <= 0 || h <= 0) { w = t->win_w; h = t->win_h; }
    if (w <= 0 || h <= 0) return 0;
    *nx = (float)mx / (float)w;
    *ny = (float)my / (float)h;
    return 1;
}

int tc_pointer_event(TouchControls *t, SDL_Event *e, int w, int h, int browse) {
    SDL_Event out;
    if (w <= 0 || h <= 0) return 0;
    if (e->type != SDL_FINGERDOWN && e->type != SDL_FINGERUP && e->type != SDL_FINGERMOTION) return 0;
    if (e->type == SDL_FINGERDOWN) {
        if (t->menu_finger) return 0;
        t->menu_finger = 1; t->menu_id = (int64_t)e->tfinger.fingerId;
        t->menu_x = e->tfinger.x; t->menu_y = e->tfinger.y;
        if (browse) return 0;
    } else if (!t->menu_finger || t->menu_id != (int64_t)e->tfinger.fingerId) return 0;
    if (browse && e->type == SDL_FINGERMOTION) return 0;
    memset(&out, 0, sizeof out);
    if (e->type == SDL_FINGERUP) {
        float dx = (e->tfinger.x - t->menu_x) * w, dy = (e->tfinger.y - t->menu_y) * h;
        t->menu_finger = 0;
        /* A swipe browses in its direction, using the same keys as a keyboard.
         * 44 logical points separate it from normal tap jitter. */
        if (browse && (fabsf(dx) >= 44 || fabsf(dy) >= 44)) {
            out.type = SDL_KEYDOWN;
            out.key.timestamp = e->tfinger.timestamp;
            out.key.state = SDL_PRESSED;
            out.key.keysym.sym = fabsf(dx) >= fabsf(dy) ? (dx > 0 ? SDLK_RIGHT : SDLK_LEFT) : (dy > 0 ? SDLK_DOWN : SDLK_UP);
            out.key.keysym.scancode = fabsf(dx) >= fabsf(dy) ? (dx > 0 ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT) : (dy > 0 ? SDL_SCANCODE_DOWN : SDL_SCANCODE_UP);
            *e = out;
            return 1;
        }
    }
    if (e->type == SDL_FINGERMOTION) {
        out.type = SDL_MOUSEMOTION;
        out.motion.timestamp = e->tfinger.timestamp;
        out.motion.which = SDL_TOUCH_MOUSEID;
        out.motion.state = SDL_BUTTON_LMASK;
        out.motion.x = (int)(e->tfinger.x * w);
        out.motion.y = (int)(e->tfinger.y * h);
    } else {
        int press = e->type == SDL_FINGERDOWN || browse;
        out.type = press ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        out.button.timestamp = e->tfinger.timestamp;
        out.button.which = SDL_TOUCH_MOUSEID;
        out.button.button = SDL_BUTTON_LEFT;
        out.button.state = press ? SDL_PRESSED : SDL_RELEASED;
        out.button.x = (int)(e->tfinger.x * w);
        out.button.y = (int)(e->tfinger.y * h);
    }
    *e = out;
    return 1;
}

uint32_t tc_event(TouchControls *t, const SDL_Event *e) {
    if (!t->enabled) return 0;
    float nx, ny;
    switch (e->type) {
    case SDL_FINGERDOWN:
        if (e->tfinger.y > 1.0f) return 0;
        return tc_down(t, (int64_t)e->tfinger.fingerId, e->tfinger.x, e->tfinger.y, e->tfinger.timestamp);
    case SDL_FINGERMOTION: return tc_motion(t, (int64_t)e->tfinger.fingerId, e->tfinger.x, e->tfinger.y);
    case SDL_FINGERUP: return tc_up(t, (int64_t)e->tfinger.fingerId, e->tfinger.x, e->tfinger.y, e->tfinger.timestamp);
    case SDL_MOUSEBUTTONDOWN:
        if (!t->accept_mouse || e->button.button != SDL_BUTTON_LEFT) return 0;
        if (!tc_mouse_norm(t, e->button.windowID, e->button.x, e->button.y, &nx, &ny)) { t->active = 1; return 0; }
        if (ny > 1.0f) return 0;
        return tc_down(t, TC_MOUSE_ID, nx, ny, e->button.timestamp);
    case SDL_MOUSEMOTION:
        if (!t->accept_mouse || !(e->motion.state & SDL_BUTTON_LMASK)) return 0;
        if (!tc_mouse_norm(t, e->motion.windowID, e->motion.x, e->motion.y, &nx, &ny)) return 0;
        return tc_motion(t, TC_MOUSE_ID, nx, ny);
    case SDL_MOUSEBUTTONUP:
        if (!t->accept_mouse || e->button.button != SDL_BUTTON_LEFT) return 0;
        if (!tc_mouse_norm(t, e->button.windowID, e->button.x, e->button.y, &nx, &ny)) { tc_release_all(t); return 0; }
        return tc_up(t, TC_MOUSE_ID, nx, ny, e->button.timestamp);
    case SDL_KEYDOWN:
    case SDL_JOYBUTTONDOWN:
    case SDL_CONTROLLERBUTTONDOWN:
        t->active = 0; tc_release_all(t); return 0;
    case SDL_JOYHATMOTION:
        if (e->jhat.value != SDL_HAT_CENTERED) { t->active = 0; tc_release_all(t); }
        return 0;
    case SDL_JOYAXISMOTION:
        if (e->jaxis.value > TC_AXIS_HIDE || e->jaxis.value < -TC_AXIS_HIDE) { t->active = 0; tc_release_all(t); }
        return 0;
    case SDL_CONTROLLERAXISMOTION:
        if (e->caxis.value > TC_AXIS_HIDE || e->caxis.value < -TC_AXIS_HIDE) { t->active = 0; tc_release_all(t); }
        return 0;
    case SDL_APP_WILLENTERBACKGROUND:
    case SDL_APP_DIDENTERBACKGROUND:
        tc_release_all(t); return 0;
    case SDL_WINDOWEVENT:
        if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST) tc_release_all(t);
        return 0;
    default: return 0;
    }
}

uint32_t tc_held(const TouchControls *t) {
    uint32_t m = 0;
    if (!tc_visible(t)) return 0;
    for (int b = 0; b < TC_COUNT; b++)
        if (b != TC_PAUSE && tc_count(t, b) > 0) m |= 1u << TC_SPEC[b].action;
    return m;
}

/* ---- drawing ---- */
#ifdef TC_TEST_RENDER
void uf_begin(TcDraw *, int, int);
void uf_end(TcDraw *);
void uf_color(TcDraw *, float, float, float, float);
void uf_rect(TcDraw *, float, float, float, float);
void uf_circle(TcDraw *, float, float, float);
void uf_ring(TcDraw *, float, float, float, float);
void uf_triangle(TcDraw *, float, float, float, float, float, float);
#else
static void uf_begin(TcDraw *, int, int);
static void uf_end(TcDraw *);
static void uf_color(TcDraw *, float, float, float, float);
static void uf_rect(TcDraw *, float, float, float, float);
static void uf_circle(TcDraw *, float, float, float);
static void uf_ring(TcDraw *, float, float, float, float);
static void uf_triangle(TcDraw *, float, float, float, float, float, float);
#include "rhi.h"
#include "generated_shaders.h"   /* src/shaders/: make-embedded byte arrays */


#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define UF_SEGS 32

/* Same parameter block as frontend/frontend_draw.c. */
typedef struct UfParams {
    float uMVP[16];
    float uColor[4];
} UfParams;

static const RhiParamField uf_param_fields[] = {
    {"uMVP",   RHI_PARAM_MAT4, offsetof(UfParams, uMVP),   1},
    {"uColor", RHI_PARAM_VEC4, offsetof(UfParams, uColor), 1},
};
static const RhiParamLayout uf_param_layout = {
    uf_param_fields, sizeof uf_param_fields / sizeof uf_param_fields[0], sizeof(UfParams), "FeParams"
};

struct TcDraw {
    RhiShader shader;
    UfParams *params;
    RhiPipeline pipeline;
    RhiBuffer quad;      /* unit square (0,0)-(1,1), 6 vertices */
    RhiBuffer tri;       /* (0,0) (1,0) (0,1) */
    RhiBuffer disc;      /* unit disc at the origin, UF_SEGS triangles */
    RhiStateSnapshot saved;
    int w, h, in_frame;
};

static char *uf_text(const unsigned char *body, unsigned len) {
    char *t = (char *)malloc(len + 1);
    if (t) { memcpy(t, body, len); t[len] = 0; }
    return t;
}

static RhiBuffer uf_vbo(const float *v, size_t bytes) {
    return rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX, RHI_UPDATE_STATIC, bytes, v});
}

TcDraw *tc_draw_create(void) {
    TcDraw *u = (TcDraw *)calloc(1, sizeof *u);
    if (!u) return 0;

    static const char *const attributes[] = { "aPos" };
    static const RhiParamLayout *const blocks[] = { &uf_param_layout };
    char *vs = uf_text(src_shaders_frontend_vert, src_shaders_frontend_vert_len);
    char *fs = uf_text(src_shaders_frontend_frag, src_shaders_frontend_frag_len);
    if (vs && fs)
        u->shader = rhi_shader_create(&(RhiShaderDesc){ vs, fs, attributes, 1, "frontend", blocks, 1 });
    free(vs); free(fs);
    u->params = (UfParams *)rhi_shader_params(u->shader, 0);

    RhiPipelineDesc pd;
    rhi_pipeline_desc_init(&pd);
    pd.shader = u->shader;
    pd.vertex.attribs[0] = (RhiVertexAttrib){ 0, 0, 0, RHI_VERTEX_FLOAT2 };
    pd.vertex.attrib_count = 1;
    pd.depth_write = 0;
    pd.blend = 1;
    pd.src_rgb = pd.src_alpha = RHI_BLEND_SRC_ALPHA;
    pd.dst_rgb = pd.dst_alpha = RHI_BLEND_ONE_MINUS_SRC_ALPHA;
    u->pipeline = rhi_pipeline_create(&pd);

    const float quad[] = { 0,0, 1,0, 1,1, 0,0, 1,1, 0,1 };
    const float tri[] = { 0,0, 1,0, 0,1 };
    float disc[UF_SEGS * 6];
    for (int i = 0; i < UF_SEGS; i++) {
        float a0 = 6.28318530718f * (float)i / UF_SEGS, a1 = 6.28318530718f * (float)(i + 1) / UF_SEGS;
        float *p = disc + i * 6;
        p[0] = 0; p[1] = 0;
        p[2] = cosf(a0); p[3] = sinf(a0);
        p[4] = cosf(a1); p[5] = sinf(a1);
    }
    u->quad = uf_vbo(quad, sizeof quad);
    u->tri = uf_vbo(tri, sizeof tri);
    u->disc = uf_vbo(disc, sizeof disc);
    if (!u->params || !u->pipeline.id || !u->quad.id || !u->tri.id || !u->disc.id) {
        tc_draw_destroy(u);
        return 0;
    }
    return u;
}

void tc_draw_destroy(TcDraw *u) {
    if (!u) return;
    rhi_shader_destroy(u->shader);
    rhi_buffer_destroy(u->quad);
    rhi_buffer_destroy(u->tri);
    rhi_buffer_destroy(u->disc);
    free(u);
}

static void uf_begin(TcDraw *u, int w, int h) {
    if (!u || w <= 0 || h <= 0) return;
    rhi_cmd_save_state(&u->saved);
    u->w = w; u->h = h; u->in_frame = 1;
    rhi_cmd_set_viewport(0, 0, w, h);
    rhi_cmd_bind_pipeline(u->pipeline);
}

static void uf_end(TcDraw *u) {
    if (!u || !u->in_frame) return;
    rhi_cmd_restore_state(&u->saved);
    u->in_frame = 0;
}

static void uf_color(TcDraw *u, float r, float g, float b, float a) {
    if (!u) return;
    u->params->uColor[0] = r; u->params->uColor[1] = g;
    u->params->uColor[2] = b; u->params->uColor[3] = a;
}

/* Affine map of the unit shape: x' = a*x + c*y + tx, y' = b*x + d*y + ty (pixels, y down) to NDC. */
static void uf_draw(TcDraw *u, RhiBuffer vb, unsigned count,
                    float a, float b, float c, float d, float tx, float ty) {
    float sx = 2.0f / (float)u->w, sy = -2.0f / (float)u->h;
    float M[16] = { a * sx, b * sy, 0, 0,  c * sx, d * sy, 0, 0,  0, 0, 1, 0,  tx * sx - 1.0f, ty * sy + 1.0f, 0, 1 };
    memcpy(u->params->uMVP, M, sizeof M);
    rhi_cmd_bind_vertex_buffer(0, vb, 0);
    rhi_cmd_draw(count, 0);
}

static void uf_rect(TcDraw *u, float x, float y, float w, float h) {
    if (!u || !u->in_frame) return;
    uf_draw(u, u->quad, 6, w, 0, 0, h, x, y);
}

static void uf_circle(TcDraw *u, float cx, float cy, float r) {
    if (!u || !u->in_frame) return;
    uf_draw(u, u->disc, UF_SEGS * 3, r, 0, 0, r, cx, cy);
}

static void uf_ring(TcDraw *u, float cx, float cy, float r, float width) {
    if (!u || !u->in_frame || r <= 0.0f || width <= 0.0f) return;
    enum { N = 40 };
    float step = 6.2831853f / (float)N;
    float len = 2.0f * r * sinf(step * 0.5f) * 1.04f;   /* chord, a little long so segments overlap */
    for (int i = 0; i < N; i++) {
        float a = step * (float)i, ca = cosf(a), sa = sinf(a);
        float ta = a + step * 0.5f + 1.5707963f, tx = cosf(ta), ty = sinf(ta);   /* chord direction */
        /* unit quad: x along the chord, y inward */
        uf_draw(u, u->quad, 6, tx * len, ty * len, -ca * width, -sa * width, cx + ca * r, cy + sa * r);
    }
}

static void uf_triangle(TcDraw *u, float x0, float y0, float x1, float y1, float x2, float y2) {
    if (!u || !u->in_frame) return;
    uf_draw(u, u->tri, 3, x1 - x0, y1 - y0, x2 - x0, y2 - y0, x0, y0);
}

#endif

static void tc_icon(TcDraw *uf, int b, float cx, float cy, float r) {
    float k = r * 0.45f;
    switch (b) {
    case TC_STEER_L: uf_triangle(uf, cx - k, cy, cx + k * 0.6f, cy - k, cx + k * 0.6f, cy + k); break;
    case TC_STEER_R: uf_triangle(uf, cx + k, cy, cx - k * 0.6f, cy - k, cx - k * 0.6f, cy + k); break;
    case TC_GAS: case TC_SHIFT_UP: uf_triangle(uf, cx, cy - k, cx - k, cy + k * 0.7f, cx + k, cy + k * 0.7f); break;
    case TC_BRAKE: case TC_SHIFT_DOWN: uf_triangle(uf, cx, cy + k, cx - k, cy - k * 0.7f, cx + k, cy - k * 0.7f); break;
    case TC_NOS: uf_triangle(uf, cx + k * 0.3f, cy - k, cx - k * 0.6f, cy + k * 0.1f, cx + k * 0.1f, cy + k * 0.1f);
                 uf_triangle(uf, cx - k * 0.1f, cy - k * 0.1f, cx + k * 0.6f, cy - k * 0.1f, cx - k * 0.3f, cy + k); break;
    case TC_HANDBRAKE: uf_rect(uf, cx - k * 0.2f, cy - k, k * 0.4f, k * 1.3f); uf_rect(uf, cx - k * 0.2f, cy + k * 0.5f, k * 0.4f, k * 0.4f); break;
    case TC_CAMERA: uf_rect(uf, cx - k, cy - k * 0.6f, k * 2.0f, k * 1.3f); break;
    case TC_PAUSE: uf_rect(uf, cx - k * 0.7f, cy - k, k * 0.5f, k * 2.0f); uf_rect(uf, cx + k * 0.2f, cy - k, k * 0.5f, k * 2.0f); break;
    case TC_ENTER_RACE: uf_triangle(uf, cx + k, cy, cx - k * 0.7f, cy - k, cx - k * 0.7f, cy + k); break;
    default: break;
    }
}

/* Small platform-overlay label, drawn with the same primitives as the touch controls.
 * E N T E R, five columns by seven rows; this is not part of the retail interface. */
static void tc_enter_label(TcDraw *uf,float cx,float cy,float r) {
    static const unsigned char letters[5][7]={
        {31,16,16,30,16,16,31},{17,25,21,19,17,17,17},
        {31,4,4,4,4,4,4},{31,16,16,30,16,16,31},{30,17,17,30,20,18,17}};
    float pixel=floorf(r*1.75f/29.0f);if(pixel<1)pixel=1;
    float x=cx-29*pixel*.5f,y=cy-7*pixel*.5f;
    for(int c=0;c<5;c++)for(int row=0;row<7;row++)for(int col=0;col<5;col++)
        if(letters[c][row]&(1u<<(4-col)))uf_rect(uf,x+(6*c+col)*pixel,y+row*pixel,pixel,pixel);
}

void tc_draw(const TouchControls *t, TcDraw *uf, int w, int h) {
    if (!t || !uf || w <= 0 || h <= 0 || !tc_visible(t)) return;
    uf_begin(uf, w, h);
    for (int b = 0; b < TC_COUNT; b++) {
        if (!tc_btn_enabled(t, b)) continue;
        if (!t->active && b != TC_ENTER_RACE) continue; /* advertise entry without covering the HUD */
        float cx, cy, r;
        tc_layout(t, b, &cx, &cy, &r);
        float px = cx * (float)h, py = cy * (float)h, pr = r * (float)h;
        int held = tc_count(t, b) > 0;
        if(tc_button_label(t,b)) {
            uf_color(uf,0.03f,0.06f,0.04f,held?0.98f:0.88f);uf_circle(uf,px,py,pr);
            uf_color(uf,0.85f,1.0f,0.55f,1);uf_ring(uf,px,py,pr,pr*.06f+1);
            tc_enter_label(uf,px,py,pr);continue;
        }
        /* Faint fill, solid rim and a light glyph: the HUD gauges under the thumbs stay readable. */
        uf_color(uf, 1.0f, 1.0f, 1.0f, held ? 0.30f : 0.08f);
        uf_circle(uf, px, py, pr);
        uf_color(uf, 1.0f, 1.0f, 1.0f, held ? 0.85f : 0.55f);
        uf_ring(uf, px, py, pr, pr * 0.07f + 1.0f);
        uf_color(uf, 1.0f, 1.0f, 1.0f, held ? 0.90f : 0.60f);
        tc_icon(uf, b, px, py, pr);
    }
    uf_end(uf);
}
