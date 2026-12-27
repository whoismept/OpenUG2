/* Data-driven exhaust particles. No game assets or record values are embedded. */
#ifndef NITRO_FLAME_H
#define NITRO_FLAME_H
#include <stdint.h>
enum { NITRO_FLAME_EMITTERS = 4, NITRO_FLAME_LIVE = 1024 };
typedef struct { float c[3], ax[3], ay[3], uv[4]; unsigned char rgba[4]; } NitroFlameSprite;
/* Host interpretation: degrees, metres and seconds. */
typedef struct {
    uint8_t cols, rows;         /* +0x19, +0x1a: atlas dimensions, decoded from power-of-two exponents */
    uint8_t random_frame;       /* +0x1c: start on a random atlas frame, else on frame 0 */
    float rate, rate_var;       /* +0x34: particles per emitter time unit; +0x38, +0x40, +0x48: part of the value that varies */
    float life, life_var;       /* +0x3c */
    float speed, speed_var;     /* +0x44 */
    float cone;                 /* +0x50: range of the start direction */
    float center[3], extent[3]; /* +0x60, +0x70: start box in the placement's axes */
    float rgba[4][4];           /* +0x100: cubic coefficients, highest power first; [power][channel] */
    float size[4];              /* +0x140: width cubic, coefficients 16 bytes apart */
} NitroFlameDef;

typedef struct {
    float p[3], v[3];
    float left, life;           /* remaining and initial seconds */
    uint8_t frame;
} FlameParticle;

typedef struct { float pos[3], axis[3][3]; } FlamePlacement;

/* What faces the camera: right, up and forward are unit vectors. */
typedef struct {
    float pos[3], right[3], up[3], forward[3];
} FlameView;


typedef struct {
    NitroFlameDef def;
    float axis[3][3];
    char texture[49];
} NitroFlameEmitter;
typedef struct { int count; NitroFlameEmitter emitter[NITRO_FLAME_EMITTERS]; } NitroFlame;
typedef struct {
    float wait[NITRO_FLAME_EMITTERS][2];
    uint32_t rng;
    int count;
    struct { FlameParticle particle; uint8_t emitter; } live[NITRO_FLAME_LIVE];
} NitroFlameState;
/* Whole GLOBALB bundle; malformed or unavailable records yield no effect. */
int nitro_flame_read(NitroFlame *out, const unsigned char *data, long len);
/* One simulation tick. Model and mounts are in car/body axes.
 * Host density: 60 emitter time units per simulation second.
 * Mounts with have=0 are skipped. Existing particles finish after release. */
void nitro_flame_step(NitroFlameState *state, const NitroFlame *effect,
    const float tip[2][3], const uint8_t have[2], const float model[16],
    int active, float dt);
int nitro_flame_sprites(const NitroFlameState *state, const NitroFlame *effect,
    int emitter, const FlameView *view, NitroFlameSprite *out);
#endif
