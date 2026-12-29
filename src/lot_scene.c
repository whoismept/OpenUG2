#include "lot_scene.h"

#include <limits.h>
#include <math.h>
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

int lot_marker(const unsigned char *data, size_t size, uint32_t hash, NisAnchor *out)
{
    NisAnchor found = {{0, 0, 0}, 0};
    size_t off = 0;
    int matches = 0;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!data) return 0;
    while (off < size) {
        uint32_t tag, len;
        size_t end;
        if (size - off < 8) return 0;
        tag = rd32(data + off);
        len = rd32(data + off + 4);
        off += 8;
        if (len > size - off) return 0;
        end = off + len;
        if (tag == 0x34146u) {
            size_t p;
            if (len < 8 || (len - 8) % 48 != 0) return 0;
            for (p = off + 8; p < end; p += 48) {
                const unsigned char *r = data + p;
                if (rd32(r + 8) != hash) continue;
                if (rd32(r + 12) != 0 || ++matches != 1) return 0;
                found.pos[0] = rdf(r + 16);
                found.pos[1] = rdf(r + 20);
                found.pos[2] = rdf(r + 24);
                found.yaw = (float)((unsigned)r[32] | (unsigned)r[33] << 8) *
                            (6.2831853f / 65536.0f);
                if (!isfinite(found.pos[0]) || !isfinite(found.pos[1]) ||
                    !isfinite(found.pos[2])) return 0;
            }
        }
        off = end;
    }
    if (matches != 1) return 0;
    *out = found;
    return 1;
}

static unsigned char *read_path(const char *root, const char *name, LotRead reader, long *length)
{
    char path[1024];
    int n = snprintf(path, sizeof path, "%s/%s", root, name);
    if (n < 0 || (size_t)n >= sizeof path) return NULL;
    return reader(path, length);
}

int lot_scene_load(LotScene *out, const char *root, uint32_t hash, uint32_t zone, LotRead read_file)
{
    static const char *const paths[2] = {
        "NIS/Scene_ShopEnter1_BundleB.bun", "NIS/Scene_ShopExit1_BundleB.bun"
    };
    static const char *const names[2] = {"ShopEnter1", "ShopExit1"};
    unsigned char *markers = NULL, *global = NULL, *bundle = NULL;
    long marker_len = 0, global_len = 0, bundle_len = 0;
    int ok = 0, i;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!root || !read_file) return 0;
    markers = read_path(root, "TRACKS/ROUTESL4RA/TrackPosMarkersFreeRoam.bin", read_file, &marker_len);
    if (!markers || marker_len <= 0 || !lot_marker(markers, (size_t)marker_len, hash, &out->anchor)) goto done;
    free(markers);
    markers = NULL;
    global = read_path(root, "GLOBAL/InGameFreeRoam.bun", read_file, &global_len);
    if (!global || global_len <= 0) goto done;
    for (i = 0; i < 2; ++i) {
        bundle_len = 0;
        bundle = read_path(root, paths[i], read_file, &bundle_len);
        if (!bundle || bundle_len <= 0 ||
            !nis_car_path_load(&out->car[i], bundle, (size_t)bundle_len, 1) ||
            !nis_scene_camera_load_track(&out->camera[i], names[i], global, (size_t)global_len,
                                         bundle, (size_t)bundle_len, 0) ||
            !out->camera[i].local || out->car[i].frames <= 0 ||
            out->car[i].frames > INT_MAX / 2 ||
            out->camera[i].ticks != out->car[i].frames * 2) goto done;
        free(bundle);
        bundle = read_path(root, i ? "NIS/Scene_ShopExit1_EvtTrk.txt" : "NIS/Scene_ShopEnter1_EvtTrk.txt",
                           read_file, &bundle_len);
        if (!bundle || bundle_len <= 0 ||
            !lot_cue_load(&out->cue[i], bundle, (size_t)bundle_len, i, out->camera[i].ticks)) goto done;
        free(bundle);
        bundle = NULL;
    }
    free(global);
    global = NULL;
    bundle = read_path(root, "TRACKS/L4RA.BUN", read_file, &bundle_len);
    ok = bundle && bundle_len > 0 && lot_door_load(&out->door, bundle, (size_t)bundle_len, zone);
done:
    free(markers);
    free(global);
    free(bundle);
    if (!ok) memset(out, 0, sizeof *out);
    return ok;
}

void lot_scene_pose(const LotScene *s, int leaving, int tick, float pos[3], float *heading)
{
    float local[3], yaw, c, sn;
    if (!s || !pos || !heading) return;
    nis_car_path_sample(&s->car[leaving != 0], tick, local, &yaw);
    c = cosf(s->anchor.yaw);
    sn = sinf(s->anchor.yaw);
    pos[0] = s->anchor.pos[0] + c * local[0] - sn * local[1];
    pos[1] = s->anchor.pos[1] + sn * local[0] + c * local[1];
    pos[2] = s->anchor.pos[2] + local[2];
    *heading = s->anchor.yaw + yaw;
}

/* Only the opening lot. Like career discovery, match the site's nearby trigger.
 * The scene uses the shop name for the marker and the zone for the shutter. */
void lot_offer(LotVisit *v, const ShopCareer *shops, const unsigned char *places, long length,
               const ShopSite *site, int index)
{
    if (v->state != LOT_IDLE || !places || length <= 0 || site->kind != SHOP_CARLOT) return;
    for (int i = 0; i < shops->nshop; i++) {
        const ShopWorldShop *s = &shops->shop[i];
        float pos[3], road[2];
        if ((s->type & 7) != shop_retail_type(site->kind) || s->hash != shop_hash("CC_CAR_LOT_1") ||
            !shop_trigger_place(places, length, 14, s->place, pos, road) ||
            hypotf(pos[0] - site->pos[0], pos[1] - site->pos[1]) >= 40.0f) continue;
        if (v->state == LOT_PROMPT) { v->state = LOT_IDLE; return; }
        v->state = LOT_PROMPT;
        v->hash = s->hash;
        v->zone = s->zone;
        v->site = index;
    }
}

void lot_start(LotVisit *v, int leaving)
{
    if (!leaving) { v->preview = -1; v->quit = 0; }
    v->state = leaving ? LOT_EXIT : LOT_ENTER;
    v->tick = 0;
    v->travel = 0;
}

int lot_playing(const LotVisit *v) { return v->state == LOT_ENTER || v->state == LOT_EXIT; }

int lot_busy(const LotVisit *v, int open)
{
    return lot_playing(v) || v->state == LOT_RESTORE || (v->state == LOT_INSIDE && !open);
}

/* Use the same fixed ticks as the camera. Integrate signed travel for wheel roll. */
int lot_advance(LotVisit *v, int steps, int skip)
{
    if (!lot_playing(v)) return 0;
    int leaving = v->state == LOT_EXIT;
    int end = v->scene.camera[leaving].ticks;
    if (skip) v->tick = end;
    while (steps-- > 0 && v->tick < end) {
        float a[3], b[3], yaw;
        nis_car_path_sample(&v->scene.car[leaving], v->tick, a, &yaw);
        nis_car_path_sample(&v->scene.car[leaving], ++v->tick, b, &yaw);
        v->travel += (b[0]-a[0])*cosf(yaw) + (b[1]-a[1])*sinf(yaw);
    }
    if (v->tick < end) return 0;
    v->state = leaving ? LOT_IDLE : LOT_INSIDE;
    return leaving;
}

void lot_restore(LotVisit *v, int ready, int selected)
{
    if (v->state != LOT_RESTORE || !ready) return;
    if (selected == v->target && selected >= 0) lot_start(v, 1);
    else v->state = LOT_INSIDE;  /* stay in the browser so Back can retry */
}
