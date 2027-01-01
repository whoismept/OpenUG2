#ifndef LOT_WORLD_H
#define LOT_WORLD_H
#include "lot_scene.h"
#include "world.h"

/* The four closed panels straddle this lot's marker, ordered top to bottom.
 * Match placement IDs once. Never retain mesh pointers or move other shops. */
static int lot_door_bind(LotDoor *d, const N2Scene *city, const NisAnchor *a) {
    float z[LOT_PANELS] = {0};
    if (!d || !city || !a) return 0;
    memset(d->pose, 0, sizeof d->pose);
    for (int j = 0; j < city->count; j++) {
        const N2Mesh *m = city->meshes + j;
        if (!m->placement_id || m->prop_id || !world_motion_panel(m->aname)) continue;
        for (int i = 0; i < LOT_PANELS; i++) if (m->world_model_key == d->model[i] ||
                                                      m->world_base_model_key == d->model[i]) {
            if (m->nverts <= 0 || !m->verts) return 0;
            float lo[3], hi[3];
            memcpy(lo, m->verts, sizeof lo); memcpy(hi, lo, sizeof hi);
            for (int v = 1; v < m->nverts; v++) for (int k = 0; k < 3; k++) {
                lo[k] = fminf(lo[k], m->verts[v*5+k]);
                hi[k] = fmaxf(hi[k], m->verts[v*5+k]);
            }
            if (a->pos[0] < lo[0] || a->pos[0] > hi[0] || a->pos[1] < lo[1] || a->pos[1] > hi[1]) continue;
            if (d->pose[i].placement && d->pose[i].placement != m->placement_id) return 0;
            z[i] = d->pose[i].placement ? fmaxf(z[i], hi[2]) : hi[2];
            d->pose[i].placement = m->placement_id;
        }
    }
    for (int i = 0; i < LOT_PANELS; i++)
        if (!d->pose[i].placement || (i && z[i] >= z[i-1])) return 0;
    return 1;
}

static int lot_prepare(LotVisit *v, const N2Scene *city, const char *root, LotRead reader) {
    if (!lot_scene_load(&v->scene, root, v->hash, v->zone, reader)) return 0;
    NisAnchor *a = &v->scene.anchor;
    if (!lot_door_bind(&v->scene.door, city, a)) return 0;
    /* Scene heights are relative to the floor. Try the low reference first,
       then the highest surface at the marker, keeping its height if absent. */
    float z;
    if ((world_ground_at(city,a->pos[0],a->pos[1],1.0f,&z) != WSURF_NONE && z <= 1.0f) ||
        world_ground_at(city,a->pos[0],a->pos[1],N2_GROUND_HIGHEST,&z) != WSURF_NONE) a->pos[2] = z;
    return 1;
}

#endif
