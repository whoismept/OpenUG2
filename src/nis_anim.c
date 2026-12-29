#include "nis_anim.h"
#include "nis_bank.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t r32(const unsigned char *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t r16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
static float rf(const unsigned char *p) { uint32_t u = r32(p); float f; memcpy(&f, &u, 4); return f; }

/* One relocated bank: a .data copy plus the bank symbol's offset. .rel.data entries are R_MIPS_32 (type 2):
 * *P = S + A, S = the symbol's value when it is defined in .data (else 0); results are .data offsets. */
typedef NisBank Bank;

static int in(const Bank *b, uint32_t off, size_t len) { return off <= b->size && len <= b->size - off; }

int nis_bank_open(const unsigned char *p, size_t n, const char *prefix, NisBank *b, char *name, size_t name_cap) {
    if (!p || !b || !prefix) return 0;
    memset(b, 0, sizeof *b);
    size_t e = 0;
    if (n >= 4 && !memcmp(p, "\x7f" "ELF", 4)) e = 0;
    else if (n >= 12 && !memcmp(p + 8, "\x7f" "ELF", 4)) e = 8;     /* optional eight-byte prefix */
    else return 0;
    const unsigned char *h = p + e; size_t hn = n - e;
    if (hn < 0x34 || h[4] != 1 || h[5] != 1 || h[6] != 1 || r16(h+0x2e) != 40) return 0;
    uint32_t shoff = r32(h + 0x20); uint16_t shnum = r16(h + 0x30), shstrndx = r16(h + 0x32);
    if (shnum == 0 || shnum > 64 || shstrndx >= shnum || shoff > hn || (size_t)shnum * 40 > hn - shoff) return 0;
    const unsigned char *sh = h + shoff;
    uint32_t stro = r32(sh + shstrndx * 40 + 16), strsz = r32(sh + shstrndx * 40 + 20);
    if (stro > hn || strsz > hn - stro) return 0;
    int data = -1, symtab = -1, strtab = -1, rel = -1;
    for (int i = 0; i < shnum; i++) {
        uint32_t nm = r32(sh + i * 40);
        if (nm >= strsz) continue;
        const char *s = (const char *)h + stro + nm;
        size_t room = strsz - nm;
        if (!memchr(s, 0, room)) continue;
        if (!strcmp(s, ".rel.data")) rel = i;
        else if (!strcmp(s, ".data")) data = i; else if (!strcmp(s, ".symtab")) symtab = i; else if (!strcmp(s, ".strtab")) strtab = i;
    }
    if (data < 0 || symtab < 0 || strtab < 0) return 0;
    uint32_t doff = r32(sh + data * 40 + 16), dsz = r32(sh + data * 40 + 20);
    uint32_t so = r32(sh + symtab * 40 + 16), ssz = r32(sh + symtab * 40 + 20);
    uint32_t to = r32(sh + strtab * 40 + 16), tsz = r32(sh + strtab * 40 + 20);
    if (ssz % 16 || doff > hn || dsz > hn - doff || so > hn || ssz > hn - so || to > hn || tsz > hn - to) return 0;
    unsigned char *copy = malloc(dsz ? dsz : 1);
    if (!copy) return 0;
    memcpy(copy, h + doff, dsz);
    if (rel >= 0) {
        uint32_t ro = r32(sh + rel * 40 + 16), rsz = r32(sh + rel * 40 + 20);
        if (rsz % 8 || ro > hn || rsz > hn - ro) { free(copy); return 0; }
        for (size_t i = 0; i < rsz; i += 8) {
            uint32_t off = r32(h + ro + i), info = r32(h + ro + i + 4), si = info >> 8, S = 0;
            if ((info & 0xff) != 2 || off > dsz || dsz - off < 4) { free(copy); return 0; }
            if (si >= ssz / 16) { free(copy); return 0; }
            unsigned section = r16(h + so + si * 16 + 14);
            if (section != 0 && section != (unsigned)data) { free(copy); return 0; }
            if (section == (unsigned)data) S = r32(h + so + si * 16 + 4);
            int64_t value = (int64_t)S + (int32_t)r32(copy + off);
            if (S > dsz || value < 0 || (uint64_t)value > dsz) { free(copy); return 0; }
            uint32_t v = (uint32_t)value;
            copy[off] = (unsigned char)v; copy[off + 1] = (unsigned char)(v >> 8);
            copy[off + 2] = (unsigned char)(v >> 16); copy[off + 3] = (unsigned char)(v >> 24);
        }
    }
    for (size_t i = 0; i < ssz; i += 16) {
        uint32_t nm = r32(h + so + i), val = r32(h + so + i + 4);
        if (nm >= tsz) continue;
        const char *s = (const char *)h + to + nm;
        if (!memchr(s, 0, tsz - nm)) continue;
        if (r16(h+so+i+14) == (uint16_t)data && !strncmp(s, prefix, strlen(prefix))) {
            if (val > dsz || dsz-val < 0x18) break;
            if (name && name_cap) snprintf(name, name_cap, "%s", s + strlen(prefix));
            b->data = copy; b->size = dsz; b->bank = val;
            return 1;
        }
    }
    free(copy);
    return 0;
}

/* Finds the anim named `name`; returns its .data offset or UINT32_MAX. */
static uint32_t find_anim(const Bank *b, const char *name, const char *suffix) {
    uint32_t cnt = r32(b->data + b->bank + 4), arr = r32(b->data + b->bank + 0x10), nms = r32(b->data + b->bank + 0x14);
    if (cnt > 4096 || !in(b, arr, (size_t)cnt * 4) || !in(b, nms, (size_t)cnt * 4)) return UINT32_MAX;
    for (uint32_t k = 0; k < cnt; k++) {
        uint32_t np = r32(b->data + nms + 4 * k);
        if (np >= b->size) continue;
        const char *s = (const char *)b->data + np;
        size_t len = strlen(name), tail = strlen(suffix), room = b->size - np;
        if (len < room && tail < room - len && !memcmp(s, name, len) &&
            !memcmp(s + len, suffix, tail) && s[len + tail] == 0) return r32(b->data + arr + 4 * k);
    }
    return UINT32_MAX;
}

/* Decodes a delta channel (or a type 0x0f compound with one child) into keys[k][0..ncomp). */
static int decode(const Bank *b, uint32_t ap, int want_type, int ncomp_want, float *keys, int stride, int *nkeys) {
    if (!in(b, ap, 0x10)) return 0;
    if (r16(b->data + ap) == 0x0f) {                      /* compound: u16 nchild at +8, child at +0xc */
        if (r16(b->data + ap + 8) != 1) return 0;
        ap = r32(b->data + ap + 0xc);                      /* the single child's offset */
        if (!in(b, ap, 0x10)) return 0;
    }
    if (r16(b->data + ap) != want_type) return 0;
    uint32_t qp = r32(b->data + ap + 4); int n = r16(b->data + ap + 8);
    if (n < 1 || n > NIS_CAR_MAX_KEYS || !in(b, qp, 4)) return 0;
    int nc = r16(b->data + qp), bits = b->data[qp + 2];
    if (nc != ncomp_want || (bits != 16 && bits != 8 && bits != 4) || !in(b, qp + 4, (size_t)nc * 12)) return 0;
    size_t row = bits == 16 ? (size_t)nc * 2 : bits == 8 ? (size_t)nc : (size_t)(nc + 1) / 2;
    uint32_t kb = qp + 4 + (uint32_t)nc * 12;
    if (!in(b, kb, row * (size_t)(n - 1))) return 0;
    for (int c = 0; c < nc; c++) {
        keys[c] = rf(b->data + qp + 4 + c * 12 + 8);
        if (!isfinite(keys[c]) || fabsf(keys[c]) > (want_type == 0x0b ? 2.0f : 1000000.0f) || !isfinite(rf(b->data + qp + 4 + c * 12)) ||
            !isfinite(rf(b->data + qp + 4 + c * 12 + 4))) return 0;
    }
    for (int k = 0; k + 1 < n; k++) {
        const unsigned char *r = b->data + kb + row * (size_t)k;
        for (int c = 0; c < nc; c++) {
            unsigned code = bits == 16 ? r16(r + 2 * c) : bits == 8 ? r[c] : (unsigned)(r[c >> 1] >> (4 * (c & 1))) & 15u;
            float dmin = rf(b->data + qp + 4 + c * 12), dscale = rf(b->data + qp + 4 + c * 12 + 4);
            float v = keys[k * stride + c] + dmin + dscale * (float)code;
            if (!isfinite(v) || fabsf(v) > (want_type == 0x0b ? 2.0f : 1000000.0f)) return 0;
            keys[(k + 1) * stride + c] = v;
        }
    }
    *nkeys = n;
    return 1;
}

/* Type 0x15 stores Y/Z anchors and deltas in independent eight-key blocks. */
static int decode_panel_translation(const Bank *b, uint32_t ap, NisCarPath *out, int *nkeys) {
    if (!in(b, ap, 16) || r16(b->data + ap) != 0x0f || r16(b->data + ap + 8) != 1) return 0;
    ap = r32(b->data + ap + 12);
    if (!in(b, ap, 44) || r16(b->data + ap) != 0x15 ||
        r16(b->data + ap + 14) != 2 || r16(b->data + ap + 16) != 0x0103) return 0;
    int n = r16(b->data + ap + 12);
    if (n < 2 || n > NIS_CAR_MAX_KEYS) return 0;
    uint32_t quant = ap + 20, blocks = ap + 44;
    size_t full = (size_t)n / 8, rem = (size_t)n % 8;
    size_t bytes = full * 18 + (rem ? 4 + 2 * (rem - 1) : 0);
    if (!in(b, blocks, bytes)) return 0;
    for (int c = 0; c < 2; c++) {
        const unsigned char *q = b->data + quant + c * 12;
        float base = rf(q), range = rf(q + 4);
        float bias = range * (2.0f * r16(q + 8) / 65535.0f - 1.0f);
        float step = 2.0f * range * r16(q + 10) / (65535.0f * 255.0f);
        if (!isfinite(base) || !isfinite(range) || !isfinite(bias) || !isfinite(step)) return 0;
        for (int k = 0; k < n; k += 8) {
            const unsigned char *block = b->data + blocks + (size_t)(k / 8) * 18;
            float v = base + range * r16(block + c * 2) / 65535.0f;
            for (int j = 0; j < 8 && k + j < n; j++) {
                if (j) v += bias + step * block[4 + (j - 1) * 2 + c];
                if (!isfinite(v) || fabsf(v) > 1000000.0f) return 0;
                out->t[k + j][c + 1] = v;
            }
        }
    }
    *nkeys = n;
    return 1;
}

int nis_panel_path_load(NisCarPath *out, const unsigned char *chunk, size_t size, const char *name) {
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!chunk || !name || !*name) return 0;
    Bank b;
    if (!nis_bank_open(chunk, size, "__AnimationBank:::", &b, NULL, 0)) return 0;
    uint32_t t = find_anim(&b, name, "_t"), q = find_anim(&b, name, "_q");
    int nt = 0, nq = 0;
    int ok = t != UINT32_MAX && q != UINT32_MAX &&
        decode_panel_translation(&b, t, out, &nt) &&
        decode(&b, q, 0x0b, 4, &out->q[0][0], 4, &nq) && nt == nq;
    free(b.data);
    for (int k = 0; ok && k < nq; k++) {
        float norm = 0, dot = 0;
        for (int c = 0; c < 4; c++) {
            norm += out->q[k][c] * out->q[k][c];
            if (k) dot += out->q[k][c] * out->q[k-1][c];
        }
        if (!(norm > 0)) { ok = 0; break; }
        /* Adjacent keys must use the same hemisphere for linear interpolation. */
        norm = (dot < 0 ? -1.0f : 1.0f) / sqrtf(norm);
        for (int c = 0; c < 4; c++) out->q[k][c] *= norm;
    }
    if (!ok) { memset(out, 0, sizeof *out); return 0; }
    out->nkeys = nt;
    return 1;
}

static int scene_frames(const unsigned char *p, size_t n, int depth) {
    if (depth > 16) return 0;
    for (size_t at = 0; at + 8 <= n;) {
        uint32_t tag = r32(p + at), size = r32(p + at + 4); at += 8;
        if (size > n - at) return 0;
        if (tag == 0x00037030 && size >= 0x34) { uint32_t f = r32(p + at + 0x28); return f > 0 && f < 18000 ? (int)f : 0; }
        if (tag & 0x80000000u) { int f = scene_frames(p + at, size, depth + 1); if (f) return f; }
        at += size;
    }
    return 0;
}

int nis_car_path_load(NisCarPath *path, const unsigned char *bun, size_t size, int car) {
    char tn[32], qn[32];
    if (!path || !bun) return 0;
    memset(path, 0, sizeof *path);
    snprintf(tn, sizeof tn, "ZPM_Car%d_t", car); snprintf(qn, sizeof qn, "ZPM_Car%d_q", car);
    int got_t = 0, got_q = 0, nt = 0, nq = 0;
    for (size_t at = 0; at + 8 <= size;) {
        uint32_t tag = r32(bun + at), sz = r32(bun + at + 4); at += 8;
        if (sz > size - at) return 0;
        Bank b;
        if (tag == 0x00e34010 && nis_bank_open(bun + at, sz, "__AnimationBank:::", &b, NULL, 0)) {
            uint32_t a;
            if (!got_t && (a = find_anim(&b, tn, "")) != UINT32_MAX) got_t = decode(&b, a, 0x0a, 3, &path->t[0][0], 3, &nt);
            if (!got_q && (a = find_anim(&b, qn, "")) != UINT32_MAX) got_q = decode(&b, a, 0x0b, 4, &path->q[0][0], 4, &nq);
            free(b.data);
        }
        at += sz;
    }
    path->frames = scene_frames(bun, size, 0);
    if (!got_t || !got_q || nt != nq || !path->frames) { memset(path, 0, sizeof *path); return 0; }
    path->nkeys = nt;
    return 1;
}

void nis_car_path_sample(const NisCarPath *p, int tick, float pos[3], float *yaw) {
    if (!p || p->nkeys < 1) { pos[0] = pos[1] = pos[2] = 0; *yaw = 0; return; }
    float kt = tick < 0 ? 0.0f : (float)tick * 0.25f;          /* 60 Hz tick -> frame/2 at 30 frames/s */
    int i = (int)floorf(kt); float u = kt - (float)i;
    if (i >= p->nkeys - 1) { i = p->nkeys - 1; u = 0; }
    int j = i + 1 < p->nkeys ? i + 1 : i;
    float q[4];
    for (int c = 0; c < 3; c++) pos[c] = p->t[i][c] + (p->t[j][c] - p->t[i][c]) * u;
    for (int c = 0; c < 4; c++) q[c] = p->q[i][c] + (p->q[j][c] - p->q[i][c]) * u;   /* componentwise interpolation */
    /* yaw about +z of quaternion (x, y, z, w) */
    *yaw = atan2f(2.0f * (q[3] * q[2] + q[0] * q[1]), 1.0f - 2.0f * (q[1] * q[1] + q[2] * q[2]));
}
