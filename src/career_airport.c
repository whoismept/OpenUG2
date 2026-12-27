#include "career_airport.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float rdf(const unsigned char *p)
{
    uint32_t bits = rd32(p);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

int career_airport_marker(const unsigned char *data, size_t size, float pose[4])
{
    const unsigned char *name = (const unsigned char *)"ForwardStartingPosition";
    uint32_t hash = ~0u;
    size_t off = 0;
    if (!data || !pose) return 0;
    while (*name) hash = hash * 33u + *name++;
    while (off <= size && size - off >= 8) {
        uint32_t tag = rd32(data + off), len = rd32(data + off + 4);
        off += 8;
        if (len > size - off) return 0;
        if (tag == 0x34146u) {
            size_t end = off + len;
            if (len < 8) return 0;
            for (size_t p = off + 8; p <= end && end - p >= 48; p += 48) {
                const unsigned char *r = data + p;
                if (rd32(r + 8) == hash && rd32(r + 12) == 0) {
                    float candidate[4] = {rdf(r + 16), rdf(r + 20), rdf(r + 24),
                        (float)((unsigned)r[32] | (unsigned)r[33] << 8) * (6.2831853f / 65536.0f)};
                    if (!isfinite(candidate[0]) || !isfinite(candidate[1]) || !isfinite(candidate[2])) continue;
                    memcpy(pose, candidate, sizeof candidate);
                    return 1;
                }
            }
            return 0;
        }
        off += len;
    }
    return 0;
}

int career_airport_load(CareerAirport *airport, const char *root, CareerAirportRead read_file)
{
    static const char *const paths[] = {"GLOBAL/InGameFreeRoam.bun",
        "NIS/Scene_CareerNis1_BundleB.bun", "TRACKS/ROUTESL4RA/TrackPosMarkersFreeRoam.bin"};
    unsigned char *data[3] = {NULL, NULL, NULL};
    long length[3] = {0, 0, 0};
    CareerAirport result = {0};
    char path[1024];
    int ok = 0;
    if (!airport) return 0;
    memset(airport, 0, sizeof *airport);
    if (!root || !read_file) return 0;
    for (int i = 0; i < 3; i++) {
        int n = snprintf(path, sizeof path, "%s/%s", root, paths[i]);
        if (n < 0 || (size_t)n >= sizeof path || !(data[i] = read_file(path, &length[i])) || length[i] <= 0)
            goto done;
    }
    if (nis_scene_camera_load_track(&result.camera, "CareerNis1", data[0], (size_t)length[0],
                                    data[1], (size_t)length[1], 0) && !result.camera.local &&
        career_airport_marker(data[2], (size_t)length[2], result.pose)) {
        result.waiting = 1;
        *airport = result;
        ok = 1;
    }
done:
    for (int i = 0; i < 3; i++) free(data[i]);
    return ok;
}

void career_airport_start(CareerAirport *airport)
{
    if (airport && airport->waiting) {
        airport->waiting = 0;
        airport->active = 1;
        airport->tick = 0;
    }
}

void career_airport_skip(CareerAirport *airport)
{
    if (airport) airport->waiting = airport->active = 0;
}

void career_airport_step(CareerAirport *airport, int ticks)
{
    if (!airport || !airport->active || ticks <= 0) return;
    if (ticks >= airport->camera.ticks - airport->tick) career_airport_skip(airport);
    else airport->tick += ticks;
}
