#ifndef NIS_RENDER_H
#define NIS_RENDER_H
#include "nis_char.h"
#include "race_intro.h"
/* The shared header's existing indentation diagnostics belong to its own build sites. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include "render.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

typedef struct NisRender NisRender;
/* Replaces the optional people, independently of the intro's camera and car paths. */
void nis_render_load(NisRender **nr, const char *root, const RaceIntro *intro, RaceIntroRead read_file);
void nis_render_free(NisRender *nr);
/* Restores shader parameters. Releases resources when the intro loses the view. */
int nis_render_draw(NisRender **nr, const RProg *r, const RaceIntro *intro,
                    int visible, const float vp[16], float tick);
#endif
