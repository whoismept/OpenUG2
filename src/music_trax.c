#include "music_trax.h"

int music_trax_configure(MusicTrax *t, const StProfile *p)
{
    int changed = !t->initialized || t->random != (p->audio.trax_order != 0);
    for (int i = 0; i < ST_TRAX_COUNT; i++)
        if (t->entries[i].track != p->trax[i].track || t->entries[i].mode != p->trax[i].mode)
            changed = 1;
    if (!changed) return 0;
    for (int i = 0; i < ST_TRAX_COUNT; i++) t->entries[i] = p->trax[i];
    t->cursor[0] = t->cursor[1] = 0;
    t->random = p->audio.trax_order != 0;
    t->initialized = 1;
    return 1;
}

/* Saved order, or an independent random choice among enabled slots. */
int music_trax_next(MusicTrax *t, int in_game)
{
    unsigned list = !!in_game, mask = 1u << list, count = 0;
    for (int i = 0; i < ST_TRAX_COUNT; i++)
        if (t->entries[i].track < ST_TRAX_COUNT && (t->entries[i].mode & mask)) count++;
    if (!count) return -1;
    /* Keep music independent of the simulation's random sequence. */
    unsigned pick = 0;
    if (t->random) {
        t->rng = t->rng * UINT32_C(1664525) + UINT32_C(1013904223);
        pick = t->rng % count;
    }
    for (int i = 0; i < ST_TRAX_COUNT; i++) {
        unsigned slot = t->random ? (unsigned)i : t->cursor[list]++ % ST_TRAX_COUNT;
        if (t->entries[slot].track < ST_TRAX_COUNT && (t->entries[slot].mode & mask)) {
            if (!pick--) return (int)t->entries[slot].track;
        }
    }
    return -1;
}
