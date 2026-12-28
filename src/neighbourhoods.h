/* The city's neighbourhoods: the zones of kind 17 in the free-roam path file, and which one the car has just driven into.
   Pure; tools/neighbourhoods_test.c drives it. PROVENANCE[HUD-19]. */
#ifndef OPENUG2_NEIGHBOURHOODS_H
#define OPENUG2_NEIGHBOURHOODS_H
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "asset_chunks.h"

#define NEIGHBOURHOODS 13
#define NEIGHBOURHOOD_POINTS 16
#define NEIGHBOURHOOD_TICKS 30   /* choice: this long inside before it counts, so a border is not announced twice */
typedef struct { int name, points; float box[4], xy[NEIGHBOURHOOD_POINTS][2]; } Neighbourhood;
typedef struct { Neighbourhood zone[NEIGHBOURHOODS]; int n, at, next, ticks, parsed; } Neighbourhoods;   /* at, next: zone + 1, 0 none */

/* A zone's code is the hash of the name after NEIGHBOURHOOD_. One zone has none, and one name is left for it. */
static const char *const neighbourhood_name[NEIGHBOURHOODS] = {
    "EL_NORTE", "JACKSON_HEIGHTS", "PIGEON_PARK", "BEACON_HILL_EAST", "BEACON_HILL_WEST", "HOTELS", "FINANCE", "FORT_UNION",
    "SOUTH_MARKET", "STADIUM", "AIRPORT", "COAL_HARBOUR_EAST", "COAL_HARBOUR_WEST" };
static inline uint32_t neighbourhood_hash(const char *s) { uint32_t h = 0xffffffffu; while (*s) h = h * 33u + (unsigned char)*s++; return h; }

static int neighbourhood_chunk(const unsigned char *d, uint32_t tag, long beg, long end, void *ctx) {
    Neighbourhoods *z = ctx;
    if (tag != 0x3414au) return (tag >> 28) == 8;
    if (z->parsed) return 0;
    z->parsed = 1;
    for (long at = beg; end - at >= 68;) {   /* kind, place, box at 32, code at 48, points and size at 64 */
        uint32_t kind, code; uint16_t points, size;
        memcpy(&kind, d + at, 4); memcpy(&code, d + at + 48, 4); memcpy(&points, d + at + 64, 2); memcpy(&size, d + at + 66, 2);
        if (size < 68 || size > end - at) break;
        if (kind == 17 && z->n < NEIGHBOURHOODS && points >= 3 && points <= NEIGHBOURHOOD_POINTS && 68 + 8 * points <= size) {
            Neighbourhood n = { .name = -1, .points = points }; int ok = 1;
            memcpy(n.box, d + at + 32, sizeof n.box); memcpy(n.xy, d + at + 68, 8u * points);
            for (int i = 0; i < 4; i++) ok &= isfinite(n.box[i]) != 0;
            for (int i = 0; i < points; i++) ok &= isfinite(n.xy[i][0]) && isfinite(n.xy[i][1]);
            if (!code) n.name = 0;
            else for (int i = 1; i < NEIGHBOURHOODS; i++) if (neighbourhood_hash(neighbourhood_name[i]) == code) n.name = i;
            if (ok && n.name >= 0) z->zone[z->n++] = n;
        }
        at += size;
    }
    return 0;
}
static inline int neighbourhoods_parse(Neighbourhoods *z, const unsigned char *data, long len) {
    memset(z, 0, sizeof *z);
    if (data && len > 0) asset_chunks_walk(data, 0, len, neighbourhood_chunk, z);
    return z->n;
}
static inline int neighbourhood_contains(const Neighbourhood *z, float x, float y) {
    if (!(x >= z->box[0] && y >= z->box[1] && x <= z->box[2] && y <= z->box[3])) return 0;
    int inside = 0;
    for (int a = 0, b = z->points - 1; a < z->points; b = a++)
        if ((z->xy[a][1] > y) != (z->xy[b][1] > y) &&
            x < (z->xy[b][0] - z->xy[a][0]) * (y - z->xy[a][1]) / (z->xy[b][1] - z->xy[a][1]) + z->xy[a][0]) inside = !inside;
    return inside;
}
/* One tick of driving about. The name's index when the car has come into another neighbourhood, else -1; the one it starts
 * in goes without saying, and between two the last one stays. */
static inline int neighbourhoods_step(Neighbourhoods *z, float x, float y) {
    int in = 0;
    if (z->at && neighbourhood_contains(&z->zone[z->at - 1], x, y)) in = z->at;
    for (int i = 0; !in && i < z->n; i++) if (neighbourhood_contains(&z->zone[i], x, y)) in = i + 1;
    if (!in || in == z->at) { z->next = z->ticks = 0; return -1; }
    if (!z->at) { z->at = in; return -1; }
    if (in != z->next) { z->next = in; z->ticks = 0; }
    if (++z->ticks < NEIGHBOURHOOD_TICKS) return -1;
    z->at = in; z->next = z->ticks = 0;
    return z->zone[in - 1].name;
}
static inline void neighbourhoods_leave(Neighbourhoods *z) { z->at = z->next = z->ticks = 0; }
#endif
