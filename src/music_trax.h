#ifndef MUSIC_TRAX_H
#define MUSIC_TRAX_H
#include "settings.h"
typedef struct MusicTrax {
    StTraxEntry entries[ST_TRAX_COUNT];
    unsigned cursor[2];
    uint32_t rng;
    int random, initialized;
} MusicTrax;
int music_trax_configure(MusicTrax *t, const StProfile *profile);
int music_trax_next(MusicTrax *t, int in_game);
#endif
