#ifndef RACE_INTRO_H
#define RACE_INTRO_H
#include <stddef.h>
#include <stdint.h>
#include "nis_anim.h"
#include "nis_flyover.h"

#define RACE_INTRO_CARS 6
/* Only the authored scene before StartCountdown. The host owns the countdown. */
typedef struct {
    int ready, running, scene, track, a, b, c, cars, tick, npath;
    int slot[RACE_INTRO_CARS]; /* player, then opponents */
    NisAnchor anchor;
    NisFlyoverTrack camera;
    NisCarPath path[RACE_INTRO_CARS];
} RaceIntro;
int race_intro_select(RaceIntro *ri, const uint8_t *common, size_t size, int event_id,
                      int type, int cars, int slot1, unsigned seed);
int race_intro_timing(RaceIntro *ri, const uint8_t *scene, size_t size);
/* Loads selection, camera, all car paths and the forward start-line marker.
 * Missing or unsupported data leaves an inactive scene, with no fallback delay. */
/* The host supplies its existing file reader; returned storage is freed here. */
typedef unsigned char *(*RaceIntroRead)(const char *path, long *length);
int race_intro_load(RaceIntro *ri, const char *root, const char *region, int event_id,
                    int cars, int slot1, unsigned seed, RaceIntroRead read_file);
int race_intro_grid_slot(const float (*grid)[3], int count, const float pos[3]);
void race_intro_start(RaceIntro *ri);
void race_intro_skip(RaceIntro *ri);
/* Returns 1 for a tick owned by the scene, including its last tick. */
int race_intro_step(RaceIntro *ri);
int race_intro_cinematic(const RaceIntro *ri);
/* Relinquishing the view is permanent until a new scene starts. */
int race_intro_retain(RaceIntro *ri, int eligible);
int race_intro_marker(const uint8_t *d, size_t n, int depth, int event_id, NisAnchor *out);
/* Presentation only: never changes the physics bodies or their grid placement. */
void race_intro_present(const RaceIntro *ri, int slot, float tick, float pos[3], float *heading);
#endif
