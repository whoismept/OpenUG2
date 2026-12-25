#ifndef FE_CREDITS_H
#define FE_CREDITS_H
#include "ugui/ugui_assets.h"
#include "ugui/ugui_ui.h"

/* Zero-initialize before first use. Text stays owned until fcr_close/open. */
typedef struct FeCredits {
    char *text;
    const char **line;
    int nlines;
    float ms;
} FeCredits;
int fcr_open(FeCredits *, const char *dataroot, const char *language);
void fcr_close(FeCredits *);
void fcr_update(FeCredits *, float ms);
int fcr_place(float age, float *y, float *alpha);
void fcr_draw(const FeCredits *, const UgAssets *, UgCanvas *);
#endif
