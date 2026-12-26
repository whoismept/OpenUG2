/* Optional CPU-only check against an installed game's assets. */
#include "career_airport.h"
#include "car_mod.h"
#include "nis_flyover.h"
#include "world.h"
#include "world_resident.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *read_asset(const char *root, const char *name, long *len)
{
    char path[1024];
    int n = snprintf(path, sizeof path, "%s/%s", root, name);
    if (n < 0 || (size_t)n >= sizeof path) return NULL;
    return n2_read_file(path, len);
}

static void free_tex(N2Tex *t)
{
    free(t->rgb); free(t->alpha); free(t->dxt);
}

static void check_camera_sample(const NisFlyoverTrack *track, float tick,
                                float x, float y, float radius,
                                int *outside, int *invalid, float *max_distance)
{
    NisFlyoverPose p;
    nis_scene_camera_sample(track, tick, NULL, &p);
    for (int i = 0; i < 3; i++)
        if (!isfinite(p.eye[i]) || !isfinite(p.look[i])) *invalid = 1;
    if (!isfinite(p.fov) || p.fov <= 0.0f) *invalid = 1;
    float distance = hypotf(p.eye[0] - x, p.eye[1] - y);
    if (distance > *max_distance) *max_distance = distance;
    if (distance > radius) ++*outside;
}

static int car_check(const char *root)
{
    long gl = 0, tl = 0, bl = 0;
    unsigned char *g = read_asset(root, "CARS/350Z/GEOMETRY.BIN", &gl);
    unsigned char *t = read_asset(root, "CARS/350Z/TEXTURES.BIN", &tl);
    unsigned char *b = read_asset(root, "GLOBAL/GLOBALB.BUN", &bl);
    if (!g || !t || !b || gl <= 0 || tl <= 0 || bl <= 0) {
        free(g); free(t); free(b); puts("car: required archive missing"); return 0;
    }
    uint32_t keys[2048], seen[2048];
    N2Tpk shared = n2_tpk_open(b, bl);
    int nk = n2_car_tex_keys(t, tl, keys, 2048);
    nk += n2_tpk_keys(b, shared, keys + nk, 2048 - nk);
    N2Scene scene = {0}; N2CarConfig cfg = {0};
    n2_car_skin_use("350Z", t, tl);
    int meshes = n2_load_car_colored(g, gl, &scene, keys, nk, &cfg, 0);
    int plate = n2_mod_add_plate(root, g, gl, &scene);
    int stock_wheel = n2_car_prepare_wheels(&scene);
    int ns = 0, ok = 0, missing = 0;
    for (int i = 0; i < scene.count; i++) {
        uint32_t key = scene.meshes[i].texkey;
        if (!key) continue;
        int j = 0; while (j < ns && seen[j] != key) j++;
        if (j < ns) continue;
        if (ns == 2048) { missing++; break; }
        seen[ns++] = key;
        N2Tex tex = {0};
        int loaded = n2_load_car_tex_by_key(t, tl, key, &tex);
        if (!loaded) loaded = n2_tpk_decode(b, bl, shared, key, &tex);
        if (loaded && tex.rgb && tex.w > 0 && tex.h > 0) ok++; else missing++;
        free_tex(&tex);
    }
    printf("350Z: %d source meshes, %d with plate, plate status %d, stock wheel %s; %d/%d textures decoded, %d missing\n",
           meshes, scene.count, plate, stock_wheel >= 0 ? "loaded" : "missing", ok, ns, missing);
    n2_free_scene(&scene); free(shared.blk); free(g); free(t); free(b);
    return meshes > 0 && plate >= 0 && stock_wheel >= 0 && ns > 0 && !missing;
}

static int world_check(const char *root, const float pose[4], const NisFlyoverTrack *track)
{
    char path[1024];
    int n = snprintf(path, sizeof path, "%s/TRACKS", root);
    if (n < 0 || (size_t)n >= sizeof path) return 0;
    WorldResident *resident = calloc(1, sizeof *resident);
    if (!resident) return 0;
    WorldNeighborhood *w = &resident->world;
    /* Gameplay's resident policy loads a 1400-unit neighborhood around a
       position rounded to a 400-unit cell. */
    float x = floorf(pose[0] / 400.0f + 0.5f) * 400.0f;
    float y = floorf(pose[1] / 400.0f + 0.5f) * 400.0f;
    WResidentBuildArgs args = {path, "STREAML4RA", -1, N2_SKY_NIGHT,
                               {1400.0f, 933.0f, 67.0f, 400.0f}};
    int ready = world_resident_prepare(resident, &args, x, y, NULL);
    int meshes = w->scene.count;
    int outside = 0, invalid = 0;
    float max_distance = 0;
    for (int i = 0; i <= track->ticks; i++)
        check_camera_sample(track, (float)i, x, y, args.policy.resident_radius, &outside, &invalid, &max_distance);
    for (int i = 0; i < track->count; i++)
        check_camera_sample(track, track->keys[i].time * track->ticks, x, y,
                            args.policy.resident_radius, &outside, &invalid, &max_distance);
    float ground = 0;
    world_ground_grid_activate(&w->grid);
    int ground_kind = world_ground_at(&w->scene, pose[0], pose[1], pose[2], &ground);
    int supported = ground_kind && isfinite(ground) && ground <= pose[2] + 0.25f;
    int airport = 0, ns = 0, ok = 0, missing = 0, no_key = 0;
    int cap = w->scene.count + w->vista.count;
    uint32_t *seen = calloc((size_t)(cap ? cap : 1), sizeof *seen);
    if (!seen) { world_resident_free(resident); return 0; }
    for (int group = 0; group < 2; group++) {
        N2Scene *s = group ? &w->vista : &w->scene;
        for (int i = 0; i < s->count; i++) {
            N2Mesh *m = &s->meshes[i]; uint32_t key = m->texkey;
            if (strstr(m->sname, "AIRPORT")) airport++;
            if (!key) { no_key++; continue; }
            int j = 0; while (j < ns && seen[j] != key) j++;
            if (j < ns) continue;
            seen[ns++] = key;
            N2Tex t = {0}; int loaded = 0;
            for (int r = 0; r < w->nreg && !loaded; r++)
                loaded = n2_tpk_decode(w->rgn[r].data, w->rgn[r].len, w->rgn[r].tpk, key, &t);
            if (!loaded && w->loc4) loaded = n2_load_car_tex_by_key(w->loc4, w->loc4len, key, &t);
            if (!loaded && w->master) loaded = n2_tpk_decode(w->master, w->masterlen, w->mastertpk, key, &t);
            if (!loaded && w->common) loaded = n2_tpk_decode(w->common, w->commonlen, w->commontpk, key, &t);
            if (loaded && t.rgb && t.w > 0 && t.h > 0) ok++; else missing++;
            free_tex(&t);
        }
    }
    printf("world: %d meshes, %d vista meshes, %d airport-named meshes; %d/%d textures decoded, %d missing\n",
           meshes, w->vista.count, airport, ok, ns, missing);
    printf("world: %d unkeyed meshes; %ld missing models, %ld rejected meshes\n", no_key,
           w->inst_stats.missing_models, w->inst_stats.rejected_meshes);
    if (w->inst_stats.missing_models)
        puts("world: scenery completeness FAIL (some placements have no loaded model)");
    printf("world: grass texture %s\n", w->have_grass && w->grass.rgb ? "decoded" : "unavailable");
    printf("camera: %d of %d sampled eyes outside resident radius; eye/look/fov finite=%s\n",
           outside, track->ticks + 1 + track->count, invalid ? "no" : "yes");
    printf("camera: maximum center distance %.1f; full draw radius covered=%s\n", max_distance,
           max_distance + args.policy.draw_radius <= args.policy.resident_radius ? "yes" : "no");
    printf("marker: ground %s (surface %d, height %.2f, marker %.2f)\n",
           supported ? "supported" : "unavailable", ground_kind, ground, pose[2]);
    int grass = w->have_grass && w->grass.rgb;
    int coverage = max_distance + args.policy.draw_radius <= args.policy.resident_radius;
    long missing_models = w->inst_stats.missing_models;
    free(seen); world_resident_free(resident);
    return ready && meshes > 0 && airport > 0 && grass && ns > 0 && !missing &&
           !outside && !invalid && supported && coverage && !missing_models;
}

int main(int argc, char **argv)
{
    if (argc < 2 || !argv[1][0]) { puts("airport data: SKIP (supply data root)"); return 0; }
    const char *root = argv[1]; long cl = 0, sl = 0, ml = 0;
    unsigned char *c = read_asset(root, "GLOBAL/InGameFreeRoam.bun", &cl);
    unsigned char *s = read_asset(root, "NIS/Scene_CareerNis1_BundleB.bun", &sl);
    unsigned char *m = read_asset(root, "TRACKS/ROUTESL4RA/TrackPosMarkersFreeRoam.bin", &ml);
    if (!c && !s && !m) { puts("airport data: SKIP (no data root)"); return 0; }
    NisFlyoverTrack track = {0}; float pose[4];
    int camera = c && s && cl > 0 && sl > 0 &&
        nis_scene_camera_load_track(&track, "CareerNis1", c, (size_t)cl, s, (size_t)sl, 0) && !track.local;
    int marker = m && ml > 0 && career_airport_marker(m, (size_t)ml, pose);
    printf("camera: %s (%d keys, %d ticks); marker: %s\n", camera ? "loaded" : "FAILED", track.count, track.ticks, marker ? "loaded" : "FAILED");
    free(c); free(s); free(m);
    int car = car_check(root);
    int world = marker && camera ? world_check(root, pose, &track) : 0;
    printf("airport data: %s\n", camera && marker && car && world ? "PASS" : "FAIL");
    return camera && marker && car && world ? 0 : 1;
}
