#include "race_intro.h"
#include <stdio.h>
#include <ctype.h>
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

int race_intro_select_players(RaceIntro *ri, const uint8_t *common, size_t size, int event_id, int type, int cars,
                              const RaceIntroContext *ctx, unsigned seed) {
    size_t n = 0;
    const uint8_t *p = common ? chunk_find(common, size, 0, 0x00037070u, 0, &n) : NULL;
    if (!ri || !p || !ctx || n < 0x2bc || !ctx->slots || (ctx->slots >> RACE_INTRO_CARS) ||
        ctx->primary_slot < 1 || ctx->primary_slot > RACE_INTRO_CARS || ctx->views < 1 || ctx->views > 2) return 0;
    size_t mask_offset = ctx->alternate_masks ? 0x91c : 0x37c;
    uint32_t count = race_intro_u32(p), masks = race_intro_u32(p+(ctx->alternate_masks ? 0x18 : 0x14));
    if (count > 48 || 0x1c + 12*(size_t)count > n || masks > 4096 ||
        mask_offset + 12*(size_t)masks > n) return 0;
    uint64_t mask = UINT64_MAX;
    for (uint32_t j = 0; j < masks; j++) {
        const uint8_t *m = p + mask_offset + 12*j;
        if ((m[0] | m[1]<<8) == event_id) {
            mask = (uint64_t)race_intro_u32(m+4) | (uint64_t)(m[8] | m[9]<<8)<<32;
            break;
        }
    }
    int scene[48], track[48], found = 0;
    for (uint32_t k = 0; k < count; k++) {
        const uint8_t *r = p + 0x1c + 12*k;
        if (!(mask & ((uint64_t)1 << k)) || !(r[5] & 0x40) ||
            (r[5] & ctx->slots) != ctx->slots || cars < r[6] || cars > r[7]) continue;
        int number = 0;
        for (int i = 1; i < 60 && !number; i++) if (scene_hash(i) == race_intro_u32(r)) number = i;
        if (!number) continue;
        if (r[8] != type && !(type == 3 && r[8] == 2 && cars <= 2 && number == 13 && r[4] == 0) &&
            !(ctx->views == 2 && type == 1 && r[8] == 2)) continue;
        if (number == 15 && ctx->primary_slot == 2 && ctx->hydraulics_level <= 1) continue;
        if (ctx->suv_event && number != 8 && number != 12) continue;
        if (ctx->views == 2 && !((number == 12 && r[4] == 2) ||
                              (number == 13 && (r[4] == 0 || r[4] == 2)))) continue;
        scene[found] = number; track[found] = r[4]; found++;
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

int race_intro_flash_parse(RaceIntro *ri, const char *text, size_t size) {
    if (!ri || !text || !size) return 0;
    ri->nflash = 0;
    for (size_t at = 0; at < size;) {
        size_t end = at;
        while (end < size && text[end] != '\n') {
            if (!text[end]) return 0;
            end++;
        }
        size_t len = end - at;
        if (len >= 512) return 0;
        char line[512], tag[32], kind[64], flag[32], value[32], frame[32];
        memcpy(line, text + at, len); line[len] = 0;
        char *first = line;
        while (isspace((unsigned char)*first)) first++;
        if (!*first || (first[0] == '/' && first[1] == '/')) { at = end < size ? end + 1 : end; continue; }
        int n = sscanf(first, "%31s %31s %63s %31s %31s", tag, frame, kind, flag, value);
        if (n < 3 || strcmp(tag, "EVENT:")) return 0;
        char *tail;
        float f = strtof(frame, &tail);
        if (tail == frame || (*tail && strcmp(tail, "f")) || !isfinite(f) || f < 0 || f >= 18000) return 0;
        if (!strcmp(kind, "SCREEN_FLASH")) {
            if (n < 5) return 0;
            char *valtail;
            float v = strtof(value, &valtail);
            if (strcmp(flag, "1") || valtail == value || (*valtail && strcmp(valtail, "f")) ||
                !isfinite(v) || ri->nflash >= RACE_INTRO_FLASHES) return 0;
            int i = ri->nflash++;
            ri->flash_tick[i] = (int)(f * 2); ri->flash_on[i] = v > 0;
        }
        at = end < size ? end + 1 : end;
    }
    return 1;
}

float race_intro_flash(const RaceIntro *ri, int tick) {
    static const float gain[6] = {1, 1, 1, .7f, .3f, .1f};
    if (!ri || tick < 0) return 0;
    int latest = -1, enabled = 0;
    for (int i = 0; i < ri->nflash; i++)
        if (ri->flash_tick[i] <= tick && ri->flash_tick[i] >= latest) {
            latest = ri->flash_tick[i]; enabled = ri->flash_on[i];
        }
    int elapsed = tick - latest;
    return enabled && elapsed < 6 ? gain[elapsed] * (255.0f / 128.0f - 1) : 0;
}

static int scene_has_actors(const uint8_t *d, size_t n, int depth) {
    for (size_t at = 0; at + 8 <= n;) {
        uint32_t tag = race_intro_u32(d+at), size = race_intro_u32(d+at+4);
        at += 8;
        if (size > n-at) return -1;
        if (tag == 0x00037040u) return 1;
        if (tag == 0x80037020u && depth < 4) {
            int found = scene_has_actors(d+at, size, depth+1);
            if (found) return found;
        }
        at += size;
    }
    return 0;
}


static int race_intro_marker_way(const uint8_t *d, size_t n, int depth, int event_id, int reverse, NisAnchor *out);

static int race_intro_load_selected(RaceIntro *ri, const char *root, const char *region, int event_id,
                                    int cars, int opening, int reverse, RaceIntroRead read_file, RaceIntroValidate validate) {
    char path[1024], name[16];
    long scene_len = 0, camera_len = 0;
    snprintf(name, sizeof name, "IntroNis%02d", ri->scene);
    snprintf(path, sizeof path, "%s/NIS/Scene_%s_BundleB.bun", root, name);
    unsigned char *scene = read_file(path, &scene_len);
    snprintf(path, sizeof path, "%s/GLOBAL/InGameRace.bun", root);
    unsigned char *camera = read_file(path, &camera_len);
    int ok = scene && camera && scene_len > 0 && camera_len > 0 &&
        race_intro_timing(ri, scene, (size_t)scene_len) &&
        nis_scene_camera_load_track(&ri->camera, name, camera, (size_t)camera_len, scene, (size_t)scene_len,
                                    ri->track);
    if (ok && opening) {
        int actors = scene_has_actors(scene, (size_t)scene_len, 0);
        if (actors < 0 || (actors && (!validate || !validate(scene, (size_t)scene_len)))) ok = 0;
    }
    if (ok)
        while (ri->npath < ri->cars && ri->npath < RACE_INTRO_CARS &&
               nis_car_path_load(&ri->path[ri->npath], scene, (size_t)scene_len, ri->npath+1)) ri->npath++;
    free(scene); free(camera);
    ok = ok && ri->cars >= cars && ri->npath == ri->cars;
    if (ok) {
        long length = 0;
        snprintf(path, sizeof path, "%s/NIS/Scene_%s_EvtTrk.txt", root, name);
        unsigned char *events = read_file(path, &length);
        intro_hyd_parse(&ri->hydraulics, (const char *)events, length > 0 ? (size_t)length : 0);
        intro_fx_parse(&ri->effects, (const char *)events, length > 0 ? (size_t)length : 0);
        int parsed = events && length > 0 && race_intro_flash_parse(ri, (const char *)events, (size_t)length);
        if (opening && events && length > 0 && !parsed) ok = 0;
        if (!parsed) ri->nflash = 0;
        free(events);
    }
    snprintf(path, sizeof path, "%s/TRACKS/ROUTES%s/TrackPosMarkersAll.bin", root, region);
    long marker_len = 0;
    unsigned char *markers = ok ? read_file(path, &marker_len) : NULL;
    ok = markers && marker_len > 0 && race_intro_marker_way(markers, (size_t)marker_len, 0, event_id, reverse, &ri->anchor);
    free(markers);
    ri->ready = ok;
    return ok;
}

int race_intro_load_context(RaceIntro *ri, const char *dataroot, const char *region, int event_id, int cars, int slot1,
                            unsigned seed, RaceIntroRead read_file, const RaceIntroContext *ctx,
                            RaceIntroValidate validate) {
    char path[1024];
    if (!ri) return 0;
    memset(ri, 0, sizeof *ri);
    if (!dataroot || !region || !read_file) return 0;
    snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", dataroot);
    long event_len = 0;
    unsigned char *events = read_file(path, &event_len);
    EventType event = {event_id, -1};
    if (events && event_len > 0 && !asset_chunks_walk(events, 0, event_len, event_type_visit, &event)) event.type = -1;
    free(events);
    if (event.type < 0) return 0;
    snprintf(path, sizeof path, "%s/GLOBAL/InGameCommon.bun", dataroot);
    long common_len = 0;
    unsigned char *common = read_file(path, &common_len);
    if (!common || common_len <= 0) { free(common); return 0; }
    int ok = ctx && race_intro_select_players(ri, common, (size_t)common_len, event_id, event.type, cars, ctx, seed) &&
        race_intro_load_selected(ri, dataroot, region, event_id, cars, 1, ctx->alternate_masks, read_file, validate);
    if (!ok) {
        memset(ri, 0, sizeof *ri);
        ok = race_intro_select(ri, common, (size_t)common_len, event_id, event.type, cars, slot1, seed) &&
            race_intro_load_selected(ri, dataroot, region, event_id, cars, 0, 0, read_file, NULL);
    }
    free(common);
    if (!ok) memset(ri, 0, sizeof *ri);
    return ok;
}

int race_intro_load(RaceIntro *ri, const char *root, const char *region, int event_id, int cars, int slot1,
                    unsigned seed, RaceIntroRead read_file) {
    return race_intro_load_context(ri, root, region, event_id, cars, slot1, seed, read_file, NULL, NULL);
}

void race_intro_start(RaceIntro *ri) {
    ri->tick = 0;
    ri->flash_tail = 0;
    memset(ri->travel, 0, sizeof ri->travel);
    memset(ri->step, 0, sizeof ri->step);
    ri->running = ri->ready;
}
void race_intro_skip(RaceIntro *ri) { ri->tick = 2*ri->c; ri->running = 0; ri->flash_tail = 0; }
int race_intro_step(RaceIntro *ri) {
    if (!race_intro_cinematic(ri)) {
        if (ri->flash_tail > 0) { ri->tick++; ri->flash_tail--; }
        return 0;
    }
    /* The grid and gearbox stay still while the intro moves each car.
     * Project signed displacement onto its forward axis once per 60 Hz
     * tick. Local space cancels the scene's common rotation and offset. */
    for (int i=0; i<ri->npath && i<RACE_INTRO_CARS; i++) {
        float a[3], b[3], ha, hb;
        nis_car_path_sample(&ri->path[i], ri->tick, a, &ha);
        nis_car_path_sample(&ri->path[i], ri->tick+1, b, &hb);
        float ds = (b[0]-a[0])*cosf(hb) + (b[1]-a[1])*sinf(hb);
        ri->step[i] = isfinite(ds) && fabsf(ds)*60 >= .1f ? ds : 0;
        ri->travel[i] += ri->step[i];
    }
    if (++ri->tick >= 2*ri->c) { ri->running = 0; ri->flash_tail = 6; }
    return 1;
}
float race_intro_wheel_angle(const RaceIntro *ri, int slot, float alpha, float radius) {
    if (!ri || !race_intro_cinematic(ri) || slot<0 || slot>=ri->npath || slot>=RACE_INTRO_CARS ||
        ri->path[slot].nkeys<1 || !isfinite(alpha) || alpha<0 || alpha>1 || !isfinite(radius) || radius<=0) return 0;
    float angle = (ri->travel[slot] - (1-alpha)*ri->step[slot]) / radius;
    return isfinite(angle) ? fmodf(angle, 6.28318530718f) : 0;
}

int race_intro_cinematic(const RaceIntro *ri) {
    return ri->ready && ri->running && ri->tick < 2*ri->c;
}

int race_intro_retain(RaceIntro *ri, int eligible) {
    if (!eligible) { ri->running = 0; ri->flash_tail = 0; }
    return race_intro_cinematic(ri);
}

static int race_intro_marker_way(const uint8_t *d, size_t n, int depth, int event_id, int reverse, NisAnchor *out) {
    if (!d || !out || depth > 16) return 0;
    for (size_t at = 0; at + 8 <= n;) {
        uint32_t tag = race_intro_u32(d+at), size = race_intro_u32(d+at+4);
        at += 8;
        if (size > n-at) return 0;
        if (tag == 0x34146) {
            for (size_t off = 8; off + 48 <= size; off += 48) {
                const uint8_t *r = d+at+off;
                if (race_intro_u32(r+8) != scene_hash_name(reverse ? "BackwardStartLine" : "ForwardStartLine") ||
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
        } else if ((tag & 0x80000000u) && race_intro_marker_way(d+at, size, depth+1, event_id, reverse, out)) return 1;
        at += size;
    }
    return 0;
}
int race_intro_marker(const uint8_t *d, size_t n, int depth, int event_id, NisAnchor *out) {
    return race_intro_marker_way(d, n, depth, event_id, 0, out);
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
