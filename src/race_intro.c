#include "race_intro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "asset_chunks.h"

static uint32_t race_intro_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

/* First payload of chunk `want` whose first word is `key` (any first word when key is 0). */
static const uint8_t *chunk_find(const uint8_t *d, size_t n, int depth, uint32_t want, uint32_t key,
                                 size_t *size_out) {
    if (depth > 32) return NULL;
    for (size_t at = 0; at + 8 <= n; ) {
        uint32_t tag = race_intro_u32(d+at), size = race_intro_u32(d+at+4);
        at += 8;
        if (size > n - at) return NULL;
        if (tag == want && size >= 4 && (!key || race_intro_u32(d+at) == key)) { *size_out = size; return d+at; }
        if (tag & 0x80000000u) {
            const uint8_t *p = chunk_find(d+at, size, depth+1, want, key, size_out);
            if (p) return p;
        }
        at += size;
    }
    return NULL;
}
static uint32_t scene_hash_name(const char *name) {
    uint32_t h = ~0u;
    for (const char *p = name; *p; p++) h = h*33u + (unsigned char)*p;
    return h;
}
static uint32_t scene_hash(int number) {
    char name[16];
    uint32_t h = ~0u;
    snprintf(name, sizeof name, "IntroNis%02d", number);
    for (const char *p = name; *p; p++) h = h*33u + (unsigned char)*p;
    return h;
}

int race_intro_select(RaceIntro *ri, const uint8_t *common, size_t size, int event_id, int type, int cars,
                      int slot1, unsigned seed) {
    size_t n = 0;
    const uint8_t *p = common ? chunk_find(common, size, 0, 0x00037070u, 0, &n) : NULL;
    if (!ri || !p || n < 0x37c || cars < 1 || cars > RACE_INTRO_CARS || slot1 < 1 || slot1 > RACE_INTRO_CARS) return 0;
    uint32_t count = race_intro_u32(p+0xc), masks = race_intro_u32(p+0x14);
    if (count > 16 || 0x2bc + 20*(size_t)count > n || masks > 4096 || 0x37c + 12*(size_t)masks > n) return 0;
    /* Per-event candidate mask at +0x37c. */
    int mask = -1;
    for (uint32_t j = 0; j < masks; j++) {
        const uint8_t *m = p + 0x37c + 12*j;
        if ((m[0] | m[1]<<8) == event_id) mask = m[2] | m[3]<<8;
    }
    int scene[16], track[16], found = 0;
    for (uint32_t k = 0; k < count; k++) {
        const uint8_t *r = p + 0x2bc + 20*k;
        if (mask >= 0 && !((mask >> k) & 1)) continue;
        if (!(r[5] & 0x40) || cars < r[6] || cars > r[7]) continue;
        int number = 0;
        for (int i = 1; i < 60 && !number; i++) if (scene_hash(i) == race_intro_u32(r)) number = i;
        if (!number) continue;
        if (r[8] != type) continue;
        scene[found] = number; track[found] = r[0x0b + slot1]; found++;
    }
    if (!found) return 0;
    ri->scene = scene[seed % found]; ri->track = track[seed % found];
    return 1;
}

int race_intro_timing(RaceIntro *ri, const uint8_t *scene, size_t size) {
    size_t n = 0;
    const uint8_t *p = ri && scene ? chunk_find(scene, size, 0, 0x00037030u, scene_hash(ri->scene), &n) : NULL;
    if (!p || n < 0x34) return 0;
    uint32_t a = race_intro_u32(p+0x28), b = race_intro_u32(p+0x2c), c = race_intro_u32(p+0x30);
    if (!c || c > b || b > a || a >= 18000 ||
        race_intro_u32(p+0x24) < 1 || race_intro_u32(p+0x24) > RACE_INTRO_CARS) return 0;
    ri->cars = (int)race_intro_u32(p+0x24);
    ri->a = (int)a; ri->b = (int)b; ri->c = (int)c;
    return 1;
}

typedef struct { int id, type; } EventType;
static int event_type_visit(const unsigned char *data, uint32_t tag, long beg, long end, void *context) {
    EventType *event = context;
    if (tag != 0x34201) return (tag >> 28) == 8;
    if ((end-beg) % 296) return 0;
    for (long at = beg; at < end; at += 296)
        if (race_intro_u32(data+at+140) == (uint32_t)event->id) event->type = data[at+0xf6];
    return 0;
}

int race_intro_load(RaceIntro *ri, const char *dataroot, const char *region, int event_id, int cars, int slot1,
                    unsigned seed, RaceIntroRead read_file) {
    char path[1024], name[16];
    long common_len = 0, scene_len = 0, camera_len = 0;
    if (!ri) return 0;
    memset(ri, 0, sizeof *ri);
    if (!dataroot || !region || !read_file) return 0;
    /* The event's authored type is independent of the host's race-kind enum. */
    snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", dataroot);
    long event_len = 0;
    unsigned char *events = read_file(path, &event_len);
    EventType event = {event_id, -1};
    if (events && event_len > 0 && !asset_chunks_walk(events, 0, event_len, event_type_visit, &event)) event.type = -1;
    int type = event.type;
    free(events);
    if (type < 0) return 0;
    snprintf(path, sizeof path, "%s/GLOBAL/InGameCommon.bun", dataroot);
    unsigned char *common = read_file(path, &common_len);
    int ok = common && common_len > 0 &&
        race_intro_select(ri, common, (size_t)common_len, event_id, type, cars, slot1, seed);
    free(common);
    if (!ok) return 0;
    snprintf(name, sizeof name, "IntroNis%02d", ri->scene);
    snprintf(path, sizeof path, "%s/NIS/Scene_%s_BundleB.bun", dataroot, name);
    unsigned char *scene = read_file(path, &scene_len);
    snprintf(path, sizeof path, "%s/GLOBAL/InGameRace.bun", dataroot);
    unsigned char *camera = read_file(path, &camera_len);
    ok = scene && camera && scene_len > 0 && camera_len > 0 &&
        race_intro_timing(ri, scene, (size_t)scene_len) &&
        nis_scene_camera_load_track(&ri->camera, name, camera, (size_t)camera_len, scene, (size_t)scene_len,
                                    ri->track);
    if (ok)
        while (ri->npath < ri->cars && ri->npath < RACE_INTRO_CARS &&
               nis_car_path_load(&ri->path[ri->npath], scene, (size_t)scene_len, ri->npath+1))
            ri->npath++;
    free(scene); free(camera);
    ok = ok && ri->cars >= cars && ri->npath == ri->cars;
    snprintf(path, sizeof path, "%s/TRACKS/ROUTES%s/TrackPosMarkersAll.bin", dataroot, region);
    long marker_len = 0;
    unsigned char *markers = ok ? read_file(path, &marker_len) : NULL;
    ok = markers && marker_len > 0 && race_intro_marker(markers, (size_t)marker_len, 0, event_id, &ri->anchor);
    free(markers);
    ri->ready = ok;
    return ok;
}

void race_intro_start(RaceIntro *ri) {
    ri->tick = 0;
    ri->running = ri->ready;
}
void race_intro_skip(RaceIntro *ri) { ri->tick = 2*ri->c; ri->running = 0; }
int race_intro_step(RaceIntro *ri) {
    if (!race_intro_cinematic(ri)) return 0;
    if (++ri->tick >= 2*ri->c) ri->running = 0;
    return 1;
}
int race_intro_cinematic(const RaceIntro *ri) {
    return ri->ready && ri->running && ri->tick < 2*ri->c;
}

int race_intro_retain(RaceIntro *ri, int eligible) {
    if (!eligible) ri->running = 0;
    return race_intro_cinematic(ri);
}

int race_intro_marker(const uint8_t *d, size_t n, int depth, int event_id, NisAnchor *out) {
    if (!d || !out || depth > 16) return 0;
    for (size_t at = 0; at + 8 <= n;) {
        uint32_t tag = race_intro_u32(d+at), size = race_intro_u32(d+at+4);
        at += 8;
        if (size > n-at) return 0;
        if (tag == 0x34146) {
            for (size_t off = 8; off + 48 <= size; off += 48) {
                const uint8_t *r = d+at+off;
                if (race_intro_u32(r+8) != scene_hash_name("ForwardStartLine") ||
                    race_intro_u32(r+36) != (uint32_t)event_id) continue;
                float pos[3];
                for (int k = 0; k < 3; k++) {
                    uint32_t bits = race_intro_u32(r+16+4*k);
                    memcpy(&pos[k], &bits, sizeof bits);
                }
                if (!isfinite(pos[0]) || !isfinite(pos[1]) || !isfinite(pos[2]) ||
                    fabsf(pos[0]) > 1000000 || fabsf(pos[1]) > 1000000 || fabsf(pos[2]) > 1000000) continue;
                memcpy(out->pos, pos, sizeof pos);
                out->yaw = (float)(r[32] | r[33]<<8) * (6.28318530718f/65536.0f);
                return 1;
            }
        } else if ((tag & 0x80000000u) && race_intro_marker(d+at, size, depth+1, event_id, out)) return 1;
        at += size;
    }
    return 0;
}
void race_intro_present(const RaceIntro *ri, int slot, float tick, float pos[3], float *heading) {
    if (!race_intro_cinematic(ri)) return;
    /* Fractional rendering does not advance the simulation clock. */
    float a[3], b[3], ha, hb;
    if (slot < 0 || slot >= ri->npath) return;
    int t = (int)tick;
    nis_car_path_sample(&ri->path[slot], t, a, &ha);
    nis_car_path_sample(&ri->path[slot], t+1, b, &hb);
    float u = tick-t, c = cosf(ri->anchor.yaw), s = sinf(ri->anchor.yaw);
    for (int k = 0; k < 3; k++) a[k] += (b[k]-a[k])*u;
    float d = remainderf(hb-ha, 6.28318530718f);
    pos[0] = ri->anchor.pos[0]+c*a[0]-s*a[1];
    pos[1] = ri->anchor.pos[1]+s*a[0]+c*a[1];
    pos[2] = ri->anchor.pos[2];
    *heading = ri->anchor.yaw+ha+d*u;
}

int race_intro_grid_slot(const float (*grid)[3], int count, const float pos[3]) {
    int slot = -1; float best = INFINITY;
    for (int i = 0; i < count; i++) {
        float d = hypotf(grid[i][0]-pos[0], grid[i][1]-pos[1]);
        if (d < best) { best = d; slot = i; }
    }
    return slot;
}
