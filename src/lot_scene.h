#ifndef LOT_SCENE_H
#define LOT_SCENE_H

#include <stddef.h>
#include <stdint.h>
#include "shop.h"
#include "lot_door.h"
#include "lot_cue.h"
#include "nis_anim.h"
#include "nis_flyover.h"

typedef struct {
    NisAnchor anchor;
    LotDoor door;
    LotCue cue[2];
    NisCarPath car[2];
    NisFlyoverTrack camera[2];
} LotScene;
typedef unsigned char *(*LotRead)(const char *, long *);

int lot_marker(const unsigned char *data, size_t size, uint32_t hash, NisAnchor *out);
int lot_scene_load(LotScene *out, const char *root, uint32_t hash, uint32_t zone, LotRead read_file);
void lot_scene_pose(const LotScene *s, int leaving, int tick, float pos[3], float *heading);

enum { LOT_IDLE, LOT_PROMPT, LOT_ENTER, LOT_INSIDE, LOT_RESTORE, LOT_EXIT };
typedef struct {
    LotScene scene;
    int state, tick, site, target, preview, quit;
    float travel;
    uint32_t hash, zone;
} LotVisit;

void lot_offer(LotVisit *v, const ShopCareer *shops, const unsigned char *places, long length,
               const ShopSite *site, int index);
void lot_start(LotVisit *v, int leaving);
int lot_playing(const LotVisit *v);
int lot_busy(const LotVisit *v, int open);
int lot_advance(LotVisit *v, int steps, int skip);
void lot_restore(LotVisit *v, int ready, int selected);

#endif
