#ifndef HOST_HUD_FRAME_H
#define HOST_HUD_FRAME_H
#include "hud.h"
typedef struct {
    void (*prepare)(void *, HudState *);
    void *prepare_user;
    void (*draw)(void *, Hud *, const RProg *, GpuMesh *, const HudState *, int, int);
    void *draw_user;
} HostHudFrame;
static inline void host_hud_draw(HostHudFrame *frame, Hud *hud, const RProg *program,
                                 GpuMesh *quad, const HudState *state, int width, int height) {
    HudState copy = *state;
    if (frame->prepare) frame->prepare(frame->prepare_user, &copy);
    if (frame->draw) frame->draw(frame->draw_user, hud, program, quad, &copy, width, height);
    else hud_draw(hud, program, quad, &copy, width, height);
}
#endif
