#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nfsu2.h"
#include "world_instance.h"
#include "physics.h"
#include "world_capture_policy.h"

/* Test the private prototype library without widening the production API. The
 * normal translation unit is still linked by the Makefile; rename only its
 * public functions in this isolated copy and expose its private helpers here. */
#define winst_parse_regions winst_parse_regions_test_copy
#define winst_default_focus winst_default_focus_test_copy
#define winst_free_regions winst_free_regions_test_copy
#define winst_select_regions winst_select_regions_test_copy
#define winst_decode_placement winst_decode_placement_test_copy
#define winst_place_mesh winst_place_mesh_test_copy
#define world_instance_build world_instance_build_test_copy
#define world_instance_build_for_event world_instance_build_for_event_test_copy
#define winst_test_collect_placements winst_test_collect_placements_test_copy
#define winst_test_placement_live_allocations winst_test_placement_live_allocations_test_copy
#define static
#include "../src/world_instance.c"
#undef static
#undef winst_test_placement_live_allocations
#undef winst_test_collect_placements
#undef world_instance_build
#undef world_instance_build_for_event
#undef winst_place_mesh
#undef winst_decode_placement
#undef winst_select_regions
#undef winst_free_regions
#undef winst_parse_regions
#undef winst_default_focus

/* Test-only observation hook; it is deliberately not part of world_instance.h. */
long winst_test_placement_live_allocations(void);

static void put_u16(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
}

static void put_s16(unsigned char *p, int v) {
    put_u16(p, (unsigned int)(unsigned short)v);
}

static void put_u32(unsigned char *p, unsigned long v) {
    p[0] = (unsigned char)(v & 0xfful);
    p[1] = (unsigned char)((v >> 8) & 0xfful);
    p[2] = (unsigned char)((v >> 16) & 0xfful);
    p[3] = (unsigned char)((v >> 24) & 0xfful);
}

static void put_f32(unsigned char *p, float v) {
    unsigned int bits = 0;
    memcpy(&bits, &v, sizeof bits);
    put_u32(p, bits);
}

static int near(float a, float b) {
    return fabsf(a - b) <= 1e-6f;
}

static int close3(const float *v, float x, float y, float z) {
    return near(v[0], x) && near(v[1], y) && near(v[2], z);
}

static void make_instance_record(unsigned char record[64], int type,
                                 float x0, float y0, float x1, float y1);
static long add_section(unsigned char *buf, long pos, int region_id,
                        const char *type_name,
                        const unsigned char *placements, int placement_count);

static void free_scene(N2Scene *scene) {
    for (int i = 0; i < scene->count; i++) {
        free(scene->meshes[i].verts);
        free(scene->meshes[i].idx);
        free(scene->meshes[i].vcol);
    }
    free(scene->meshes);
    memset(scene, 0, sizeof *scene);
}

static long make_regions(unsigned char *buf, size_t cap) {
    const long filler = 3;
    const long record = 0x24 + 4 * 8;
    const long child_size = filler + record;
    const long used = 8 + 8 + child_size;
    assert(cap >= (size_t)used);
    memset(buf, 0, cap);

    put_u32(buf + 0, 0x80034150ul);
    put_u32(buf + 4, (unsigned long)(8 + child_size));
    put_u32(buf + 8, 0x00034152ul);
    put_u32(buf + 12, (unsigned long)child_size);
    memset(buf + 16, 0x11, (size_t)filler);

    unsigned char *r = buf + 16 + filler;
    put_u16(r + 8, 17);
    put_u16(r + 10, 4);
    put_f32(r + 0x0c, -10.0f);
    put_f32(r + 0x10, -5.0f);
    put_f32(r + 0x14, 10.0f);
    put_f32(r + 0x18, 5.0f);
    put_f32(r + 0x24 + 0, -10.0f);
    put_f32(r + 0x24 + 4, -5.0f);
    put_f32(r + 0x24 + 8, 10.0f);
    put_f32(r + 0x24 + 12, -5.0f);
    put_f32(r + 0x24 + 16, 10.0f);
    put_f32(r + 0x24 + 20, 5.0f);
    put_f32(r + 0x24 + 24, -10.0f);
    put_f32(r + 0x24 + 28, 5.0f);
    return used;
}

static void test_regions(void) {
    unsigned char buf[256];
    long used = make_regions(buf, sizeof buf);
    WInstRegion *r = NULL;
    int nr = 0;
    assert(winst_parse_regions(buf, used, &r, &nr) == 1);
    assert(nr == 1 && r[0].id == 17 && r[0].nxy == 4);
    assert(near(r[0].bb[0], -10.0f) && near(r[0].bb[1], -5.0f));
    assert(near(r[0].bb[2], 10.0f) && near(r[0].bb[3], 5.0f));

    unsigned char selected[32] = {0};
    int home = -1;
    assert(winst_select_regions(r, nr, 0, 0, 2, selected, 32, &home) == 1);
    assert(home == 0 && selected[17] == 1);
    memset(selected, 0, sizeof selected);
    home = -1;
    assert(winst_select_regions(r, nr, 30, 0, 5, selected, 32, &home) == 0);
    assert(home == -1);
    winst_free_regions(r, nr);

    r = NULL;
    nr = 0;
    assert(winst_parse_regions(buf, used - 1, &r, &nr) == 0);
    assert(r == NULL && nr == 0);
}

static void test_default_focus_uses_a_region_present_in_stream(void) {
    unsigned char companion[256], stream[512], placement[64];
    long companion_len = make_regions(companion, sizeof companion);
    make_instance_record(placement, 0, -1.0f, -1.0f, 1.0f, 1.0f);

    long stream_len = add_section(stream, 0, 17, "XO_HOME", placement, 1);
    float focus[2] = {99.0f, 99.0f};
    assert(winst_default_focus(companion, companion_len, stream, stream_len,
                               focus) == 1);
    assert(near(focus[0], 0.0f) && near(focus[1], 0.0f));

    stream_len = add_section(stream, 0, 23, "XO_FOREIGN", placement, 1);
    focus[0] = focus[1] = 99.0f;
    assert(winst_default_focus(companion, companion_len, stream, stream_len,
                               focus) == 0);
    assert(near(focus[0], 99.0f) && near(focus[1], 99.0f));
}

static void test_placement(void) {
    unsigned char record[64];
    memset(record, 0, sizeof record);
    put_u16(record + 0x18, 3);
    put_u16(record + 0x1a, 0x8040);
    put_f32(record + 0x00, 100.0f);
    put_f32(record + 0x04, -25.0f);
    put_f32(record + 0x08, 7.5f);
    put_f32(record + 0x0c, 100.0f);
    put_f32(record + 0x10, -25.0f);
    put_f32(record + 0x14, 7.5f);
    put_f32(record + 0x20, 100.0f);
    put_f32(record + 0x24, -25.0f);
    put_f32(record + 0x28, 7.5f);
    const int rot[9] = {0, -8192, 0, 8192, 0, 0, 0, 0, 8192};
    for (int i = 0; i < 9; i++) put_s16(record + 0x2c + 2 * i, rot[i]);

    WInstPlacement p;
    assert(winst_decode_placement(record, (long)sizeof record, &p) == 1);
    assert(p.type_index == 3 && p.flags == 0x8040);
    assert(near(p.bounds_min[0], 100.0f) && near(p.bounds_min[1], -25.0f));
    assert(near(p.bounds_min[2], 7.5f));
    assert(near(p.bounds_max[0], 100.0f) && near(p.bounds_max[1], -25.0f));
    assert(near(p.bounds_max[2], 7.5f));
    const float want[16] = {
        0, -1, 0, 0, 1, 0, 0, 0,
        0, 0, 1, 0, 100, -25, 7.5f, 1
    };
    for (int i = 0; i < 16; i++) assert(near(p.matrix[i], want[i]));

    memset(&p, 0, sizeof p);
    assert(winst_decode_placement(record, (long)sizeof record - 1, &p) == 0);
}

static void test_decoded_asymmetric_placement(void) {
    unsigned char record[64];
    memset(record, 0, sizeof record);
    put_f32(record + 0x00, 99.5f);
    put_f32(record + 0x04, -25.0f);
    put_f32(record + 0x08, 7.5f);
    put_f32(record + 0x0c, 104.0f);
    put_f32(record + 0x10, -22.0f);
    put_f32(record + 0x14, 7.5f);
    put_u16(record + 0x18, 3);
    put_f32(record + 0x20, 100.0f);
    put_f32(record + 0x24, -25.0f);
    put_f32(record + 0x28, 7.5f);
    const int rot[9] = {8192, 4096, 0, -4096, 8192, 0, 0, 0, 8192};
    for (int i = 0; i < 9; i++) put_s16(record + 0x2c + 2 * i, rot[i]);

    WInstPlacement placement;
    assert(winst_decode_placement(record, (long)sizeof record, &placement) == 1);
    assert(close3(placement.bounds_min, 99.5f, -25.0f, 7.5f));
    assert(close3(placement.bounds_max, 104.0f, -22.0f, 7.5f));

    float verts[] = {
        0, 0, 0, 0, 0,
        4, 0, 0, 1, 0,
        4, 1, 0, 1, 1,
        0, 1, 0, 0, 1,
    };
    uint16_t idx[] = {0, 1, 2, 0, 2, 3};
    N2Mesh src;
    memset(&src, 0, sizeof src);
    src.verts = verts;
    src.idx = idx;
    src.nverts = 4;
    src.nidx = 6;
    N2Scene dst;
    WInstStats stats;
    memset(&dst, 0, sizeof dst);
    memset(&stats, 0, sizeof stats);
    assert(winst_place_mesh(&dst, &src, placement.matrix, "XO_ASYMMETRIC", &stats) == 1);
    assert(dst.count == 1);
    assert(close3(dst.meshes[0].verts + 0, 100.0f, -25.0f, 7.5f));
    assert(close3(dst.meshes[0].verts + 5, 104.0f, -23.0f, 7.5f));
    assert(close3(dst.meshes[0].verts + 10, 103.5f, -22.0f, 7.5f));
    assert(close3(dst.meshes[0].verts + 15, 99.5f, -24.0f, 7.5f));
    float placed_min[3] = {dst.meshes[0].verts[0], dst.meshes[0].verts[1],
                           dst.meshes[0].verts[2]};
    float placed_max[3] = {placed_min[0], placed_min[1], placed_min[2]};
    for (int i = 1; i < 4; i++) {
        const float *v = dst.meshes[0].verts + i * 5;
        for (int axis = 0; axis < 3; axis++) {
            if (v[axis] < placed_min[axis]) placed_min[axis] = v[axis];
            if (v[axis] > placed_max[axis]) placed_max[axis] = v[axis];
        }
    }
    assert(close3(placed_min, 99.5f, -25.0f, 7.5f));
    assert(close3(placed_max, 104.0f, -22.0f, 7.5f));
    free_scene(&dst);
}

static void test_direct_placement(void) {
    float verts[] = {
        0, 0, 0, 0.25f, 0.50f,
        2, 0, 0, 0.75f, 0.50f,
        0, 1, 0, 0.25f, 1.00f,
    };
    uint16_t idx[] = { 0, 1, 2 };
    unsigned char vcol[] = {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
    };
    N2Mesh src;
    memset(&src, 0, sizeof src);
    src.verts = verts;
    src.vcol = vcol;
    src.nverts = 3;
    src.idx = idx;
    src.nidx = 3;
    src.cat = N2_OTHER;
    src.texkey = 0x12345678u;
    src.scen = N2_SC_PROP;
    src.vrepair = 1;
    snprintf(src.sname, sizeof src.sname, "XO_SOURCE");

    WInstPlacement p;
    memset(&p, 0, sizeof p);
    p.matrix[0] = 0;  p.matrix[1] = 1;  p.matrix[2] = 0;
    p.matrix[4] = -1; p.matrix[5] = 0;  p.matrix[6] = 0;
    p.matrix[8] = 0;  p.matrix[9] = 0;  p.matrix[10] = 1;
    p.matrix[12] = 100; p.matrix[13] = -25; p.matrix[14] = 7.5f;
    p.matrix[15] = 1;

    N2Scene dst;
    WInstStats st;
    memset(&dst, 0, sizeof dst);
    memset(&st, 0, sizeof st);
    assert(winst_place_mesh(&dst, &src, p.matrix, "XO_TEST", &st) == 1);
    assert(dst.count == 1 && dst.meshes[0].inst == 1);
    assert(strcmp(dst.meshes[0].aname, "XO_TEST") == 0);
    assert(close3(dst.meshes[0].verts + 0, 100.0f, -25.0f, 7.5f));
    assert(close3(dst.meshes[0].verts + 5, 100.0f, -23.0f, 7.5f));
    assert(close3(dst.meshes[0].verts + 10, 99.0f, -25.0f, 7.5f));
    assert(dst.meshes[0].verts != src.verts && dst.meshes[0].idx != src.idx);
    assert(dst.meshes[0].vcol != src.vcol);
    assert(dst.meshes[0].cat == src.cat && dst.meshes[0].texkey == src.texkey);
    assert(dst.meshes[0].scen == src.scen && dst.meshes[0].vrepair == src.vrepair);
    assert(strcmp(dst.meshes[0].sname, src.sname) == 0);

    float identity[16] = {
        1, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 1, 0, 0, 0, 0, 1,
    };
    src.verts[0] = 100000000.0f;
    assert(winst_place_mesh(&dst, &src, identity, "XO_TEST", &st) == 1);
    assert(dst.count == 2);
    long live_before_rejections = winst_test_placement_live_allocations();
    const float invalid[] = { NAN, INFINITY, -INFINITY, 100000008.0f };
    for (int i = 0; i < (int)(sizeof invalid / sizeof invalid[0]); i++) {
        src.verts[0] = invalid[i];
        assert(winst_place_mesh(&dst, &src, identity, "XO_TEST", &st) == 0);
        assert(dst.count == 2 && st.rejected_meshes == i + 1);
        assert(winst_test_placement_live_allocations() == live_before_rejections);
    }
    src.verts[0] = 0;
    free_scene(&dst);
}

static long add_leaf(unsigned char *buf, long pos, unsigned long magic,
                     const unsigned char *body, long body_len) {
    put_u32(buf + pos, magic);
    put_u32(buf + pos + 4, (unsigned long)body_len);
    memcpy(buf + pos + 8, body, (size_t)body_len);
    return pos + 8 + body_len;
}

static void test_empty_prototype(void) {
    enum { KEY = 0x12345678 };
    unsigned char model[512], header[192], mesh[68], filler[8];
    memset(header, 0, sizeof header); memset(mesh, 0, sizeof mesh);
    memset(filler, 0x11, sizeof filler);
    put_u32(header + 0x10, KEY);
    for (int i = 0; i < 3; i++) {
        put_u32(header + 32 + 4*i, 0x7f7fffff);
        put_u32(header + 48 + 4*i, 0xff7fffff);
    }
    memcpy(header + 0xa4, "AN_EMPTY_MODEL", sizeof "AN_EMPTY_MODEL");
    put_u32(mesh + 8, 16);
    for (int kind = 0; kind < 10; kind++) {
        long n = 0;
        n = add_leaf(model, n, 0x00134011u, header, sizeof header);
        long texture = n;
        n = add_leaf(model, n, 0x00134012u, filler, kind == 7 ? sizeof filler : 0);
        long container = n; n += 8;
        n = add_leaf(model, n, 0x00134900u, mesh, sizeof mesh);
        n = add_leaf(model, n, 0x00134b01u, filler, sizeof filler);
        n = add_leaf(model, n, 0x00134b02u, filler, sizeof filler);
        n = add_leaf(model, n, 0x00134b03u, filler, sizeof filler);
        put_u32(model + container, 0x80134100u);
        put_u32(model + container + 4, (unsigned long)(n - container - 8));
        if (kind == 1) put_u32(model + 8 + 32, 0); /* bad bounds */
        if (kind == 2) put_u32(model + container + 8 + 8 + 52, 1); /* geometry count */
        if (kind == 3) model[n - 1] = 0; /* non-filler index */
        if (kind == 4) n--; /* truncated leaf */
        if (kind == 6) model[container + 8 + 8 + sizeof mesh + 8] = 0; /* non-filler vertex */
        if (kind == 7) model[texture + 8] = 0; /* nonempty texture list */
        if (kind == 8) put_u32(model + texture, 0x00134013u); /* missing texture leaf */
        if (kind == 9) n = add_leaf(model, n, 0x00134012u, filler, 0); /* duplicate */
        WInstLibrary library = {0}; WInstStats stats = {0};
        WInstPlacement placement = {0}; placement.model_keys[0] = kind == 5 ? KEY + 1 : KEY;
        winst_collect_model(&library, model, 0, n, NULL, 0);
        const WInstProto *proto = winst_library_resolve(&library, &placement, "AN_EMPTY_MODEL", &stats);
        if (kind == 0) {
            assert(proto && proto->scene.count == 0 && stats.missing_models == 0);
            assert(stats.keyed_models == 1);
        } else assert(!proto && stats.missing_models == 1);
        winst_library_free(&library);
    }
}

static void make_instance_record(unsigned char record[64], int type,
                                 float x0, float y0, float x1, float y1) {
    memset(record, 0, 64);
    put_f32(record + 0x00, x0);
    put_f32(record + 0x04, y0);
    put_f32(record + 0x08, -1.0f);
    put_f32(record + 0x0c, x1);
    put_f32(record + 0x10, y1);
    put_f32(record + 0x14, 1.0f);
    put_u16(record + 0x18, (unsigned int)type);
    put_f32(record + 0x20, 0.5f * (x0 + x1));
    put_f32(record + 0x24, 0.5f * (y0 + y1));
    for (int i = 0; i < 3; i++) put_s16(record + 0x2c + 2 * (i * 3 + i), 8192);
}

static long add_section(unsigned char *buf, long pos, int region_id,
                        const char *type_name,
                        const unsigned char *placements, int placement_count) {
    unsigned char info[60], type[68], instances[12 + 5 * 64];
    assert(placement_count >= 0 && placement_count <= 5);
    memset(info, 0, sizeof info);
    memset(type, 0, sizeof type);
    memset(instances, 0x11, 12);
    put_u32(info + 0x0c, (unsigned long)region_id);
    snprintf((char *)type, 32, "%s", type_name);
    memcpy(instances + 12, placements, (size_t)placement_count * 64);

    long section = pos;
    pos += 8;
    pos = add_leaf(buf, pos, 0x00034101ul, info, sizeof info);
    pos = add_leaf(buf, pos, 0x00034102ul, type, sizeof type);
    pos = add_leaf(buf, pos, 0x00034103ul, instances,
                   12 + (long)placement_count * 64);
    put_u32(buf + section, 0x80034100ul);
    put_u32(buf + section + 4, (unsigned long)(pos - section - 8));
    return pos;
}

static long add_model(unsigned char *buf, long pos, const char *name) {
    unsigned char model[512], header[128], verts[72], idx[6];
    memset(model, 0, sizeof model);
    memset(header, 0, sizeof header);
    memset(verts, 0, sizeof verts);
    memset(idx, 0, sizeof idx);
    snprintf((char *)header, 32, "%s", name);
    for (int i = 0; i < 16; i++)
        put_f32(header + 0x40 + i * 4, i % 5 == 0 ? 1.0f : 0.0f);
    put_f32(verts + 24, 1.0f);
    put_f32(verts + 48 + 4, 1.0f);
    put_u16(idx + 0, 0);
    put_u16(idx + 2, 1);
    put_u16(idx + 4, 2);
    long model_len = 0;
    model_len = add_leaf(model, model_len, 0x00134011ul, header, sizeof header);
    model_len = add_leaf(model, model_len, 0x00134b01ul, verts, sizeof verts);
    model_len = add_leaf(model, model_len, 0x00134b03ul, idx, sizeof idx);
    put_u32(buf + pos, 0x80134010ul);
    put_u32(buf + pos + 4, (unsigned long)model_len);
    memcpy(buf + pos + 8, model, (size_t)model_len);
    return pos + 8 + model_len;
}

typedef struct {
    int count;
    char name[32];
    WInstPlacement placement;
} VisitCapture;

static int capture_placement(const WInstPlacement *placement,
                             const char *type_name, void *userdata) {
    VisitCapture *capture = (VisitCapture *)userdata;
    capture->count++;
    capture->placement = *placement;
    snprintf(capture->name, sizeof capture->name, "%s", type_name);
    return 1;
}

static void test_section_collection(void) {
    unsigned char data[1024], first[2 * 64], second[64];
    memset(data, 0, sizeof data);
    make_instance_record(first + 0, 0, -2.0f, -2.0f, 2.0f, 2.0f);
    make_instance_record(first + 64, 0, 50.0f, 50.0f, 52.0f, 52.0f);
    make_instance_record(second, 1, -1.0f, -1.0f, 1.0f, 1.0f);
    long used = 0;
    used = add_section(data, used, 17, "XO_NEAR", first, 2);
    used = add_section(data, used, 23, "XO_INVALID", second, 1);

    VisitCapture capture;
    WInstStats stats;
    memset(&capture, 0, sizeof capture);
    memset(&stats, 0, sizeof stats);
    assert(winst_test_collect_placements(data, used, 0.0f, 0.0f, 5.0f,
                                         capture_placement, &capture, &stats) == 1);
    assert(capture.count == 1);
    assert(strcmp(capture.name, "XO_NEAR") == 0);
    assert(capture.placement.type_index == 0);
    assert(stats.instances_seen == 3);
    assert(stats.instances_in_range == 2);
    assert(stats.rejected_meshes == 1);

    unsigned char nested[sizeof data + 8];
    put_u32(nested, 0x80000001ul);
    put_u32(nested + 4, (unsigned long)used);
    memcpy(nested + 8, data, (size_t)used);
    memset(&capture, 0, sizeof capture);
    memset(&stats, 0, sizeof stats);
    assert(winst_test_collect_placements(nested, used + 8,
                                         0.0f, 0.0f, 5.0f,
                                         capture_placement, &capture, &stats) == 1);
    assert(capture.count == 1 && stats.instances_seen == 3);
    assert(winst_test_collect_placements(data, used - 1,
                                         0.0f, 0.0f, 5.0f,
                                         capture_placement, &capture, &stats) == 0);
    assert(winst_test_collect_placements(nested, used + 7,
                                         0.0f, 0.0f, 5.0f,
                                         capture_placement, &capture, &stats) == 0);
}

static void test_instance_failure_aborts(void) {
    float verts[] = {
        NAN, 0, 0, 0, 0,
        1, 0, 0, 0, 0,
        0, 1, 0, 0, 0,
    };
    uint16_t idx[] = {0, 1, 2};
    N2Mesh mesh;
    WInstProto proto;
    WInstLibrary library;
    N2Scene scene, vista;
    WInstStats stats;
    WInstBuildVisit build;
    WInstPlacement placement;
    memset(&mesh, 0, sizeof mesh);
    memset(&proto, 0, sizeof proto);
    memset(&library, 0, sizeof library);
    memset(&scene, 0, sizeof scene);
    memset(&vista, 0, sizeof vista);
    memset(&stats, 0, sizeof stats);
    memset(&placement, 0, sizeof placement);
    mesh.verts = verts;
    mesh.nverts = 3;
    mesh.idx = idx;
    mesh.nidx = 3;
    mesh.cat = N2_OTHER;
    proto.scene.meshes = &mesh;
    proto.scene.count = 1;
    proto.name_hash = winst_name_key("XO_FAIL", proto.name);
    library.items = &proto;
    library.count = 1;
    for (int i = 0; i < 16; i++) placement.matrix[i] = i % 5 == 0 ? 1.0f : 0.0f;
    build.library = &library;
    build.scene = &scene;
    build.vista = &vista;
    build.stats = &stats;

    assert(winst_build_visit(&placement, "XO_FAIL", &build) == 0);
    assert(scene.count == 0 && vista.count == 0);
    assert(stats.rejected_meshes == 1);
}

static void test_ground_stage_eligibility_and_failure(void) {
    float verts[] = {
        0, 0, 0, 0, 0,
        1, 0, 0, 0, 0,
        0, 1, 0, 0, 0,
    };
    uint16_t idx[] = {0, 1, 2};
    N2Mesh mesh[2];
    WInstProto proto[2];
    WInstLibrary library;
    N2Scene scene, vista;
    WInstStats stats;
    memset(mesh, 0, sizeof mesh);
    memset(proto, 0, sizeof proto);
    memset(&library, 0, sizeof library);
    mesh[0].verts = verts;
    mesh[0].nverts = 3;
    mesh[0].idx = idx;
    mesh[0].nidx = 3;
    mesh[0].cat = N2_ROAD;
    proto[0].scene.meshes = mesh;
    proto[0].scene.count = 1;
    proto[0].has_matrix = 1;
    proto[0].matrix[0] = proto[0].matrix[5] = proto[0].matrix[10] =
        proto[0].matrix[15] = 1.0f;
    proto[0].matrix[12] = 7.0f;
    winst_name_key("TRN_GROUND", proto[0].name);
    library.items = proto;
    library.count = 1;

    memset(&scene, 0, sizeof scene);
    memset(&vista, 0, sizeof vista);
    memset(&stats, 0, sizeof stats);
    assert(winst_place_ground_prototypes(&library, &scene, &vista, &stats) == 1);
    assert(scene.count == 1 && near(scene.meshes[0].verts[0], 7.0f));
    assert(stats.own_matrix_meshes == 1);
    free_scene(&scene);

    proto[1] = proto[0];
    library.count = 2;
    memset(&scene, 0, sizeof scene);
    memset(&vista, 0, sizeof vista);
    memset(&stats, 0, sizeof stats);
    assert(winst_place_ground_prototypes(&library, &scene, &vista, &stats) == 1);
    assert(scene.count == 2);
    assert(near(scene.meshes[0].verts[0], 0.0f));
    assert(near(scene.meshes[1].verts[0], 0.0f));
    assert(stats.own_matrix_meshes == 0);
    free_scene(&scene);

    library.count = 1;
    proto[0].scene.count = 2;
    mesh[1] = mesh[0];
    mesh[1].cat = N2_OTHER;
    memset(&scene, 0, sizeof scene);
    memset(&vista, 0, sizeof vista);
    memset(&stats, 0, sizeof stats);
    assert(winst_place_ground_prototypes(&library, &scene, &vista, &stats) == 1);
    assert(scene.count == 1 && near(scene.meshes[0].verts[0], 0.0f));
    assert(stats.own_matrix_meshes == 0);
    free_scene(&scene);

    proto[0].scene.count = 1;
    verts[0] = NAN;
    memset(&scene, 0, sizeof scene);
    memset(&vista, 0, sizeof vista);
    memset(&stats, 0, sizeof stats);
    assert(winst_place_ground_prototypes(&library, &scene, &vista, &stats) == 0);
    assert(scene.count == 0 && vista.count == 0);
    assert(stats.rejected_meshes == 1);
    verts[0] = 0.0f;
}

static int write_fixture_file(const char *path,
                              const unsigned char *data, long len) {
    FILE *file = fopen(path, "wb");
    if (!file) return 0;
    size_t written = fwrite(data, 1, (size_t)len, file);
    int closed = fclose(file);
    return written == (size_t)len && closed == 0;
}

/* Synthetic bytes only. Catch selecting a display-name collision instead of
 * the type record's explicit key, or inventing an unlisted LOD/name fallback. */
static long add_keyed_model(unsigned char *buf, long pos, const char *name,
                            uint32_t key, float width) {
    unsigned char header[8 + 192], verts[72], idx[6], slot[8];
    memset(header, 0, sizeof header); memset(header, 0x11, 8);
    memset(verts, 0, sizeof verts); memset(slot, 0, sizeof slot);
    put_u32(header + 8 + 0x10, key);
    for (int i = 0; i < 16; i++)
        put_f32(header + 8 + 0x40 + i * 4, i % 5 == 0 ? 1.0f : 0.0f);
    snprintf((char *)header + 8 + 0xa4, 28, "%s", name);
    if (!strncmp(name, "XT_", 3)) memcpy(header + 8 + 0x24, "mmRBl", 5);
    put_f32(verts + 24, width); put_f32(verts + 48 + 4, 1.0f);
    put_f32(verts + 24 + 16, 0.75f);
    put_u16(idx, 0); put_u16(idx + 2, 1); put_u16(idx + 4, 2);
    put_u32(slot, 0x1234);
    long start = pos; pos += 8;
    pos = add_leaf(buf, pos, 0x134011, header, sizeof header);
    pos = add_leaf(buf, pos, 0x134012, slot, sizeof slot);
    pos = add_leaf(buf, pos, 0x134b01, verts, sizeof verts);
    pos = add_leaf(buf, pos, 0x134b03, idx, sizeof idx);
    put_u32(buf + start, 0x80134010);
    put_u32(buf + start + 4, (unsigned long)(pos - start - 8));
    return pos;
}

static void test_builder_authored_model_keys(void) {
    const char *root = "build/world_instance_key_fixture";
    const char *companion_path = "build/world_instance_key_fixture/L4RA.BUN";
    const char *stream_path = "build/world_instance_key_fixture/STREAML4RA.BUN";
    assert(mkdir(root, 0777) == 0 || errno == EEXIST);
    unsigned char companion[256], stream[4096], placement[64];
    long clen = make_regions(companion, sizeof companion);
    assert(write_fixture_file(companion_path, companion, clen));
    const struct { uint32_t keys[3]; int count; float width; } cases[] = {
        {{0x20202020, 0x10101010, 0x30303030}, 1, 2.0f}, /* primary beats name */
        {{0x40404040, 0x20202020, 0x30303030}, 1, 2.0f}, /* B before Z */
        {{0x40404040, 0x50505050, 0x30303030}, 1, 3.0f}, /* explicit Z key */
        {{0, 0, 0x30303030}, 1, 3.0f},                /* skip empty slots */
        {{0x40404040, 0, 0}, 0, 0.0f},                /* no name substitution */
        {{0, 0, 0}, 1, 1.0f},                        /* old unkeyed format */
    };
    for (int c = 0; c < (int)(sizeof cases / sizeof cases[0]); c++) {
        memset(stream, 0, sizeof stream);
        long len = add_keyed_model(stream, 0, "XO_REUSED", 0x10101010, 1.0f);
        len = add_keyed_model(stream, len, "XO_REUSED", 0x20202020, 2.0f);
        len = add_keyed_model(stream, len, "XT_FOLIAGE_A", 0x30303030, 3.0f);
        make_instance_record(placement, 0, -1.0f, -1.0f, 1.0f, 1.0f);
        long section = len;
        len = add_section(stream, len, 17, "XO_REUSED", placement, 1);
        N2Leaf types[1]; int nt = 0;
        n2_find_leaves(stream, section + 8, len, 0x34102, types, &nt, 1);
        assert(nt == 1);
        for (int k = 0; k < 3; k++)
            put_u32(stream + types[0].off + 0x20 + k * 4, cases[c].keys[k]);
        assert(write_fixture_file(stream_path, stream, len));
        const char *requested[] = { "STREAML4RA" };
        N2Scene scene = {0}, vista = {0}; WInstStats stats = {0};
        assert(world_instance_build(&scene, &vista, root, requested, 1,
                                    0, 0, 5, NULL, 0, &stats) == 1);
        assert(scene.count == cases[c].count && vista.count == 0);
        assert(stats.missing_models == (cases[c].count == 0));
        assert(stats.keyed_models == (c < 4));
        assert(stats.lod_fallbacks == (c >= 1 && c <= 3));
        assert(stats.unkeyed_models == (c == 5));
        if (scene.count) {
            uint32_t key=cases[c].width==3.0f?0x30303030:
                         cases[c].width==2.0f?0x20202020:0x10101010;
            assert(scene.meshes[0].world_model_key==key);
            uint32_t base=key;
            for(int lod=0;lod<3;lod++)if(cases[c].keys[lod]) {base=cases[c].keys[lod];break;}
            assert(scene.meshes[0].world_base_model_key==base);
            assert(near(scene.meshes[0].verts[5], cases[c].width));
            assert(scene.meshes[0].nidx == 3 && scene.meshes[0].idx[2] == 2);
            assert(near(scene.meshes[0].verts[8], 0.75f));
            assert(scene.meshes[0].texkey == 0x1234);
            if (cases[c].width == 3.0f) {
                assert(scene.meshes[0].scen == N2_SC_TREE);
                assert(strcmp(scene.meshes[0].sname, "XT_FOLIAGE_A") == 0);
            }
        }
        free_scene(&scene); free_scene(&vista);
    }
    remove(companion_path); remove(stream_path); rmdir(root);
}

static void test_road_sign_family_placements(void) {
    const char *root="build/world_instance_sign_fixture";
    const char *cp="build/world_instance_sign_fixture/L4RA.BUN";
    const char *sp="build/world_instance_sign_fixture/STREAML4RA.BUN";
    const struct {const char *name;int movable;} cases[]={
        {"XS_Speed35_1a_00",1},{"XS_WarnCurve_1a_00",1},
        {"XS_NoParkAnytime_1a_00",1},{"XS_NoParkingA_1a_00",1},
        {"XS_SignalAhead_1a_00",1},{"XS_DoNotEnter_1a_00",1},
        {"XS_Yeild_1a_00",1},{"XS_SlowTraffic_1a_00",1},
        {"XS_CurvyRd_1a_00",1},{"XS_FreewayEnds_1a_00",1},
        {"XS_35FT_1a_00",1},{"XS_MedianPoleL_1a_00",1},
        {"XS_ChevronTallA_1a_00",1},
        {"XS_BurgerKing_1a_00",0},{"XS_Freeway_Navy_G_1a_00",0},
        {"XS_SignBoardF_1a_00",0},{"XB_BUILDING_1a_00",0}
    };
    assert(mkdir(root,0777)==0 || errno==EEXIST);
    unsigned char companion[256],stream[4096],placements[128];
    long clen=make_regions(companion,sizeof companion);assert(write_fixture_file(cp,companion,clen));
    for(unsigned c=0;c<sizeof cases/sizeof cases[0];c++) {
        long len=add_keyed_model(stream,0,cases[c].name,0xabc000u+c,1);
        make_instance_record(placements,0,-1,-1,1,1);
        make_instance_record(placements+64,0,2,-1,4,1);
        long section=len;len=add_section(stream,len,17,cases[c].name,placements,2);
        N2Leaf types[1];int nt=0;n2_find_leaves(stream,section+8,len,0x34102,types,&nt,1);assert(nt==1);
        /* Unknown first key uses a valid source LOD, without changing eligibility. */
        put_u32(stream+types[0].off+0x20,0xeee000u+c);
        put_u32(stream+types[0].off+0x24,0xabc000u+c);
        assert(write_fixture_file(sp,stream,len));
        const char *requested[]={"STREAML4RA"};N2Scene scene={0},vista={0};WInstStats stats={0};
        assert(world_instance_build(&scene,&vista,root,requested,1,0,0,10,NULL,0,&stats));
        assert(scene.count==2 && vista.count==0 && stats.lod_fallbacks==2);
        for(int i=0;i<2;i++)assert((scene.meshes[i].prop_id!=0)==cases[c].movable);
        if(cases[c].movable)assert(scene.meshes[0].prop_id!=scene.meshes[1].prop_id);
        free_scene(&scene);free_scene(&vista);
    }
    remove(cp);remove(sp);rmdir(root);
}

static long fixture_group(unsigned char *dst, const char *name,
                           const unsigned *refs, int count) {
    long size = (52 + 2 * count + 3) & ~3;
    memset(dst, 0, (size_t)size);
    strcpy((char *)dst + 8, name);
    uint32_t hash = 0xffffffffu;
    for (const char *p=name; *p; p++) hash=hash*33u+(unsigned char)*p;
    put_u32(dst+40,hash);put_u32(dst+48,(unsigned)count);
    for (int i=0;i<count;i++) put_u16(dst+52+2*i,refs[i]);
    return size;
}

/* Selection may hide trackside dressing; it must never remove the ground.
 * Road and terrain meshes reach the scene through winst_place_ground_prototypes,
 * which runs over the model library before the section walk and takes no
 * selection, and winst_build_visit then skips every ROAD/TERRAIN mesh. Delete
 * either half and a raced event opens a hole in the world.
 *
 * This matters on real data (M161): 1292 authored placements across 17 L4RB and
 * L4RC events carry road-named prototypes (TRN_ROADpiece*, TRN_ROADskid*) and
 * are exclusive to one event's group, so a sibling event's selection does hide
 * those placements. It stays safe only because of the two rules above. */
static void test_selection_never_hides_ground(void) {
    const char *root="build/world_instance_ground_fixture";
    const char *cp="build/world_instance_ground_fixture/L4RA.BUN";
    const char *sp="build/world_instance_ground_fixture/STREAML4RA.BUN";
    assert(mkdir(root,0777)==0 || errno==EEXIST);
    unsigned char companion[1024],stream[8192],roads[2*64],walls[2*64],ov[24]={0},groups[256];
    long clen=make_regions(companion,sizeof companion), glen=0;
    /* override 0: a ROAD-classified placement, exclusive to event 7
       override 1: a wall placement, exclusive to event 7
       override 2: a wall placement, exclusive to event 8 */
    const unsigned g7[]={0,1}, g8[]={2};
    glen+=fixture_group(groups+glen,"BARRIERS_7",g7,2);
    glen+=fixture_group(groups+glen,"BARRIERS_8",g8,1);
    const unsigned sec[]={17,23,23}, row[]={0,0,1};
    for(int i=0;i<3;i++){put_u16(ov+8*i,sec[i]);put_u16(ov+8*i+2,row[i]);put_u16(ov+8*i+6,1);}
    clen=add_leaf(companion,clen,0x34107,ov,sizeof ov);
    clen=add_leaf(companion,clen,0x34108,groups,glen);
    assert(write_fixture_file(cp,companion,clen));

    /* "ROAD" in the authored name is what n2_mesh_category keys on. */
    long slen=add_keyed_model(stream,0,"XB_ROADSLAB",0x11112222,4);
    slen=add_keyed_model(stream,slen,"XB_WALLPANEL",0x33334444,4);
    /* The drivable surface is an authored world-space chunk, so its records
       carry the identity transform -- that is what makes it the ground pass's
       to own and keeps it out of reach of the scenery selection. A transformed
       record would make it an ordinary instance instead, which
       test_ground_prototype_follows_its_instance_transform covers. */
    for(int i=0;i<2;i++){
        make_instance_record(roads+64*i,0,-2,-2,2,2);
        make_instance_record(walls+64*i,0,(float)(i*4+0),2,(float)(i*4+4),4);
    }
    slen=add_section(stream,slen,17,"XB_ROADSLAB",roads,2);
    slen=add_section(stream,slen,23,"XB_WALLPANEL",walls,2);
    assert(write_fixture_file(sp,stream,slen));

    const char *bundles[]={"STREAML4RA"};
    /* event, total meshes, placements the selection hides */
    const struct {int event,count;long hidden;} cases[]={{0,3,0},{7,2,1},{8,2,2}};
    for(int i=0;i<3;i++){
        N2Scene scene={0},vista={0};WInstStats stats;
        assert(world_instance_build_for_event(&scene,&vista,root,bundles,1,0,0,100,NULL,0,&stats,cases[i].event));
        assert(scene.count==cases[i].count && vista.count==0);
        assert(stats.scenery_hidden==cases[i].hidden);
        assert(stats.scenery_effective==cases[i].event);
        int nroad=0;
        for(int j=0;j<scene.count;j++)
            if(scene.meshes[j].cat==N2_ROAD||scene.meshes[j].cat==N2_TERRAIN)nroad++;
        /* The invariant. Event 8 hides the road-named placement itself, yet the
           drivable mesh is still there, placed once from the library. */
        assert(nroad==1);
        free_scene(&scene);free_scene(&vista);
    }
    remove(cp);remove(sp);rmdir(root);
}

/* A ground-classified prototype reached by a record that carries a transform is
 * an instanced object, not a world-space chunk. Retail data proves the
 * partition: across every shipped bundle no ground prototype is reached by both
 * an identity and a transformed record, and L4RA alone had 66 transformed ones
 * -- XO_RoadBarrierB, TRN_OldTownGrass and TRN_wallguardpost02 collapsed onto
 * the map origin, TRN_BushBottomwall_02 stranded 203 m from its record. */
static void test_ground_prototype_follows_its_instance_transform(void) {
    const char *root="build/world_instance_ground_xform_fixture";
    const char *cp="build/world_instance_ground_xform_fixture/L4RA.BUN";
    const char *sp="build/world_instance_ground_xform_fixture/STREAML4RA.BUN";
    assert(mkdir(root,0777)==0 || errno==EEXIST);
    unsigned char companion[1024],stream[8192],slabs[2*64];
    long clen=make_regions(companion,sizeof companion);
    assert(write_fixture_file(cp,companion,clen));

    /* "ROAD" in the authored name is what n2_mesh_category keys on. */
    long slen=add_keyed_model(stream,0,"XB_ROADSLAB",0x11112222,4);
    make_instance_record(slabs+0,0,  2,  6,   6, 10);   /* T = ( 4, 8) */
    make_instance_record(slabs+64,0,-14,-10, -10,-6);   /* T = (-12,-8) */
    slen=add_section(stream,slen,17,"XB_ROADSLAB",slabs,2);
    assert(write_fixture_file(sp,stream,slen));

    const char *bundles[]={"STREAML4RA"};
    N2Scene scene={0},vista={0};WInstStats stats;
    assert(world_instance_build(&scene,&vista,root,bundles,1,0,0,100,NULL,0,&stats)==1);
    /* One mesh per record, at that record's matrix -- never one copy at the
       prototype origin standing in for both. */
    assert(scene.count==2 && vista.count==0);
    assert(stats.own_matrix_meshes==0);
    int at_first=0,at_second=0,at_origin=0;
    for(int i=0;i<scene.count;i++){
        assert(scene.meshes[i].cat==N2_ROAD);
        float x=scene.meshes[i].verts[0],y=scene.meshes[i].verts[1];
        if(near(x,4.0f)&&near(y,8.0f))at_first++;
        else if(near(x,-12.0f)&&near(y,-8.0f))at_second++;
        else if(near(x,0.0f)&&near(y,0.0f))at_origin++;
    }
    assert(at_first==1 && at_second==1 && at_origin==0);
    free_scene(&scene);free_scene(&vista);

    /* The same prototype reached only by identity records keeps the chunk
       contract: emitted once by the ground pass, whatever the record count. */
    memset(stream,0,sizeof stream);
    slen=add_keyed_model(stream,0,"XB_ROADSLAB",0x11112222,4);
    make_instance_record(slabs+0,0,-2,-2,2,2);
    make_instance_record(slabs+64,0,-2,-2,2,2);
    slen=add_section(stream,slen,17,"XB_ROADSLAB",slabs,2);
    assert(write_fixture_file(sp,stream,slen));
    memset(&scene,0,sizeof scene);memset(&vista,0,sizeof vista);
    assert(world_instance_build(&scene,&vista,root,bundles,1,0,0,100,NULL,0,&stats)==1);
    assert(scene.count==1 && scene.meshes[0].cat==N2_ROAD);
    assert(near(scene.meshes[0].verts[0],0.0f));
    free_scene(&scene);free_scene(&vista);

    /* The authored LOD alternatives and the bundle's duplicated copies of the
       same object must all be claimed, not just the one the resolver picks:
       an unclaimed ground sibling is still emitted at the prototype origin. */
    memset(stream,0,sizeof stream);
    slen=add_keyed_model(stream,0,"XB_ROADSLAB_1A",0xaaaa0001,4);
    slen=add_keyed_model(stream,slen,"XB_ROADSLAB_1B",0xbbbb0002,4);
    slen=add_keyed_model(stream,slen,"XB_ROADSLAB_1A",0xaaaa0001,4); /* duplicate */
    make_instance_record(slabs+0,0,2,6,6,10);   /* T = (4, 8) */
    long sec=slen;
    slen=add_section(stream,slen,17,"XB_ROADSLAB_1A",slabs,1);
    {
        N2Leaf types[1]; int nt=0;
        n2_find_leaves(stream,sec+8,slen,0x34102,types,&nt,1);
        assert(nt==1);
        put_u32(stream+types[0].off+0x20,0xaaaa0001ul);
        put_u32(stream+types[0].off+0x24,0xbbbb0002ul);
    }
    assert(write_fixture_file(sp,stream,slen));
    memset(&scene,0,sizeof scene);memset(&vista,0,sizeof vista);
    assert(world_instance_build(&scene,&vista,root,bundles,1,0,0,100,NULL,0,&stats)==1);
    assert(scene.count==1 && scene.meshes[0].cat==N2_ROAD);
    assert(near(scene.meshes[0].verts[0],4.0f) && near(scene.meshes[0].verts[1],8.0f));
    free_scene(&scene);free_scene(&vista);

    remove(cp);remove(sp);rmdir(root);
}

/* Missing event filtering used to emit every race's props; filtering by model
 * name instead would also remove the identically named ordinary neighbors. */
static void test_scenery_event_assembly(void) {
    const char *root="build/world_instance_event_fixture";
    const char *cp="build/world_instance_event_fixture/L4RA.BUN";
    const char *sp="build/world_instance_event_fixture/STREAML4RA.BUN";
    assert(mkdir(root,0777)==0 || errno==EEXIST);
    unsigned char companion[1024],stream[4096],placements[5*64],ov[32]={0},groups[256];
    long clen=make_regions(companion,sizeof companion), glen=0;
    const unsigned a[]={0,1,2}, b[]={1,3}, smoke[]={2}, career[]={3};
    glen+=fixture_group(groups+glen,"BARRIERS_7",a,3);
    glen+=fixture_group(groups+glen,"PLAYER_BARRIERS_8",b,2);
    glen+=fixture_group(groups+glen,"SMOKEABLE",smoke,1);
    glen+=fixture_group(groups+glen,"BARRIERS_CAREER2",career,1);
    const unsigned rows[]={0,1,2,4},refs[]={1,2,2,2};
    for(int i=0;i<4;i++){put_u16(ov+8*i,17);put_u16(ov+8*i+2,rows[i]);put_u16(ov+8*i+6,refs[i]);}
    clen=add_leaf(companion,clen,0x34107,ov,sizeof ov);
    clen=add_leaf(companion,clen,0x34108,groups,glen);
    assert(write_fixture_file(cp,companion,clen));
    long slen=add_keyed_model(stream,0,"XB_SAME_MODEL",0x12345678,4);
    N2Leaf vb[1];int nvb=0;
    n2_find_leaves(stream,0,slen,0x134b01,vb,&nvb,1);assert(nvb==1);
    /* Vertical 4 m wide, 3 m high wall, eligible in the real collider path. */
    put_f32(stream+vb[0].off+48+4,0);
    put_f32(stream+vb[0].off+48+8,3);
    for(int i=0;i<5;i++){
        make_instance_record(placements+64*i,0,(float)(i*10),-1,(float)(i*10+4),1);
        put_f32(placements+64*i+0x20,(float)(i*10));
    }
    slen=add_section(stream,slen,17,"XB_SAME_MODEL",placements,5);
    assert(write_fixture_file(sp,stream,slen));
    const char *bundles[]={"STREAML4RA"};
    const struct {int event,count;unsigned rows;} cases[]={
        {0,5,31},{-1,2,12},{7,4,15},{8,4,30},{-4,3,28},{-3,2,12},{-1,2,12}};
    uint64_t identities[5]={0};
    for(unsigned i=0;i<sizeof cases/sizeof *cases;i++){
        N2Scene scene={0},vista={0};WInstStats stats;
        assert(world_instance_build_for_event(&scene,&vista,root,bundles,1,0,0,100,NULL,0,&stats,cases[i].event));
        assert(scene.count==cases[i].count && vista.count==0);
        /* Selection reports the requested event, including an absent own group. */
        assert(stats.scenery_effective==cases[i].event);
        unsigned seen=0;
        for(int j=0;j<scene.count;j++){
            int row=(int)lroundf(scene.meshes[j].verts[0]/10);
            assert(row>=0&&row<5);seen|=1u<<row;
            assert(scene.meshes[j].nidx==3 && scene.meshes[j].texkey==0x1234);
            assert(scene.meshes[j].placement_id);
            if(identities[row])assert(identities[row]==scene.meshes[j].placement_id);
            identities[row]=scene.meshes[j].placement_id;
            for(int other=0;other<5;other++)if(other!=row && identities[other])
                assert(identities[row]!=identities[other]);
        }
        assert(seen==cases[i].rows);
        float ob[5][4],oz[5][2];int src[5];
        int nwall=phys_collect_walls(&scene,ob,src,oz,5);
        assert(nwall==cases[i].count);
        for(int row=0;row<5;row++) {
            float p[3]={(float)(row*10+1),0.5f,0.5f},v[2]={0,-1};
            int hits=collide_walls(p,v,(const float(*)[4])ob,(const float(*)[2])oz,
                                   nwall,1.0f,0.3f,1.8f,&scene,src,NULL,0);
            assert(hits==((cases[i].rows>>row)&1u));
            assert(hits ? v[1]==0 : v[1]==-1);
        }
        free_scene(&scene);free_scene(&vista);
    }
    N2Scene scene={0},vista={0};WInstStats stats;
    /* A race without an own group keeps shared scenery while other events'
     * placements remain inactive, consistently with BUN collision selection. */
    assert(world_instance_build_for_event(&scene,&vista,root,bundles,1,0,0,100,NULL,0,&stats,999));
    assert(scene.count==2 && vista.count==0 && stats.scenery_hidden==3);
    assert(stats.scenery_effective==999);
    {   unsigned seen=0;
        for(int j=0;j<scene.count;j++){
            int row=(int)lroundf(scene.meshes[j].verts[0]/10);
            assert(row>=0&&row<5);seen|=1u<<row;
        }
        assert(seen==12u);
    }
    free_scene(&scene);free_scene(&vista);
    memset(&scene,0,sizeof scene);memset(&vista,0,sizeof vista);
    /* Out-of-contract ids and corrupt tables still fail closed. */
    assert(!world_instance_build_for_event(&scene,&vista,root,bundles,1,0,0,10,NULL,0,&stats,-7));
    assert(!scene.count&&!vista.count);
    assert(!world_instance_build_for_event(&scene,&vista,root,bundles,1,0,0,10,NULL,0,&stats,65536));
    assert(!scene.count&&!vista.count);
    /* Every override is checked, including row 4 outside this local view.
     * Bad row, missing section, stale flags and duplicate targets fail atomically. */
    for(int badcase=0;badcase<4;badcase++) {
        unsigned char invalid[sizeof ov];memcpy(invalid,ov,sizeof ov);
        if(badcase==0)put_u16(invalid+24+2,65535);
        if(badcase==1)put_u16(invalid+24,999);
        if(badcase==2)put_u16(invalid+24+4,1);
        if(badcase==3)put_u16(invalid+24+2,0);
        long bad=make_regions(companion,sizeof companion);
        bad=add_leaf(companion,bad,0x34107,invalid,sizeof invalid);
        bad=add_leaf(companion,bad,0x34108,groups,glen);
        assert(write_fixture_file(cp,companion,bad));
        assert(!world_instance_build_for_event(&scene,&vista,root,bundles,1,0,0,10,NULL,0,&stats,-1));
        assert(!scene.count&&!vista.count);
    }
    remove(cp);remove(sp);rmdir(root);
}

static void test_positioned_model_name_boundaries(void) {
    unsigned char data[512], header[192]; char name[8];
    memset(header, 0, sizeof header);
    memcpy(header, "XO_OLD", 7);
    put_u32(header + 0x10, 0x10203040);
    /* An unterminated positioned field must not escape its leaf into the
       next chunk. Invalid/absent fields must retain the legacy result. */
    const struct { int length, mode; const char *want; } cases[] = {
        {128, 0, "XO_OLD"}, {192, 1, "XO_OLD"},
        {192, 2, "XO_OLD"}, {192, 3, "XT_LONG"},
        {192, 4, "XT_END"}, {192, 0, "XO_OLD"},
    };
    for (int c = 0; c < (int)(sizeof cases / sizeof cases[0]); c++) {
        memset(header + 0xa4, 0, sizeof header - 0xa4);
        if (cases[c].mode == 1) memcpy(header + 0xa4, "XT_BAD!", 8);
        if (cases[c].mode == 2) memset(header + 0xa4, 'A', sizeof header - 0xa4);
        if (cases[c].mode == 3) memcpy(header + 0xa4, "XT_LONG_NAME", 13);
        if (cases[c].mode == 4) memcpy(header + 0xa4, "XT_END", 7);
        int len = cases[c].mode == 4 ? 0xa4 + 7 : cases[c].length;
        long used = add_leaf(data, 0, 0x134011, header, len);
        assert(winst_model_identity(data, 0, used, name, sizeof name) == 0x10203040);
        assert(strcmp(name, cases[c].want) == 0);
    }
    memset(name, 0xcc, sizeof name);
    assert(winst_model_identity(data, 0, 0, name, sizeof name) == 0);
    assert(name[0] == 0);
}

static void test_builder_uses_bounds_across_unmapped_sections(void) {
    const char *root = "build/world_instance_cross_section_fixture";
    assert(mkdir(root, 0777) == 0 || errno == EEXIST);
    unsigned char companion[256], stream[4096], car[64], decks[2 * 64];
    long companion_len = make_regions(companion, sizeof companion);
    memset(stream, 0, sizeof stream);
    long stream_len = 0;
    stream_len = add_model(stream, stream_len, "XO_CAR");
    stream_len = add_model(stream, stream_len, "XB_DECK");
    make_instance_record(car, 0, -1.0f, -1.0f, 1.0f, 1.0f);
    make_instance_record(decks, 0, -2.0f, -2.0f, 2.0f, 2.0f);
    make_instance_record(decks + 64, 0, 50.0f, 50.0f, 52.0f, 52.0f);
    stream_len = add_section(stream, stream_len, 17, "XO_CAR", car, 1);
    stream_len = add_section(stream, stream_len, 23, "XB_DECK", decks, 2);
    assert(write_fixture_file(
        "build/world_instance_cross_section_fixture/L4RD.BUN",
        companion, companion_len));
    assert(write_fixture_file(
        "build/world_instance_cross_section_fixture/STREAML4RD.BUN",
        stream, stream_len));

    N2Scene scene, vista;
    WInstStats stats;
    memset(&scene, 0, sizeof scene);
    memset(&vista, 0, sizeof vista);
    memset(&stats, 0, sizeof stats);
    const char *requested[] = { "STREAML4RD" };
    assert(world_instance_build(&scene, &vista, root, requested, 1,
                                0.0f, 0.0f, 5.0f,
                                NULL, 0, &stats) == 1);
    assert(strcmp(stats.bundle, "STREAML4RD") == 0);
    assert(stats.home_region == 17);
    assert(stats.regions_total == 1 && stats.regions_selected == 1);
    assert(scene.count == 2 && vista.count == 0);
    assert(stats.instances_seen == 3 && stats.instances_in_range == 2);
    assert(strcmp(scene.meshes[0].aname, "XO_CAR") == 0);
    assert(strcmp(scene.meshes[1].aname, "XB_DECK") == 0);
    free_scene(&scene);
    free_scene(&vista);

    remove("build/world_instance_cross_section_fixture/L4RD.BUN");
    remove("build/world_instance_cross_section_fixture/STREAML4RD.BUN");
    rmdir(root);
}

static void test_builder_home_atomicity_and_bundle_isolation(void) {
    const char *root = "build/world_instance_fixture";
    assert(mkdir(root, 0777) == 0 || errno == EEXIST);
    unsigned char companion[256], stream_a[512], stream_b[512], stream_c[2048];
    unsigned char placement[64];
    long companion_len = make_regions(companion, sizeof companion);
    make_instance_record(placement, 0, -1.0f, -1.0f, 1.0f, 1.0f);
    long stream_a_len = add_section(stream_a, 0, 23, "XO_WRONG", placement, 1);
    long stream_b_len = add_section(stream_b, 0, 17, "XO_HOME", placement, 1);
    unsigned char model[512], header[128], verts[72], idx[6];
    memset(model, 0, sizeof model);
    memset(header, 0, sizeof header);
    memset(verts, 0, sizeof verts);
    memset(idx, 0, sizeof idx);
    memcpy(header, "XO_FAIL", 8);
    for (int i = 0; i < 16; i++) put_f32(header + 0x40 + i * 4,
                                          i % 5 == 0 ? 1.0f : 0.0f);
    put_f32(verts + 24, 1.0f);
    put_f32(verts + 48 + 4, 1.0f);
    put_u16(idx + 0, 0);
    put_u16(idx + 2, 1);
    put_u16(idx + 4, 2);
    long model_len = 0;
    model_len = add_leaf(model, model_len, 0x00134011ul, header, sizeof header);
    model_len = add_leaf(model, model_len, 0x00134b01ul, verts, sizeof verts);
    model_len = add_leaf(model, model_len, 0x00134b03ul, idx, sizeof idx);
    put_u32(stream_c, 0x80134010ul);
    put_u32(stream_c + 4, (unsigned long)model_len);
    memcpy(stream_c + 8, model, (size_t)model_len);
    make_instance_record(placement, 0, -1.0f, -1.0f, 1.0f, 1.0f);
    put_f32(placement + 0x20, NAN);
    long stream_c_len = add_section(stream_c, 8 + model_len, 17,
                                    "XO_FAIL", placement, 1);
    assert(write_fixture_file("build/world_instance_fixture/L4RA.BUN",
                              companion, companion_len));
    assert(write_fixture_file("build/world_instance_fixture/L4RB.BUN",
                              companion, companion_len));
    assert(write_fixture_file("build/world_instance_fixture/L4RC.BUN",
                              companion, companion_len));
    assert(write_fixture_file("build/world_instance_fixture/STREAML4RA.BUN",
                              stream_a, stream_a_len));
    assert(write_fixture_file("build/world_instance_fixture/STREAML4RB.BUN",
                              stream_b, stream_b_len));
    assert(write_fixture_file("build/world_instance_fixture/STREAML4RC.BUN",
                              stream_c, stream_c_len));

    N2Mesh scene_sentinel, vista_sentinel;
    memset(&scene_sentinel, 0, sizeof scene_sentinel);
    memset(&vista_sentinel, 0, sizeof vista_sentinel);
    scene_sentinel.cat = 77;
    vista_sentinel.cat = 88;
    N2Scene scene = { &scene_sentinel, 1, 1 };
    N2Scene vista = { &vista_sentinel, 1, 1 };
    WInstStats stats;
    const char *only_wrong[] = { "STREAML4RA" };
    memset(&stats, 0, sizeof stats);
    assert(world_instance_build(&scene, &vista, root, only_wrong, 1,
                                0.0f, 0.0f, 5.0f,
                                NULL, 0, &stats) == 0);
    assert(scene.meshes == &scene_sentinel && scene.count == 1 && scene.cap == 1);
    assert(vista.meshes == &vista_sentinel && vista.count == 1 && vista.cap == 1);
    assert(scene.meshes[0].cat == 77 && vista.meshes[0].cat == 88);
    assert(stats.home_region == 17 && stats.bundle[0] == 0);

    const char *forced_failure[] = { "STREAML4RC" };
    memset(&stats, 0, sizeof stats);
    assert(world_instance_build(&scene, &vista, root, forced_failure, 1,
                                0.0f, 0.0f, 5.0f,
                                NULL, 0, &stats) == 0);
    assert(scene.meshes == &scene_sentinel && scene.count == 1 && scene.cap == 1);
    assert(vista.meshes == &vista_sentinel && vista.count == 1 && vista.cap == 1);
    assert(scene.meshes[0].cat == 77 && vista.meshes[0].cat == 88);
    assert(stats.rejected_meshes == 1);

    memset(&scene, 0, sizeof scene);
    memset(&vista, 0, sizeof vista);
    memset(&stats, 0, sizeof stats);
    const char *requested[] = { "STREAML4RA", "STREAML4RB" };
    assert(world_instance_build(&scene, &vista, root, requested, 2,
                                0.0f, 0.0f, 5.0f,
                                NULL, 0, &stats) == 1);
    assert(strcmp(stats.bundle, "STREAML4RB") == 0);
    assert(stats.home_region == 17);
    assert(scene.count == 0 && vista.count == 0);

    remove("build/world_instance_fixture/L4RA.BUN");
    remove("build/world_instance_fixture/L4RB.BUN");
    remove("build/world_instance_fixture/L4RC.BUN");
    remove("build/world_instance_fixture/STREAML4RA.BUN");
    remove("build/world_instance_fixture/STREAML4RB.BUN");
    remove("build/world_instance_fixture/STREAML4RC.BUN");
    rmdir(root);
}

static void test_private_prototype_paths(void) {
    WInstLibrary library;
    WInstProto proto[2];
    N2Mesh ranges[2];
    WInstStats st;
    char folded[28];
    memset(&library, 0, sizeof library);
    memset(proto, 0, sizeof proto);
    memset(ranges, 0, sizeof ranges);
    memset(&st, 0, sizeof st);
    library.items = proto;
    library.count = 1;
    proto[0].name_hash = winst_name_key("XO_TARGET", folded);
    snprintf(proto[0].name, sizeof proto[0].name, "XO_OTHER");
    assert(winst_library_find(&library, "xo_target", &st) == NULL);
    assert(st.missing_models == 1);

    proto[0].name_hash = winst_name_key("xo_target", proto[0].name);
    proto[0].has_matrix = 1;
    proto[0].scene.meshes = ranges;
    proto[0].scene.count = 2;
    ranges[0].cat = N2_ROAD;
    ranges[1].cat = N2_ROAD;
    assert(winst_library_find(&library, "XO_TARGET", &st) == &proto[0]);
    assert(st.missing_models == 1);
    assert(winst_proto_has_own_matrix(&library, &proto[0]) == 1);

    proto[1] = proto[0];
    library.count = 2;
    assert(winst_proto_has_own_matrix(&library, &proto[0]) == 0);

    unsigned char model[512], header[128], slot[8], sub[60], verts[72], idx[6];
    memset(model, 0, sizeof model);
    memset(header, 0, sizeof header);
    memset(slot, 0, sizeof slot);
    memset(sub, 0, sizeof sub);
    memset(verts, 0, sizeof verts);
    memset(idx, 0, sizeof idx);
    memcpy(header, "TRN_ROAD_TEST", 13);
    for (int i = 0; i < 16; i++) put_f32(header + 0x40 + i * 4,
                                          i % 5 == 0 ? 1.0f : 0.0f);
    put_u32(slot, 0x1234);
    put_u32(sub + 12, 2); /* malformed: a material range cannot be a triangle */
    put_u32(sub + 28, 0);
    put_u32(sub + 52, 0);
    put_f32(verts + 24, 1.0f);
    put_f32(verts + 48 + 4, 1.0f);
    put_u16(idx + 0, 0);
    put_u16(idx + 2, 1);
    put_u16(idx + 4, 2);
    long used = 0;
    used = add_leaf(model, used, 0x00134011ul, header, sizeof header);
    used = add_leaf(model, used, 0x00134012ul, slot, sizeof slot);
    used = add_leaf(model, used, 0x00134b02ul, sub, sizeof sub);
    used = add_leaf(model, used, 0x00134b01ul, verts, sizeof verts);
    used = add_leaf(model, used, 0x00134b03ul, idx, sizeof idx);
    memset(&library, 0, sizeof library);
    winst_collect_model(&library, model, 0, used, NULL, 0);
    assert(library.count == 1 && library.items[0].scene.count == 1);
    assert(library.items[0].scene.meshes[0].nidx == 3);
    assert(library.items[0].scene.meshes[0].texkey == 0x1234u);
    winst_library_free(&library);

    /* SKYDOME's two textures live in shared LOC4 and are therefore absent
       from the region-local key inventory. The instance prototype builder
       must still retain its exact dome/cap material partition. */
    {
        unsigned char sky[1024], sh[128], ss[16], sm[120], sv[72], si[12];
        memset(sky, 0, sizeof sky); memset(sh, 0, sizeof sh);
        memset(ss, 0, sizeof ss); memset(sm, 0, sizeof sm);
        memset(sv, 0, sizeof sv); memset(si, 0, sizeof si);
        memcpy(sh, "SKYDOME", 7);
        for (int i = 0; i < 16; i++) put_f32(sh + 0x40 + i * 4,
                                              i % 5 == 0 ? 1.0f : 0.0f);
        put_u32(ss + 0, 0x5fb8bcd1u); put_u32(ss + 8, 0x2414a01eu);
        put_u32(sm + 12, 3); put_u32(sm + 28, 1); put_u32(sm + 52, 0);
        put_u32(sm + 60 + 12, 3); put_u32(sm + 60 + 28, 0);
        put_u32(sm + 60 + 52, 3);
        put_f32(sv + 24, 1.0f); put_f32(sv + 48 + 4, 1.0f);
        put_u16(si + 0, 0); put_u16(si + 2, 1); put_u16(si + 4, 2);
        put_u16(si + 6, 0); put_u16(si + 8, 2); put_u16(si + 10, 1);
        long sn = 0;
        sn = add_leaf(sky, sn, 0x00134011ul, sh, sizeof sh);
        sn = add_leaf(sky, sn, 0x00134012ul, ss, sizeof ss);
        sn = add_leaf(sky, sn, 0x00134b02ul, sm, sizeof sm);
        sn = add_leaf(sky, sn, 0x00134b01ul, sv, sizeof sv);
        sn = add_leaf(sky, sn, 0x00134b03ul, si, sizeof si);
        memset(&library, 0, sizeof library);
        winst_collect_model(&library, sky, 0, sn, NULL, 0);
        assert(library.count == 1 && library.items[0].scene.count == 2);
        assert(library.items[0].scene.meshes[0].texkey == 0x2414a01eu);
        assert(library.items[0].scene.meshes[1].texkey == 0x5fb8bcd1u);
        winst_library_free(&library);
    }
}

static void test_world2_capture_policy(void) {
    WorldCapturePolicy capture = world_capture_policy(1, 1, 0, 1);
    assert(capture.preserve_explicit_pose);
    assert(capture.fixed_camera);
    assert(capture.freeze_motion);

    WorldCapturePolicy interactive = world_capture_policy(1, 0, 0, 1);
    assert(interactive.preserve_explicit_pose);
    assert(!interactive.fixed_camera);
    assert(!interactive.freeze_motion);

    WorldCapturePolicy no_heading = world_capture_policy(1, 1, 0, 0);
    assert(no_heading.preserve_explicit_pose);
    assert(!no_heading.fixed_camera);
    assert(!no_heading.freeze_motion);

    WorldCapturePolicy legacy = world_capture_policy(0, 1, 0, 1);
    assert(!legacy.preserve_explicit_pose);
    assert(!legacy.fixed_camera);
    assert(!legacy.freeze_motion);

    WorldCapturePolicy legacy_static = world_capture_policy(0, 1, 1, 1);
    assert(!legacy_static.preserve_explicit_pose);
    assert(!legacy_static.fixed_camera);
    assert(!legacy_static.freeze_motion);
}

/* M150 regression: "start" means the selected STREAM bundle's authored
   focus, not a hard-coded L4RA coordinate. Explicit X,Y remains an override. */
static void test_world_spawn_policy(void) {
    float xy[2] = {-99.0f, -99.0f};
    assert(world_spawn_parse("start", xy) == WORLD_SPAWN_AUTHORED);
    assert(xy[0] == -99.0f && xy[1] == -99.0f);
    assert(world_spawn_parse("12.5,-7.25", xy) == WORLD_SPAWN_EXPLICIT);
    assert(fabsf(xy[0] - 12.5f) < 0.001f);
    assert(fabsf(xy[1] + 7.25f) < 0.001f);
    assert(world_spawn_parse("12.5,-7.25junk", xy) == WORLD_SPAWN_INVALID);
    assert(world_spawn_parse(NULL, xy) == WORLD_SPAWN_INVALID);
}

static long add_common_material_model_named(unsigned char *buf, long pos,
                                            uint32_t model_key,
                                            uint32_t slot0, uint32_t slot1,
                                            const char *name) {
    unsigned char header[8 + 192], slots[16], subs[120];
    unsigned char verts[72], indices[12];
    memset(header, 0, sizeof header); memset(header, 0x11, 8);
    memset(slots, 0, sizeof slots); memset(subs, 0, sizeof subs);
    memset(verts, 0, sizeof verts); memset(indices, 0, sizeof indices);
    put_u32(header + 8 + 0x10, model_key);
    for (int i = 0; i < 16; i++)
        put_f32(header + 8 + 0x40 + i * 4, i % 5 == 0 ? 1.0f : 0.0f);
    snprintf((char *)header + 8 + 0xa4,
             sizeof header - (8 + 0xa4), "%s", name);
    put_u32(slots, slot0); put_u32(slots + 8, slot1);
    put_u32(subs + 12, 3); put_u32(subs + 28, 0); put_u32(subs + 52, 0);
    put_u32(subs + 60 + 12, 3); put_u32(subs + 60 + 28, 1);
    put_u32(subs + 60 + 52, 3);
    put_f32(verts + 24, 1.0f); put_f32(verts + 48 + 4, 1.0f);
    put_u16(indices, 0); put_u16(indices + 2, 1); put_u16(indices + 4, 2);
    put_u16(indices + 6, 0); put_u16(indices + 8, 2); put_u16(indices + 10, 1);
    long start = pos; pos += 8;
    pos = add_leaf(buf, pos, 0x00134011ul, header, sizeof header);
    pos = add_leaf(buf, pos, 0x00134012ul, slots, sizeof slots);
    pos = add_leaf(buf, pos, 0x00134b02ul, subs, sizeof subs);
    pos = add_leaf(buf, pos, 0x00134b01ul, verts, sizeof verts);
    pos = add_leaf(buf, pos, 0x00134b03ul, indices, sizeof indices);
    put_u32(buf + start, 0x80134010ul);
    put_u32(buf + start + 4, (unsigned long)(pos - start - 8));
    return pos;
}

static long add_common_material_model(unsigned char *buf, long pos,
                                      uint32_t model_key,
                                      uint32_t slot0, uint32_t slot1) {
    return add_common_material_model_named(buf, pos, model_key, slot0, slot1,
                                           "XO_COMMON_MATERIAL");
}

/* M149 regression: PAN_* prototypes are authored far-horizon geometry. The
   legacy parser already routes them away from the physical scene, and the
   instance builder must preserve that contract. Otherwise PAN_HILLRIDGE is
   classified as TERRAIN and becomes a support plane hundreds of metres above
   the city. */
static void test_panorama_prototype_routes_to_vista(void) {
    static const char *names[] = { "PAN_HILLRIDGE", "PAN_HILLRIDGEHILL" };
    for (int i = 0; i < 2; i++) {
        unsigned char object[4096];
        uint32_t keys[2] = { 0xaabbccddu, 0x11223344u };
        WInstLibrary library = {0};
        long length = add_common_material_model_named(
            object, 0, 0x55667788u, keys[0], keys[1], names[i]);
        winst_collect_models(&library, object, 0, length, keys, 2);
        assert(library.count == 1);
        assert(library.items[0].is_vista == 1);
        winst_library_free(&library);
    }
}

/* The conservatory "river": three shipped impostor objects carry no usable
   0x134011 name -- retail left one as OBJECT01 and two whose name leaf is not
   ASCII -- so no spelling rule can reach them and they entered the world as
   solid geometry, laying TRN_COASTROADLOD_A_DM across the park. Their MATERIAL
   is the identification, and routing must not depend on the name. */
static void test_impostor_atlas_routes_unnamed_backdrop_to_vista(void) {
    static const char *names[] = { "OBJECT01", "ACvE7B" };
    for (int i = 0; i < 2; i++) {
        unsigned char object[4096];
        uint32_t keys[2] = { 0x0801e3a1u, 0x11223344u };  /* TRN_COASTROADLOD_A_DM */
        WInstLibrary library = {0};
        long length = add_common_material_model_named(
            object, 0, 0x55667788u, keys[0], keys[1], names[i]);
        winst_collect_models(&library, object, 0, length, keys, 2);
        assert(library.count == 1);
        assert(library.items[0].is_vista == 1);
        winst_library_free(&library);
    }
    /* ...and an ordinary material under the same names still reaches the world. */
    unsigned char object[4096];
    uint32_t keys[2] = { 0xaabbccddu, 0x11223344u };
    WInstLibrary library = {0};
    long length = add_common_material_model_named(
        object, 0, 0x55667788u, keys[0], keys[1], "OBJECT01");
    winst_collect_models(&library, object, 0, length, keys, 2);
    assert(library.count == 1);
    assert(library.items[0].is_vista == 0);
    winst_library_free(&library);
}

/* A texture slot may name a MATERIAL with no diffuse map rather than a
   texture. HEADLIGHTGLOW is the light-pool card on street fixtures; no shipped
   pack holds a record for it, so the "substitute the object's sibling key"
   fallback painted the fixture's own lens art across a 2.8 m cone -- the pale
   disc the player reported as a "moon" standing in the road (XO_LightWallA,
   210 submeshes across 132 object kinds on STREAML4RA). Both halves matter:
   the light-pool range must be dropped, and an ordinary unresolved slot -- a
   real texture that merely lives in a pack this bundle does not ship -- must
   still take the fallback, or buildings lose walls. */
static uint32_t mat_name_hash(const char *name) {
    uint32_t h = 0xFFFFFFFFu;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++)
        h = h * 33u + *p;
    return h;
}

static void test_lightpool_slot_is_dropped_not_substituted(void) {
    assert(mat_name_hash("HEADLIGHTGLOW") == N2_MAT_HEADLIGHTGLOW);
    assert(n2_slot_is_lightpool(N2_MAT_HEADLIGHTGLOW));
    assert(!n2_slot_is_lightpool(0u));

    /* slot0 shipped, slot1 = the light pool. The fixture's two submeshes pick
       mat 0 and mat 1, so exactly one range may survive. */
    unsigned char object[4096];
    uint32_t keys[1] = { 0xaabbccddu };
    WInstLibrary library = {0};
    long length = add_common_material_model_named(
        object, 0, 0x55667788u, keys[0], N2_MAT_HEADLIGHTGLOW, "XO_LIGHTWALLA_1A_00");
    winst_collect_models(&library, object, 0, length, keys, 1);
    assert(library.count == 1);
    assert(library.items[0].scene.count == 1);
    assert(library.items[0].scene.meshes[0].texkey == keys[0]);
    winst_library_free(&library);

    /* Same shape, but slot1 is an ordinary texture this bundle does not ship
       (ARC_UC_RODEO01_LB). That range still draws, wearing the sibling key. */
    WInstLibrary unshipped = {0};
    length = add_common_material_model_named(
        object, 0, 0x55667788u, keys[0], 0x1ef14012u, "XB_UC_RODEOTOWERA_1A_00");
    winst_collect_models(&unshipped, object, 0, length, keys, 1);
    assert(unshipped.count == 1);
    assert(unshipped.items[0].scene.count == 2);
    for (int i = 0; i < 2; i++)
        assert(unshipped.items[0].scene.meshes[i].texkey == keys[0]);
    winst_library_free(&unshipped);
}

/* PAN_OCEAN wears the backdrop prefix but is the map's water surface, and
   culling it by prefix left every canal and the bay as empty void. The measured
   numbers below are the shipped ones (--vista-census 0): the ocean is a
   horizontal sheet, every other PAN_ asset is a wall or a shell, and the
   nearest horizontal one is a 234 m PAN_INDUSTRIALNORTHBRIDGE_C fragment. */
static void test_ground_sheet_separates_water_from_backdrops(void) {
    N2Geom ocean = {0};
    ocean.xyspan = 10021.0f; ocean.zspan = 13.0f;
    ocean.planarity = 1.000f; ocean.dom[2] = 1.000f;
    assert(n2_is_ground_sheet(&ocean));
    N2Geom ocean_b98 = ocean;                    /* L4RF's smaller inlet sheet */
    ocean_b98.xyspan = 3278.0f; ocean_b98.zspan = 0.0f;
    assert(n2_is_ground_sheet(&ocean_b98));

    N2Geom bridge = {0};                         /* horizontal, but 234 m wide */
    bridge.xyspan = 234.0f; bridge.zspan = 20.0f;
    bridge.planarity = 0.998f; bridge.dom[2] = 0.99f;
    assert(!n2_is_ground_sheet(&bridge));
    N2Geom hillridge = {0};                      /* 8958 m wide, but a wall */
    hillridge.xyspan = 8958.0f; hillridge.zspan = 1856.0f;
    hillridge.planarity = 0.768f; hillridge.dom[2] = 1.000f;
    assert(!n2_is_ground_sheet(&hillridge));
    N2Geom skydome = {0};                        /* huge, flat-ish, but a shell */
    skydome.xyspan = 19397.0f; skydome.zspan = 8010.0f;
    skydome.planarity = 0.637f; skydome.dom[2] = -1.000f;
    assert(!n2_is_ground_sheet(&skydome));
}

static long make_common_tpk(unsigned char *buf, size_t cap,
                            uint32_t slot0, uint32_t slot1) {
    const long record_size = 0x7c, header_size = 2 * record_size;
    const long pixel_chunk = 8 + header_size;
    const long used = pixel_chunk + 9;
    assert(cap >= (size_t)used);
    memset(buf, 0, cap);
    put_u32(buf, 0xb3310000ul); put_u32(buf + 4, (unsigned long)header_size);
    memcpy(buf + 8, "COMMON_SLOT_ZERO", 17);
    put_u32(buf + 8 + 0x18, slot0);
    memcpy(buf + 8 + record_size, "COMMON_SLOT_ONE", 16);
    put_u32(buf + 8 + record_size + 0x18, slot1);
    put_u32(buf + pixel_chunk, 0x33320002ul);
    return used;
}

/* M145 integration regression: exercise the public builder with slot keys
   available only from GLOBAL/InGameCommon.bun. Removing common-key inventory
   assembly must make the exact per-submesh assertions fail. */
static void test_common_key_submesh_resolution(void) {
    const char *base = "build/world_instance_common_fixture";
    const char *tracks = "build/world_instance_common_fixture/TRACKS";
    const char *global = "build/world_instance_common_fixture/GLOBAL";
    const char *companion_path =
        "build/world_instance_common_fixture/TRACKS/L4RA.BUN";
    const char *stream_path =
        "build/world_instance_common_fixture/TRACKS/STREAML4RA.BUN";
    const char *common_path =
        "build/world_instance_common_fixture/GLOBAL/InGameCommon.bun";
    const uint32_t model_key = 0x55667788u;
    const uint32_t slot0 = 0xaabbccddu, slot1 = 0x11223344u;
    assert(mkdir(base, 0777) == 0 || errno == EEXIST);
    assert(mkdir(tracks, 0777) == 0 || errno == EEXIST);
    assert(mkdir(global, 0777) == 0 || errno == EEXIST);

    unsigned char companion[256], stream[4096], common[512], placement[64];
    long companion_len = make_regions(companion, sizeof companion);
    long stream_len = add_common_material_model(stream, 0, model_key, slot0, slot1);
    make_instance_record(placement, 0, -1.0f, -1.0f, 1.0f, 1.0f);
    long section = stream_len;
    stream_len = add_section(stream, stream_len, 17, "XO_COMMON_MATERIAL", placement, 1);
    N2Leaf types[1]; int ntypes = 0;
    n2_find_leaves(stream, section + 8, stream_len, 0x34102, types, &ntypes, 1);
    assert(ntypes == 1);
    put_u32(stream + types[0].off + 0x20, model_key);
    long common_len = make_common_tpk(common, sizeof common, slot0, slot1);
    assert(write_fixture_file(companion_path, companion, companion_len));
    assert(write_fixture_file(stream_path, stream, stream_len));
    assert(write_fixture_file(common_path, common, common_len));

    const char *bundles[] = {"STREAML4RA"};
    N2Scene scene = {0}, vista = {0}; WInstStats stats = {0};
    assert(world_instance_build(&scene, &vista, tracks, bundles, 1,
                                0, 0, 5, NULL, 0, &stats) == 1);
    assert(scene.count == 2 && vista.count == 0);
    assert(scene.meshes[0].mat_exact == 1 && scene.meshes[0].texkey == slot0);
    assert(scene.meshes[1].mat_exact == 1 && scene.meshes[1].texkey == slot1);
    assert(scene.meshes[0].placement_id &&
           scene.meshes[0].placement_id==scene.meshes[1].placement_id);
    assert(scene.meshes[0].world_base_model_key==scene.meshes[0].world_model_key &&
           scene.meshes[0].world_base_model_key==scene.meshes[1].world_base_model_key);
    free_scene(&scene); free_scene(&vista);

    remove(common_path); remove(companion_path); remove(stream_path);
    rmdir(global); rmdir(tracks); rmdir(base);
}

int main(void) {
    test_empty_prototype();
    test_scenery_event_assembly();
    test_selection_never_hides_ground();
    test_ground_prototype_follows_its_instance_transform();
    test_builder_authored_model_keys();
    test_road_sign_family_placements();
    test_positioned_model_name_boundaries();
    test_regions();
    test_default_focus_uses_a_region_present_in_stream();
    test_placement();
    test_decoded_asymmetric_placement();
    test_direct_placement();
    test_private_prototype_paths();
    test_section_collection();
    test_instance_failure_aborts();
    test_ground_stage_eligibility_and_failure();
    test_builder_uses_bounds_across_unmapped_sections();
    test_builder_home_atomicity_and_bundle_isolation();
    test_world2_capture_policy();
    test_world_spawn_policy();
    test_common_key_submesh_resolution();
    test_panorama_prototype_routes_to_vista();
    test_impostor_atlas_routes_unnamed_backdrop_to_vista();
    test_lightpool_slot_is_dropped_not_substituted();
    test_ground_sheet_separates_water_from_backdrops();
    puts("world_instance_test: PASS");
    return 0;
}
