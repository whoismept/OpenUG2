#include "lot_door.h"
#include "shop.h"

/* In L4RA the same animation group is placed in many shop zones.
 * Its child nodes bind a model and a fixed X to each named track. */
static float rf(const unsigned char *p) {
    uint32_t bits = shop_rd_u32(p);
    float v;
    memcpy(&v, &bits, sizeof v);
    return v;
}

static int read_matrix(const unsigned char *p, float m[16]) {
    for (int i = 0; i < 16; i++) {
        m[i] = rf(p + i * 4);
        if (!isfinite(m[i]) || fabsf(m[i]) > 1000000.0f) return 0;
    }
    return 1;
}

static void compose(const float a[16], const float b[16], float out[16]) {
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            out[col * 4 + row] = a[row] * b[col * 4] + a[4 + row] * b[col * 4 + 1]
                               + a[8 + row] * b[col * 4 + 2] + a[12 + row] * b[col * 4 + 3];
        }
    }
}

int lot_door_load(LotDoor *d, const unsigned char *data, size_t size, uint32_t zone) {
    uint32_t group = 0;
    float placement[16], root[16], bind[LOT_PANELS];
    unsigned nodes = 0, paths = 0;
    int rooted = 0;
    if (!d || !data || !zone) return 0;
    memset(d, 0, sizeof *d);
    for (size_t off = 0; off < size;) {
        if (size - off < 8) return 0;
        uint32_t tag = shop_rd_u32(data + off), len = shop_rd_u32(data + off + 4);
        off += 8;
        if (len > size - off) return 0;
        const unsigned char *p = data + off;
        if (tag == 0x37090 && len >= 0x88 && (shop_rd_u32(p+40) == zone || shop_rd_u32(p+44) == zone)) {
            if (group || !read_matrix(p + 0x48, placement)) return 0;
            group = shop_rd_u32(p + 12);
        }
        off += len;
    }
    if (!group) return 0;
    for (int i = 0; i < LOT_PANELS; i++) {
        char name[40];
        snprintf(name, sizeof name, "XO_DOORPIECE%c_1A_RB_00", 'A'+i);
        d->model[i] = shop_hash(name);
    }
    /* The first pass has checked all chunk extents. */
    for (size_t off = 0; off < size;) {
        uint32_t tag = shop_rd_u32(data + off), len = shop_rd_u32(data + off + 4);
        const unsigned char *p = data + off + 8;
        if (tag == 0x37080 && len >= 0x78 && shop_rd_u32(p + 40) == group) {
            uint32_t node = shop_rd_u32(p+12), parent = shop_rd_u32(p+16), model = shop_rd_u32(p+20);
            if (node == group && !parent && model == shop_hash("ANM_DOORANIM_RB_00")) {
                if (rooted || !read_matrix(p + 0x38, root)) return 0;
                rooted = 1;
            }
            if (parent == group) for (int i = 0; i < LOT_PANELS; i++) if (model == d->model[i]) {
                bind[i] = rf(p + 0x68);
                if (!isfinite(bind[i]) || fabsf(bind[i]) > 1000000.0f || (nodes & (1u << i))) return 0;
                nodes |= 1u << i;
            }
        }
        if (tag == 0x00e34010) for (int i = 0; i < LOT_PANELS; i++) {
            if (paths & (1u << i)) continue;
            char name[64];
            snprintf(name, sizeof name, "ANM_DoorAnim_RB_00_XO_DoorPiece%c_1a_RB_00", 'A'+i);
            if (nis_panel_path_load(&d->panel[i], p, len, name)) paths |= 1u << i;
        }
        off += 8u + (size_t)len;
    }
    if (!rooted || nodes != (1u << LOT_PANELS) - 1 || paths != nodes) return 0;
    compose(placement, root, d->root);
    /* The closed-pose inverse below requires orthogonal, unit-length axes. */
    for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) {
        float dot = 0;
        for (int k = 0; k < 3; k++) dot += d->root[4*a+k] * d->root[4*b+k];
        if (!isfinite(dot) || fabsf(dot - (a == b)) > 1e-4f) return 0;
    }
    for (int i = 0; i < LOT_PANELS; i++) {
        if (d->panel[i].nkeys != d->panel[0].nkeys) return 0;
        for (int k = 0; k < d->panel[i].nkeys; k++) d->panel[i].t[k][0] = bind[i];
    }
    return 1;
}

static void local_pose(const LotDoor *d, int panel, int k, float u, float m[16]) {
    int next = k < d->panel[panel].nkeys - 1 ? k + 1 : k;
    const float *q0 = d->panel[panel].q[k], *q1 = d->panel[panel].q[next];
    const float *t0 = d->panel[panel].t[k], *t1 = d->panel[panel].t[next];
    float q[4];
    for (int c = 0; c < 4; c++) q[c] = q0[c] + (q1[c] - q0[c]) * u;
    float norm = sqrtf(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
    float x = q[0]/norm, y = q[1]/norm, z = q[2]/norm, w = q[3]/norm;
    const float pose[16] = {
        1 - 2*(y*y + z*z), 2*(x*y + z*w),     2*(x*z - y*w),     0,
        2*(x*y - z*w),     1 - 2*(x*x + z*z), 2*(y*z + x*w),     0,
        2*(x*z + y*w),     2*(y*z - x*w),     1 - 2*(x*x + y*y), 0,
        t0[0] + (t1[0] - t0[0]) * u, t0[1] + (t1[1] - t0[1]) * u,
        t0[2] + (t1[2] - t0[2]) * u, 1
    };
    memcpy(m, pose, sizeof pose);
}

static void panel_matrix(const LotDoor *d, int i, float key, float m[16]) {
    const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (!(key > 0)) {
        memcpy(m, identity, sizeof identity);
        return;
    }
    key = fminf(key, d->panel[i].nkeys - 1);
    int k = (int)key;
    float local[16], closed[16], world[16], inverse[16];
    local_pose(d, i, 0, 0, local);
    compose(d->root, local, closed);
    local_pose(d, i, k, key - k, local);
    compose(d->root, local, world);

    /* Invert the closed rigid transform with R^T and -R^T t. */
    memcpy(inverse, identity, sizeof inverse);
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++)
            inverse[col * 4 + row] = closed[row * 4 + col];
        inverse[12 + row] = -(closed[row * 4] * closed[12] +
                              closed[row * 4 + 1] * closed[13] +
                              closed[row * 4 + 2] * closed[14]);
    }
    compose(world, inverse, m);
}

void lot_door_sample(LotDoor *d, float open) {
    /* Equal openings reuse the upload. A zero revision restores the closed mesh. */
    uint32_t revision = 0;
    if (open > 0) memcpy(&revision, &open, sizeof revision);
    if (revision && revision == d->pose[0].revision) return;
    for (int i = 0; i < LOT_PANELS; i++) {
        panel_matrix(d, i, open * (d->panel[i].nkeys - 1), d->pose[i].matrix);
        d->pose[i].revision = revision;
    }
}
