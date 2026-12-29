#ifndef LOT_DOOR_H
#define LOT_DOOR_H
#include "world_motion.h"
#include "nis_anim.h"
#include "nis_flyover.h"

enum { LOT_PANELS = 4 };
typedef struct {
    NisCarPath panel[LOT_PANELS];
    float root[16];
    uint32_t model[LOT_PANELS];
    N2DrawPose pose[LOT_PANELS];
} LotDoor;

int lot_door_load(LotDoor *d, const unsigned char *data, size_t size, uint32_t zone);
void lot_door_sample(LotDoor *d, float open);

#endif
