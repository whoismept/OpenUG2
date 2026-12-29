#include "lot_scene.h"
#include "nis_test_data.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void lot_cue_test(void) {
    LotCue c;
    const char *entry = "OTHER text\r\n EVENT: 0f WORLD_MESSAGE DOOR_POSITION 0 0\r\nEVENT: 4 WORLD_MESSAGE DOOR_POSITION 1f 6f\n";
    const char *exit_track = "EVENT: 0 WORLD_MESSAGE DOOR_POSITION 1 0\nEVENT: 2 WORLD_MESSAGE DOOR_POSITION 0 4\n";
    assert(lot_cue_load(&c, (const unsigned char *)entry, strlen(entry), 0, 40));
    assert(lot_cue_open(&c, -1) == 0 && lot_cue_open(&c, 8) == 0);
    assert(lot_cue_open(&c, 14) == 0.5f && lot_cue_open(&c, 20) == 1);
    assert(lot_cue_load(&c, (const unsigned char *)exit_track, strlen(exit_track), 1, 40));
    assert(lot_cue_open(&c, 8) == 0.5f && lot_cue_open(&c, 12) == 0);
    assert(!lot_cue_load(&c, (const unsigned char *)entry, strlen(entry), 1, 40));
    assert(!lot_cue_load(&c, (const unsigned char *)entry, strlen(entry), 0, 8));
    { const char *bad = "EVENT: 0 WORLD_MESSAGE DOOR_POSITION 0 0\n";
      assert(!lot_cue_load(&c, (const unsigned char *)bad, strlen(bad), 0, 40)); }
    { const char *bad = "EVENT: 0 WORLD_MESSAGE DOOR_POSITION 0 0\nEVENT: 4 WORLD_MESSAGE DOOR_POSITION 1 nan\n";
      assert(!lot_cue_load(&c, (const unsigned char *)bad, strlen(bad), 0, 40)); }
    { const char *bad = "EVENT: 0 WORLD_MESSAGE DOOR_POSITION 0 0\nEVENT: 4 WORLD_MESSAGE DOOR_POSITION 1 6 extra\n";
      assert(!lot_cue_load(&c, (const unsigned char *)bad, strlen(bad), 0, 40)); }
    assert(lot_cue_open(&c, 20) == 0);
}

static void lot_panel_test(void)
{
    unsigned char elf[1024];
    unsigned char *d = elf + 512;
    NisCarPath *path = malloc(sizeof *path);
    assert(path);
    fake_bank(elf, 8);
    memcpy(d + 64, "Panel_t", 8); memcpy(d + 80, "Panel_q", 8);
    /* Replace the translation child with a ten-key Y/Z block stream. */
    put32(d + 140, 400);
    memset(d + 400, 0, 68);
    put16(d + 400, 0x15); put16(d + 412, 10);
    put16(d + 414, 2); put16(d + 416, 0x0103);
    for (int c = 0; c < 2; c++) {
        unsigned char *q = d + 420 + c * 12;
        putf(q, c ? -10.0f : 5.0f); putf(q + 4, 255.0f);
        put16(q + 8, 32768); put16(q + 10, 65535);
    }
    put16(d + 444, 0); put16(d + 446, 65535);
    for (int j = 0; j < 7; j++) { d[448 + j * 2] = 2; d[449 + j * 2] = 3; }
    put16(d + 462, 65535); put16(d + 464, 0);
    d[466] = 4; d[467] = 5;
    put16(d + 184, 10); /* quaternion child key count */
    memset(d + 356, 0, 36);
    assert(nis_panel_path_load(path, elf, sizeof elf, "Panel"));
    assert(path->nkeys == 10 && path->frames == 0);
    for (int k = 0; k < 10; k++) {
        float bias = 255.0f / 65535.0f;
        float y = k < 8 ? 5.0f + k * (bias + 4.0f) : 260.0f + (k - 8) * (bias + 8.0f);
        float z = k < 8 ? 245.0f + k * (bias + 6.0f) : -10.0f + (k - 8) * (bias + 10.0f);
        assert(path->t[k][0] == 0 && fabsf(path->t[k][1] - y) < 0.001f);
        assert(fabsf(path->t[k][2] - z) < 0.001f);
        assert(path->q[k][0] == 0 && path->q[k][1] == 0 &&
               path->q[k][2] == 0 && path->q[k][3] == 1);
    }
    /* Failures must clear even a previously populated output. */
    assert(!nis_panel_path_load(path, elf, sizeof elf, "Missing"));
    for (size_t i = 0; i < sizeof *path; i++) assert(((unsigned char *)path)[i] == 0);
    put16(d + 184, 9);
    memset(path, 0x7f, sizeof *path);
    assert(!nis_panel_path_load(path, elf, sizeof elf, "Panel"));
    for (size_t i = 0; i < sizeof *path; i++) assert(((unsigned char *)path)[i] == 0);
    put16(d + 184, 10);
    put32(elf + 64 + 2 * 40 + 20, 467); /* final partial block is truncated */
    memset(path, 0x7f, sizeof *path);
    assert(!nis_panel_path_load(path, elf, sizeof elf, "Panel"));
    for (size_t i = 0; i < sizeof *path; i++) assert(((unsigned char *)path)[i] == 0);
    assert(!nis_panel_path_load(path, NULL, 0, "Panel"));
    assert(!nis_panel_path_load(path, elf, 12, "Panel"));
    free(path);
}

static void lot_visit_test(void)
{
    static LotVisit v;
    int i;
    memset(&v, 0, sizeof v);
    for (i = 0; i < 2; ++i) {
        v.scene.car[i].nkeys = 2;
        v.scene.car[i].frames = 2;
        v.scene.car[i].q[0][3] = v.scene.car[i].q[1][3] = 1.0f;
        v.scene.camera[i].ticks = 4;
    }
    v.scene.car[0].t[1][0] = 4.0f;
    v.scene.car[1].t[1][0] = -4.0f;
    assert(!lot_playing(&v) && !lot_busy(&v, 0));
    assert(!lot_advance(&v, 4, 1) && v.state == LOT_IDLE);
    lot_restore(&v, 1, 0);
    assert(v.state == LOT_IDLE);

    lot_start(&v, 0);
    assert(lot_playing(&v) && lot_busy(&v, 1));
    assert(!lot_advance(&v, 2, 0) && v.tick == 2);
    assert(fabsf(v.travel - 2.0f) < 0.001f);
    assert(!lot_advance(&v, 2, 0) && v.state == LOT_INSIDE);
    assert(fabsf(v.travel - 4.0f) < 0.001f);
    assert(lot_busy(&v, 0) && !lot_busy(&v, 1));
    v.state = LOT_RESTORE;
    v.target = 3;
    lot_restore(&v, 0, 3);
    assert(v.state == LOT_RESTORE && lot_busy(&v, 1));
    lot_restore(&v, 1, 3);
    assert(v.state == LOT_EXIT && v.tick == 0 && v.travel == 0.0f);
    assert(lot_advance(&v, 4, 0) && v.state == LOT_IDLE);
    assert(fabsf(v.travel + 4.0f) < 0.001f);

    lot_start(&v, 0);
    assert(v.travel == 0.0f);
    assert(!lot_advance(&v, 1, 1) && v.state == LOT_INSIDE);
    assert(v.tick == 4 && v.travel == 0.0f);
    lot_start(&v, 1);
    assert(lot_advance(&v, 1, 1) && v.state == LOT_IDLE);
    assert(v.tick == 4 && v.travel == 0.0f);
    v.state = LOT_RESTORE;
    lot_restore(&v, 1, 2);
    assert(v.state == LOT_INSIDE && v.target == 3 && lot_busy(&v, 0));
    v.state = LOT_RESTORE;    /* retry with the same target */
    lot_restore(&v, 0, 3);
    assert(v.state == LOT_RESTORE);
    lot_restore(&v, 1, 3);
    assert(v.state == LOT_EXIT);
    v.quit = 1;
    v.preview = 2;
    lot_start(&v, 0);
    assert(v.state == LOT_ENTER && !v.quit && v.preview == -1);
    v.state = LOT_RESTORE;
    v.target = -1;
    lot_restore(&v, 1, -1);
    assert(v.state == LOT_INSIDE);
    v.state = -1;
    assert(!lot_playing(&v) && !lot_busy(&v, 0));
    assert(!lot_advance(&v, 4, 0) && v.state == -1);
    lot_restore(&v, 1, 0);
    assert(v.state == -1);
}

static unsigned char valid_marker[64];
static int marker_available;

static unsigned char *missing_file(const char *path, long *length)
{
    if (marker_available && strstr(path, "TrackPosMarkersFreeRoam")) {
        unsigned char *copy = malloc(sizeof valid_marker);
        assert(copy);
        memcpy(copy, valid_marker, sizeof valid_marker);
        *length = sizeof valid_marker;
        return copy;
    }
    return NULL;
}

static unsigned char *read_file(const char *path, long *length)
{
    FILE *f = fopen(path, "rb");
    unsigned char *data = NULL;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET)) goto done;
    data = malloc((size_t)n);
    if (!data) goto done;
    if (fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; goto done; }
    *length = n;
done:
    fclose(f);
    return data;
}

static int close_float(float actual, float expected)
{
    return isfinite(actual) && isfinite(expected) &&
           fabsf(actual - expected) <= 1e-5f * (1.0f + fabsf(expected));
}

static int anchored_point(const float world[3], const float local[3], const NisAnchor *a)
{
    float c = cosf(a->yaw), sn = sinf(a->yaw);
    return close_float(world[0], a->pos[0] + c * local[0] - sn * local[1]) &&
           close_float(world[1], a->pos[1] + sn * local[0] + c * local[1]) &&
           close_float(world[2], a->pos[2] + local[2]);
}

static void synthetic(void)
{
    unsigned char markers[112] = {0};
    const uint32_t hash = hash_name("fixture_shop");
    unsigned char *r = markers + 16;
    NisAnchor a = {{0}, 0};
    put32(markers, 0x34146); put32(markers + 4, 56);
    put32(r + 8, hash); putf(r + 16, 10); putf(r + 20, 20); putf(r + 24, 30);
    put16(r + 32, 16384);
    assert(lot_marker(markers, 64, hash, &a));
    assert(a.pos[0] == 10 && a.pos[1] == 20 && a.pos[2] == 30);
    assert(fabsf(a.yaw - 1.5707963f) < 1e-5f);
    assert(!lot_marker(NULL, 64, hash, &a));
    assert(a.pos[0] == 0 && a.pos[1] == 0 && a.pos[2] == 0 && a.yaw == 0);
    assert(!lot_marker(markers, 64, hash, NULL));
    assert(!lot_marker(markers, 7, hash, &a));
    assert(!lot_marker(markers, 63, hash, &a));
    assert(!lot_marker(markers, 64, hash + 1, &a));
    put32(r + 12, 1); assert(!lot_marker(markers, 64, hash, &a)); put32(r + 12, 0);
    putf(r + 16, NAN); assert(!lot_marker(markers, 64, hash, &a)); putf(r + 16, 10);
    memcpy(valid_marker, markers, sizeof valid_marker);
    put32(markers + 4, 104); memcpy(r + 48, r, 48);
    assert(!lot_marker(markers, sizeof markers, hash, &a));
    put32(markers + 4, 105); assert(!lot_marker(markers, sizeof markers, hash, &a));

    static LotScene s;
    for (marker_available = 0; marker_available < 2; marker_available++) {
        memset(&s, 0x7f, sizeof s);
        assert(!lot_scene_load(&s, "fixture", hash, 1, missing_file));
        const unsigned char *p = (const unsigned char *)&s;
        for (size_t i = 0; i < sizeof s; i++) assert(p[i] == 0);
    }
    memset(&s, 0x7f, sizeof s);
    assert(!lot_scene_load(&s, NULL, hash, 1, missing_file));
    assert(!lot_scene_load(&s, "fixture", hash, 1, NULL));
    assert(!lot_scene_load(NULL, "fixture", hash, 1, missing_file));
    memset(&s, 0, sizeof s);
    s.anchor.pos[0] = 10; s.anchor.pos[1] = 20; s.anchor.pos[2] = 30;
    s.anchor.yaw = 1.5707963f;
    for (int i = 0; i < 2; i++) {
        s.car[i].nkeys = 1; s.car[i].frames = 1;
        s.car[i].t[0][0] = (float)(i + 1); s.car[i].t[0][1] = 2;
        s.car[i].t[0][2] = 3; s.car[i].q[0][3] = 1;
    }
    float pos[3], heading;
    lot_scene_pose(&s, 0, 0, pos, &heading);
    assert(anchored_point(pos, s.car[0].t[0], &s.anchor));
    assert(fabsf(pos[0] - 8) < 1e-5f && fabsf(pos[1] - 21) < 1e-5f && fabsf(pos[2] - 33) < 1e-5f);
    assert(fabsf(heading - s.anchor.yaw) < 1e-5f);
    lot_scene_pose(&s, 1, 0, pos, &heading);
    assert(fabsf(pos[0] - 8) < 1e-5f && fabsf(pos[1] - 22) < 1e-5f && fabsf(pos[2] - 33) < 1e-5f);
    assert(fabsf(heading - s.anchor.yaw) < 1e-5f);
    s.car[0].nkeys = 0;
    lot_scene_pose(&s, 0, 0, pos, &heading);
    assert(anchored_point(pos, (const float[3]){0, 0, 0}, &s.anchor));
    assert(close_float(heading, s.anchor.yaw));
}

static int real_data(const char *root)
{
    char path[1024]; long length = 0;
    int n = snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", root);
    if (n < 0 || (size_t)n >= sizeof path) return 0;
    unsigned char *data = read_file(path, &length);
    ShopCareer *career = calloc(1, sizeof *career);
    if (!data || !career || !shop_career_read(data, length, career)) {
        free(data); free(career); fprintf(stderr, "cannot read career shops\n"); return 0;
    }
    free(data);
    int count = 0, ok = 1;
    for (int i = 0; i < career->nshop; i++) {
        if ((career->shop[i].type & 7) != shop_retail_type(SHOP_CARLOT)) continue;
        count++;
        static LotScene s;
        if (!lot_scene_load(&s, root, career->shop[i].hash, career->shop[i].zone, read_file)) { ok = 0; continue; }
        for (int panel = 0; panel < LOT_PANELS; panel++) {
            NisCarPath *path = &s.door.panel[panel];
            if (path->nkeys < 2) ok = 0;
            lot_door_sample(&s.door, 1.0f);
            if (!s.door.pose[panel].revision) ok = 0;
            for (int k = 0; k < 16; k++) if (!isfinite(s.door.pose[panel].matrix[k])) ok = 0;
        }
        lot_door_sample(&s.door, 0.0f);
        for (int p = 0; p < LOT_PANELS; p++) {
            if (s.door.pose[p].revision) ok = 0;
            for (int k = 0; k < 16; k++) if (s.door.pose[p].matrix[k] != (k%5 == 0)) ok = 0;
        }
        for (int j = 0; j < 2; j++) {
            if (!s.camera[j].local || s.camera[j].count <= 0 || s.car[j].nkeys <= 0) { ok = 0; continue; }
            for (int tick = 0; tick <= s.camera[j].ticks; tick++) {
                NisFlyoverPose camera, local;
                nis_scene_camera_sample(&s.camera[j], (float)tick, NULL, &local);
                nis_scene_camera_sample(&s.camera[j], (float)tick, &s.anchor, &camera);
                if (!isfinite(camera.fov) || camera.fov <= 0 ||
                    !close_float(camera.fov, local.fov) ||
                    !anchored_point(camera.eye, local.eye, &s.anchor) ||
                    !anchored_point(camera.look, local.look, &s.anchor)) ok = 0;
            }
            for (int tick = 0; tick <= s.car[j].frames * 2; tick++) {
                float pos[3], heading, local[3], yaw;
                nis_car_path_sample(&s.car[j], tick, local, &yaw);
                lot_scene_pose(&s, j, tick, pos, &heading);
                if (!anchored_point(pos, local, &s.anchor) ||
                    !close_float(heading, s.anchor.yaw + yaw)) ok = 0;
            }
        }
    }
    free(career);
    printf("lot data: %d marker and shutter sets, %s\n", count, count && ok ? "PASS" : "FAIL");
    return count && ok;
}

int main(int argc, char **argv)
{
    synthetic();
    lot_cue_test();
    lot_panel_test();
    lot_visit_test();
    puts("lot_scene_test: PASS");
    return argc < 2 || real_data(argv[1]) ? 0 : 1;
}
