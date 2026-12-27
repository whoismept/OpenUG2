/* NIS actors and skinned meshes. Actor chunk 0x37040, after 8 filler bytes: +4 name hash, +0x0c flags,
 * +0x10 row-vector matrix, +0x50 mesh hash, +0x6c anim hash, +0x70 skeleton hash.
 * Mesh tree 0x80134010: 0x134011 header (+0x18 hash), 0x134012 texture hashes (stride 8),
 * 0x134013 light material hashes (stride 8), 0x134b01 vertices
 * (60 bytes), 0x134b02 submeshes (60 bytes), 0x134b03 u16 indices; the last three start after 0x11 filler. */
#include "nis_char.h"
/* The shared header's existing indentation diagnostics belong to its own build sites. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include "nfsu2.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint32_t r32(const unsigned char *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t r16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
static float rf(const unsigned char *p) { uint32_t u = r32(p); float f; memcpy(&f, &u, 4); return f; }

typedef struct { const unsigned char *p; size_t n; } Span;
typedef struct { Span head, tex, shader, vert, sub, index; } MeshParts;

static int mesh_parts(const unsigned char *p, size_t n, int depth, MeshParts *m) {
    size_t at = 0;
    for (; n - at >= 8;) {
        uint32_t tag = r32(p + at), len = r32(p + at + 4); at += 8;
        if (len > n - at) return 0;
        Span s = {p + at, len};
        if (tag == 0x00134011) m->head = s;
        else if (tag == 0x00134012) m->tex = s;
        else if (tag == 0x00134013) m->shader = s;
        else if (tag == 0x00134b01) m->vert = s;
        else if (tag == 0x00134b02) m->sub = s;
        else if (tag == 0x00134b03) m->index = s;
        if ((tag & 0x80000000u) && (depth >= 8 || !mesh_parts(s.p, s.n, depth + 1, m))) return 0;
        at += len;
    }
    return at == n;
}

static int find_mesh(const unsigned char *p, size_t n, int depth, uint32_t hash, MeshParts *out) {
    for (size_t at = 0; n - at >= 8;) {
        uint32_t tag = r32(p + at), len = r32(p + at + 4); at += 8;
        if (len > n - at) return 0;
        if (tag == 0x80134010) {
            MeshParts m; memset(&m, 0, sizeof m);
            if (!mesh_parts(p + at, len, 0, &m)) return 0;
            if (m.head.n >= 0x1c && r32(m.head.p + 0x18) == hash) { *out = m; return 1; }
        }
        if ((tag & 0x80000000u) && depth < 8 && find_mesh(p + at, len, depth + 1, hash, out)) return 1;
        at += len;
    }
    return 0;
}

static Span skip_filler(Span s) {
    while (s.n >= 4 && r32(s.p) == 0x11111111u) { s.p += 4; s.n -= 4; }
    return s;
}

void nis_char_free(NisChar *ch) {
    if (!ch) return;
    free(ch->pos); free(ch->nrm); free(ch->uv); free(ch->weight); free(ch->bone); free(ch->index);
    memset(ch, 0, sizeof *ch);
}

int nis_char_load(NisChar *ch, const unsigned char *bun, size_t size, uint32_t hash) {
    MeshParts m;
    if (!ch) return 0;
    memset(ch, 0, sizeof *ch);
    if (!bun || !find_mesh(bun, size, 0, hash, &m)) return 0;
    Span v = skip_filler(m.vert), s = skip_filler(m.sub), x = skip_filler(m.index);
    size_t nv = v.n / 60, ns = s.n / 60, ni = x.n / 2, nt = m.tex.n / 8;
    if (v.n % 60 || s.n % 60 || x.n % 2 || m.tex.n % 8 || !nv || nv > NIS_MAX_VERTS || !ns || ns > NIS_MAX_SUBS || !ni || ni > 6 * NIS_MAX_VERTS || nt > NIS_MAX_SUBS)
        return 0;
    ch->hash = hash; ch->nv = (int)nv; ch->ni = (int)ni; ch->nsub = (int)ns; ch->ntex = (int)nt;
    ch->pos = malloc(nv * 3 * sizeof *ch->pos);
    ch->nrm = malloc(nv * 3 * sizeof *ch->nrm);
    ch->uv = malloc(nv * 2 * sizeof *ch->uv);
    ch->weight = calloc(nv * 3, sizeof *ch->weight);
    ch->bone = calloc(nv * 3, 1);
    ch->index = malloc(ni * sizeof *ch->index);
    unsigned char *done = calloc(nv, 1);
    if (!ch->pos || !ch->nrm || !ch->uv || !ch->weight || !ch->bone || !ch->index || !done) goto fail;
    for (size_t i = 0; i < nt; i++) ch->tex_hash[i] = r32(m.tex.p + 8 * i);
    for (size_t i = 0; i < ni; i++) ch->index[i] = r16(x.p + 2 * i);
    for (size_t i = 0; i < nv; i++) {
        const unsigned char *p = v.p + 60 * i;
        for (int k = 0; k < 15; k++) if (k != 6 && !isfinite(rf(p + 4 * k))) goto fail;   /* 6 = colour */
        for (int k = 0; k < 3; k++) { ch->pos[i * 3 + k] = rf(p + 4 * k); ch->nrm[i * 3 + k] = rf(p + 12 + 4 * k); }
        ch->uv[i * 2] = rf(p + 28); ch->uv[i * 2 + 1] = rf(p + 32);
    }
    for (size_t i = 0; i < ns; i++) {
        const unsigned char *r = s.p + 60 * i;
        uint32_t count = r32(r + 12), tex = r32(r + 28), first = r32(r + 52);
        if (first > ni || count > ni - first || count % 3) goto fail;
        size_t mat = r[32];                        /* index into 0x134013 (stride 8), 0xff = none */
        ch->sub[i] = (NisCharSub){(int)first, (int)count, tex < nt ? (int)tex : -1,
                                  mat < m.shader.n / 8 ? r32(m.shader.p + 8 * mat) : 0};
        /* A vertex takes its bone palette (19 bytes at +33) from the first submesh that uses it. */
        for (uint32_t k = first; k < first + count; k++) {
            size_t n = ch->index[k];
            if (n >= nv) goto fail;
            if (done[n]) continue;
            done[n] = 1;
            const unsigned char *p = v.p + 60 * n;
            for (int j = 0; j < 3; j++) {
                float w = rf(p + 36 + 4 * j), at = rf(p + 48 + 4 * j);
                if (!(w > 0)) continue;
                if (w > 1.001f || !(at >= 0 && at < 19) || at != floorf(at)) goto fail;
                int bone = r[33 + (int)at];
                if (bone >= NIS_MAX_BONES) goto fail;
                ch->weight[n * 3 + j] = w; ch->bone[n * 3 + j] = (uint8_t)bone;
                if (bone > ch->max_bone) ch->max_bone = bone;
            }
        }
    }
    free(done);
    return 1;
fail:
    free(done);
    nis_char_free(ch);
    return 0;
}

void nis_char_skin(const NisChar *ch, const float (*m)[16], const float actor[16], float *pos, float *nrm) {
    float pal[NIS_MAX_BONES][16];
    for (int i = 0; i <= ch->max_bone; i++) nis_mat_mul(m[i], actor, pal[i]);
    for (int v = 0; v < ch->nv; v++) {
        float w[4][3] = {{0}};
        for (int j = 0; j < 3; j++) {
            float a = ch->weight[v * 3 + j];
            if (!(a > 0)) continue;
            const float *s = pal[ch->bone[v * 3 + j]];
            for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) w[r][c] += a * s[r * 4 + c];
        }
        const float *p = ch->pos + v * 3, *n = ch->nrm + v * 3;
        float o[3], len = 0;
        for (int c = 0; c < 3; c++) {
            pos[v * 3 + c] = p[0] * w[0][c] + p[1] * w[1][c] + p[2] * w[2][c] + w[3][c];
            o[c] = n[0] * w[0][c] + n[1] * w[1][c] + n[2] * w[2][c];
            len += o[c] * o[c];
        }
        len = len > 0 ? 1.0f / sqrtf(len) : 0;
        for (int c = 0; c < 3; c++) nrm[v * 3 + c] = o[c] * len;
    }
}

void nis_scene_chars_free(NisSceneChars *s) {
    if (!s) return;
    for (int i = 0; i < s->nmeshes; i++) nis_char_free(&s->mesh[i]);
    for (int i = 0; i < s->nclips; i++) nis_clip_free(&s->clip[i]);
    for (int i = 0; i < s->ntex; i++) { free(s->tex[i].rgb); free(s->tex[i].alpha); }
    free(s);
}

/* One actor chunk: resolves (and shares) its mesh, skeleton and clip. */
static int add_actor(NisSceneChars *s, const unsigned char *bun, size_t size, const unsigned char *p, size_t n) {
    if (s->nactors >= NIS_MAX_ACTORS || n < 8 + 0x88) return 0;
    p += 8;
    NisActor *a = &s->actor[s->nactors];
    a->name = r32(p + 4); a->flags = r32(p + 0x0c);
    for (int i = 0; i < 16; i++) { a->matrix[i] = rf(p + 0x10 + 4 * i); if (!isfinite(a->matrix[i])) return 0; }
    uint32_t mesh = r32(p + 0x50), anim = r32(p + 0x6c), skel = r32(p + 0x70);
    for (a->skel = 0; a->skel < s->nskels && s->skel_hash[a->skel] != skel; a->skel++) {}
    if (a->skel == s->nskels) {
        if (s->nskels >= NIS_MAX_SKELS || !nis_skel_load(&s->skel[a->skel], bun, size, skel)) return 0;
        s->skel_hash[s->nskels++] = skel;
    }
    for (a->mesh = 0; a->mesh < s->nmeshes && s->mesh[a->mesh].hash != mesh; a->mesh++) {}
    if (a->mesh == s->nmeshes) {
        if (s->nmeshes >= NIS_MAX_CHARS || !nis_char_load(&s->mesh[a->mesh], bun, size, mesh)) return 0;
        s->nmeshes++;
    }
    if (s->mesh[a->mesh].max_bone >= s->skel[a->skel].nbones) return 0;
    for (a->clip = 0; a->clip < s->nclips && (s->clip_hash[a->clip] != anim || s->clip_skel[a->clip] != a->skel); a->clip++) {}
    if (a->clip == s->nclips) {
        if (s->nclips >= NIS_MAX_CLIPS || !nis_clip_load(&s->clip[a->clip], bun, size, anim, &s->skel[a->skel])) return 0;
        s->clip_hash[a->clip] = anim; s->clip_skel[a->clip] = a->skel;
        s->nclips++;
    }
    s->nactors++;
    return 1;
}

/* Actor chunks sit inside the scene container (0x80037020). */
static int add_actors(NisSceneChars *s, const unsigned char *bun, size_t size, const unsigned char *p, size_t n,
                      int depth) {
    size_t at = 0;
    while (n - at >= 8) {
        uint32_t tag = r32(p + at), len = r32(p + at + 4); at += 8;
        if (len > n - at) return 0;
        if (tag == 0x00037040 && !add_actor(s, bun, size, p + at, len)) return 0;
        if (tag == 0x80037020 && (depth >= 4 || !add_actors(s, bun, size, p + at, len, depth + 1))) return 0;
        at += len;
    }
    return at == n;
}

static int load_textures(NisSceneChars *s, const unsigned char *bun, size_t size) {
    N2Tpk tpk = n2_tpk_open(bun, (long)size);
    int ok = 1;
    for (int i = 0; ok && i < s->nmeshes; i++) {
        NisChar *m = &s->mesh[i];
        for (int k = 0; ok && k < m->nsub; k++) {
            if (m->sub[k].tex < 0) continue;
            uint32_t hash = m->tex_hash[m->sub[k].tex];
            int t = 0;
            while (t < s->ntex && s->tex[t].hash != hash) t++;
            if (t == s->ntex) {
                N2Tex tex;
                if (t >= NIS_MAX_TEX || !n2_tpk_decode(bun, (long)size, tpk, hash, &tex)) { ok = 0; break; }
                free(tex.dxt);
                s->tex[t] = (NisCharTex){hash, tex.w, tex.h, n2_tex_mode(&tex), tex.rgb, tex.alpha};
                s->ntex++;
            }
            m->sub[k].tex = t;
        }
    }
    free(tpk.blk);
    return ok;
}

NisSceneChars *nis_scene_chars_load(const unsigned char *bun, size_t size) {
    if (!bun || size < 8 || size > 0x40000000) return NULL;
    NisSceneChars *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    if (!add_actors(s, bun, size, bun, size, 0) || !s->nactors || !load_textures(s, bun, size)) goto fail;
    return s;
fail:
    nis_scene_chars_free(s);
    return NULL;
}

float nis_actor_key(const NisSceneChars *s, int actor, float frame) {
    const NisActor *a = &s->actor[actor];
    if (!(frame > 0)) return 0;
    /* Presentation choice: 15 keys per second, clamped to the last key. */
    float key = frame * 0.5f, last = (float)(s->clip[a->clip].nkeys - 1);
    return key < last ? key : last;
}

void nis_scene_chars_update(const NisSceneChars *s, float frame, float *const *pos, float *const *nrm) {
    for (int i = 0; s && i < s->nactors; i++) {
        const NisActor *a = &s->actor[i];
        float pose[NIS_MAX_BONES][12], pal[NIS_MAX_BONES][16];
        nis_clip_pose(&s->clip[a->clip], nis_actor_key(s, i, frame), pose);
        nis_skel_palette(&s->skel[a->skel], (const float (*)[12])pose, pal);
        nis_char_skin(&s->mesh[a->mesh], (const float (*)[16])pal, a->matrix, pos[i], nrm[i]);
    }
}
