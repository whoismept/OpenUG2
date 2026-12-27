/* tyre_smoke_test.c -- src/tyre_smoke.h: when puffs come, how they swell and go, and the picture for them. */
#include "tyre_smoke.h"
#include <assert.h>
#include <stdio.h>

static void run(TyreSmoke *s, const SmokeWheel *wheel, const float vel[2], float seconds) {
    for (int t = 0; t < (int)(seconds * 60 + .5f); t++) tyre_smoke_step(s, wheel, vel, 1 / 60.0f);
}
int main(void) {
    static TyreSmoke s, other;
    const float still[2] = { 0, 0 }, fast[2] = { 20, 0 };
    SmokeWheel wheel[4] = { { .strength = 0 }, { .strength = 0 }, { .at = { 0, 1, 5 }, .strength = 1 }, { .at = { 0, -1, 5 }, .strength = NAN } };
    run(&s, wheel, still, 1);
    assert(s.count > 45 && s.count < 100);                    /* one wheel, and the one with a bad number stays silent */
    for (int i = 0; i < s.count; i++) {
        const SmokePuff *p = &s.puff[i];
        assert(p->p[1] > 0 - .8f && p->p[2] > 5 && p->frame < 4 && tyre_smoke_density(p) >= 0 && tyre_smoke_density(p) <= .52f);
    }
    run(&s, NULL, still, 3); assert(!s.count);                /* the wheel lets go: what hangs in the air thins out */
    wheel[2].strength = .3f; run(&other, wheel, still, 1); wheel[2].strength = 1; run(&s, wheel, still, 1);
    assert(other.count < s.count * .8f);                      /* a small slide smokes less */
    tyre_smoke_reset(&s); assert(!s.count);
    for (int k = 0; k < 4; k++) wheel[k].strength = 1;
    run(&s, wheel, fast, 20); assert(s.count > 300 && s.count <= TYRE_SMOKE_PUFFS);

    SmokePuff p = { .life = 2, .size = 1, .dense = .5f };
    float young = tyre_smoke_radius(&p), thick; p.age = .15f; thick = tyre_smoke_density(&p);
    p.age = 1.5f; assert(tyre_smoke_radius(&p) > 3 * young && tyre_smoke_density(&p) < .4f * thick);
    p.age = 2; assert(tyre_smoke_density(&p) == 0);

    /* sprites: farthest first, none inside the camera, each a quarter of the picture */
    static SmokeSprite out[TYRE_SMOKE_PUFFS];
    const float eye[3] = { -30, 0, 7 }, right[3] = { 0, -1, 0 }, up[3] = { 0, 0, 1 }; const unsigned char tint[3] = { 200, 200, 200 };
    int n = tyre_smoke_sprites(&s, eye, right, up, tint, out); float last = 1e9f;
    assert(n > 200 && n <= s.count);
    for (int i = 0; i < n; i++) {
        float d = hypotf(hypotf(out[i].c[0] - eye[0], out[i].c[1] - eye[1]), out[i].c[2] - eye[2]);
        assert(d <= last + 1e-3f && out[i].rgba[3] > 0 && out[i].rgba[0] >= 159 && out[i].rgba[0] <= 200); last = d;
        assert(out[i].uv[2] - out[i].uv[0] == .5f && out[i].uv[1] <= .5f && fabsf(out[i].ax[1]*out[i].ay[1] + out[i].ax[2]*out[i].ay[2]) < 1e-3f);
    }
    s.count = 1; assert(!tyre_smoke_sprites(&s, s.puff[0].p, right, up, tint, out));

    static unsigned char rgb[64*64*3], alpha[64*64], work[64*64];
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        int in = (x % 32 - 16) * (x % 32 - 16) + (y % 32 - 16) * (y % 32 - 16) < 150;
        alpha[y*64+x] = in ? 68 : 0; for (int k = 0; k < 3; k++) rgb[3*(y*64+x)+k] = 128;
    }
    tyre_smoke_picture(rgb, alpha, work, 64, 64);
    assert(rgb[0] == 255 && alpha[16*64+16] == 255 && alpha[0] == 0 && alpha[31] == 0 && alpha[16*64+27] > 0 && alpha[16*64+27] < 240 && alpha[16*64+28] < alpha[16*64+27]);
    puts("tyre_smoke_test: PASS"); return 0;
}
