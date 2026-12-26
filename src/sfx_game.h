/* Driving effects from installed banks, using the shared sample mixer. */
#ifndef OPENUG2_SFX_GAME_H
#define OPENUG2_SFX_GAME_H
#include <stdint.h>

typedef struct SfxGame SfxGame;
typedef struct SfgInput {
    float hit;       /* existing collision latch; .45 is its current ceiling */
    float master;    /* overall gain, clamped to 0..1; NaN mutes */
    float sfx_volume, tire_volume; /* category gains */
    float skid, road, speed; /* skid and road levels, and road speed in m/s */
    float skid_gain, road_gain;
    int gear;        /* positive forward gear; changes play one shift */
} SfgInput;

/* Loads and decodes on the caller's thread. NULL if no group decodes.
 * All operations must be serialized against render by the host. */
SfxGame *sfg_create(const char *dataroot, uint32_t out_rate);
void sfg_destroy(SfxGame *g);
enum { SFG_HAS_IMPACT = 1, SFG_HAS_SKID = 2, SFG_HAS_ROAD = 4, SFG_HAS_SHIFT = 8, SFG_HAS_SCRAPE = 16 };
unsigned sfg_groups(const SfxGame *g);
int sfg_clip_count(const SfxGame *g);
/* Caller serializes these against render. */
void sfg_scrape(SfxGame *g, float level, float gain);
int sfg_wall_class(float forward_normal_dot);
/* Classes: car side/end = 0/1, landing = 3, wall front/side = 4/5. */
int sfg_collision(SfxGame *g, int contact_class, float momentum);
void sfg_contacts_begin(SfxGame *g, float dt);
/* Returns -1 if unavailable, 0 if retained, 1 if scheduled. */
int sfg_contact(SfxGame *g, uint64_t key, int contact_class, float momentum);
/* Adds mono s16 output. No allocation, file access or locking. Nonpositive
 * sizes are no-ops. Zero master stops active voices and discards this hit. */
void sfg_render(SfxGame *g, const SfgInput *in, int16_t *out, int n);
#endif
