#ifndef REAR_MIRROR_H
#define REAR_MIRROR_H
/* The shared asset header predates this module; keep its existing indentation
 * diagnostics from being repeated by this new translation unit. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include "render.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "settings.h"
#include "camera.h"

#define REAR_MIRROR_WIDTH 256
#define REAR_MIRROR_HEIGHT 40
#define REAR_MIRROR_DISTANCE 220.f

typedef struct RearMirror {
    RhiTexture color, depth;
    RhiShader shader;
    RhiPipeline pipeline;
    RhiBuffer vertices;
    RhiStateSnapshot saved;
    int failed, active, ready;
    int scene_draws, panel_draws; /* commands issued this frame, including sky and actors */
} RearMirror;

typedef struct RearMirrorActor {
    const N2Scene *scene;
    const GpuMesh *gpu;
    float pos[3], heading, ride, color[3], bounds[6];
    const uint32_t *tex_keys;
    const RhiTexture *textures;
    const char *alpha, *mode;
    int ntextures, stock_wheel, wheels, night, braking;
    float wheel_world[4][16], body_spec, head_gain, tail_gain;
    const GpuMesh *fallback_wheel;
    RhiTexture fallback_texture;
} RearMirrorActor;

static inline int rear_mirror_supported(RhiBackend backend) {
    return backend == RHI_BACKEND_GL || backend == RHI_BACKEND_GLES2;
}
/* Camera options are distinct from the camera view enum. */
static inline int rear_mirror_camera_allowed(int camera_option) {
    return camera_option == CAM_OPT_BUMPER || camera_option == CAM_OPT_HOOD;
}
static inline int rear_mirror_visible(const StGameplay *g, int camera_option,
                                      int overlay, int presentation,
                                      int detached, int diagnostic) {
    return g && g->rearview_mirror && rear_mirror_camera_allowed(camera_option) &&
        !overlay && !presentation && !detached && !diagnostic;
}
/* Approximation from an observed 1170x643 still, not recovered frame art. */
static inline void rear_mirror_rect(int w, int h, float r[4]) {
    float s=h/643.f;
    r[2]=265*s; r[3]=45*s; r[0]=(w-r[2])*.5f; r[1]=75*s;
}
static inline void rear_mirror_camera(const float pos[3], float heading,
                                      float roof, float eye[3], float direction[3]) {
    memcpy(eye,pos,3*sizeof(float)); eye[2]+=roof+.3f;
    direction[0]=-cosf(heading); direction[1]=-sinf(heading); direction[2]=-.035f;
}
static inline int rear_mirror_batch_allowed(const N2Batch *b, const float eye[3]) {
    float d2=0;
    if(b->unresolved || b->index_count<=0 || b->drawmode==N2_DRAW_BLEND || b->drawmode==N2_DRAW_ADD)return 0;
    for(int a=0;a<3;a++) {
        float d=fmaxf(b->bbox_min[a]-eye[a],fmaxf(eye[a]-b->bbox_max[a],0));d2+=d*d;
    }
    return d2<=REAR_MIRROR_DISTANCE*REAR_MIRROR_DISTANCE;
}
/* GL and GLES. Begin clears its own texture pass; finish restores the
 * caller's target/state. Hidden frames call reset only and allocate nothing. */
void rear_mirror_reset(RearMirror *m);
int rear_mirror_begin(RearMirror *m, const float fog[3]);
void rear_mirror_finish(RearMirror *m);
int rear_mirror_render(RearMirror *m, const RProg *r,
    const UG2WorldPipelines *wp, const UG2CarPipelines *cp,
    const N2Batch *world, int count, const N2Batch *sky, int nsky,
    const RearMirrorActor *actors, int nactors, const float pos[3], float heading, float roof, float vcolor, float prelit_gain);
int rear_mirror_draw(RearMirror *m, int width, int height);
void rear_mirror_destroy(RearMirror *m);
#endif
