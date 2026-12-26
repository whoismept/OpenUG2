/* Collision one-shots from the installed bank, using the shared sample mixer. */
#ifndef OPENUG2_SFX_GAME_H
#define OPENUG2_SFX_GAME_H
#include <stdint.h>

typedef struct SfxGame SfxGame;
typedef struct SfgInput {
    float hit;       /* existing collision latch; .45 is its current ceiling */
    float master;    /* effects gain, clamped to 0..1; NaN mutes */
} SfgInput;

/* Loads and decodes on the caller's thread. NULL if no collision clip decodes.
 * All operations must be serialized against render by the host. */
SfxGame *sfg_create(const char *dataroot, uint32_t out_rate);
void sfg_destroy(SfxGame *g);
enum { SFG_HAS_IMPACT = 1 };
unsigned sfg_groups(const SfxGame *g);
int sfg_clip_count(const SfxGame *g);
/* Adds mono s16 output. No allocation, file access or locking. Nonpositive
 * sizes are no-ops. Zero master stops active voices and discards this hit. */
void sfg_render(SfxGame *g, const SfgInput *in, int16_t *out, int n);
#endif
