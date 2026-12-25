#ifndef NIS_SKEL_H
#define NIS_SKEL_H
#include <stddef.h>
#include <stdint.h>

/* NIS character skeletons and clips from a scene bundle (chunks 0x00e34009 and 0x00e34010).
 * Matrices are row-vector (translation in row 3), stored row-major: m[row * 4 + column]. */
#define NIS_MAX_BONES 64
#define NIS_CLIP_MAX_KEYS 2048

typedef struct {
    int nbones;
    int parent[NIS_MAX_BONES];                 /* -1 or a smaller index */
    float scale[NIS_MAX_BONES][3], q[NIS_MAX_BONES][4], t[NIS_MAX_BONES][3];
    float ib[NIS_MAX_BONES][16];               /* inverse bind */
} NisSkel;

/* A pose is 12 floats per bone: scale 0..3, quaternion xyzw 4..7, translation 8..11 (3 and 11 unused). */
typedef struct { int nkeys, nbones; float *keys; } NisClip;   /* keys[nkeys][nbones][12]; key = frame / 2 */

/* The engine's name hash (seed 0xffffffff, h * 33 + c), used for anim and skeleton references. */
uint32_t nis_name_hash(const char *s);
/* Each returns 1 on success; 0 for missing or malformed data (the output is then empty). */
int nis_skel_load(NisSkel *sk, const unsigned char *bun, size_t size, uint32_t hash);
int nis_clip_load(NisClip *c, const unsigned char *bun, size_t size, uint32_t hash, const NisSkel *sk);
void nis_clip_free(NisClip *c);
/* Presentation choice: linear component interpolation, with no rotation renormalisation; clamps `key`. */
void nis_clip_pose(const NisClip *c, float key, float (*pose)[12]);
/* m[i] = inverseBind[i] * global[i]; the actor matrix is applied by nis_char_skin. */
void nis_skel_palette(const NisSkel *sk, const float (*pose)[12], float (*m)[16]);
/* out = a * b (row-vector order: a first). `out` must not alias. */
void nis_mat_mul(const float a[16], const float b[16], float out[16]);
#endif
