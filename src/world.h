/* world.h — OpenUG2 World module: multi-region city loading (STREAM .BUN
 * stitching into one scene), per-region texture binding, per-mesh bounds
 * for draw culling, and a grid-accelerated ground query. Owns the region
 * file buffers between load and texture upload. */
#ifndef OPENUG2_WORLD_H
#define OPENUG2_WORLD_H

#include "nfsu2.h"
#include "physics.h"
#include "render.h"
#include "debug.h"   /* ScriptedDef, for world_scripted_defs */
#include "world_instance.h"
#include "ug2_track_collision.h"
#include "career_roads.h"

#define WORLD_MAXREG 16
#define WORLD_MAXDIST 24
#define WORLD_MAXEVENT 128
#define WORLD_MAXBARRIER 2048
#define WORLD_EVPOLY 33

/* WEvent / WBarrier / MODE_* live in debug.h so the ImGui panel can read them
 * without pulling in GL — same reason ScriptedDef does. */

/* A district = one connected component of the drivable nav graph (Phase 68).
 *
 * Replaces the old bbox zones, which were unusable: 3D mesh bounds overlap, so
 * one building could span several "districts". Districts are now derived from
 * road connectivity, which is what a player actually experiences.
 *
 * DATA AUDIT first (Data-First): the nav node's +8 u32 is NOT a region code.
 * It is two u16s (bits 7..15 never set; the high half is usually 0xffff, the
 * same no-link sentinel as the other slots). Over all 18064 nodes the low u16
 * takes 113 values and EVERY value spans nearly the whole city (value 0:
 * X[-2986..2520] Y[-2274..3116]), where a geographic id would be compact. It
 * is constant in runs and flips at segment boundaries, i.e. a per-segment road
 * id/class. And the five district NAMES the game shows are UI-only strings
 * (the LANGUAGES files), bound to no coordinates anywhere. Hence topology, not lookup. */
typedef struct {
    char  tok[4];   /* 2-letter area code straight out of the TRN_ asset names */
    int   n;        /* nav nodes fused into this district */
    float bb[4];    /* x0, x1, y0, y1 of those nodes */
    float cx, cy;   /* node centroid */
    float medz;     /* median terrain elevation (separates the hill districts) */
} WDistrict;

typedef struct {
    char name[64];
    unsigned char *data; long len;   /* file buffer, freed after texture bind */
    N2Tpk tpk;
    int mesh0, mesh1;                /* this region's mesh range in the scene */
} WRegion;

/* Per-mesh XY buckets of ground triangles (CSR, ascending triangle ids). */
typedef struct {
    const float *verts;
    const uint16_t *idx;
    int ntri, nx, ny;
    float x0, y0, sx, sy;
    int *start, *list;
} WTriIndex;

/* Owned uniform-grid acceleration data for ROAD/TERRAIN queries. Building a
 * second grid does not affect the active world; activation is explicit so a
 * replacement neighborhood can be validated before any gameplay query sees
 * it. */
typedef struct {
    const N2Mesh *meshes;
    int mesh_count;
    float x0, y0;
    int gw, gh;
    int *start;
    int *list;
    float (*bounds)[4]; /* per mesh: XY bounds of its indexed triangles */
    WTriIndex *tri;     /* per mesh; NULL list = scan every triangle */
} WGroundGrid;

typedef struct {
    N2Scene scene;
    N2Scene vista;
    WRegion rgn[WORLD_MAXREG];
    int nreg;
    unsigned char *loc4; long loc4len;
    unsigned char *master; long masterlen; N2Tpk mastertpk; int master_mapped;
    unsigned char *common; long commonlen; N2Tpk commontpk;
    N2Tex grass; int have_grass;
    N2LightSrc *lights; int nlights, lightcap;
    float (*mbb)[4];
    WGroundGrid grid;
    WInstStats inst_stats;
    UG2TrackCollision track_collision;
    float center[2], radius;
} WorldNeighborhood;

typedef struct {
    WDistrict dist[WORLD_MAXDIST]; int ndist;
    CareerRoads career_roads;
    int *navcomp;
    float *nav; int nnav;
    int *navedge; int nnavedge;
    float navbb[4];
    int *adjstart, *adjlist; int nadj;
    WEvent ev[WORLD_MAXEVENT]; int nev;
    int *navev;
    char *navopen;
    WBarrier bar[WORLD_MAXBARRIER]; int nbar;
    int mode, active_ev, nmasked;
    WRace race;
} WorldCity;

static inline const char *world_event_caption(const WorldCity *city, int index, const char *fallback) {
    return index >= 0 && index < city->nev ? city->ev[index].info.name : fallback;
}

typedef struct {
    WorldNeighborhood neighborhood;
    WorldCity city;
} World;

typedef struct {
    int enabled;
    float focus_x, focus_y;
    float view_radius;
    int scenery_event; /* 0 unchanged, -1 open, -2-stage career 0..4, positive event (| WG_RUN_BACKWARD if backward) */
} WLoadOptions;

/* Load the navigation graph for the loaded regions from TRACKS/ROUTES<REGION>/
 * Paths*.bin. Each file's 0x34148 leaf is an array of 24-byte records:
 *   +0 float X, +4 float Y, +8 flags, +12/+14/+16 u16 neighbour indices
 *   (0xffff = none), +20 float cumulative distance along the segment.
 * Files concatenate several segments, so consecutive records are only joined
 * when they are close enough to be one road (see NAV_LINK_MAX in world.c).
 * Returns the node count. */
int world_load_nav(World *w, const char *troot);

/* Flood-fill the nav graph into connected drivable components, largest first.
 * Returns the district count. */
int world_build_districts(World *w);

/* District of the nav node nearest (x,y) within maxdist, else -1. */
int world_district_at(const World *w, float x, float y, float maxdist);

/* Canonical district display names. The 2-letter codes are the artists' own
 * (read from the TRN_ asset names); the human names below were supplied by the
 * project owner from the in-game world map as EXTERNAL ground truth -- they are
 * NOT derived from the shipped files, which bind those strings to no
 * coordinates (see the LANGUAGES audit in Phase 66). */
const char *world_district_name(const char *tok);

/* Index of the nav node nearest (x,y), or -1 if the graph is empty. */
int world_nav_nearest(const World *w, float x, float y);
int world_nav_nearest_open(const World *w, const float at[2]);   /* -1 when a closed road lies before every node */

/* A* over the welded nav graph. Writes the node-index path (start..goal) into
 * out[] and the route length in metres into *outdist. Returns the node count,
 * 0 if unreachable. */
/* Career free roam first avoids selected authored lines; an unreachable target
 * retries the existing unrestricted search. Race corridors are unchanged. */
int world_route(const World *w, int start, int goal, int *out, int cap, float *outdist);
int  world_route_open(const World *w, const float from[2], const float to[2], float *outdist);

/* Parse the shipped race-event catalog for the loaded regions (Phase 71).
 *
 * DATA-FIRST: the split between freeroam and races is the game's own, not ours.
 * Every TRACKS/ROUTES<REG>/Paths<id>.bin holds three race-only leaves (0x34148
 * racing line, 0x34149, 0x3414c catalog) on top of the two leaves that are
 * BYTE-IDENTICAL in every file of a region (0x3414a, 0x3414d — the shared
 * freeroam network). PathsFreeRoam.bin carries only the shared pair. So a race
 * event IS a per-event route network laid over the common city.
 *
 * 0x3414c is that region's event catalog: 272-byte records,
 *   +0 u16 event id   +2 u8 outline point count   +3 u8 circuit flag
 *   +4 u8 flag        +5 u8 length hint (x100 m)  +6 u16 pad
 *   +8 33 * (f32 x, f32 y) track-outline polygon, closed (pts[n-1] == pts[0]).
 * Returns the event count. Call before world_load_nav so it can tag nodes. */
int world_load_events(World *w, const char *troot);

/* Switch the engine between freeroam and a race event (evidx into w->ev, or -1).
 *
 * In MODE_RACE_EVENT the drivable graph is masked to the event's own corridor
 * and every link that leaves it becomes a barrier — that is the road closure
 * the neon blockades represent, derived from the event's shipped route network
 * rather than from hand-placed coordinates. Returns the barrier count. */
int world_set_mode(World *w, int mode, int evidx);

/* Arm a race on event evidx: switch to MODE_RACE_EVENT, build the checkpoint
 * gates, load the start grid, and reset the lap counters (Phase 72).
 *
 * DATA-FIRST, and a CORRECTION to the Phase 71 note: chunk 0x34146
 * (TrackPosMarkers) is NOT a checkpoint list. Measured for event 4001, its 18
 * records all sit inside a 15 x 30 m patch around (-400, 255) — two 4-wide,
 * 2-deep STARTING GRIDS (one per race direction, matching Routes<id>F/B.bin)
 * plus one lone marker each. They are spawn slots, not course anchors.
 *
 * The course order comes from the event's own 0x3414c outline polygon, whose
 * vertices are ordered around the lap and land 2-23 m from a racing-line node
 * (measured over all 17 of event 4001's). Each vertex is snapped to its nearest
 * node so the gate sits on the road, and squared to the direction of travel
 * taken from its polygon neighbours. Cross-check: outline vertex 0 is 8 m from
 * the 0x34146 start grid, so both decodes agree on where the start line is.
 *
 * Returns the gate count (gate 0 = start/finish, 1.. = checkpoints). */
int world_race_grid_ground(const N2Scene *scene,const WEvent *event,const float grid[3],float *z);
int world_race_start(World *w, const char *troot, int evidx, int maxlaps);
/* The same with the direction of travel: every event but the drift ones ships a backward grid and route. */
int world_race_start_way(World *w, const char *troot, int evidx, int maxlaps, int backward);

/* Feed the car's XY once per frame. Only the single armed gate can be cleared,
 * and only by CROSSING it (previous position -> current position segment test),
 * so corner-cutting and standing on a gate both fail to score. Returns 1 on the
 * frame a gate is cleared. */
int world_race_update(World *w, float x, float y);
/* The starting gun begins lap one; initial grid placement need not recross
   gate zero. Player and opponents subsequently use the same ordered gates. */
int world_race_bind_course(WRace *race,const N2Path *course,float half_width);
void world_race_begin(WRace *race,float x,float y);
int world_race_progress_update(WRace *race,int circuit,float x,float y);
float world_race_progress_value(const WRace *race,float x,float y);

void world_race_stop(World *w);

/* Load trackname ("ALL" = every STREAM*.BUN under troot, else one region)
 * into w->scene. Builds per-mesh bounds and the ground grid. Returns the
 * mesh count (0 = nothing readable). */
int world_load(World *w, const char *troot, const char *trackname);
int world_load_ex(World *w, const char *troot, const char *trackname,
                  const WLoadOptions *options);
/* Enable compiled gameplay corrections before loading/starting resident workers. */
void world_collision_init(void);
enum { WCOLLISION_LEGACY, WCOLLISION_BUN };
/* Startup only, before resident workers. Original BUN walls are the default. */
int world_collision_init_source(int source);

int world_neighborhood_load(WorldNeighborhood *neighborhood,
                            const char *troot, const char *trackname,
                            const WLoadOptions *options);
int world_city_load(WorldCity *city,
                    const WorldNeighborhood *initial_neighborhood,
                    const char *troot, const char *trackname);

void world_neighborhood_free(WorldNeighborhood *neighborhood);
void world_city_free(WorldCity *city);
/* Knockdown state survives resident swaps; reset only on a committed map change. */
extern float g_world_prop_impact_kmh; /* calibrated fallback, not a decoded retail value */
void world_props_step(float dt);
void world_props_step_collisions(float dt,const N2Scene *scene,const float (*walls)[4],
        const float (*heights)[2],const int *sources,int count);
void world_props_reset(void);
int world_prop_update_mesh(N2Mesh *mesh);
typedef struct { float pos[3],tail[3],alpha; } WorldPropSpark;
/* Read-only render snapshot; sparks originate only from ground sliding. */
int world_prop_sparks(WorldPropSpark *out,int capacity);

int  world_ground_grid_build(WGroundGrid *grid, const N2Scene *scene,
                             const float (*mbb)[4]);
void world_ground_grid_activate(const WGroundGrid *grid);
void world_ground_grid_free(WGroundGrid *grid);

/* Decode + upload every distinct mesh texture (own TPK -> LOC4 -> master).
 * After all original region attempts, retry unbound requests against
 * GLOBAL/InGameCommon.bun. Write the key->GL map, then free region buffers
 * and the common bytes/index. Needs a GL context.
 * Returns the number of textures bound.
 * modes (optional, NULL to skip): parallel array receiving each resolved
 * key's authored N2_DRAW_* mode (n2_tex_mode on the same decoded record),
 * M135. */
int world_bind_textures(World *w, uint32_t *keys, RhiTexture *texs,
                        unsigned char *modes, int cap);

/* Zero-initialize for one binding; keep its world and output arrays alive.
 * 0 pending, 1 complete, -1 failed. At most max_decodes uncached resolution
 * attempts per step (misses count too); cached requests do not consume quota.
 * count/map are partial until complete. Only one binding may be in flight,
 * on the GL thread. Cancel via normal neighborhood/resource teardown: this
 * cursor owns no allocations, and the cache retains successful GL uploads. */
typedef struct {
    int pass, region, request, count;
    uint32_t build, source;
} WTextureBind;
int world_bind_textures_step(World *w, uint32_t *keys, RhiTexture *texs,
                             unsigned char *modes, int cap,
                             WTextureBind *binding, int max_decodes);

/* The textures world_bind_textures writes are owned by a process-wide
 * key -> texture cache, not by the caller: a moving-residency swap re-requests
 * essentially the same ~1100 keys, and re-decoding/re-uploading them was the
 * bulk of the frame-thread stall at a district boundary. Callers borrow the
 * names and must not delete them. Binding returns -1 on allocation/upload
 * failure; callers must reject that candidate. Releases every cached texture; call it on a
 * GL thread, and before pointing the loader at different archives in the same
 * process (a track switch re-execs, so only tests need that). */
void world_texture_cache_clear(void);

/* Ground height at (x,y): same contract as n2_ground_z but only tests the
 * road/terrain meshes whose bbox covers the point (grid lookup). */
/* Which kind of surface the ground query landed on. */
enum { WSURF_NONE = 0, WSURF_ROAD, WSURF_TERRAIN };

/* THE ground-contact query: the nearest-to-reference supporting layer under
 * (x,y), plus what it is. `fallback` doubles as the layer reference exactly as
 * before. Writes the surface Z (or `fallback` when nothing supports the XY) and
 * returns WSURF_*. world_ground_z is a thin wrapper on this, so there is one
 * layer-selection rule, not two. */
int world_ground_at(const N2Scene *s, float x, float y, float fallback, float *outz);
/* Whether there is any ground under a body at this height: 0 for one that has fallen out of the world. */
int world_ground_below(const N2Scene *s, float x, float y, float z);

/* Same layer-selection rule, with the selected triangle's unit normal. Height
 * and chassis orientation therefore cannot come from different stacked decks. */
int world_ground_pose(const N2Scene *s, float x, float y, float fallback,
                      float *outz, float outn[3]);

/* Full result from the same ground selector. `mesh` is always an index in the
 * caller's scene (also when the world grid fast path uses a scratch scene).
 * Intended for contact diagnostics; it does not change selection behaviour. */
typedef struct {
    int mesh, tri, cat;
    float z, normal[3];
} WGroundHit;
int world_ground_hit(const N2Scene *s, float x, float y, float fallback,
                     WGroundHit *hit);

/* Derive a chassis plane from the footprint around an already-selected centre
 * contact. Returns 0 when the footprint cannot be supported by one coherent
 * layer; callers then keep their previous stable orientation. */
int world_ground_patch_normal(const N2Scene *s, float x, float y, float heading,
                              float front, float rear, float halftrack,
                              const WGroundHit *centre, float outn[3]);

/* Reachable wheel support (M130, corrected in M130-R).
 *
 * CANDIDATE vs CONTACT. A triangle covering the wheel XY is a CANDIDATE. Only a
 * candidate inside the wheel's own contact window -- [wheel_z - reach_down,
 * wheel_z + reach_up], both measured in centimetres, not metres -- is a
 * suspension CONTACT. The distinction is the whole point: on L4RB the selected
 * layer jumped from ROAD z=-9.114 to TERRAIN z=+4.224 in 16 frames, and a
 * surface metres overhead is a candidate the wheel can see, never support it
 * can stand on. There is no recovery reach: a car under a deck stays under it.
 *
 * SELECTION RULE among reachable candidates: the one CLOSEST to wheel_z wins
 * (smallest |dz|). Continuity, not height: the surface the wheel is already
 * riding is 0 m away and therefore always beats anything stacked above it, and
 * when the layer the wheel is on ends, the window -- not the tie-break -- is
 * what refuses the remaining layer overhead. (Measured: with the window at
 * 0.25/0.18 the L4RB deck 7.0 m up is rejected outright.)
 *
 * Returns WSURF_* when there is a contact and fills `hit` with it; returns
 * WSURF_NONE otherwise. `cand` (optional) always receives the nearest covering
 * candidate, contact or not, so a rejection can still be attributed to a mesh
 * and triangle. *verdict is one of: */
#define WWS_CONTACT  0   /* reachable contact; `hit` is valid                  */
#define WWS_ABOVE    1   /* nearest candidate is above the contact window      */
#define WWS_BELOW    2   /* nearest candidate is below it: the wheel is in air */
#define WWS_NOCOVER  3   /* no triangle covers the XY at all                   */
int world_wheel_support(const N2Scene *s, float x, float y, float wheel_z,
                        float reach_up, float reach_down,
                        WGroundHit *hit, WGroundHit *cand, int *verdict);
/* ax/ay are model-derived wheel offsets, filled before gathering. NULL ride
 * seeds a placement; live vehicles query from each sprung wheel's position. */
int world_ride_gather(const N2Scene *scene, const float pos[3], float heading,
                      const float vel[2], float old_heading, const PhysRideState *ride,
                      PhysRideSupport *support, WGroundHit hit[4],
                      WGroundHit cand[4], int verdict[4]);

/* Earliest above-to-below crossing of a ROAD/TERRAIN triangle by a segment.
 * Returns a movement fraction [0,1], 1 for no crossing. Both endpoints below
 * a sheet do not collide: this is not an overhead-layer recovery query.
 * The caller supplies the wheel's upper contact envelope, not the body origin.
 * Does not move the car, change the contact window, or mutate grid ownership. */
float world_ground_sweep(const N2Scene *s, const float from[3],
                         const float to[3], WGroundHit *hit);

/* Retract a camera sphere toward a clear anchor using actual world triangles.
 * Two-sided, including ground/ceilings and visible structures whose body walls
 * were replaced by BUN; ignores sky and glow geometry. */
float world_camera_clip(const N2Scene *s,const float (*bounds)[4],
                         const float anchor[3],float eye[3],float radius);
float world_ground_z(const N2Scene *s, float x, float y, float fallback);
void world_ground_selftest(void);

/* Push the car circle (centre pos[3], radius r) out of any near-vertical
   guardrail/fence face baked into the road/terrain. Returns 1 if it pushed. */
/* Report-only record of the first triangle that satisfied the push test, filled
 * during the SAME pass before the shove (NULL to ignore). Purely diagnostic:
 * the push itself is unchanged. */
typedef struct { int mesh, tri; float nz, zlo, zhi, edged; } WRailHit;
int world_wall_push(const N2Scene *s, float *pos, float r, WRailHit *hit);
/* Gameplay road/terrain wall response using the car's oriented body footprint.
 * Unlike the legacy circle helper above, this preserves velocity along the
 * contacted face and clips the face to the body's actual height. */
int world_body_wall_push(const N2Scene *s,float *pos,float vel[2],float heading,
                         const float bb[6],float z0,float z1,WRailHit *hit);
/* Sweep ordinary player/AI movement through both wall sets in short steps.
   dz is predicted airborne travel this tick; Z integration remains the ride
   solver's job. Returns building contacts, with terrain contacts separately. */
int world_body_walls_move(const N2Scene *s,const float old[3],float pos[3],
        float vel[2],float heading,const float bb[6],float z0,float z1,float dz,
        const float obst[][4],const float obz[][2],int nobst,const int *src,
        PhysWallContact *contacts,int max_contacts,WRailHit *rail,int *rail_count);
/* Non-mutating circle probe for spawn validation, using the same height-clipped
   road/terrain faces as gameplay, including tall retaining walls. */
int world_wall_clear_at(const N2Scene *s, float x, float y, float z, float r);
/* M133 texture-binding census: set before world_bind_textures to report every
 * key that produced no GPU texture, split by cause. Diagnostic only. */
extern int g_world_texaudit, g_world_texnoise, g_world_texmiss;
/* M113 rail-candidate census (diagnostic; see world.c). */
extern int  world_rail_census;
extern long world_rc_cand[2][8], world_rc_push[2][8];
extern float world_rc_min[2], world_rc_max[2];

/* Decode the scripted-object entity DEFINITIONS (name + FNV-32 hash + local
 * OBB extents) from each loaded district's companion L4R*.BUN, deduped by
 * hash. Read-only inspector data — the companion carries no world placement
 * or mesh (see docs/FORMATS.md). Returns the number written (<= cap). */
int world_scripted_defs(const World *w, const char *troot,
                        ScriptedDef *out, int cap);

#endif
