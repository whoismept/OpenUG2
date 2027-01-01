#ifndef NIS_ANIM_H
#define NIS_ANIM_H
#include <stddef.h>

/* NIS car path from a scene bundle's EAGL animation bank (ELF32 relocatable inside chunk 0x00e34010).
 * Channels ZPM_Car<n>_t (vec3, type 0x0a) and
 * ZPM_Car<n>_q (quaternion, type 0x0b) are delta-quantised: key 0 = init, key k+1 = key k + dmin + dscale*code.
 * Sampling uses two scene frames per key, with scene frames at 30 Hz. */
#define NIS_CAR_MAX_KEYS 512

typedef struct {
    int nkeys, frames;                       /* key count, scene length in frames (scene record +0x28) */
    float t[NIS_CAR_MAX_KEYS][3];            /* local position, z up, car forward = local +x */
    float q[NIS_CAR_MAX_KEYS][4];            /* local rotation quaternion x, y, z, w */
} NisCarPath;

/* Returns 1 when ZPM_Car<car>_t and _q decode from `bun`; 0 for missing or malformed data. */
int nis_car_path_load(NisCarPath *path, const unsigned char *bun, size_t size, int car);
/* Decodes named panel channels from one bank payload; X and frames remain zero. */
int nis_panel_path_load(NisCarPath *out, const unsigned char *chunk, size_t size, const char *name);
/* Samples at `tick` (60 Hz simulation ticks from the scene start): position and yaw (radians, CCW about +z). */
void nis_car_path_sample(const NisCarPath *path, int tick, float pos[3], float *yaw);

#endif
