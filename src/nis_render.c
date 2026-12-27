#include "nis_render.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct NisRender {
    NisSceneChars *s;
    RhiBuffer vbo[NIS_MAX_ACTORS];          /* nv * 5 floats (pos, uv) then nv * 3 (normal) */
    RhiBuffer ibo[NIS_MAX_CHARS];
    RhiTexture tex[NIS_MAX_TEX];
    float *data[NIS_MAX_ACTORS];            /* CPU copy of vbo */
    float *pos, *nrm;                       /* skinning scratch, largest mesh */
    float frame;                            /* frame the buffers hold */
};

void nis_render_free(NisRender *nr) {
    if (!nr) return;
    for (int i = 0; i < NIS_MAX_ACTORS; i++) { rhi_buffer_destroy(nr->vbo[i]); free(nr->data[i]); }
    for (int i = 0; i < NIS_MAX_CHARS; i++) rhi_buffer_destroy(nr->ibo[i]);
    for (int i = 0; i < NIS_MAX_TEX; i++) rhi_texture_destroy(nr->tex[i]);
    nis_scene_chars_free(nr->s);
    free(nr->pos); free(nr->nrm);
    free(nr);
}

static NisRender *nis_render_create(NisSceneChars *s) {
    if (!s) return NULL;
    NisRender *nr = calloc(1, sizeof *nr);
    if (!nr) { nis_scene_chars_free(s); return NULL; }
    nr->s = s; nr->frame = -1;
    size_t most = 0;
    for (int i = 0; i < s->nmeshes; i++) {
        const NisChar *m = &s->mesh[i];
        if ((size_t)m->nv > most) most = (size_t)m->nv;
        nr->ibo[i] = rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_INDEX, RHI_UPDATE_STATIC,
                                                        (size_t)m->ni * sizeof *m->index, m->index});
        if (!nr->ibo[i].id) goto fail;
    }
    nr->pos = malloc(most * 3 * sizeof(float));
    nr->nrm = malloc(most * 3 * sizeof(float));
    if (!nr->pos || !nr->nrm) goto fail;
    for (int a = 0; a < s->nactors; a++) {
        const NisChar *m = &s->mesh[s->actor[a].mesh];
        size_t bytes = (size_t)m->nv * 8 * sizeof(float);
        nr->data[a] = calloc(1, bytes);
        nr->vbo[a] = rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX, RHI_UPDATE_STREAM, bytes, NULL});
        if (!nr->data[a] || !nr->vbo[a].id) goto fail;
        for (int v = 0; v < m->nv; v++) memcpy(nr->data[a] + v * 5 + 3, m->uv + v * 2, 2 * sizeof(float));
    }
    for (int i = 0; i < s->ntex; i++) {
        N2Tex t = {0};
        t.w = s->tex[i].w; t.h = s->tex[i].h; t.rgb = s->tex[i].rgb; t.alpha = s->tex[i].alpha;
        nr->tex[i] = upload_tex(&t);
        if (!nr->tex[i].id) goto fail;
    }
    return nr;
fail:
    nis_render_free(nr);
    return NULL;
}

static void skin(NisRender *nr, float frame) {
    const NisSceneChars *s = nr->s;
    if (frame == nr->frame) return;
    nr->frame = frame;
    for (int a = 0; a < s->nactors; a++) {
        const NisActor *actor = &s->actor[a];
        const NisChar *m = &s->mesh[actor->mesh];
        float pose[NIS_MAX_BONES][12], pal[NIS_MAX_BONES][16];
        nis_clip_pose(&s->clip[actor->clip], nis_actor_key(s, a, frame), pose);
        nis_skel_palette(&s->skel[actor->skel], (const float (*)[12])pose, pal);
        nis_char_skin(m, (const float (*)[16])pal, actor->matrix, nr->pos, nr->nrm);
        for (int v = 0; v < m->nv; v++) {
            memcpy(nr->data[a] + v * 5, nr->pos + v * 3, 3 * sizeof(float));
        }
        memcpy(nr->data[a] + m->nv * 5, nr->nrm, (size_t)m->nv * 3 * sizeof(float));
        rhi_buffer_replace(nr->vbo[a], (size_t)m->nv * 8 * sizeof(float), nr->data[a]);
    }
}

/* The character scene is optional and owned separately from camera and car state. */
void nis_render_load(NisRender **nr, const char *root, const RaceIntro *intro, RaceIntroRead read_file) {
    nis_render_free(*nr); *nr = NULL;
    if (!root || !read_file || !race_intro_cinematic(intro)) return;
    char path[1024]; long length = 0;
    snprintf(path, sizeof path, "%s/NIS/Scene_IntroNis%02d_BundleB.bun", root, intro->scene);
    unsigned char *data = read_file(path, &length);
    NisSceneChars *s = data && length > 0 ? nis_scene_chars_load(data, (size_t)length) : NULL;
    free(data);
    if (s) *nr = nis_render_create(s);
}

/* Plain textured presentation: double-sided, without character-specific lighting or shadows. */
int nis_render_draw(NisRender **owner, const RProg *r, const RaceIntro *intro,
                    int visible, const float vp[16], float tick) {
    NisRender *nr = *owner;
    if (!visible) { nis_render_free(nr); *owner = NULL; return 0; }
    if (!nr) return 0;
    UG2Params *p = r->p, saved = *p;
    UG2CarPipelines pipe;
    render_car_pipelines(r, &pipe);
    skin(nr, tick * 0.5f);
    float c = cosf(intro->anchor.yaw), s = sinf(intro->anchor.yaw);
    float anchor[16] = {c,s,0,0, -s,c,0,0, 0,0,1,0,
                        intro->anchor.pos[0],intro->anchor.pos[1],intro->anchor.pos[2],1};
    mat_mul(vp, anchor, p->uMVP); render_model(r, anchor);
    p->uUnlit = 0; p->uAlpha = 1; p->uSoft = 0;
    p->uTex = 0; p->uDecal = 0; p->uVColor = 0;
    p->uAmbient = 1.0f / 1.35f; p->uDiffuse = 0; p->uSpec = 0;
    ug2_vec3(p->uLight, 0, 0, 1);
    p->uGloss = 1; p->uClearcoat = 0; p->uRimTint = 0; p->uFresnel = 0;
    p->uEmissiveTex = 0; p->uVista = 0; p->uUVCheck = 0;
    p->uWetness = 0; p->uHeadGain = 0; p->uEnv = 0; p->uEnvReady = 0;
    p->uRoadReflection = 0; ug2_vec3(p->uEmissive, 0, 0, 0);
    ug2_vec3(p->uColor, 1, 1, 1);
    int draws = 0;
    for (int phase = 0; phase < 3; phase++)
        for (int a = 0; a < nr->s->nactors; a++) {
            const NisChar *m = &nr->s->mesh[nr->s->actor[a].mesh];
            for (int k = 0; k < m->nsub; k++) {
                const NisCharSub *sub = &m->sub[k];
                int mode = sub->tex >= 0 ? nr->s->tex[sub->tex].mode : N2_DRAW_OPAQUE;
                int want = mode == N2_DRAW_BLEND ? 1 : mode == N2_DRAW_ADD ? 2 : 0;
                if (want != phase || !sub->count) continue;
                rhi_cmd_bind_pipeline(phase == 1 ? pipe.glass : phase == 2 ? pipe.halo : pipe.opaque[RHI_CULL_NONE]);
                p->uUseTex = sub->tex >= 0;
                p->uAlphaTest = mode == N2_DRAW_CUTOUT;
                p->uTextureAlpha = phase != 0;
                if (sub->tex >= 0) rhi_cmd_bind_texture(0, nr->tex[sub->tex]);
                rhi_cmd_bind_vertex_buffer(0, nr->vbo[a], 0);
                rhi_cmd_bind_vertex_buffer(1, nr->vbo[a], (uint32_t)(m->nv * 5 * sizeof(float)));
                rhi_cmd_bind_vertex_buffer(2, (RhiBuffer){0}, 0);
                rhi_cmd_bind_index_buffer(nr->ibo[nr->s->actor[a].mesh]);
                rhi_cmd_draw_indexed((uint32_t)sub->count, (uint32_t)sub->first);
                draws++;
            }
        }
    *p = saved;
    return draws;
}
