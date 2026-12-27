#ifndef OPENUG2_WORLD_TIPS_H
#define OPENUG2_WORLD_TIPS_H
#include "challenge.h"
#include "asset_chunks.h"
#include <limits.h>
#include <math.h>

#define WORLD_TIP_ZONES CAREER_MESSAGES
typedef struct { uint32_t hash; float cx, cy, poly[4][2]; } WorldTipZone;
typedef struct { WorldTipZone zone[WORLD_TIP_ZONES]; int nzone; } WorldTips;

static int world_tip_sms(const ChallengeData *data, uint32_t hash) {
    if (!data || !hash) return -1;
    for (int i = 0; i < data->nsms; i++)
        if (data->sms[i].sms_class == 9 && data->sms[i].kind == 15 && data->sms[i].after == hash) return i;
    return -1;
}
typedef struct { WorldTips *tips; const ChallengeData *data; int found; } WorldTipParse;
static int world_tip_chunk(const unsigned char *d, uint32_t tag, long beg, long end, void *ctx) {
    WorldTipParse *p = ctx;
    if (tag != 0x3414au) return (tag >> 28) == 8;
    if (p->found) return 0;
    p->found = 1;
    for (long at = beg; end - at >= 68 && p->tips->nzone < WORLD_TIP_ZONES; at += 4) {
        const unsigned char *r = d + at;
        uint32_t hash = shop_rd_u32(r + 16);
        if (world_tip_sms(p->data, hash) < 0 || r[32] != 4 || r[33] || r[34] != 100 || r[35]) continue;
        float bb[4], pt[8], x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        int ok = 1;
        for (int i = 0; i < 4; i++) { bb[i] = shop_rd_f32(r + 4*i); if (!isfinite(bb[i]) || fabsf(bb[i]) >= 1e9f) ok = 0; }
        for (int i = 0; i < 8; i++) { pt[i] = shop_rd_f32(r + 36 + 4*i); if (!isfinite(pt[i]) || fabsf(pt[i]) >= 1e9f) ok = 0; }
        if (!ok) continue;
        for (int i = 0; i < 4; i++) {
            x0 = fminf(x0, pt[2*i]); x1 = fmaxf(x1, pt[2*i]);
            y0 = fminf(y0, pt[2*i+1]); y1 = fmaxf(y1, pt[2*i+1]);
        }
        if (fabsf(x0-bb[0]) > .01f || fabsf(y0-bb[1]) > .01f || fabsf(x1-bb[2]) > .01f ||
            fabsf(y1-bb[3]) > .01f || x1-x0 > 20 || y1-y0 > 20) continue;
        int dup = 0;
        for (int i = 0; i < p->tips->nzone; i++) if (p->tips->zone[i].hash == hash) dup = 1;
        if (dup) continue;
        WorldTipZone *z = &p->tips->zone[p->tips->nzone++];
        z->hash = hash; z->cx = (bb[0]+bb[2])*.5f; z->cy = (bb[1]+bb[3])*.5f;
        for (int i = 0; i < 4; i++) { z->poly[i][0] = pt[2*i]; z->poly[i][1] = pt[2*i+1]; }
    }
    return 0;
}
static int world_tips_parse(WorldTips *tips, const ChallengeData *data, const unsigned char *buf, long len) {
    if (!tips) return 0;
    memset(tips, 0, sizeof *tips);
    if (!data || !buf || len <= 0) return 0;
    WorldTipParse p = { tips, data, 0 };
    asset_chunks_walk(buf, 0, len, world_tip_chunk, &p);
    return tips->nzone;
}
static int world_tip_contains(const WorldTipZone *z, float x, float y) {
    if (!z || !isfinite(x) || !isfinite(y)) return 0;
    int inside = 0;
    for (int a = 0, b = 3; a < 4; b = a++) {
        float xa = z->poly[a][0], ya = z->poly[a][1], xb = z->poly[b][0], yb = z->poly[b][1];
        if (!isfinite(xa) || !isfinite(ya) || !isfinite(xb) || !isfinite(yb)) return 0;
        if ((ya > y) != (yb > y) && x < (xb-xa)*(y-ya)/(yb-ya)+xa) inside = !inside;
    }
    return inside;
}
static int world_tip_nearest(const WorldTips *tips, const ChallengeData *data, const Career *career, const float car[3]) {
    if (!tips || !data || !career || !car || !isfinite(car[0]) || !isfinite(car[1])) return -1;
    float best = 200.0f * 200.0f; int found = -1;
    for (int i = 0; i < tips->nzone; i++) {
        const WorldTipZone *z = &tips->zone[i]; int m = world_tip_sms(data, z->hash);
        if (m < 0 || career_flag(career, "SMS", data->sms[m].hash)) continue;
        float dx = z->cx-car[0], dy = z->cy-car[1], d = dx*dx+dy*dy;
        if (d < best) { best = d; found = i; }
    }
    return found;
}
static int world_tip_collect(const WorldTips *tips, const ChallengeData *data, Career *career, float x, float y) {
    if (!tips || !data || !career || !isfinite(x) || !isfinite(y)) return -1;
    for (int i = 0; i < tips->nzone; i++) {
        const WorldTipZone *z = &tips->zone[i]; int m = world_tip_sms(data, z->hash);
        if (m < 0 || career_flag(career, "SMS", data->sms[m].hash) || !world_tip_contains(z, x, y)) continue;
        int64_t reward = data->sms[m].reward;
        if ((reward > 0 && career->money > INT64_MAX-reward) || (reward < 0 && career->money < -reward)) return -1;
        if (!career_flag_set(career, "SMS", data->sms[m].hash)) return -1;
        career->money += reward; return m;
    }
    return -1;
}
#endif
