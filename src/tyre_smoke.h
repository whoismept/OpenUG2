/* Tyre smoke that billows: soft puffs that swell, turn, slow down and thin out behind a sliding wheel.
 *
 * PROVENANCE[SMOKE-01]: this project's own movement and numbers with the installed SFX_SMOKE_B_CS picture. The original's
 * road-skid emitter (src/tyre_fx.h) is written for wheels that spin on one spot; along a slide it leaves thin stripes.
 * Header-only and pure; tools/tyre_smoke_test.c drives it. */
#ifndef OPENUG2_TYRE_SMOKE_H
#define OPENUG2_TYRE_SMOKE_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#define TYRE_SMOKE_PUFFS 512
#define TYRE_SMOKE_RATE  75.0f   /* puffs a second from one wheel in a full slide */

typedef struct { float p[3], v[3], age, life, size, turn, spin, dense, shade; uint8_t frame; } SmokePuff;
typedef struct { SmokePuff puff[TYRE_SMOKE_PUFFS]; int count; uint32_t rng; float wait[4]; } TyreSmoke;
/* What one wheel does: where its tyre meets the road, and how hard it slides there, 0 to 1. */
typedef struct { float at[3], strength; } SmokeWheel;
typedef struct { float c[3], ax[3], ay[3], uv[4]; unsigned char rgba[4]; } SmokeSprite;

static inline float tyre_smoke_random(TyreSmoke *s) {   /* 0 to 1 */
    if (!s->rng) s->rng = 2463534242u;
    s->rng ^= s->rng << 13; s->rng ^= s->rng >> 17; s->rng ^= s->rng << 5;
    return (float)(s->rng >> 8) / 16777216.0f;
}
static inline void tyre_smoke_reset(TyreSmoke *s) { s->count = 0; memset(s->wait, 0, sizeof s->wait); }
/* Radius of a puff: quick at first, then ever slower. */
static inline float tyre_smoke_radius(const SmokePuff *p) { return p->size * (.34f + 1.60f * (1 - expf(-2.0f * p->age))); }
static inline float tyre_smoke_density(const SmokePuff *p) {
    float t = p->age / p->life;
    return t < 0 || t >= 1 ? 0 : p->dense * fminf(1, .25f + p->age / .10f) * powf(1 - t, 1.5f);
}
/* One simulation tick. vel: the car in m/s; without wheels the smoke in the air only finishes. */
static inline void tyre_smoke_step(TyreSmoke *s, const SmokeWheel wheel[4], const float vel[2], float dt) {
    if (!(dt > 0) || dt > .25f) return;
    int kept = 0;
    float slow = expf(-1.7f * dt), rise = expf(-1.0f * dt);
    for (int i = 0; i < s->count; i++) {
        SmokePuff p = s->puff[i];
        p.age += dt;
        if (p.age >= p.life) continue;
        for (int k = 0; k < 3; k++) p.p[k] += p.v[k] * dt;
        p.v[0] *= slow; p.v[1] *= slow; p.v[2] *= rise; p.turn += p.spin * dt;
        s->puff[kept++] = p;
    }
    s->count = kept;
    for (int w = 0; w < 4; w++) {
        float strength = wheel && isfinite(wheel[w].strength) ? fminf(1, wheel[w].strength) : 0;
        if (!(strength > .02f)) { s->wait[w] = 0; continue; }
        s->wait[w] -= dt * TYRE_SMOKE_RATE * (.45f + .55f * strength);
        while (s->wait[w] <= 0) {
            float back = tyre_smoke_random(s) * dt;   /* spread along the way of this tick, so that no steps show */
            s->wait[w] += .7f + .6f * tyre_smoke_random(s);
            if (s->count >= TYRE_SMOKE_PUFFS) continue;
            SmokePuff *p = &s->puff[s->count++]; memset(p, 0, sizeof *p);
            float side = 6.2831853f * tyre_smoke_random(s), push = .9f * tyre_smoke_random(s);
            for (int k = 0; k < 2; k++) {
                p->p[k] = wheel[w].at[k] - vel[k] * back + .12f * (tyre_smoke_random(s) - .5f);
                p->v[k] = vel[k] * (.42f + .14f * tyre_smoke_random(s));
            }
            p->v[0] += push * cosf(side); p->v[1] += push * sinf(side);
            p->p[2] = wheel[w].at[2] + .12f; p->v[2] = .35f + .55f * tyre_smoke_random(s);
            p->life = (1.4f + 1.4f * tyre_smoke_random(s)) * (.6f + .4f * strength);
            p->size = (.75f + .5f * tyre_smoke_random(s)) * (.65f + .35f * strength);
            p->dense = (.33f + .18f * tyre_smoke_random(s)) * (.35f + .65f * strength);
            p->turn = 6.2831853f * tyre_smoke_random(s); p->spin = 1.4f * (tyre_smoke_random(s) - .5f);
            p->shade = .80f + .20f * tyre_smoke_random(s);   /* small differences keep the folds visible where it is thick */
            p->frame = (uint8_t)(tyre_smoke_random(s) * 4);
        }
    }
}
/* Sprites facing the camera, farthest first; right and up are its unit vectors. `out` holds TYRE_SMOKE_PUFFS. */
static inline int tyre_smoke_sprites(const TyreSmoke *s, const float eye[3], const float right[3], const float up[3],
                                     const unsigned char tint[3], SmokeSprite *out) {
    int n = 0;
    float far_[TYRE_SMOKE_PUFFS];
    for (int i = 0; i < s->count; i++) {
        const SmokePuff *p = &s->puff[i];
        float r = tyre_smoke_radius(p), d = 0, c[3] = { p->p[0], p->p[1], p->p[2] + .45f * r };   /* it swells upwards, off the road */
        for (int k = 0; k < 3; k++) d += (c[k] - eye[k]) * (c[k] - eye[k]);
        d = sqrtf(d);
        float a = tyre_smoke_density(p) * fminf(1, fmaxf(0, (d - r - .4f) / 1.6f));   /* thin away before the camera is in it */
        if (!(a > .004f)) continue;
        SmokeSprite q; float co = cosf(p->turn) * r, si = sinf(p->turn) * r;
        for (int k = 0; k < 3; k++) { q.c[k] = c[k]; q.ax[k] = right[k]*co + up[k]*si; q.ay[k] = up[k]*co - right[k]*si; }
        q.uv[0] = (p->frame & 1) * .5f; q.uv[1] = (p->frame >> 1 & 1) * .5f; q.uv[2] = q.uv[0] + .5f; q.uv[3] = q.uv[1] + .5f;
        for (int k = 0; k < 3; k++) q.rgba[k] = (unsigned char)(tint[k] * p->shade);
        q.rgba[3] = (unsigned char)(a * 255 + .5f);
        int j = n++;
        for (; j > 0 && far_[j-1] < d; j--) { far_[j] = far_[j-1]; out[j] = out[j-1]; }
        far_[j] = d; out[j] = q;
    }
    return n;
}
/* The picture for it: four puffs in one square, kept in 4-bit steps at half scale. Full scale, smoothed inside each
 * puff's own quarter, and faded out towards the quarter's edge so that no cut shows. */
static inline void tyre_smoke_picture(unsigned char *rgb, unsigned char *alpha, unsigned char *work, int w, int h) {
    int peak = 1, bright = 1, hw = w / 2, hh = h / 2;
    for (int i = 0; i < w*h; i++) if (alpha[i] > peak) peak = alpha[i];
    for (int i = 0; i < 3*w*h; i++) if (rgb[i] > bright) bright = rgb[i];
    for (int i = 0; i < 3*w*h; i++) rgb[i] = (unsigned char)(rgb[i] * 255 / bright);
    for (int pass = 0; pass < 2; pass++) {
        memcpy(work, alpha, (size_t)w * h);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int x0 = x / hw * hw, y0 = y / hh * hh, sum = 0, n = 0;
            for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                int px = x + dx, py = y + dy, k = (2 - (dx != 0)) * (2 - (dy != 0));
                n += k;
                if (px >= x0 && px < x0 + hw && py >= y0 && py < y0 + hh) sum += k * work[py*w + px];
            }
            alpha[y*w + x] = (unsigned char)(sum / n);
        }
    }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float u = (x % hw + .5f) / hw * 2 - 1, v = (y % hh + .5f) / hh * 2 - 1, r = sqrtf(u*u + v*v);
        float edge = fminf(1, fmaxf(0, (1 - r) / .35f)), a = fminf(255, alpha[y*w + x] * 255.0f / peak * 1.15f);
        alpha[y*w + x] = (unsigned char)(a * edge * edge * (3 - 2 * edge));
    }
}
#endif
