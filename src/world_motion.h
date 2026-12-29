#ifndef WORLD_MOTION_H
#define WORLD_MOTION_H
#include <stdint.h>
#include <string.h>

/* A rigid draw transform for one placed object. The scene and its collisions stay in place. */
typedef struct { uint64_t placement; unsigned revision; float matrix[16]; } N2DrawPose;

static inline int world_motion_panel(const char *name) {
    return !strncmp(name, "XO_DoorPiece", 12);
}
#endif
