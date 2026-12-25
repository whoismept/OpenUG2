#ifndef NIS_CHAR_H
#define NIS_CHAR_H
#include "nis_skel.h"

/* Animated characters of a NIS scene bundle: actor chunks 0x00037040, meshes 0x80134010, their textures,
 * skeletons and clips. Skinning is done on the CPU. */
#define NIS_MAX_ACTORS 64
#define NIS_MAX_CHARS 32
#define NIS_MAX_CLIPS 64
#define NIS_MAX_SKELS 8
#define NIS_MAX_TEX 64
#define NIS_MAX_SUBS 32
#define NIS_MAX_VERTS 16384

/* Index range; tex = texture index or -1; material = light material hash (GLOBALB 0x135200), 0 = none. */
typedef struct { int first, count, tex; uint32_t material; } NisCharSub;

/* One skinnable mesh (vertices in bind space). */
typedef struct {
    uint32_t hash;
    int nv, ni, nsub, ntex;
    float *pos, *nrm, *uv;                       /* nv * 3, nv * 3, nv * 2 */
    float *weight;                               /* nv * 3; 0 = unused influence */
    uint8_t *bone;                               /* nv * 3 */
    uint16_t *index;                             /* ni */
    int max_bone;                                /* highest bone used */
    uint32_t tex_hash[NIS_MAX_SUBS];             /* the mesh's texture list */
    NisCharSub sub[NIS_MAX_SUBS];                /* sub.tex indexes tex_hash until the scene remaps it */
} NisChar;

/* alpha may be NULL; mode is n2_tex_mode of the texture record (N2_DRAW_*). */
typedef struct { uint32_t hash; int w, h, mode; unsigned char *rgb, *alpha; } NisCharTex;

typedef struct {
    uint32_t name, flags;
    float matrix[16];                            /* row-vector actor matrix (bundle space) */
    int mesh, skel, clip;                        /* indices into the scene's arrays */
} NisActor;

typedef struct {
    int nactors, nmeshes, nskels, nclips, ntex;
    NisActor actor[NIS_MAX_ACTORS];
    NisChar mesh[NIS_MAX_CHARS];
    NisSkel skel[NIS_MAX_SKELS];
    uint32_t skel_hash[NIS_MAX_SKELS], clip_hash[NIS_MAX_CLIPS];
    int clip_skel[NIS_MAX_CLIPS];
    NisClip clip[NIS_MAX_CLIPS];
    NisCharTex tex[NIS_MAX_TEX];
} NisSceneChars;

/* Loads the mesh with this hash; sub[].tex indexes tex_hash[]. Returns 1 on success. */
int nis_char_load(NisChar *ch, const unsigned char *bun, size_t size, uint32_t hash);
void nis_char_free(NisChar *ch);
/* pos/nrm take nv * 3 floats. `m` is the skeleton palette, `actor` the actor matrix; nrm is unit length. */
void nis_char_skin(const NisChar *ch, const float (*m)[16], const float actor[16], float *pos, float *nrm);

/* All actors of a scene bundle. NULL when the bundle has no actors or anything referenced is missing or
 * malformed. sub[].tex of the returned meshes indexes scene->tex[]. `bun` is not kept. */
NisSceneChars *nis_scene_chars_load(const unsigned char *bun, size_t size);
void nis_scene_chars_free(NisSceneChars *s);
/* Clip key of an actor at a scene frame (30/s): key = frame / 2, clamped. */
float nis_actor_key(const NisSceneChars *s, int actor, float frame);
/* Skins every actor at `frame`: pos[a] and nrm[a] take mesh[actor[a].mesh].nv * 3 floats. */
void nis_scene_chars_update(const NisSceneChars *s, float frame, float *const *pos, float *const *nrm);
#endif
