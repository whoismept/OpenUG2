/* speed_blur.h -- optional speed-dependent radial world filter. */
#ifndef SPEED_BLUR_H
#define SPEED_BLUR_H
#include "rhi.h"
#include <math.h>

/* Zero-initialize; owns its resources until speed_blur_destroy. */
typedef struct SpeedBlur {
    RhiTexture tex[2];
    RhiShader shader;
    RhiPipeline tap, blend;
    RhiBuffer vertices;
    int width, height;
} SpeedBlur;

/* GL/GLES: draw over the main target before cars and UI. Speed is in m/s.
 * Disabled or slow calls allocate nothing and leave the picture untouched.
 * Restores caller state, including on failure. Returns 1 when it drew. */
int speed_blur_draw(SpeedBlur *, int width, int height, RhiBackend,
                    int enabled, float speed_ms);
void speed_blur_destroy(SpeedBlur *);
#endif
