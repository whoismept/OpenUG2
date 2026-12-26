#ifndef NIS_FLYOVER_H
#define NIS_FLYOVER_H
#include <stddef.h>

#define NIS_FLYOVER_MAX_KEYS 127

typedef struct { float eye[3], look[3], fov; } NisFlyoverPose;
typedef struct {
    float time, tangent[2], eye[2][3], look[2][3], lens[2];
    unsigned char eye_curve, look_curve, eye_space, look_space;
} NisFlyoverKey;
typedef struct {
    NisFlyoverKey keys[NIS_FLYOVER_MAX_KEYS];
    int count, ticks;
    int local;      /* keys are in space 3: relative to the scene anchor */
} NisFlyoverTrack;
/* Scene anchor for space-3 tracks: world position and heading (radians, CCW about +Z). */
typedef struct { float pos[3], yaw; } NisAnchor;

/* Loads the named scene's "Track <track_no>" (0..9).
 * Returns zero for missing, unsupported or malformed data. */
int nis_scene_camera_load_track(NisFlyoverTrack *track, const char *scene_name, const unsigned char *camera,
                                size_t camera_size, const unsigned char *scene, size_t scene_size, int track_no);
/* Samples a track; space-3 keys are rotated by anchor->yaw and offset by anchor->pos (anchor may be NULL for space 1). */
void nis_scene_camera_sample(const NisFlyoverTrack *track, float tick, const NisAnchor *anchor, NisFlyoverPose *out);
#endif
