#include "nis_skel.h"
#include "nis_bank.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint32_t r32(const unsigned char *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t r16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
static float rf(const unsigned char *p) { uint32_t u = r32(p); float f; memcpy(&f, &u, 4); return f; }
static int in(const NisBank *b, size_t off, size_t len) { return off <= b->size && len <= b->size - off; }

uint32_t nis_name_hash(const char *s) {
    uint32_t h = 0xffffffffu;
    while (*s) h = h * 33u + (unsigned char)*s++;
    return h;
}

static int skel_parse(NisSkel *sk, const NisBank *b) {
    size_t base = b->bank;
    uint32_t n = r32(b->data + base + 8);
    if (n < 1 || n > NIS_MAX_BONES || !in(b, base + 16, (size_t)n * 0x70)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const unsigned char *p = b->data + base + 16 + 0x70 * (size_t)i;
        float f[28];
        for (int k = 0; k < 28; k++) f[k] = rf(p + 4 * k);
        int32_t par = (int32_t)r32(p + 12);
        if (par < -1 || par >= (int32_t)i) return 0;
        for (int k = 0; k < 28; k++) if (k != 3 && !isfinite(f[k])) return 0;
        /* This reader supports rigid bones only; the scene files have unit bind scale. */
        for (int k = 0; k < 3; k++) if (fabsf(f[k] - 1) > 0.00001f) return 0;
        sk->parent[i] = par;
        memcpy(sk->scale[i], f, sizeof sk->scale[i]);
        memcpy(sk->q[i], f + 4, sizeof sk->q[i]);
        memcpy(sk->t[i], f + 8, sizeof sk->t[i]);
        memcpy(sk->ib[i], f + 12, sizeof sk->ib[i]);
    }
    sk->nbones = (int)n;
    return 1;
}

int nis_skel_load(NisSkel *sk, const unsigned char *bun, size_t size, uint32_t hash) {
    if (!sk) return 0;
    memset(sk, 0, sizeof *sk);
    if (!bun) return 0;
    for (size_t at = 0; size - at >= 8;) {
        uint32_t tag = r32(bun + at), len = r32(bun + at + 4); at += 8;
        if (len > size - at) return 0;
        NisBank b; char name[64];
        if (tag == 0x00e34009 && nis_bank_open(bun + at, len, "__Skeleton:::", &b, name, sizeof name)) {
            int match = nis_name_hash(name) == hash;
            int ok = match && skel_parse(sk, &b);
            free(b.data);
            if (match) { if (!ok) memset(sk, 0, sizeof *sk); return ok; }
        }
        at += len;
    }
    return 0;
}

/* Types 0x0a (ncomp 3) and 0x0b (ncomp 4): key 0 = init, key k+1 = key k + dmin + dscale * code. */
static int chan_delta(const NisBank *b, size_t c, int w, float *keys, int nkeys, int ndof) {
    if (!in(b, c, 10)) return 0;
    size_t qp = r32(b->data + c + 4); int n = r16(b->data + c + 8);
    if (!in(b, qp, 4)) return 0;
    int nc = r16(b->data + qp), bits = b->data[qp + 2], ch = nc / w;
    if (ch < 1 || nc != ch * w || nc > ndof || (n != nkeys && n != 1) ||
        (bits != 16 && bits != 8 && bits != 4) || !in(b, c + 10, (size_t)ch * 2) || !in(b, qp + 4, (size_t)nc * 12))
        return 0;
    size_t row = bits == 16 ? (size_t)nc * 2 : bits == 8 ? (size_t)nc : (size_t)(nc + 1) / 2;
    size_t kb = qp + 4 + (size_t)nc * 12;
    if (!in(b, kb, row * (size_t)(n - 1))) return 0;
    for (int i = 0; i < nc; i++) {
        int dof = r16(b->data + c + 10 + 2 * (i / w));
        if (dof + w > ndof) return 0;
        int at = dof + i % w;
        const unsigned char *h = b->data + qp + 4 + 12 * (size_t)i;
        float dmin = rf(h), dscale = rf(h + 4), v = rf(h + 8);
        for (int k = 0; k < nkeys; k++) {
            if (k && k < n) {
                const unsigned char *r = b->data + kb + row * (size_t)(k - 1);
                unsigned code = bits == 16 ? r16(r + 2 * i) : bits == 8 ? r[i] : (unsigned)(r[i >> 1] >> (4 * (i & 1))) & 15u;
                v += dmin + dscale * (float)code;
            }
            if (!isfinite(v)) return 0;
            keys[(size_t)k * ndof + at] = v;
        }
    }
    return 1;
}

/* Types 0x14 (w 3) and 0x15 (w 1). Blocks of 2^shift keys: u16 anchors, then u8 deltas, block size even. */
static int chan_block(const NisBank *b, size_t c, int w, float *keys, int nkeys, int ndof) {
    if (!in(b, c, 20)) return 0;
    size_t dp = r32(b->data + c + 4), tp = r32(b->data + c + 8);
    int n = r16(b->data + c + 12), nd = r16(b->data + c + 14), shift = b->data[c + 16], ncst = b->data[c + 17];
    int m = nd * w;
    if (tp != 0 || shift > 8 || m > ndof || n < 1 || (m && n != nkeys) || !in(b, dp, (size_t)nd * 2) ||
        !in(b, c + 20, (size_t)nd * 12 * w))
        return 0;
    int bk = 1 << shift;
    size_t blk = ((size_t)(bk + 1) * m + 1) & ~(size_t)1;
    size_t o = c + 20 + (size_t)nd * 12 * w;
    size_t e = o + blk * (size_t)(n >> shift);
    int rest = n & (bk - 1);
    if (rest) e = (e + (size_t)(rest + 1) * m + 1) & ~(size_t)1;
    if (!in(b, o, e - o) || !in(b, e, (size_t)ncst * 2)) return 0;
    for (int i = 0; i < m; i++) {
        int dof = r16(b->data + dp + 2 * (i / w));
        if (dof + w > ndof) return 0;
        int at = dof + i % w;
        const unsigned char *q = b->data + c + 20 + (size_t)(i / w) * 12 * w;
        int j = i % w;
        float base = rf(q + 4 * j), range = rf(q + 4 * (w + j));
        unsigned bias = r16(q + 8 * w + 2 * j), span = r16(q + 10 * w + 2 * j);
        float first = range * (1.0f / 65535.0f);
        float dmin = 2.0f * range * (float)bias / 65535.0f - range;
        float step = 2.0f * range * (float)span / 65535.0f * (1.0f / 255.0f);
        float v = 0;
        for (int k = 0; k < nkeys; k++) {
            const unsigned char *p = b->data + o + blk * (size_t)(k >> shift);
            int r = k & (bk - 1);
            if (!r) v = base + first * (float)r16(p + 2 * i);
            else v += dmin + step * (float)p[(size_t)(r + 1) * m + i];
            if (!isfinite(v)) return 0;
            keys[(size_t)k * ndof + at] = v;
        }
    }
    size_t dofs = e;
    e = (e + (size_t)ncst * 2 + 3) & ~(size_t)3;
    if (!in(b, e, (size_t)ncst * 4 * w)) return 0;
    for (int i = 0; i < ncst; i++) {
        int dof = r16(b->data + dofs + 2 * i);
        if (dof + w > ndof) return 0;
        for (int j = 0; j < w; j++) {
            float v = rf(b->data + e + 4 * (size_t)(i * w + j));
            if (!isfinite(v)) return 0;
            for (int k = 0; k < nkeys; k++) keys[(size_t)k * ndof + dof + j] = v;
        }
    }
    return 1;
}

static int clip_parse(NisClip *c, const NisBank *b, size_t ap, const NisSkel *sk) {
    if (!in(b, ap, 12) || r16(b->data + ap) != 0x0f) return 0;
    int nch = r16(b->data + ap + 8), n = r16(b->data + ap + 10);
    if (nch < 1 || nch > 16 || n < 1 || n > NIS_CLIP_MAX_KEYS || !in(b, ap + 12, (size_t)nch * 4)) return 0;
    int ndof = sk->nbones * 12;
    float *keys = calloc((size_t)n * ndof, sizeof *keys);
    if (!keys) return 0;
    for (int k = 0; k < n; k++)                              /* unwritten components keep the bind value */
        for (int i = 0; i < sk->nbones; i++) {
            float *p = keys + (size_t)k * ndof + i * 12;
            memcpy(p, sk->scale[i], sizeof sk->scale[i]);
            memcpy(p + 4, sk->q[i], sizeof sk->q[i]);
            memcpy(p + 8, sk->t[i], sizeof sk->t[i]);
        }
    for (int i = 0; i < nch; i++) {
        size_t ch = r32(b->data + ap + 12 + 4 * i);
        int ok = 0;
        if (in(b, ch, 2)) switch (r16(b->data + ch)) {
        case 0x0a: ok = chan_delta(b, ch, 3, keys, n, ndof); break;
        case 0x0b: ok = chan_delta(b, ch, 4, keys, n, ndof); break;
        case 0x14: ok = chan_block(b, ch, 3, keys, n, ndof); break;
        case 0x15: ok = chan_block(b, ch, 1, keys, n, ndof); break;
        }
        if (!ok) { free(keys); return 0; }
    }
    c->keys = keys; c->nkeys = n; c->nbones = sk->nbones;
    return 1;
}

int nis_clip_load(NisClip *c, const unsigned char *bun, size_t size, uint32_t hash, const NisSkel *sk) {
    if (!c) return 0;
    memset(c, 0, sizeof *c);
    if (!bun || !sk || sk->nbones < 1 || sk->nbones > NIS_MAX_BONES) return 0;
    for (size_t at = 0; size - at >= 8;) {
        uint32_t tag = r32(bun + at), len = r32(bun + at + 4); at += 8;
        if (len > size - at) return 0;
        NisBank b;
        if (tag == 0x00e34010 && nis_bank_open(bun + at, len, "__AnimationBank:::", &b, NULL, 0)) {
            uint32_t cnt = r32(b.data + b.bank + 4), arr = r32(b.data + b.bank + 0x10), nms = r32(b.data + b.bank + 0x14);
            int found = 0, ok = 0;
            if (cnt <= 4096 && in(&b, arr, (size_t)cnt * 4) && in(&b, nms, (size_t)cnt * 4))
                for (uint32_t k = 0; k < cnt && !found; k++) {
                    size_t np = r32(b.data + nms + 4 * k);
                    if (np >= b.size || !memchr(b.data + np, 0, b.size - np)) continue;
                    if (nis_name_hash((const char *)b.data + np) != hash) continue;
                    found = 1;
                    ok = clip_parse(c, &b, r32(b.data + arr + 4 * k), sk);
                }
            free(b.data);
            if (found) return ok;
        }
        at += len;
    }
    return 0;
}

void nis_clip_free(NisClip *c) {
    if (!c) return;
    free(c->keys);
    memset(c, 0, sizeof *c);
}

void nis_clip_pose(const NisClip *c, float key, float (*pose)[12]) {
    if (!c || !c->keys) return;
    if (!(key > 0)) key = 0;
    if (key > (float)(c->nkeys - 1)) key = (float)(c->nkeys - 1);
    int i = (int)key, j = i + 1 < c->nkeys ? i + 1 : i;
    float u = key - (float)i;
    const float *a = c->keys + (size_t)i * c->nbones * 12, *b = c->keys + (size_t)j * c->nbones * 12;
    for (int k = 0; k < c->nbones * 12; k++) (&pose[0][0])[k] = a[k] + (b[k] - a[k]) * u;
}

void nis_mat_mul(const float a[16], const float b[16], float out[16]) {
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            out[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c] + a[r * 4 + 3] * b[12 + c];
}

void nis_skel_palette(const NisSkel *sk, const float (*pose)[12], float (*m)[16]) {
    float g[NIS_MAX_BONES][16];
    for (int i = 0; i < sk->nbones; i++) {
        const float *q = pose[i] + 4, *t = pose[i] + 8;
        float x = q[0], y = q[1], z = q[2], w = q[3];
        float local[16] = {
            1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), 0,
            2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x), 0,
            2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y), 0,
            t[0], t[1], t[2], 1
        };
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) local[r * 4 + c] *= pose[i][r];
        if (sk->parent[i] < 0) memcpy(g[i], local, sizeof local);
        else nis_mat_mul(local, g[sk->parent[i]], g[i]);
        nis_mat_mul(sk->ib[i], g[i], m[i]);
    }
}
