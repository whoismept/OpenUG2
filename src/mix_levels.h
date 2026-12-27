/* Static driving-bus levels and road-noise curve. */
#ifndef OPENUG2_MIX_LEVELS_H
#define OPENUG2_MIX_LEVELS_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>

static inline uint32_t mix_u32(const unsigned char *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
/* Section `slot` of car map `map`: its item list, the item count, and the words left in the file. */
static inline const unsigned char *mix_section(const unsigned char *d, size_t n, unsigned map, unsigned slot,
                                               uint32_t *items, size_t *words) {
    if (!d || !items || !words || map > 1 || slot >= 8 || n < 0x34) return NULL;
    size_t base = mix_u32(d + 0x10 + 4 * map);
    if (base > n || n - base < 32 || (mix_u32(d + base) & 0xffff) != map) return NULL;
    size_t at = mix_u32(d + base + 4 * slot);
    if (at > n - base || n - base - at < 16) return NULL;
    *items = mix_u32(d + base + at); *words = (n - base - at - 16) / 4;
    return d + base + at + 16;
}

typedef struct { int loaded; float music, skid, road; } MixLevels;   /* linear, engine = 1 */
/* Without the file: the project's own round values. */
#define MIX_LEVELS_BUILTIN {0, .65f, .60f, .40f}

/* Static level in dB of output `out` of map `map`: its own item plus the buses it refers to. */
static inline int mix_output_db(const unsigned char *d, size_t n, unsigned map, unsigned out, float *db) {
    uint32_t items, buses = 0; size_t left, bleft = 0;
    const unsigned char *p = mix_section(d, n, map, 4, &items, &left);
    for (uint32_t i = 0; p && i < items; i++) {
        if (left < 3) return 0;
        uint32_t id = mix_u32(p), refs = id >> 16 & 0xff, words = 3 + refs;
        if (id >> 28 != 0xc || words > left) return 0;
        if ((id & 0xff) != out) { p += words * 4; left -= words; continue; }
        float sum = -(float)(mix_u32(p + 4) >> 16) / 100;
        for (uint32_t r = 0; r < refs; r++) {
            uint32_t ref = mix_u32(p + 12 + 4 * r);
            if (ref >> 28 != 3) continue;           /* the others are modifiers and distance laws */
            if ((ref >> 16 & 0xff) != map) return 0;
            const unsigned char *b = mix_section(d, n, map, 3, &buses, &bleft);
            int found = 0;
            for (uint32_t k = 0; b && k < buses; k++) {
                if (bleft < 2) return 0;
                uint32_t bid = mix_u32(b), bw = 2 + (bid >> 16 & 0xff);
                if (bid >> 28 != 0xd || bw > bleft) return 0;
                if ((bid & 0xff) == (ref & 0xff)) { sum -= (float)(mix_u32(b + 4) >> 16) / 100; found = 1; break; }
                b += bw * 4; bleft -= bw;
            }
            if (!found) return 0;
        }
        *db = sum;
        return sum >= -100 && sum <= 0;
    }
    return 0;
}
/* Power sum of the first two voices (left and right tyres) of an output, relative to one voice at 0 dB. */
static inline int mix_pair_gain(const unsigned char *d, size_t n, unsigned map, unsigned out, float *gain) {
    if (!d || !gain || map > 1 || n < 0x34) return 0;
    size_t base = mix_u32(d + 0x10 + 4 * map);
    if (base > n || n - base < 32 || (mix_u32(d + base) & 0xffff) != map) return 0;
    size_t at = mix_u32(d + base + 4 * 5);
    if (at > n - base) return 0;
    const unsigned char *p = d + base + at; size_t left = (n - base - at) / 4;
    while (left > 0) {
        uint32_t id = mix_u32(p), count = id & 15;
        if (id >> 28 != 0xe || (id >> 16 & 0xff) != map || count + 1 > left) return 0;
        if ((id >> 8 & 15) == out) {
            float power = 0;
            for (uint32_t k = 0; k < count && k < 2; k++)
                power += powf(10, (float)(int16_t)(mix_u32(p + 4 + 4 * k) & 0xffff) / 1000);
            *gain = sqrtf(power);
            return count >= 2 && *gain <= 2;
        }
        p += 4 * (count + 1); left -= count + 1;
    }
    return 0;
}
/* Keeps *out when anything is missing or out of shape. Map 0 = globals (output 1: music in the game),
 * map 1 = the player's car (0 engine, 6 skids, 7 road noise). */
static inline int mix_levels_parse(const unsigned char *d, size_t n, MixLevels *out) {
    float engine, music, skid, road, skids, roads;
    if (!out || !mix_output_db(d, n, 1, 0, &engine) || !mix_output_db(d, n, 0, 1, &music) ||
        !mix_output_db(d, n, 1, 6, &skid) || !mix_output_db(d, n, 1, 7, &road) ||
        !mix_pair_gain(d, n, 1, 6, &skids) || !mix_pair_gain(d, n, 1, 7, &roads)) return 0;
    out->music = powf(10, (music - engine) / 20);
    out->skid = skids * powf(10, (skid - engine) / 20);
    out->road = roads * powf(10, (road - engine) / 20);
    out->loaded = 1;
    return 1;
}

/* Tyre noise 0..1 for each side of the car, learned from the original program's behaviour.
 * A sliding wheel reports its slip and side speeds, a gripping one no slip and its side speed. Three things are heard:
 *  - wheelspin: the slip sum when it is positive;
 *  - side speed, only on a side whose tyres drag (slip sum negative), half of the sideways sound;
 *  - a tyre close to its limit: its grip use above a threshold, held for a moment. It counts by how far the
 *    car's acceleration points sideways and by the body slip angle (the other half of the sideways sound),
 *    or, with a pedal down, by how far it points backwards (braking). Both rise slowly.
 * The limits are this project's round values.
 * Wheels: 0 front left, 1 front right, 2 rear, 3 rear, sides {0,3} and {1,2}. */
typedef struct { int contact, gripping; float spin, side, use; } TyreSlip;   /* m/s; use 0..1 of the grip */
typedef struct { float speed, angle, lateral, braking, pedal; } TyreBody;    /* m/s, rad, shares 0..1 of the acceleration */
typedef struct { float level, held[2], corner[2], brake[2]; } TyreNoise;
static inline float tyre_unit(float v) { return v > 0 ? fminf(1, v) : 0; }    /* also NaN -> 0 */
static inline float tyre_toward(float v, float to, float up, float down) { return fminf(v + up, fmaxf(v - down, to)); }
/* One 60 Hz update. */
static inline float tyre_noise_step(TyreNoise *n, const TyreSlip w[4], const TyreBody *b) {
    static const int side[2][2] = {{0, 3}, {1, 2}};
    float level = 0;
    for (int s = 0; s < 2; s++) {
        float spin = 0, slide = 0, use = 0;
        for (int k = 0; k < 2; k++) {
            const TyreSlip *t = &w[side[s][k]];
            if (!t->contact) continue;
            if (!t->gripping) spin += t->spin;
            slide += t->side; use = fmaxf(use, tyre_unit(t->use));
        }
        float spinning = spin > 0 ? tyre_unit((1.25f * spin - .5f) / 11) : 0;
        float dragging = spin < 0 ? tyre_unit((1.25f * fabsf(slide) - .5f) / 11) : 0;
        n->held[s] = use > .55f && fabsf(b->speed) > .5f ? n->held[s] + 1 / 60.f : 0;
        float near_limit = n->held[s] > .13f ? tyre_unit((use - .55f) / .45f) : 0;
        float sideways = .6f * tyre_unit(b->lateral) + .4f * tyre_unit((fabsf(b->angle) - .1f) / .4f);
        n->corner[s] = tyre_toward(n->corner[s], near_limit * sideways, .02f, .045f);
        n->brake[s] = tyre_toward(n->brake[s], b->pedal > .1f ? near_limit * tyre_unit(b->braking) : 0, .035f, .04f);
        level += .5f * fmaxf(spinning, fmaxf(.5f * (dragging + n->corner[s]), .65f * n->brake[s]));
    }
    n->level += (level - n->level) * .33f;
    if (n->level < .001f) n->level = 0;
    return n->level;
}
static inline float road_noise_level(float mps) {
    static const float mph[5] = {0, 60, 100, 150, 175}, level[5] = {0, .85f, 1, .75f, .55f};
    float v = fabsf(mps) * 2.237f;
    for (int k = 1; k < 5; k++)
        if (v < mph[k]) return .75f * (level[k-1] + (level[k] - level[k-1]) * (v - mph[k-1]) / (mph[k] - mph[k-1]));
    return v >= mph[4] ? .75f * level[4] : 0;
}
#endif
