/* NIS skeleton, clip and skinned-mesh loaders: synthetic bundle (always), installed scenes (skipped when the
 * data root is absent). */
#include "nis_char.h"
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int fails;
static float worst_bind;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- synthetic bundle ---- */
typedef struct { unsigned char p[8192]; size_t n; } Buf;
static void set32(unsigned char *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8 * i)); }
static void set16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void setf(unsigned char *p, float f) { uint32_t u; memcpy(&u, &f, 4); set32(p, u); }
static void put(Buf *b, const void *p, size_t n) { memcpy(b->p + b->n, p, n); b->n += n; }
static void chunk(Buf *b, uint32_t tag, const void *p, size_t n) {
    unsigned char h[8]; set32(h, tag); set32(h + 4, (uint32_t)n); put(b, h, 8); put(b, p, n);
}
/* ELF32 with .data, .symtab (one symbol at .data + 0), .strtab, .shstrtab. */
static void elf_chunk(Buf *out, uint32_t tag, const char *sym, const unsigned char *data, size_t dn) {
    static const char names[] = "\0.data\0.symtab\0.strtab\0.shstrtab";
    Buf e = {{0}, 0x34};
    size_t sym_len = strlen(sym) + 2, doff, so, to, no, sho;
    memcpy(e.p, "\x7f" "ELF", 4);
    e.p[4] = e.p[5] = e.p[6] = 1; set16(e.p + 0x2e, 40);
    doff = e.n; put(&e, data, dn);
    so = e.n; e.n += 16; set32(e.p + so, 1); set16(e.p + so + 14, 1);
    to = e.n; e.p[e.n++] = 0; put(&e, sym, sym_len - 1);
    no = e.n; put(&e, names, sizeof names);
    sho = e.n; e.n += 5 * 40;
    const size_t sec[4][3] = {{1, doff, dn}, {7, so, 16}, {15, to, sym_len}, {23, no, sizeof names}};
    for (int i = 0; i < 4; i++) {
        unsigned char *s = e.p + sho + (i + 1) * 40;
        set32(s, (uint32_t)sec[i][0]); set32(s + 16, (uint32_t)sec[i][1]); set32(s + 20, (uint32_t)sec[i][2]);
    }
    set32(e.p + 0x20, (uint32_t)sho); set16(e.p + 0x30, 5); set16(e.p + 0x32, 4);
    chunk(out, tag, e.p, e.n);
}

static void synth_bundle(Buf *b) {
    b->n = 0;
    { /* skeleton: two bones, the second one unit up */
        unsigned char d[16 + 2 * 0x70] = {0};
        set32(d + 8, 2);
        for (int i = 0; i < 2; i++) {
            unsigned char *p = d + 16 + i * 0x70;
            for (int k = 0; k < 3; k++) setf(p + 4 * k, 1);
            set32(p + 12, (uint32_t)(i - 1));
            setf(p + 28, 1);                                   /* quat w */
            setf(p + 40, (float)i);                            /* t.z */
            for (int k = 0; k < 4; k++) setf(p + 48 + 20 * k, 1);
            setf(p + 48 + 14 * 4, (float)-i);
        }
        elf_chunk(b, 0x00e34009, "__Skeleton:::Syn", d, sizeof d);
    }
    { /* bank with one clip "syn": 3 keys; 0x0b (bone 0 quat), 0x14 (bone 1 t), 0x15 (bone 0 t.x + constant) */
        unsigned char d[512] = {0};
        set32(d + 4, 1); set32(d + 0x10, 24); set32(d + 0x14, 28); set32(d + 24, 40); set32(d + 28, 32);
        memcpy(d + 32, "syn", 4);
        set16(d + 40, 0x0f); set16(d + 48, 3); set16(d + 50, 3);
        set32(d + 52, 64); set32(d + 56, 160); set32(d + 60, 256);
        set16(d + 64, 0x0b); set32(d + 68, 80); set16(d + 72, 3); set16(d + 74, 4);
        set16(d + 80, 4); d[82] = 8;
        setf(d + 84 + 3 * 12 + 8, 1);                          /* w init; deltas are zero */
        set16(d + 160, 0x14); set32(d + 164, 384); set16(d + 172, 3); set16(d + 174, 1); d[176] = 1;
        setf(d + 180 + 8, 1); setf(d + 180 + 16, 2);            /* base z = 1, range y = 2 */
        set16(d + 384, 20);
        {   /* two blocks of two keys, m = 3, block size ((2+1)*3+1)&~1 = 10 */
            unsigned char *o = d + 216;
            set16(d + 206, 32768);                              /* bias: delta of about zero */
            set16(o + 2, 32768);                                /* key 0: y = 1 */
            set16(o + 10 + 2, 65535);                           /* key 2: y = 2 */
        }
        set16(d + 256, 0x15); set32(d + 260, 392); set16(d + 268, 3); set16(d + 270, 1); d[272] = 2; d[273] = 1;
        setf(d + 276 + 4, 1); set16(d + 284, 32768); set16(d + 392, 8);                /* bone 0 t.x, range 1 */
        set16(d + 288, 0);                                      /* anchor 0; (3+1) rows -> e = 288 + 4 */
        set16(d + 292, 9); setf(d + 296, 0.25f);                /* constant: bone 0 t.y */
        elf_chunk(b, 0x00e34010, "__AnimationBank:::Syn", d, 400);
    }
    { /* one triangle, all on bone 1, texture 0 */
        unsigned char head[0x20] = {0}, th[8] = {0}, v[4 + 180] = {0}, s[60] = {0}, x[6] = {0, 0, 1, 0, 2, 0};
        set32(head + 0x18, 0x1234); set32(th, 0x5678);
        memset(v, 0x11, 4);
        for (int i = 0; i < 3; i++) {
            unsigned char *p = v + 4 + 60 * i;
            setf(p, i == 1); setf(p + 4, i == 2); setf(p + 8, 1);
            setf(p + 20, 1); setf(p + 36, 1); setf(p + 48, 0);
        }
        set32(s + 12, 3); s[33] = 1;
        Buf m = {{0}, 0};
        chunk(&m, 0x00134011, head, sizeof head); chunk(&m, 0x00134012, th, sizeof th);
        chunk(&m, 0x00134b01, v, sizeof v); chunk(&m, 0x00134b02, s, sizeof s); chunk(&m, 0x00134b03, x, sizeof x);
        chunk(b, 0x80134010, m.p, m.n);
    }
    { /* 4x4 DXT1 texture pack: one red block */
        unsigned char h[0x7c] = {0}, px[8] = {0, 248, 0, 0, 0, 0, 0, 0};
        h[0] = 'T'; set32(h + 0x18, 0x5678); set32(h + 0x30, 0); set16(h + 0x38, 4); set16(h + 0x3a, 4); h[0x3e] = 0x22;
        chunk(b, 0xb3310000, h, sizeof h);
        static const unsigned char pad[128];                   /* pixel data on a 128-byte boundary */
        chunk(b, 0, pad, (128 - (b->n + 16) % 128) % 128);
        chunk(b, 0x33320002, px, sizeof px);
    }
    { /* actor at x = 10; unused fields must not change clamped playback */
        unsigned char a[8 + 0x90] = {0};
        unsigned char *p = a + 8;
        set32(p + 0x0c, 0x40);
        for (int k = 0; k < 4; k++) setf(p + 0x10 + 20 * k, 1);
        setf(p + 0x10 + 48, 10);
        set32(p + 0x50, 0x1234); set32(p + 0x6c, nis_name_hash("syn")); set32(p + 0x70, nis_name_hash("Syn"));
        set32(p + 0x84, 6);
        Buf c = {{0}, 0};
        chunk(&c, 0x00037040, a, sizeof a);
        chunk(b, 0x80037020, c.p, c.n);
    }
}

/* Loads and poses whatever it is given; only memory safety matters. */
static void poke(const unsigned char *p, size_t n) {
    unsigned char *copy = malloc(n ? n : 1);            /* exact size, so ASan sees an overread */
    memcpy(copy, p, n);
    NisSceneChars *s = nis_scene_chars_load(copy, n);
    if (s) {
        float *pos[NIS_MAX_ACTORS], *nrm[NIS_MAX_ACTORS];
        for (int a = 0; a < s->nactors; a++) {
            size_t nv = (size_t)s->mesh[s->actor[a].mesh].nv;
            pos[a] = malloc(nv * 12); nrm[a] = malloc(nv * 12);
        }
        nis_scene_chars_update(s, 7.5f, pos, nrm);
        for (int a = 0; a < s->nactors; a++) { free(pos[a]); free(nrm[a]); }
        nis_scene_chars_free(s);
    }
    free(copy);
}

static void synthetic(void) {
    static Buf b;
    synth_bundle(&b);
    NisSceneChars *s = nis_scene_chars_load(b.p, b.n);
    CHECK(s != NULL);
    if (!s) return;
    CHECK(s->nactors == 1 && s->nmeshes == 1 && s->ntex == 1 && s->mesh[0].nv == 3 && s->mesh[0].sub[0].tex == 0);
    CHECK(s->tex[0].w == 4 && s->tex[0].rgb[0] == 255);
    const NisClip *c = &s->clip[0];
    CHECK(c->nkeys == 3 && c->nbones == 2);
    CHECK(fabsf(c->keys[12 + 9] - 1.0f) < 1e-3f && fabsf(c->keys[2 * 24 + 12 + 9] - 2.0f) < 1e-4f);  /* 0x14 */
    CHECK(fabsf(c->keys[12 + 10] - 1.0f) < 1e-4f && fabsf(c->keys[9] - 0.25f) < 1e-6f);    /* base, constant */
    float pos[9], nrm[9], *pp[1] = {pos}, *np[1] = {nrm};
    nis_scene_chars_update(s, 0, pp, np);
    /* bone 1 at (0, 1, 1), inverse bind -1 in z, actor +10 in x: vertex 0 (0, 0, 1) -> (10, 1, 1) */
    CHECK(fabsf(pos[0] - 10) < 1e-3f && fabsf(pos[1] - 1.25f) < 1e-3f && fabsf(pos[2] - 1) < 1e-3f);
    CHECK(fabsf(nrm[2] - 1) < 1e-5f);
    CHECK(nis_actor_key(s, 0, 2) == 1 && nis_actor_key(s, 0, 8) == 2 && nis_actor_key(s, 0, -1) == 0);
    nis_scene_chars_free(s);
    for (size_t n = 0; n < b.n; n++) poke(b.p, n);                  /* truncation */
    static Buf m;
    for (size_t i = 0; i < b.n; i++)                                /* corruption */
        for (int v = 0; v < 3; v++) {
            m = b; m.p[i] = v == 0 ? 0xff : v == 1 ? m.p[i] ^ 0x80 : 0;
            poke(m.p, m.n);
        }
}

/* ---- installed data ---- */
static unsigned char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = l > 0 ? malloc((size_t)l) : NULL;
    *n = b ? fread(b, 1, (size_t)l, f) : 0; fclose(f); return b;
}
static unsigned char *scene_file(const char *root, const char *scene, size_t *n) {
    char path[1024];
    snprintf(path, sizeof path, "%s/NIS/Scene_%s_BundleB.bun", root, scene);
    return slurp(path, n);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

static void bind_identity(const NisSceneChars *s) {
    for (int k = 0; k < s->nskels; k++) {
        const NisSkel *sk = &s->skel[k];
        float pose[NIS_MAX_BONES][12] = {{0}}, pal[NIS_MAX_BONES][16], worst = 0;
        for (int i = 0; i < sk->nbones; i++) {
            memcpy(pose[i], sk->scale[i], 12);
            memcpy(pose[i] + 4, sk->q[i], 16); memcpy(pose[i] + 8, sk->t[i], 12);
        }
        nis_skel_palette(sk, (const float (*)[12])pose, pal);
        for (int i = 0; i < sk->nbones; i++)
            for (int e = 0; e < 16; e++) worst = fmaxf(worst, fabsf(pal[i][e] - (e % 5 == 0)));
        worst_bind = fmaxf(worst_bind, worst);
        CHECK(worst < 1e-5f);
    }
}

static void installed(const char *root) {
    size_t n; unsigned char *b = scene_file(root, "IntroNis08", &n);
    if (!b) { puts("nis_char_test: installed scenes SKIP"); return; }
    NisSceneChars *s = nis_scene_chars_load(b, n);
    CHECK(s && s->nactors == 2 && s->ntex > 0);
    if (s) {
        bind_identity(s);
        nis_scene_chars_free(s);
    }
    free(b);

    if ((b = scene_file(root, "IntroNis12", &n))) {
        double t0 = now(); s = nis_scene_chars_load(b, n); double load = now() - t0;
        CHECK(s && s->nactors == 21);
        if (s) {
            bind_identity(s);
            float *pos[NIS_MAX_ACTORS], *nrm[NIS_MAX_ACTORS]; int verts = 0;
            for (int a = 0; a < s->nactors; a++) {
                int nv = s->mesh[s->actor[a].mesh].nv; verts += nv;
                pos[a] = malloc(nv * 12); nrm[a] = malloc(nv * 12);
            }
            t0 = now();
            for (int f = 0; f < 20; f++) nis_scene_chars_update(s, (float)f, pos, nrm);
            printf("  12: load %.0f ms, %d actors, %d vertices, skin %.2f ms/frame\n", load * 1e3, s->nactors, verts,
                   (now() - t0) * 1e3 / 20);
            for (int a = 0; a < s->nactors; a++) { free(pos[a]); free(nrm[a]); }
            nis_scene_chars_free(s);
        }
        free(b);
    }

    if ((b = scene_file(root, "IntroNis20", &n))) {
        for (int i = 0; i < 100; i++) poke(b, n * (size_t)i / 100 + (size_t)i % 7);
        free(b);
    }

    /* every actor clip of every NIS bundle */
    char dir[1024]; snprintf(dir, sizeof dir, "%s/NIS", root);
    DIR *d = opendir(dir);
    if (!d) return;
    int actors = 0, bundles = 0; float worst_q = 0, worst_step = 0;
    for (struct dirent *e; (e = readdir(d));) {
        char path[2048];
        size_t len = strlen(e->d_name);
        if (len < 12 || strcmp(e->d_name + len - 12, "_BundleB.bun")) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (!(b = slurp(path, &n))) continue;
        int has = 0;                                      /* any chunk 0x37040 (nested in the scene container) */
        for (size_t at = 0; !has && at + 8 <= n; at += 4)
            has = !memcmp(b + at, "\x40\x70\x03\x00\x98\x00\x00\x00", 8);
        if (has) {
            s = nis_scene_chars_load(b, n);
            if (!s) { printf("FAIL: %s does not load\n", e->d_name); fails++; }
            else {
                bind_identity(s);
                bundles++; actors += s->nactors;
                for (int a = 0; a < s->nactors; a++) {
                    const NisClip *c = &s->clip[s->actor[a].clip];
                    for (int k = 0; k < c->nkeys; k++) {
                        const float *p = c->keys + (size_t)k * c->nbones * 12;
                        for (int i = 0; i < c->nbones; i++) {
                            const float *q = p + i * 12 + 4;
                            worst_q = fmaxf(worst_q, fabsf(sqrtf(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]) - 1));
                        }
                        if (k) {
                            const float *o = p - c->nbones * 12;
                            float dx = p[8] - o[8], dy = p[9] - o[9], dz = p[10] - o[10];
                            worst_step = fmaxf(worst_step, sqrtf(dx*dx + dy*dy + dz*dz));
                        }
                    }
                }
                nis_scene_chars_free(s);
            }
        }
        free(b);
    }
    closedir(d);
    printf("  %d actors in %d bundles, quaternion norm error %.4f, largest root step %.4f\n",
           actors, bundles, worst_q, worst_step);
    printf("  largest bind identity error %.2g\n", worst_bind);
    CHECK(actors > 0 && worst_q < 0.02f && worst_step < 0.5f);
}

int main(int argc, char **argv) {
    const char *root = argc > 1 ? argv[1] : NULL;
    synthetic();
    if (root) installed(root);
    else puts("nis_char_test: installed scenes SKIP (no data root)");
    puts(fails ? "nis-char-test: FAIL" : "nis-char-test: PASS");
    return fails != 0;
}
