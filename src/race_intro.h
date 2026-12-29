#ifndef RACE_INTRO_H
#define RACE_INTRO_H
#include <stddef.h>
#include <stdint.h>
#include "nis_anim.h"
#include "race_intro_hydraulics.h"
#include "race_intro_effects.h"
#include "nis_flyover.h"

#define RACE_INTRO_CARS 6
#define RACE_INTRO_FLASHES 128
typedef struct {
    unsigned slots; /* one bit per local human grid slot */
    int primary_slot, views, suv_event, hydraulics_level, alternate_masks;
} RaceIntroContext;
/* Only the authored scene before StartCountdown. The host owns the countdown. */
typedef struct {
    int ready, running, scene, track, a, b, c, cars, tick, npath;
    int flash_tail, nflash, flash_tick[RACE_INTRO_FLASHES];
    unsigned char flash_on[RACE_INTRO_FLASHES];
    int slot[RACE_INTRO_CARS]; /* player, then opponents */
    float travel[RACE_INTRO_CARS], step[RACE_INTRO_CARS]; /* metres per path, for presentation */
    IntroHydTrack hydraulics;
    IntroFxTrack effects;
    NisAnchor anchor;
    NisFlyoverTrack camera;
    NisCarPath path[RACE_INTRO_CARS];
} RaceIntro;
int race_intro_select(RaceIntro *ri, const uint8_t *common, size_t size, int event_id,
                      int type, int cars, int slot1, unsigned seed);
int race_intro_select_players(RaceIntro *ri, const uint8_t *common, size_t size, int event_id,
                              int type, int cars, const RaceIntroContext *ctx, unsigned seed);
int race_intro_timing(RaceIntro *ri, const uint8_t *scene, size_t size);
/* Loads selection, camera, all car paths and the forward start-line marker.
 * Missing or unsupported data leaves an inactive scene, with no fallback delay. */
/* The host supplies its existing file reader; returned storage is freed here. */
typedef unsigned char *(*RaceIntroRead)(const char *path, long *length);
int race_intro_load(RaceIntro *ri, const char *root, const char *region, int event_id,
                    int cars, int slot1, unsigned seed, RaceIntroRead read_file);
/* Validate actor resources during preparation; only called for actor-bearing openings. */
typedef int (*RaceIntroValidate)(const unsigned char *scene, size_t size);
/* Try the local opening first, then the previous camera flight on failure.
 * alternate_masks also selects the backward start-line marker for the opening. */
int race_intro_load_context(RaceIntro *ri, const char *root, const char *region, int event_id,
                            int cars, int slot1, unsigned seed, RaceIntroRead read_file,
                            const RaceIntroContext *ctx, RaceIntroValidate validate);
/* Bounded preparation-time parse; sampling uses 60 Hz simulation ticks. */
int race_intro_flash_parse(RaceIntro *ri, const char *text, size_t size);
float race_intro_flash(const RaceIntro *ri, int tick);
int race_intro_grid_slot(const float (*grid)[3], int count, const float pos[3]);
void race_intro_start(RaceIntro *ri);
void race_intro_skip(RaceIntro *ri);
/* Returns 1 for a tick owned by the scene, including its last tick. */
int race_intro_step(RaceIntro *ri);
/* Signed wheel rotation from the path's forward travel. Alpha samples the last fixed step. */
float race_intro_wheel_angle(const RaceIntro *ri, int slot, float alpha, float radius);
int race_intro_cinematic(const RaceIntro *ri);
/* Relinquishing the view is permanent until a new scene starts. */
int race_intro_retain(RaceIntro *ri, int eligible);
int race_intro_marker(const uint8_t *d, size_t n, int depth, int event_id, NisAnchor *out);
/* Presentation only: never changes the physics bodies or their grid placement. */
void race_intro_present(const RaceIntro *ri, int slot, float tick, float pos[3], float *heading);
#endif
