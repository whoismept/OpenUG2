/* world.c — OpenUG2 World module implementation. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <limits.h>

#include "world.h"
#include "physics.h"
#include "resource.h"
#include "world_collision_rules.h"

static const WCollisionEdits *collision_edits;
static int collision_source=WCOLLISION_BUN;
int world_collision_init_source(int source) {
    if(source!=WCOLLISION_LEGACY && source!=WCOLLISION_BUN)return 0;
    collision_source=source;
    collision_edits=&city_collision_edits;
    puts(source==WCOLLISION_BUN
        ?"world collisions: BUN track walls, named race groups; source contact flags retained"
        :"world collisions: driving ground, building facades and roadside walls; decorative scenery non-solid");
    return 1;
}
void world_collision_init(void){(void)world_collision_init_source(WCOLLISION_BUN);}

static void grid_build(World *w);
static void nav_build_adj(World *w);

typedef struct { uint64_t id;float pivot[3],direction[2],travel[2],angle,offset[3],speed,base,height,width,vz,spark_clock;int debris; } Knockdown;
static void world_prop_slide(Knockdown *p,float dt,const N2Scene *scene,const float (*walls)[4],const float (*heights)[2],const int *sources,int count);
/* ponytail: one active city and a linear list of struck panels; a city-owned
   index is needed only if independent worlds or large debris populations appear. */
static Knockdown *knockdowns;
static int nknockdowns,knockdown_cap;
float g_world_prop_impact_kmh=12;
enum { PROP_SPARK_CAP=64 };
typedef struct { WorldPropSpark draw;float velocity[3],life,ttl,floor; } PropSpark;
static PropSpark prop_sparks[PROP_SPARK_CAP];
static unsigned prop_spark_next;
static void world_prop_spark_emit(const Knockdown *p,float ground) {
    for(int i=0;i<2;i++) {
        unsigned sequence=prop_spark_next++;PropSpark *s=prop_sparks+sequence%PROP_SPARK_CAP;
        unsigned seed=(unsigned)p->id ^ (sequence*1664525u+1013904223u);
        float spread=((seed>>8)&255)/255.f-.5f;
        *s=(PropSpark){.ttl=.16f+.08f*((seed>>16)&255)/255.f,.floor=ground+.025f};s->life=s->ttl;
        float along=p->height*.5f*(1-sinf(p->angle));
        s->draw.pos[0]=p->pivot[0]+p->offset[0]+p->direction[0]*along;
        s->draw.pos[1]=p->pivot[1]+p->offset[1]+p->direction[1]*along;
        s->draw.pos[2]=s->floor;memcpy(s->draw.tail,s->draw.pos,sizeof s->draw.pos);
        s->velocity[0]=-p->travel[0]*.7f-p->travel[1]*spread;
        s->velocity[1]=-p->travel[1]*.7f+p->travel[0]*spread;
        s->velocity[2]=.6f+.4f*fabsf(spread);
    }
}
int world_prop_sparks(WorldPropSpark *out,int capacity) {
    if(!out || capacity<=0)return 0;
    int n=0;for(int i=0;i<PROP_SPARK_CAP && n<capacity;i++)if(prop_sparks[i].life>0) {
        out[n]=prop_sparks[i].draw;out[n++].alpha=prop_sparks[i].life/prop_sparks[i].ttl;
    }
    return n;
}

static Knockdown *world_prop_find(uint64_t id) {
    for(int k=0;k<nknockdowns;k++)if(knockdowns[k].id==id)return knockdowns+k;
    return NULL;
}

static int world_prop_impact(const N2Scene *scene,int mesh,const float velocity[2],float nx,float ny) {
    if(!velocity || !isfinite(velocity[0]) || !isfinite(velocity[1]) || !isfinite(nx) || !isfinite(ny))return 0;
    float speed=-(velocity[0]*nx+velocity[1]*ny);
    float length=hypotf(velocity[0],velocity[1]);
    if(!isfinite(speed) || !isfinite(length))return 0;
    uint64_t id=scene->meshes[mesh].prop_id;
    Knockdown *p=world_prop_find(id);int struck=p==NULL;
    if(struck) {
        if(speed<=0 || !isfinite(g_world_prop_impact_kmh) || speed*3.6f<g_world_prop_impact_kmh)return 0;
        if(nknockdowns==knockdown_cap) {
            int cap=knockdown_cap?knockdown_cap*2:16;
            Knockdown *grown=realloc(knockdowns,(size_t)cap*sizeof *grown);
            if(!grown){fprintf(stderr,"prop impact: cannot retain panel state\n");return 0;}
            knockdowns=grown;knockdown_cap=cap;
        }
        p=knockdowns+nknockdowns++;*p=(Knockdown){.id=id,.direction={-nx,-ny}};
        /* Edge-contact normals need not face across the panel. Its largest
           upright face supplies the tipping axis; contact chooses the side. */
        float area=0;
        for(int k=0;k<scene->count;k++)if(scene->meshes[k].prop_id==id) {
            const N2Mesh *m=scene->meshes+k;
            for(int t=0;t+2<m->nidx;t+=3) {
                if(m->idx[t]>=m->nverts || m->idx[t+1]>=m->nverts || m->idx[t+2]>=m->nverts)continue;
                const float *a=m->verts+5*m->idx[t],*b=m->verts+5*m->idx[t+1],*c=m->verts+5*m->idx[t+2];
                float ux=b[0]-a[0],uy=b[1]-a[1],uz=b[2]-a[2];
                float vx=c[0]-a[0],vy=c[1]-a[1],vz=c[2]-a[2];
                float x=uy*vz-uz*vy,y=uz*vx-ux*vz,z=ux*vy-uy*vx,n=hypotf(x,y);
                if(n>area && fabsf(z)<=.2f*n) {
                    area=n;p->direction[0]=x/n;p->direction[1]=y/n;
                }
            }
        }
        if(p->direction[0]*nx+p->direction[1]*ny>0) {
            p->direction[0]=-p->direction[0];p->direction[1]=-p->direction[1];
        }
        float lo[3]={INFINITY,INFINITY,INFINITY},hi[3]={-INFINITY,-INFINITY,-INFINITY};
        for(int k=0;k<scene->count;k++)if(scene->meshes[k].prop_id==id) {
            const N2Mesh *m=scene->meshes+k;
            for(int v=0;v<m->nverts;v++)for(int a=0;a<3;a++) {
                lo[a]=fminf(lo[a],m->verts[5*v+a]);hi[a]=fmaxf(hi[a],m->verts[5*v+a]);
            }
        }
        p->pivot[0]=(lo[0]+hi[0])*.5f;p->pivot[1]=(lo[1]+hi[1])*.5f;
        float depth=0;
        for(int k=0;k<scene->count;k++)if(scene->meshes[k].prop_id==id) {
            const N2Mesh *m=scene->meshes+k;
            for(int v=0;v<m->nverts;v++)depth=fmaxf(depth,
                (m->verts[5*v]-p->pivot[0])*p->direction[0]+(m->verts[5*v+1]-p->pivot[1])*p->direction[1]);
        }
        p->pivot[2]=lo[2]+depth; /* fallen thickness stays above the original base */
        p->base=lo[2];p->height=hi[2]-lo[2];p->width=.1f;
        for(int k=0;k<scene->count;k++)if(scene->meshes[k].prop_id==id) {
            const N2Mesh *m=scene->meshes+k;
            for(int v=0;v<m->nverts;v++)p->width=fmaxf(p->width,fabsf(
                -(m->verts[5*v]-p->pivot[0])*p->direction[1]+(m->verts[5*v+1]-p->pivot[1])*p->direction[0]));
        }
        /* Calibrated light-debris response; no retail mass/friction claim.
           Fence panels keep their existing hinged fall. */
        if(n2_road_sign(scene->meshes[mesh].sname)) {
            p->speed=fminf(8,speed*.5f);p->debris=1;
            /* The panel's face sets its flat resting orientation; vehicle
               momentum sets travel, including glancing and reverse impacts. */
            p->travel[0]=velocity[0]/length;p->travel[1]=velocity[1]/length;
            /* Authored posts can start embedded in the pavement. Release
               that existing overlap once; later upward steps still stop debris. */
            float ground;
            if(world_ground_at(scene,p->pivot[0],p->pivot[1],p->base,&ground) &&
                ground>p->base && ground-p->base<=.5f)p->offset[2]=ground-p->base;
        }
    }
    for(int k=0;k<scene->count;k++)if(scene->meshes[k].prop_id==id)scene->meshes[k].prop_broken=1;
    return struck?1:2;
}

void world_props_step_collisions(float dt,const N2Scene *scene,const float (*walls)[4],
        const float (*heights)[2],const int *sources,int count) {
    if(!isfinite(dt) || dt<=0)return;
    for(int i=0;i<PROP_SPARK_CAP;i++)if(prop_sparks[i].life>0) {
        PropSpark *s=prop_sparks+i;s->life=fmaxf(0,s->life-dt);if(!s->life)continue;
        memcpy(s->draw.tail,s->draw.pos,sizeof s->draw.pos);
        s->velocity[2]-=9.81f*dt;
        for(int a=0;a<3;a++)s->draw.pos[a]+=s->velocity[a]*dt;
        s->draw.pos[2]=fmaxf(s->floor,s->draw.pos[2]);
    }
    /* ponytail: a kinematic fall, not loose rigid-body debris; replace when
       prop mass/impact parameters and debris-ground contact are decoded. */
    for(int k=0;k<nknockdowns;k++) {
        knockdowns[k].angle=fminf(1.570796327f,knockdowns[k].angle+dt*5.235987756f);
        world_prop_slide(knockdowns+k,dt,scene,walls,heights,sources,count);
    }
}

void world_props_step(float dt) {
    world_props_step_collisions(dt,NULL,NULL,NULL,NULL,0);
}

void world_props_reset(void) {
    free(knockdowns);knockdowns=NULL;nknockdowns=knockdown_cap=0;
    memset(prop_sparks,0,sizeof prop_sparks);prop_spark_next=0;
}

int world_prop_update_mesh(N2Mesh *m) {
    if(!m || !m->prop_id)return 0;
    Knockdown *p=world_prop_find(m->prop_id);if(!p)return 0;
    float offset[3];memcpy(offset,p->offset,sizeof offset);
    /* A detached sign turns about its centre rather than swinging away from
       the incoming momentum on an imaginary fixed hinge. */
    if(p->debris)for(int a=0;a<2;a++)offset[a]-=p->direction[a]*p->height*.5f*sinf(p->angle);
    if(m->prop_angle==p->angle && !memcmp(m->prop_offset,offset,sizeof offset) && m->prop_revision)return 0;
    float angle=p->angle-m->prop_angle,c=cosf(angle),s=sinf(angle);
    for(int v=0;v<m->nverts;v++) {
        float *x=m->verts+v*5;
        for(int a=0;a<3;a++)x[a]-=m->prop_offset[a];
        float d=(x[0]-p->pivot[0])*p->direction[0]+(x[1]-p->pivot[1])*p->direction[1];
        float z=x[2]-p->pivot[2],move=d*c+z*s-d;
        x[0]+=p->direction[0]*move;x[1]+=p->direction[1]*move;
        x[2]=p->pivot[2]+z*c-d*s;
        for(int a=0;a<3;a++)x[a]+=offset[a];
    }
    m->prop_angle=p->angle;m->prop_broken=1;m->prop_revision++;
    memcpy(m->prop_offset,offset,sizeof offset);
    return 1;
}

static void world_scene_free(N2Scene *scene) {
    if (!scene) return;
    for (int i = 0; i < scene->count; i++) {
        free(scene->meshes[i].verts);
        free(scene->meshes[i].idx);
        free(scene->meshes[i].vcol);
        free(scene->meshes[i].wall_verts);
        free(scene->meshes[i].wall_idx);
    }
    free(scene->meshes);
    memset(scene, 0, sizeof *scene);
}

void world_neighborhood_free(WorldNeighborhood *neighborhood) {
    if (!neighborhood) return;
    ug2_track_collision_free(&neighborhood->track_collision);
    world_ground_grid_free(&neighborhood->grid);
    world_scene_free(&neighborhood->scene);
    world_scene_free(&neighborhood->vista);
    for (int i = 0; i < WORLD_MAXREG; i++) {
        free(neighborhood->rgn[i].tpk.blk);
        free(neighborhood->rgn[i].data);
    }
    free(neighborhood->loc4);
    free(neighborhood->mastertpk.blk);
    if (neighborhood->master_mapped)
        res_unmap_file(neighborhood->master, neighborhood->masterlen);
    else
        free(neighborhood->master);
    free(neighborhood->commontpk.blk);
    free(neighborhood->common);
    free(neighborhood->grass.rgb);
    free(neighborhood->grass.alpha);
    free(neighborhood->grass.dxt);
    free(neighborhood->lights);
    free(neighborhood->mbb);
    memset(neighborhood, 0, sizeof *neighborhood);
}

void world_city_free(WorldCity *city) {
    if (!city) return;
    free(city->navcomp);
    free(city->nav);
    free(city->navedge);
    free(city->adjstart);
    free(city->adjlist);
    free(city->navev);
    free(city->navopen);
    memset(city, 0, sizeof *city);
}

static void world_append_lights(World *w, const N2LightSrc *src, int count) {
    for (int i = 0; i < count; i++) {
        int duplicate = 0;
        for (int j = 0; j < w->neighborhood.nlights; j++)
            if (n2_light_same(w->neighborhood.lights + j, src + i)) { duplicate = 1; break; }
        if (duplicate) continue;
        if (w->neighborhood.nlights == w->neighborhood.lightcap) {
            int next = w->neighborhood.lightcap ? w->neighborhood.lightcap * 2 : 256;
            N2LightSrc *grown = (N2LightSrc *)realloc(
                w->neighborhood.lights, (size_t)next * sizeof *grown);
            if (!grown) return;
            w->neighborhood.lights = grown; w->neighborhood.lightcap = next;
        }
        w->neighborhood.lights[w->neighborhood.nlights++] = src[i];
    }
}

/* ---- load-time duplicate stripper (Phase 48) ----
   The 8 STREAM*.BUN bundles are overlapping per-race supersets, not adjacent
   tiles, so stitching them (and even a single bundle on its own) stacks exact
   copies of the same surface at dz=0.000 — the source of the --track ALL
   z-fighting and a big chunk of wasted geometry (audit: 14551 of 28270 solid
   meshes, tools/zfight_audit.c). This drops every mesh whose
   (texkey, xyz-bbox, tri, vert) key was already registered, keeping the first
   occurrence. Runs on the whole scene BEFORE mbb/grid/batches are built, so
   the ground grid, the physics ground query, and the GPU batches all see one
   clean surface layer with no further plumbing.

   Identity is exact: two meshes are removed only when texkey, material
   ownership, bounding box, indices, vertices and prelight bytes all match.
   Counts and bounds are the cheap sort prefix; n2_mesh_content_cmp proves the
   payload rather than assuming equal dimensions mean equal geometry. An instanced
   prop reused at a DIFFERENT position has a different bbox, so it is NOT a
   duplicate and is kept — only same-place, same-asset copies are removed. */
static const N2Scene *dd_s;      /* comparator context; load is single-threaded */
static const float (*dd_bb)[6];
static int dd_cmp(const void *pa, const void *pb) {
    int a = *(const int *)pa, b = *(const int *)pb;
    const N2Mesh *ma = &dd_s->meshes[a], *mb = &dd_s->meshes[b];
    if (ma->texkey != mb->texkey) return ma->texkey < mb->texkey ? -1 : 1;
    for (int k = 0; k < 6; k++)
        if (dd_bb[a][k] != dd_bb[b][k]) return dd_bb[a][k] < dd_bb[b][k] ? -1 : 1;
    int content = n2_mesh_content_cmp(ma, mb);
    if (content) return content;
    return a - b;   /* stable: the earliest original index sorts first, so it
                       is the copy we keep */
}
static int dd_same(int a, int b) {
    const N2Mesh *ma = &dd_s->meshes[a], *mb = &dd_s->meshes[b];
    for (int k = 0; k < 6; k++) if (dd_bb[a][k] != dd_bb[b][k]) return 0;
    return n2_mesh_same_content(ma, mb);
}

/* Compact w->neighborhood.scene to unique meshes, fix each region's [mesh0,mesh1) range to
   the compacted positions, free the dropped geometry. Returns meshes removed. */
static int world_dedup(World *w) {
    N2Scene *s = &w->neighborhood.scene;
    int nm = s->count;
    if (nm < 2) return 0;

    float (*bb)[6] = (float (*)[6])malloc((size_t)nm * sizeof *bb);
    int   *ord     = (int *)malloc((size_t)nm * sizeof *ord);
    char  *drop    = (char *)calloc((size_t)nm, 1);
    for (int i = 0; i < nm; i++) { n2_mesh_bbox(&s->meshes[i], bb[i]); ord[i] = i; }

    dd_s = s; dd_bb = (const float (*)[6])bb;
    qsort(ord, (size_t)nm, sizeof *ord, dd_cmp);

    long droptri = 0;
    for (int i = 0; i < nm; ) {
        int j = i + 1; while (j < nm && dd_same(ord[i], ord[j])) j++;
        for (int k = i + 1; k < j; k++) { drop[ord[k]] = 1; droptri += s->meshes[ord[k]].nidx / 3; }
        i = j;
    }

    /* new index = count of survivors before this original slot */
    int *keptbefore = (int *)malloc((size_t)(nm + 1) * sizeof *keptbefore);
    keptbefore[0] = 0;
    for (int i = 0; i < nm; i++) keptbefore[i + 1] = keptbefore[i] + (drop[i] ? 0 : 1);
    for (int r = 0; r < w->neighborhood.nreg; r++) {
        w->neighborhood.rgn[r].mesh0 = keptbefore[w->neighborhood.rgn[r].mesh0];
        w->neighborhood.rgn[r].mesh1 = keptbefore[w->neighborhood.rgn[r].mesh1];
    }

    int wr = 0;
    for (int i = 0; i < nm; i++) {
        if (drop[i]) { free(s->meshes[i].verts); free(s->meshes[i].idx);
                       free(s->meshes[i].vcol); continue; }
        if (wr != i) s->meshes[wr] = s->meshes[i];
        wr++;
    }
    s->count = wr;

    /* region ranges must stay well-formed and cover exactly the survivors */
    assert(wr == keptbefore[nm]);
    for (int r = 0; r < w->neighborhood.nreg; r++)
        assert(w->neighborhood.rgn[r].mesh0 <= w->neighborhood.rgn[r].mesh1 && w->neighborhood.rgn[r].mesh1 <= wr);

    /* z-fight proof: rebuild the key over survivors and confirm none collide.
       Cheap (load-time, one pass) and it is the actual deliverable — if this
       ever fires, duplicates slipped through and --track ALL will z-fight. */
    int residual = 0;
    {
        float (*bb2)[6] = (float (*)[6])malloc((size_t)wr * sizeof *bb2);
        int   *ord2     = (int *)malloc((size_t)wr * sizeof *ord2);
        for (int i = 0; i < wr; i++) { n2_mesh_bbox(&s->meshes[i], bb2[i]); ord2[i] = i; }
        dd_s = s; dd_bb = (const float (*)[6])bb2;
        qsort(ord2, (size_t)wr, sizeof *ord2, dd_cmp);
        for (int i = 1; i < wr; i++) if (dd_same(ord2[i-1], ord2[i])) residual++;
        free(bb2); free(ord2);
    }
    assert(residual == 0);

    free(bb); free(ord); free(drop); free(keptbefore);
    printf("dedup: %d -> %d meshes (dropped %d duplicates, %ld triangles); "
           "residual coplanar duplicates: %d\n",
           nm, wr, nm - wr, droptri, residual);
    return nm - wr;
}

/* Sector/streaming-trigger audit (Phase 20): TRACKS/ holds 8 named city
 * districts (L4RA/B/C/D/F/G/H/R), each a standalone STREAM<name>.BUN
 * geometry bundle (2 MB to 115 MB) plus a small companion <name>.BUN that
 * — per its strings dump (ZCV_ and ZCS_ prefixed names: trains,
 * drawbridges, gates, garbage cans) — holds scripted/animated set-
 * dressing, not spatial data.
 * Grepped every file under TRACKS/, GLOBAL/, FRONTEND/ for trigger,
 * portal, volume, sector, zone, hub, and region-bound keywords: zero
 * hits. There is no portal graph, trigger-volume list, or district
 * connectivity table anywhere in this data — retail's PS2-era district
 * streaming was almost certainly just "load whichever district bundle
 * the camera's fixed district ID names," not a spatial trigger system.
 *
 * CORRECTION (Phase 47, measured). This comment used to claim the
 * bundles' "mesh bounds abut with no overlap/gap", so a district
 * boundary was just where one bundle ends and the next begins. That is
 * FALSE. Measuring solid-geometry bounds per bundle — excluding
 * SKY/GLOW, whose skydome spans the whole map and masks the effect:
 *   L4RA and L4RD have IDENTICAL solid bounds; so do L4RB and L4RG.
 * The bundles are OVERLAPPING SUPERSETS, not adjacent tiles: each is a
 * per-race-route working set that re-ships whatever geometry its route
 * touches. Across all 8, 51.5% of solid meshes (14551 of 28270, 1.25M
 * triangles) are exact duplicates — identical texkey, bbox, and
 * tri/vert count. Adding tri+vert to the identity key moved the total
 * by only 4 groups, so these are true duplicates, not LOD tiers.
 *
 * So "ALL" below concatenating every STREAM*.BUN is itself the cause of
 * that mode's z-fighting: it stacks coplanar copies of one surface
 * (measured dz = 0.000 between same-texkey pairs). The fix is a
 * load-time dedupe on (texkey, bbox, tri, vert) — NOT a depth bias and
 * NOT a vista/ground poly filter, because the conflicting layers are
 * the same asset twice, not low-poly vista clashing with high-poly
 * ground.
 *
 * Phase 48: that dedupe is now world_dedup(), run below right after the
 * region loop and before mbb/grid/batch build, so the ground grid, the
 * physics ground query, and the GPU batches all see one clean surface
 * layer. It keeps the first copy of each (texkey, xyz-bbox, tri, vert)
 * and drops the rest. */
static int world_neighborhood_load_facade(World *w, const char *troot,
                                          const char *trackname,
                                          const WLoadOptions *options) {
    memset(&w->neighborhood, 0, sizeof w->neighborhood);
    const int instance_world = options && options->enabled;
    if(collision_source==WCOLLISION_BUN && !strcmp(trackname,"ALL")) {
        fprintf(stderr,"BUN collision requires one explicit STREAM bundle\n");return 0;
    }
    if (instance_world && !strcmp(trackname, "ALL")) {
        fprintf(stderr, "instance world requires one explicit STREAM bundle; "
                        "--track ALL is not a production composition\n");
        return 0;
    }

    /* Region set. ALL is a diagnostic union, not the retail open world:
       STREAM bundles overlap as route/event supersets and can author
       incompatible layers at the same world coordinates. Supported gameplay
       loads one explicit region. */
    static char regs[WORLD_MAXREG][64]; int nreg = 0;
    if (!strcmp(trackname, "ALL")) {
        int dummy = 0;
        nreg = res_list_tracks(troot, regs, WORLD_MAXREG, "", &dummy);
    }
    if (!nreg) { snprintf(regs[0], sizeof regs[0], "%s", trackname); nreg = 1; }
    w->neighborhood.nreg = nreg;

    char loc4p[1024]; snprintf(loc4p, sizeof loc4p, "%s/LOC4DYNTEX.BIN", troot);
    w->neighborhood.loc4 = n2_read_file(loc4p, &w->neighborhood.loc4len);

    /* per-region: own TPK keys + shared LOC4 keys pick each mesh's diffuse
       slot; single-region mode also pulls a big "master" neighbour's TPK for
       mid-size regions whose buildings reference it. */
    static uint32_t tkeys[16384];
    for (int r = 0; r < nreg; r++) {
        WRegion *g = &w->neighborhood.rgn[r];
        snprintf(g->name, sizeof g->name, "%s", regs[r]);
        char trackp[1024]; snprintf(trackp, sizeof trackp, "%s/%s.BUN", troot, regs[r]);
        g->data = n2_read_file(trackp, &g->len);
        g->mesh0 = g->mesh1 = w->neighborhood.scene.count;
        if (!g->data) { fprintf(stderr, "cannot read %s\n", trackp); continue; }
        {
            const int light_cap = 8192;
            N2LightSrc *lights = (N2LightSrc *)malloc(
                (size_t)light_cap * sizeof *lights);
            if (lights) {
                int nlight = n2_load_light_sources(g->data, g->len,
                                                    lights, light_cap);
                world_append_lights(w, lights, nlight);
                free(lights);
            }
        }
        g->tpk = n2_tpk_open(g->data, g->len);
        int ntk = n2_tpk_keys(g->data, g->tpk, tkeys, 16384);
        if (w->neighborhood.loc4 && ntk < 16384)
            ntk += n2_car_tex_keys(w->neighborhood.loc4, w->neighborhood.loc4len, tkeys + ntk, 16384 - ntk);
        if (nreg == 1 && g->len > 8L*1024*1024 && g->len < 60L*1024*1024) {
            /* Location-4 shared library; use the other big region if we ARE it */
            const char *mn = strcmp(regs[r], "STREAML4RD") ? "STREAML4RD" : "STREAML4RA";
            char mp[1024]; snprintf(mp, sizeof mp, "%s/%s.BUN", troot, mn);
            w->neighborhood.master = res_map_file(mp, &w->neighborhood.masterlen);
            if (w->neighborhood.master) {
                w->neighborhood.master_mapped = 1;
                w->neighborhood.mastertpk = n2_tpk_open(w->neighborhood.master, w->neighborhood.masterlen);
                if (ntk < 16384)
                    ntk += n2_tpk_keys(w->neighborhood.master, w->neighborhood.mastertpk, tkeys + ntk, 16384 - ntk);
            }
        }
        if (!instance_world) {
            n2_vista_out = &w->neighborhood.vista;      /* backdrop impostors go here, not away */
            n2_walk_meshes(g->data, 0, g->len, &w->neighborhood.scene, tkeys, ntk);
            n2_vista_out = NULL;
        }
        g->mesh1 = w->neighborhood.scene.count;
        if (!w->neighborhood.have_grass)
            w->neighborhood.have_grass = n2_load_texture(g->data, g->len, "TRN_GRASSC", &w->neighborhood.grass);
        if (!instance_world) {
            printf("region %-12s: %3ld MB, %5d meshes, %d tex keys\n",
                   regs[r], g->len >> 20, g->mesh1 - g->mesh0, ntk);
            printf("objects: %ld seen = %ld emitted + %ld routed to vista + %ld emitted "
                   "nothing (%ld of them had no 0x134B01/B03 leaf pair)  %s\n",
                   n2_obj_seen, n2_obj_emit, n2_obj_vista, n2_obj_nomesh, n2_obj_nopair,
                   n2_obj_seen == n2_obj_emit + n2_obj_vista + n2_obj_nomesh
                       ? "(closed)" : "(LEAK)");
        }
    }

    if (instance_world) {
        const char *bundle_names[WORLD_MAXREG];
        for (int r = 0; r < nreg; r++) bundle_names[r] = regs[r];
        if (!world_instance_build_for_event(&w->neighborhood.scene, &w->neighborhood.vista, troot,
                                  bundle_names, nreg,
                                  options->focus_x, options->focus_y,
                                  options->view_radius,
                                  w->neighborhood.loc4, w->neighborhood.loc4len, &w->neighborhood.inst_stats, options->scenery_event)) {
            fprintf(stderr, "instance world: no complete home district at "
                            "(%.1f, %.1f)\n",
                    options->focus_x, options->focus_y);
            return 0;
        }
        if (options->scenery_event) {
            /* Missing-own-group requests still select common scenery only. */
            int eff = w->neighborhood.inst_stats.scenery_effective;
            printf("SCENERY SELECTION mode=%s event=%d%s hidden-placements=%ld "
                   "[load-time only; shared/unknown groups unchanged]\n",
                   eff == -1 ? "free" : eff ? "event" : "unfiltered",
                   eff, options->scenery_event > 0xffff ? " backward" : "", w->neighborhood.inst_stats.scenery_hidden);
        }
        for (int r = 0; r < nreg; r++) {
            w->neighborhood.rgn[r].mesh0 = 0;
            w->neighborhood.rgn[r].mesh1 = !strcmp(w->neighborhood.rgn[r].name, w->neighborhood.inst_stats.bundle)
                            ? w->neighborhood.scene.count : 0;
            printf("region %-12s: %3ld MB, %5d instance meshes\n",
                   w->neighborhood.rgn[r].name, w->neighborhood.rgn[r].len >> 20,
                   w->neighborhood.rgn[r].mesh1 - w->neighborhood.rgn[r].mesh0);
        }
    }

    printf("authored local light sources: %d\n", w->neighborhood.nlights);

    /* strip coplanar duplicates before anything downstream sees the scene.
       This handles the overlapping-superset bundles under --track ALL: the 8
       bundles re-ship the same tiles byte-identically, so the exact key
       (texkey,bbox,tri,vert) fuses them to one clean layer (residual == 0). */
    world_dedup(w);

    /* Terrain/road de-fighting (Phase 73.5). The paved ROAD strips and the
       TERRAIN base sheet are DISTINCT meshes (different textures + bboxes, so
       world_dedup rightly keeps both) that the artists laid coplanar: the road
       sits exactly on the ground plane it covers. At equal Z the depth test
       picks per-pixel between asphalt and terrain — the shimmering "in and out
       of water" stripes. Push terrain down a hair so ROAD always wins where they
       overlap; the ground query reads these same verts and prefers the nearest
       surface, so on open terrain the car still sits on the (5 cm lower) ground
       and on a road it sits on the road — no gameplay change, fight gone.
       ponytail: a flat world-space bias, not glPolygonOffset — the fight is on
       the near ground the camera looks straight at, where 5 cm is many depth
       units; distant coplanar ground fades into fog before it can shimmer. */
    for (int i = 0; i < w->neighborhood.scene.count; i++) {
        N2Mesh *m = &w->neighborhood.scene.meshes[i];
        if (m->cat != N2_TERRAIN) continue;
        for (int v = 0; v < m->nverts; v++) m->verts[v*5+2] -= 0.05f;
    }

    if (collision_edits) {
        if (!wce_roadside(collision_edits,&w->neighborhood.scene,wce_map(collision_edits,trackname))) return 0;
    } else if (!phys_prepare_boundaries(&w->neighborhood.scene)) return 0;

    if(collision_source==WCOLLISION_BUN) {
        WRegion *region=w->neighborhood.rgn;
        const char *stem=!strncmp(region->name,"STREAM",6)?region->name+6:region->name;
        char path[1024];int plen=snprintf(path,sizeof path,"%s/%s.BUN",troot,stem);
        if(plen<0 || (size_t)plen>=sizeof path)return 0;
        long companion_len=0;unsigned char *companion=n2_read_file(path,&companion_len);
        UG2TrackGroups activation={0};
        int groups_valid=companion && ug2_track_groups_read(companion,(size_t)companion_len,&activation);
        free(companion);
        if(!groups_valid){fprintf(stderr,"invalid or missing BUN collision groups in %s\n",path);return 0;}
        float bounds[4];const float *selection=NULL;
        if(options && options->enabled && options->view_radius>0) {
            bounds[0]=options->focus_x-options->view_radius;bounds[1]=options->focus_y-options->view_radius;
            bounds[2]=options->focus_x+options->view_radius;bounds[3]=options->focus_y+options->view_radius;
            selection=bounds;
        }
        if(!region->data || !ug2_track_collision_read(region->data,(size_t)region->len,&activation,selection,&w->neighborhood.track_collision)) {
            fprintf(stderr,"invalid or missing BUN track collision data in %s\n",trackname);return 0;
        }
        uint32_t bundle=0xffffffffu;
        for(const unsigned char *p=(const unsigned char*)trackname;*p;p++)bundle=bundle*33u+*p;
        int before=w->neighborhood.scene.count;
        int event=instance_world?w->neighborhood.inst_stats.scenery_effective:options?options->scenery_event>0?options->scenery_event&0xffff:options->scenery_event:0;
        if(!wce_bun(&w->neighborhood.scene,&w->neighborhood.track_collision,bundle,event))return 0;
        printf("BUN collision: %zu groups, %zu source polygons, %zu local polygons, %d wall meshes; %zu activation groups, event=%d effective=%d\n",
            w->neighborhood.track_collision.groups,w->neighborhood.track_collision.total,
            w->neighborhood.track_collision.count,w->neighborhood.scene.count-before,
            activation.count,event,event);
    }

    /* per-mesh XY bounds — the draw cull and the ground grid both key off it */
    int nm = w->neighborhood.scene.count;
    w->neighborhood.mbb = (float (*)[4])malloc((size_t)nm * 4 * sizeof(float));
    for (int i = 0; i < nm; i++) {
        N2Mesh *m = &w->neighborhood.scene.meshes[i];
        float x0=1e30f, y0=1e30f, x1=-1e30f, y1=-1e30f;
        for (int v = 0; v < m->nverts; v++) {
            float *p = m->verts + v*5;
            if (p[0]<x0)x0=p[0]; if (p[0]>x1)x1=p[0];
            if (p[1]<y0)y0=p[1]; if (p[1]>y1)y1=p[1];
        }
        for (int v=0;m->wall_policy==2 && v<m->wall_nverts;v++) {
            const float *p=m->wall_verts+v*5;
            x0=fminf(x0,p[0]);x1=fmaxf(x1,p[0]);y0=fminf(y0,p[1]);y1=fmaxf(y1,p[1]);
        }
        w->neighborhood.mbb[i][0]=x0; w->neighborhood.mbb[i][1]=y0; w->neighborhood.mbb[i][2]=x1; w->neighborhood.mbb[i][3]=y1;
    }
    grid_build(w);
    /* Shared gameplay textures (e.g. STARTLINE) live outside TRACKS. Instance
       prototype material matching already inventories this archive during
       its build; retain the bytes here as the final texture-resolution source,
       with existing regional precedence intact. */
    char commonp[1024];
    int plen = snprintf(commonp, sizeof commonp, "%s/../GLOBAL/InGameCommon.bun", troot);
    if (plen >= 0 && (size_t)plen < sizeof commonp) {
        w->neighborhood.common = n2_read_file(commonp, &w->neighborhood.commonlen);
        if (w->neighborhood.common) w->neighborhood.commontpk = n2_tpk_open(w->neighborhood.common, w->neighborhood.commonlen);
    }
    if (options) {
        w->neighborhood.center[0] = options->focus_x;
        w->neighborhood.center[1] = options->focus_y;
        w->neighborhood.radius = options->view_radius;
    }
    return nm;
}

int world_neighborhood_load(WorldNeighborhood *neighborhood,
                            const char *troot, const char *trackname,
                            const WLoadOptions *options) {
    if (!neighborhood || !troot || !trackname) return 0;
    World facade;
    memset(&facade, 0, sizeof facade);
    int nm = world_neighborhood_load_facade(&facade, troot, trackname, options);
    *neighborhood = facade.neighborhood;
    return nm;
}

static void world_city_load_facade(World *w, const char *troot) {
    WorldCity *city = &w->city;
    world_load_events(w, troot);   /* tags nodes loaded immediately after */
    world_load_nav(w, troot);
    nav_build_adj(w);
    world_set_mode(w, MODE_FREEROAM, -1);
    world_build_districts(w);
    printf("districts: %d area codes fused onto %d nav nodes\n"
           "  (nearest TRN_ terrain mesh per node; codes are the artists' own)\n",
           city->ndist, city->nnav);
    for (int i = 0; i < city->ndist; i++)
        printf("  %-3s nodes %5d  centroid (%8.1f,%8.1f)  medianZ %7.1f  "
               "X[%7.0f..%7.0f] Y[%7.0f..%7.0f]\n",
               city->dist[i].tok, city->dist[i].n,
               city->dist[i].cx, city->dist[i].cy,
               city->dist[i].medz, city->dist[i].bb[0],
               city->dist[i].bb[1], city->dist[i].bb[2],
               city->dist[i].bb[3]);
}

int world_city_load(WorldCity *city,
                    const WorldNeighborhood *initial_neighborhood,
                    const char *troot, const char *trackname) {
    if (!city || !initial_neighborhood || !troot || !trackname) return 0;
    World facade;
    memset(&facade, 0, sizeof facade);
    facade.neighborhood = *initial_neighborhood;
    world_city_load_facade(&facade, troot);
    *city = facade.city;
    return city->nnav;
}

int world_load_ex(World *w, const char *troot, const char *trackname,
                  const WLoadOptions *options) {
    if (!w) return 0;
    memset(w, 0, sizeof *w);
    /* A full load already owns both halves. Calling the standalone loaders
       would put another World on the main thread stack during startup. */
    int nm = troot && trackname ? world_neighborhood_load_facade(w, troot, trackname, options) : 0;
    world_ground_grid_activate(&w->neighborhood.grid);
    if (troot && trackname) world_city_load_facade(w, troot);
    return nm;
}

int world_load(World *w, const char *troot, const char *trackname) {
    return world_load_ex(w, troot, trackname, NULL);
}

int g_world_texaudit = 0, g_world_texnoise = 0, g_world_texmiss = 0;
/* One source order for ordinary meshes, vistas and authored light textures.
   The shared fallback cannot replace a successful existing resolution.
   *pack (optional) receives the resolving source's stem for override lookup
   (NULL for the shared master region). */
static int world_texture_decode(const World *w, const WRegion *g,
                                uint32_t key, N2Tex *tex, int common_only,
                                const char **pack) {
    if (common_only) {
        if (pack) *pack = "INGAMECOMMON";
        int ok = n2_tpk_decode(w->neighborhood.common, w->neighborhood.commonlen, w->neighborhood.commontpk, key, tex);
        if (ok && g_world_texaudit)
            printf("TEXSOURCE key %08x  GLOBAL/InGameCommon.bun\n", key);
        return ok;
    }
    if (pack) *pack = g->name;
    int ok = n2_tpk_decode(g->data, g->len, g->tpk, key, tex);
    if (!ok && w->neighborhood.loc4) {
        if (pack) *pack = "LOC4DYNTEX";
        ok = n2_load_car_tex_by_key(w->neighborhood.loc4, w->neighborhood.loc4len, key, tex);
        /* The car decoder now exposes draw metadata. Preserve LOC4's existing
           opaque world policy until its materials receive their own GL audit. */
        if (ok) tex->order=tex->usage=tex->blend=tex->wz=0;
    }
    if (!ok && w->neighborhood.master) {
        if (pack) *pack = NULL;   /* master: plain KEY overrides only */
        ok = n2_tpk_decode(w->neighborhood.master, w->neighborhood.masterlen, w->neighborhood.mastertpk, key, tex);
    }
    return ok;
}

/* ---- process-wide key -> GL texture cache ----
 * Neighboring residents request mostly the same textures. Keep the uploaded
 * images (and final misses) instead of decoding/uploading them on every swap.
 * The sources a key resolves against (region bundle, LOC4, master, common) are
 * bundle-global and identical for every neighborhood of one process -- a track
 * switch re-execs -- so a key's decoded result cannot change between builds.
 * ponytail: retain one bundle's visited keys until shutdown; add eviction if
 * multi-bundle in-process streaming makes this measured memory cost too large.
 * The cache owns the GL names; residents only borrow them. Any caller that
 * replaces the underlying archives in-process must call
 * world_texture_cache_clear() first (see tools/world_texture_test.c).
 * Frame-thread only, so it needs no locking: binding is part of the GL half of
 * a resident build, and the worker thread only prepares CPU data. */
typedef struct {
    uint32_t key;
    RhiTexture tex;
    unsigned char mode;
    unsigned char state;    /* 0 empty, 1 bound, 2 unresolvable */
    uint32_t build, pass;   /* emitted-in-this-build / tried-against-this-source */
} WTexCacheEntry;
static WTexCacheEntry *g_texcache;
static int g_texcache_cap, g_texcache_used;
static uint32_t g_texbind_build, g_texbind_pass;

/* Slot for `key`: an occupied entry, or the empty slot it belongs in.
 * NULL only if the table cannot grow -- fail the candidate, never create an
 * unowned GL name that its borrowing resident cannot release. */
static WTexCacheEntry *world_texcache_slot(uint32_t key) {
    if ((g_texcache_used + 1) * 4 >= g_texcache_cap * 3) {
        int cap = g_texcache_cap ? g_texcache_cap * 2 : 2048;
        WTexCacheEntry *t = (WTexCacheEntry *)calloc((size_t)cap, sizeof *t);
        if (!t) return NULL;
        for (int i = 0; i < g_texcache_cap; i++) {
            if (!g_texcache[i].state) continue;
            uint32_t h = g_texcache[i].key & (uint32_t)(cap - 1);
            while (t[h].state) h = (h + 1) & (uint32_t)(cap - 1);
            t[h] = g_texcache[i];
        }
        free(g_texcache);
        g_texcache = t; g_texcache_cap = cap;
    }
    uint32_t h = key & (uint32_t)(g_texcache_cap - 1);
    while (g_texcache[h].state && g_texcache[h].key != key)
        h = (h + 1) & (uint32_t)(g_texcache_cap - 1);
    return &g_texcache[h];
}

void world_texture_cache_clear(void) {
    for (int i = 0; i < g_texcache_cap; i++)
        if (g_texcache[i].state == 1)
            rhi_texture_destroy(g_texcache[i].tex);
    free(g_texcache);
    g_texcache = NULL; g_texcache_cap = g_texcache_used = 0;
    g_texbind_build = g_texbind_pass = 0;
}

/* Bind one requested key from one source, honouring the cache. `last` marks
 * the final source this key will ever be offered, so a failure there -- and
 * only there -- is what gets remembered as unresolvable. `owner` supplies the
 * mesh named by the TEXFAIL census, or NULL for the light key (never
 * reported, same as before). */
static int world_bind_key(World *w, const WRegion *g, uint32_t tk, int pass,
                           int last, uint32_t *keys, RhiTexture *texs,
                           unsigned char *modes, int cap, WTextureBind *binding,
                           const N2Mesh *owner) {
    int *n = &binding->count;
    if (!tk || *n < 0 || *n >= cap) return 0;
    WTexCacheEntry *e = world_texcache_slot(tk);
    if (!e) { *n = -1; return 0; }
    if (e && e->state == 1) {                   /* decoded by an earlier build */
        if (e->build == binding->build) return 0;            /* already emitted */
        keys[*n] = tk; texs[*n] = e->tex;
        if (modes) modes[*n] = e->mode;
        (*n)++;
        e->build = binding->build;
        return 0;
    }
    if (e && e->state == 2) return 0;           /* known unresolvable */
    if (e && e->pass == binding->source && e->key == tk) return 0; /* failed here */
    if (e) { e->key = tk; e->pass = binding->source; }
    N2Tex tt = {0};   /* zero-init: n2_tpk_decode leaves dxt untouched */
    const char *pack = NULL;
    int ok = world_texture_decode(w, g, tk, &tt, pass, &pack);
    if (ok && !n2_tex_noise(&tt)) {   /* noise gate stays on the original */
        RhiTexture id = upload_tex_keyed(tk, pack, &tt);
        if (!id.id) {
            free(tt.rgb); free(tt.alpha); free(tt.dxt);
            *n = -1;
            return 1; /* do not cache a failed upload */
        }
        /* Exact STREAM material modes; world_texture_decode preserves the
           separate, still-conservative LOC4 fallback policy. */
        unsigned char mode = (unsigned char)n2_tex_mode(&tt);
        keys[*n] = tk; texs[*n] = id;
        if (modes) modes[*n] = mode;
        (*n)++;
        if (e) {
            if (!e->state) g_texcache_used++;
            e->state = 1; e->tex = id; e->mode = mode; e->build = binding->build;
        }
    } else {
        if (owner && g_world_texaudit && (ok || pass || !w->neighborhood.common)) {
            /* M133: separate "the archive has no such record" from "we
               decoded it and then threw it away" -- they need different
               fixes and the old counters merged them. */
            printf("TEXFAIL key %08x  %s  mesh %-30s cat %d\n", tk,
                   ok ? "DECODED-BUT-REJECTED-AS-NOISE" :
                   pass ? "not in common TPK" : "not in region/LOC4/master",
                   owner->sname, owner->cat);
            if (ok) g_world_texnoise++; else g_world_texmiss++;
        }
        if (last && e) {
            if (!e->state) g_texcache_used++;
            e->state = 2;
        }
    }
    if (ok) { free(tt.rgb); free(tt.alpha); free(tt.dxt); }
    return 1; /* one uncached decode/upload attempt, including a miss */
}

int world_bind_textures_step(World *w, uint32_t *keys, RhiTexture *texs,
                             unsigned char *modes, int cap,
                             WTextureBind *binding, int max_decodes) {
    if (binding->pass == 2) return binding->count < 0 ? -1 : 1;
    if (max_decodes <= 0) return 0;
    if (!binding->build) binding->build = ++g_texbind_build;
    int npass = w->neighborhood.common ? 2 : 1;
    /* Finish the original binding order across ALL regions first. Only then
       retry still-unbound requests against common; never borrow from an
       unrelated region or preempt a later region's successful old lookup. */
    while (binding->pass < npass) {
        if (binding->region == w->neighborhood.nreg) {
            binding->region = 0;
            binding->pass++;
            continue;
        }
        WRegion *g = &w->neighborhood.rgn[binding->region];
        if (g->data) {
            if (!binding->source) binding->source = ++g_texbind_pass;
            int last = binding->pass == npass - 1 &&
                       binding->region == w->neighborhood.nreg - 1;
            int meshes = g->mesh1 - g->mesh0;
            int light = w->neighborhood.nlights > 0;
            /* Preserve mesh -> light -> vista order within each region/pass.
             * Vistas are not region-tagged: each region gets a chance, and the
             * owning vista (not an ordinary mesh) supplies the audit label. */
            while (binding->request < meshes + light + w->neighborhood.vista.count) {
                int i = binding->request++;
                const N2Mesh *owner = i < meshes
                    ? &w->neighborhood.scene.meshes[g->mesh0 + i]
                    : i < meshes + light ? NULL
                    : &w->neighborhood.vista.meshes[i - meshes - light];
                uint32_t key = owner ? owner->texkey : N2_TEX_SFX_FLARE_GLOWA;
                int decoded = world_bind_key(w, g, key, binding->pass, last,
                    keys, texs, modes, cap, binding, owner);
                if (binding->count < 0) goto done;
                if (decoded && --max_decodes == 0) return 0;
            }
        }
        binding->request = 0;
        binding->source = 0;
        binding->region++;
    }
done:
    /* Keep every region alive until the last shared-fallback decision. */
    for (int r = 0; r < w->neighborhood.nreg; r++) {
        free(w->neighborhood.rgn[r].data); w->neighborhood.rgn[r].data = NULL;
    }
    free(w->neighborhood.commontpk.blk); memset(&w->neighborhood.commontpk, 0, sizeof w->neighborhood.commontpk);
    free(w->neighborhood.common); w->neighborhood.common = NULL; w->neighborhood.commonlen = 0;
    binding->pass = 2;
    return binding->count < 0 ? -1 : 1;
}

int world_bind_textures(World *w, uint32_t *keys, RhiTexture *texs,
                        unsigned char *modes, int cap) {
    WTextureBind binding = {0};
    while (!world_bind_textures_step(w, keys, texs, modes, cap, &binding, INT_MAX)) {}
    return binding.count;
}

/* ---- ground grid ----
   Uniform XY grid over the road/terrain meshes; each cell lists the meshes
   whose bbox overlaps it (CSR layout). A query tests only that cell's meshes
   with the exact n2_ground_z triangle scan, so overpasses still resolve to
   the highest surface under the point, same as the brute force. */
#define GCELL 64.0f
static WGroundGrid g_empty_grid;
static const WGroundGrid *g_active_grid = &g_empty_grid;
#define g_grid (*g_active_grid)
static void world_prop_slide(Knockdown *p,float dt,const N2Scene *collision_scene,
        const float (*walls)[4],const float (*heights)[2],const int *sources,int count) {
    if(p->debris!=1)return;
    /* Bounded steps keep height queries local and avoid drifting across voids. */
    int steps=(int)ceilf(fminf(dt,1)*60);dt=fminf(dt,1)/steps;
    N2Scene scene={(N2Mesh *)g_grid.meshes,g_grid.mesh_count,g_grid.mesh_count};
    for(int k=0;k<steps;k++) {
        float next=fmaxf(0,p->speed-4*dt),distance=(p->speed+next)*.5f*dt;
        float x=p->pivot[0]+p->offset[0]+p->travel[0]*distance;
        float y=p->pivot[1]+p->offset[1]+p->travel[1]*distance,z=p->base+p->offset[2];
        float ground=z;
        if(!scene.meshes || !world_ground_at(&scene,x,y,z+.05f,&ground) || ground-z>.25f) {
            p->speed=0;break;
        }
        if(collision_scene && walls && sources && count>0) {
            float half=fmaxf(.1f,p->height*.5f);
            float centre=half*(1-sinf(p->angle));
            float pose[]={x+p->direction[0]*centre,y+p->direction[1]*centre,ground};
            float vel[]={p->travel[0],p->travel[1]};
            float bb[]={-half,-p->width,0,half,p->width,.2f};
            if(collide_body_walls_preview(pose,vel,atan2f(p->direction[1],p->direction[0]),bb,
                walls,heights,count,ground+.02f,ground+.2f,collision_scene,sources)) {
                /* A wall stops translation, not gravity on a detached panel. */
                next=0;distance=0;ground=z;
                world_ground_at(&scene,p->pivot[0]+p->offset[0],p->pivot[1]+p->offset[1],z+.05f,&ground);
            }
        }
        p->offset[0]+=p->travel[0]*distance;p->offset[1]+=p->travel[1]*distance;
        p->vz-=9.81f*dt;
        p->offset[2]=fmaxf(ground-p->base,p->offset[2]+p->vz*dt);
        if(p->offset[2]<=ground-p->base)p->vz=0;
        p->speed=next;
        if(distance>0 && p->speed>.5f && p->angle>1.3f && p->vz==0) {
            p->spark_clock+=dt;
            if(p->spark_clock>=.05f){p->spark_clock=0;world_prop_spark_emit(p,ground);}
        }
        if(p->speed==0 && p->vz==0 && p->angle>=1.570796327f)p->debris=2;
    }
}
static int world_wall_buried(const N2Scene *scene,float x,float y,float z,
                             float fx,float fy,float top);

void world_ground_grid_activate(const WGroundGrid *grid) {
    g_active_grid = grid ? grid : &g_empty_grid;
    g_phys_prop_impact_hook=grid?world_prop_impact:NULL;
    g_phys_wall_buried_hook=grid?world_wall_buried:NULL;
}

/* Per-mesh triangle buckets for the ground scans below. A query point only
   visits triangles whose wg_tri_far box (slightly widened) overlaps its
   bucket, in ascending triangle order; wg_tri_far still runs on each, so the
   accepted triangles, their order and every tie-break match a full scan.
   Like `bounds`, the buckets describe the XY geometry at build time. */
#define WG_TRI_INDEX_MIN 32
static int wg_tri_cell(float v, float origin, float scale, int n) {
    float f = floorf((v - origin) * scale);       /* monotonic in v */
    return f > 0 ? (f < (float)(n-1) ? (int)f : n-1) : 0;
}
static void wg_tri_index_build(WTriIndex *ix, const N2Mesh *m) {
    int ntri = m->nidx / 3;
    memset(ix, 0, sizeof *ix);
    if ((m->cat != N2_ROAD && m->cat != N2_TERRAIN) || ntri < WG_TRI_INDEX_MIN) return;
    float *box = (float *)malloc((size_t)ntri * 4 * sizeof *box);
    if (!box) return;
    float gx0=INFINITY, gy0=INFINITY, gx1=-INFINITY, gy1=-INFINITY;
    for (int i = 0; i < ntri; i++) {
        const float *a = m->verts + m->idx[i*3]*5;
        const float *b = m->verts + m->idx[i*3+1]*5;
        const float *c = m->verts + m->idx[i*3+2]*5;
        /* wg_tri_far's acceptance box, widened so rounding can only add. */
        float x0=fminf(a[0],fminf(b[0],c[0])), x1=fmaxf(a[0],fmaxf(b[0],c[0]));
        float y0=fminf(a[1],fminf(b[1],c[1])), y1=fmaxf(a[1],fmaxf(b[1],c[1]));
        float mx=.05f*(x1-x0)+.01f, my=.05f*(y1-y0)+.01f;
        float *q = box + i*4;
        q[0]=x0-mx; q[1]=y0-my; q[2]=x1+mx; q[3]=y1+my;
        for (int k = 0; k < 4; k++) {
            if (!isfinite(q[k])) { free(box); return; }   /* scan this mesh */
            q[k] += (k < 2 ? -1.0f : 1.0f) * (fabsf(q[k])*1e-5f + 1e-3f);
            if (!isfinite(q[k])) { free(box); return; }
        }
        gx0=fminf(gx0,q[0]); gy0=fminf(gy0,q[1]); gx1=fmaxf(gx1,q[2]); gy1=fmaxf(gy1,q[3]);
    }
    float w = gx1-gx0, h = gy1-gy0;
    if (!isfinite(w) || !isfinite(h) || !(w > 0) || !(h > 0)) { free(box); return; }
    float cs = sqrtf(w) * sqrtf(h / (float)ntri);
    if (!(cs > .25f)) cs = .25f;
    int nx = (int)fminf(128.0f, w/cs + 1.0f), ny = (int)fminf(128.0f, h/cs + 1.0f);
    float sx = (float)nx / w, sy = (float)ny / h;
    int *start = (int *)calloc((size_t)nx*ny + 1, sizeof *start);
    long total = 0;
    for (int i = 0; start && i < ntri; i++) {
        const float *q = box + i*4;
        int cx0=wg_tri_cell(q[0],gx0,sx,nx), cx1=wg_tri_cell(q[2],gx0,sx,nx);
        int cy0=wg_tri_cell(q[1],gy0,sy,ny), cy1=wg_tri_cell(q[3],gy0,sy,ny);
        total += (long)(cx1-cx0+1)*(cy1-cy0+1);
        if (total > 16L*ntri) break;              /* oversized faces: scan */
        for (int cy = cy0; cy <= cy1; cy++)
            for (int cx = cx0; cx <= cx1; cx++) start[cy*nx+cx+1]++;
    }
    int *list = start && total <= 16L*ntri ? (int *)malloc((size_t)(total ? total : 1) * sizeof *list) : NULL;
    if (!list) { free(start); free(box); return; }
    for (int c = 0; c < nx*ny; c++) start[c+1] += start[c];
    int *cursor = (int *)malloc((size_t)nx*ny * sizeof *cursor);
    if (!cursor) { free(start); free(list); free(box); return; }
    memcpy(cursor, start, (size_t)nx*ny * sizeof *cursor);
    for (int i = 0; i < ntri; i++) {                /* ascending per bucket */
        const float *q = box + i*4;
        int cx0=wg_tri_cell(q[0],gx0,sx,nx), cx1=wg_tri_cell(q[2],gx0,sx,nx);
        int cy0=wg_tri_cell(q[1],gy0,sy,ny), cy1=wg_tri_cell(q[3],gy0,sy,ny);
        for (int cy = cy0; cy <= cy1; cy++)
            for (int cx = cx0; cx <= cx1; cx++) list[cursor[cy*nx+cx]++] = i;
    }
    free(cursor); free(box);
    ix->verts = m->verts; ix->idx = m->idx; ix->ntri = ntri;
    ix->x0 = gx0; ix->y0 = gy0; ix->sx = sx; ix->sy = sy; ix->nx = nx; ix->ny = ny;
    ix->start = start; ix->list = list;
}
/* Triangles of grid mesh `src` that can cover (x,y), or -1: scan them all. */
static int wg_tri_cands(int src, const N2Mesh *me, float x, float y, const int **out) {
    if (src < 0 || !g_grid.tri || src >= g_grid.mesh_count) return -1;
    const WTriIndex *ix = &g_grid.tri[src];
    if (!ix->list || ix->verts != me->verts || ix->idx != me->idx ||
        ix->ntri != me->nidx/3 || !isfinite(x) || !isfinite(y)) return -1;
    int c = wg_tri_cell(y,ix->y0,ix->sy,ix->ny)*ix->nx + wg_tri_cell(x,ix->x0,ix->sx,ix->nx);
    *out = ix->list + ix->start[c];
    return ix->start[c+1] - ix->start[c];
}

void world_ground_grid_free(WGroundGrid *grid) {
    if (!grid) return;
    if (g_active_grid == grid) world_ground_grid_activate(NULL);
    if (grid->tri)
        for (int i = 0; i < grid->mesh_count; i++) { free(grid->tri[i].start); free(grid->tri[i].list); }
    free(grid->tri);
    free(grid->start);
    free(grid->list);
    free(grid->bounds);
    memset(grid, 0, sizeof *grid);
}

int world_ground_grid_build(WGroundGrid *grid, const N2Scene *scene,
                            const float (*mbb)[4]) {
    if (!grid || !scene || !mbb || scene->count <= 0 || !scene->meshes) return 0;
    WGroundGrid next = {0};
    float x0=1e30f, y0=1e30f, x1=-1e30f, y1=-1e30f;
    for (int i = 0; i < scene->count; i++) {
        if (scene->meshes[i].cat != N2_ROAD &&
            scene->meshes[i].cat != N2_TERRAIN) continue;
        if (mbb[i][0]<x0)x0=mbb[i][0]; if (mbb[i][1]<y0)y0=mbb[i][1];
        if (mbb[i][2]>x1)x1=mbb[i][2]; if (mbb[i][3]>y1)y1=mbb[i][3];
    }
    if (x0 > x1 || y0 > y1 || !isfinite(x0) || !isfinite(y0) ||
        !isfinite(x1) || !isfinite(y1)) return 0;

    int gw = (int)((x1-x0)/GCELL) + 1;
    int gh = (int)((y1-y0)/GCELL) + 1;
    if (gw <= 0 || gh <= 0 || (size_t)gw > (size_t)-1 / (size_t)gh) return 0;
    size_t cells = (size_t)gw * (size_t)gh;
    if (cells > ((size_t)-1 / sizeof(int)) - 1) return 0;

    int *start = (int *)calloc(cells + 1, sizeof *start);
    if (!start) return 0;
    for (int i = 0; i < scene->count; i++) {
        if (scene->meshes[i].cat != N2_ROAD &&
            scene->meshes[i].cat != N2_TERRAIN) continue;
        int cx0=(int)((mbb[i][0]-x0)/GCELL), cy0=(int)((mbb[i][1]-y0)/GCELL);
        int cx1=(int)((mbb[i][2]-x0)/GCELL), cy1=(int)((mbb[i][3]-y0)/GCELL);
        if (cx0 < 0) cx0 = 0; if (cy0 < 0) cy0 = 0;
        if (cx1 >= gw) cx1 = gw-1; if (cy1 >= gh) cy1 = gh-1;
        for (int cy = cy0; cy <= cy1; cy++)
            for (int cx = cx0; cx <= cx1; cx++) start[(size_t)cy*gw+cx+1]++;
    }
    for (size_t c = 0; c < cells; c++) start[c+1] += start[c];
    int total = start[cells];
    int *list = total ? (int *)malloc((size_t)total * sizeof *list) : NULL;
    int *cursor = (int *)malloc(cells * sizeof *cursor);
    if ((total && !list) || !cursor) {
        free(start); free(list); free(cursor);
        return 0;
    }
    memcpy(cursor, start, cells * sizeof *cursor);
    for (int i = 0; i < scene->count; i++) {
        if (scene->meshes[i].cat != N2_ROAD &&
            scene->meshes[i].cat != N2_TERRAIN) continue;
        int cx0=(int)((mbb[i][0]-x0)/GCELL), cy0=(int)((mbb[i][1]-y0)/GCELL);
        int cx1=(int)((mbb[i][2]-x0)/GCELL), cy1=(int)((mbb[i][3]-y0)/GCELL);
        if (cx0 < 0) cx0 = 0; if (cy0 < 0) cy0 = 0;
        if (cx1 >= gw) cx1 = gw-1; if (cy1 >= gh) cy1 = gh-1;
        for (int cy = cy0; cy <= cy1; cy++)
            for (int cx = cx0; cx <= cx1; cx++) {
                size_t c = (size_t)cy*gw+cx;
                list[cursor[c]++] = i;
            }
    }
    free(cursor);
    next.bounds = (float (*)[4])malloc((size_t)scene->count * sizeof *next.bounds);
    if (!next.bounds) { free(start); free(list); return 0; }
    for (int i = 0; i < scene->count; i++) {
        const N2Mesh *m = &scene->meshes[i];
        float *b = next.bounds[i]; b[0]=b[1]=1e30f; b[2]=b[3]=-1e30f;
        for (int t = 0; t < m->nidx; t++) {
            const float *v = m->verts + m->idx[t]*5;
            b[0]=fminf(b[0],v[0]); b[1]=fminf(b[1],v[1]);
            b[2]=fmaxf(b[2],v[0]); b[3]=fmaxf(b[3],v[1]);
        }
    }

    next.tri = (WTriIndex *)calloc((size_t)scene->count, sizeof *next.tri);
    for (int i = 0; next.tri && i < scene->count; i++)
        wg_tri_index_build(&next.tri[i], &scene->meshes[i]);
    next.meshes = scene->meshes;next.mesh_count=scene->count;
    next.x0 = x0; next.y0 = y0;
    next.gw = gw; next.gh = gh;
    next.start = start; next.list = list;
    world_ground_grid_free(grid);
    *grid = next;
    return 1;
}

static void grid_build(World *w) {
    if (!world_ground_grid_build(&w->neighborhood.grid, &w->neighborhood.scene,
                                 (const float (*)[4])w->neighborhood.mbb)) return;
    printf("ground grid: %dx%d cells, %d mesh refs\n", w->neighborhood.grid.gw, w->neighborhood.grid.gh,
           w->neighborhood.grid.start[w->neighborhood.grid.gw*w->neighborhood.grid.gh]);
    if (w->neighborhood.vista.count) {
        float mn[3]={1e30f,1e30f,1e30f}, mx[3]={-1e30f,-1e30f,-1e30f}; long tri=0;
        for (int i = 0; i < w->neighborhood.vista.count; i++) {
            const N2Mesh *m = &w->neighborhood.vista.meshes[i]; tri += m->nidx/3;
            for (int v = 0; v < m->nverts; v++)
                for (int c = 0; c < 3; c++) {
                    float q = m->verts[v*5+c];
                    if (q < mn[c]) mn[c] = q; if (q > mx[c]) mx[c] = q;
                }
        }
        if (getenv("OPENUG2_VISTA_ALPHA")) {
            /* M132-R2 evidence, straight from the raw records: for every
               texture a vista mesh binds, what alpha does the source actually
               carry? Nothing here is inferred from pixels being black. */
            printf("VALPHA name                         key        fmt   w x h    "
                   "amin amax   a=0%%   0<a<255%%   a=255%%   vcol amin amax\n");
            uint32_t seen[512]; int nseen = 0;
            for (int i = 0; i < w->neighborhood.vista.count; i++) {
                const N2Mesh *m = &w->neighborhood.vista.meshes[i];
                uint32_t tk = m->texkey;
                int dup = 0; for (int j = 0; j < nseen; j++) if (seen[j] == tk) dup = 1;
                if (dup || nseen >= 512) continue;
                seen[nseen++] = tk;
                int vamin = 255, vamax = 0;
                for (int q = 0; q < w->neighborhood.vista.count; q++)
                    if (w->neighborhood.vista.meshes[q].texkey == tk && w->neighborhood.vista.meshes[q].vcol)
                        for (int v = 0; v < w->neighborhood.vista.meshes[q].nverts; v++) {
                            int a = w->neighborhood.vista.meshes[q].vcol[v*4+3];
                            if (a < vamin) vamin = a; if (a > vamax) vamax = a;
                        }
                N2Tex tt = {0};
                int ok = 0;
                for (int r2 = 0; r2 < w->neighborhood.nreg && !ok; r2++)
                    if (w->neighborhood.rgn[r2].data)
                        ok = n2_tpk_decode(w->neighborhood.rgn[r2].data, w->neighborhood.rgn[r2].len,
                                           w->neighborhood.rgn[r2].tpk, tk, &tt);
                if (!ok && w->neighborhood.master)
                    ok = n2_tpk_decode(w->neighborhood.master, w->neighborhood.masterlen, w->neighborhood.mastertpk, tk, &tt);
                if (!ok) { printf("VALPHA %-28s %08x   UNRESOLVED\n", m->sname, tk); continue; }
                long n = (long)tt.w*tt.h, z = 0, part = 0, full = 0;
                int amin = 255, amax = 0;
                if (tt.alpha) {
                    for (long q = 0; q < n; q++) {
                        int a = tt.alpha[q];
                        if (a < amin) amin = a; if (a > amax) amax = a;
                        if (a == 0) z++; else if (a == 255) full++; else part++;
                    }
                } else { amin = amax = 255; full = n; }
                static const char *FN[9] = {"none","DXT1","?","DXT3","?","?","?","?","P8"};
                printf("VALPHA %-28s %08x  %-5s %4dx%-4d %4d %4d  %6.2f  %8.2f  %7.2f   %4d %4d\n",
                       m->sname, tk, FN[tt.afmt&8?8:tt.afmt], tt.w, tt.h, amin, amax,
                       100.0*z/n, 100.0*part/n, 100.0*full/n,
                       vamin > vamax ? -1 : vamin, vamin > vamax ? -1 : vamax);
                free(tt.rgb); free(tt.alpha); free(tt.dxt);
            }
        }
        if (getenv("OPENUG2_VISTA_CENSUS")) {
            printf("VISTA per-mesh census (name, tris, world AABB, planarity proxy):\n");
            for (int i = 0; i < w->neighborhood.vista.count; i++) {
                const N2Mesh *m = &w->neighborhood.vista.meshes[i];
                float a[3]={1e30f,1e30f,1e30f}, b[3]={-1e30f,-1e30f,-1e30f};
                for (int v = 0; v < m->nverts; v++)
                    for (int c = 0; c < 3; c++) {
                        float q=m->verts[v*5+c];
                        if (q<a[c]) a[c]=q; if (q>b[c]) b[c]=q;
                    }
                printf("VISTA %-28s tris %5d  x[%8.0f %8.0f] y[%8.0f %8.0f] z[%8.0f %8.0f]\n",
                       m->sname[0]?m->sname:"?", m->nidx/3,
                       a[0],b[0],a[1],b[1],a[2],b[2]);
            }
        }
        printf("vista: %d meshes (%ld tris) from %ld objects (%ld PAN_, %ld family) "
               "bounds x[%.0f %.0f] y[%.0f %.0f] z[%.0f %.0f]\n",
               w->neighborhood.vista.count, tri, n2_vista_objs, n2_vista_pan, n2_vista_fam,
               mn[0],mx[0],mn[1],mx[1],mn[2],mx[2]);
    } else printf("vista: none in this region\n");
}

/* ---- scripted-object entity definitions (read-only decode) ----
   Each entity's 0x39200 record ends with `... 1, 8, FNV-32 hash, char[32]
   name`, and the name is a ZCV_/ZCS_ token. Anchoring on that token (rather
   than the 0x39200 chunk, whose preamble length varies) is the robust parse:
   validate the constant `1, 8` fields at name-12/name-8, take the hash at
   name-4, then read the paired 0x39201 hull (8-corner local OBB, 48B/corner)
   that follows within a short window. Definitions only; the data has no world
   placement or mesh (verified Phase 50, see docs/FORMATS.md). */
static void sd_scan(const unsigned char *d, long len,
                    ScriptedDef *out, int cap, int *n) {
    for (long i = 40; i + 32 < len && *n < cap; i++) {
        if (!(d[i]=='Z' && d[i+1]=='C' && (d[i+2]=='V' || d[i+2]=='S') && d[i+3]=='_'))
            continue;
        if (n2_u32(d + i - 12) != 1 || n2_u32(d + i - 8) != 8) continue;  /* record marker */
        uint32_t hash = n2_u32(d + i - 4);
        int seen = 0;
        for (int k = 0; k < *n; k++) if (out[k].hash == hash) { seen = 1; break; }
        if (seen) continue;
        ScriptedDef *e = &out[(*n)++];
        e->hash = hash;
        int j = 0; while (j < 31 && d[i+j]) { e->name[j] = (char)d[i+j]; j++; }
        e->name[j] = 0;
        e->w = e->l = e->h = 0.0f;
        for (long p = i + 32; p < i + 160 && p + 8 <= len; p += 4) {  /* paired 0x39201 */
            if (n2_u32(d + p) != 0x00039201u) continue;
            long q = p + 8 + 16;                                       /* first OBB corner */
            if (q + 8*48 <= len) {
                float mn[3] = {1e30f,1e30f,1e30f}, mx[3] = {-1e30f,-1e30f,-1e30f};
                for (int c = 0; c < 8; c++)
                    for (int a = 0; a < 3; a++) {
                        float v; memcpy(&v, d + q + c*48 + a*4, 4);
                        if (v < mn[a]) mn[a] = v;
                        if (v > mx[a]) mx[a] = v;
                    }
                e->w = mx[0]-mn[0]; e->l = mx[1]-mn[1]; e->h = mx[2]-mn[2];
            }
            break;
        }
    }
}

int world_scripted_defs(const World *w, const char *troot,
                        ScriptedDef *out, int cap) {
    int n = 0;
    for (int r = 0; r < w->neighborhood.nreg && n < cap; r++) {
        const char *rn = w->neighborhood.rgn[r].name;
        /* companion file drops the STREAM prefix: STREAML4RA -> L4RA.BUN */
        const char *stem = strncmp(rn, "STREAM", 6) ? rn : rn + 6;
        char p[1024]; snprintf(p, sizeof p, "%s/%s.BUN", troot, stem);
        long len = 0; unsigned char *d = n2_read_file(p, &len);
        if (!d) continue;
        sd_scan(d, len, out, cap, &n);
        free(d);
    }
    return n;
}

/* ---- AI / GPS navigation graph (Phase 67) --------------------------------
   The real drivable road network, as opposed to rendering bounds. Source is
   TRACKS/ROUTES<REGION>/Paths*.bin (355 files across the 8 regions); each holds
   a 0x80034147 container whose 0x34148 leaf is an array of 24-byte nodes.
   Measured record layout:
     +0  float X          +12 u16 link  +16 u16 link
     +4  float Y          +14 u16 link  (0xffff = no link)
     +8  u32 flags        +20 float cumulative distance along the segment
   A file concatenates SEVERAL segments (the distance field restarts and the
   XY jumps), so consecutive records are only joined into an edge when they sit
   within NAV_LINK_MAX. Measured spacing over 5043 sampled nodes: 20-60 m 2945,
   5-20 m 1024, 60-200 m 462, >200 m 581 -- so real road steps are well under
   120 m and the big jumps are segment breaks. */
#define NAV_LINK_MAX 120.0f

/* ---- race event catalog (Phase 71) ---------------------------------------
   Event route records define the navigation corridor. Outgoing city links
   produce approximate visual closure guides, not collision geometry.
   Authored barriers are separate scenery instances selected by group membership
   (world_scenery.h); their meshes use the ordinary body collision solver. */
int world_load_events(World *w, const char *troot) {
    w->city.nev = 0; w->city.mode = MODE_FREEROAM; w->city.active_ev = -1;
    for (int r = 0; r < w->neighborhood.nreg; r++) {
        const char *rn = w->neighborhood.rgn[r].name;
        const char *stem = strncmp(rn, "STREAM", 6) ? rn : rn + 6;
        unsigned char *d = NULL; long len = 0;
        for (int fi = 0; fi < 4000 && !d; fi++) {   /* first Paths file that exists */
            char p[1024];
            snprintf(p, sizeof p, "%s/ROUTES%s/Paths%04d.bin", troot, stem, 4000 + fi);
            d = n2_read_file(p, &len);
        }
        if (!d) continue;
        N2Leaf leaf[4]; int nl = 0;
        n2_find_leaves(d, 0, len, 0x0003414cu, leaf, &nl, 4);
        for (int L = 0; L < nl; L++) {
            int n = (int)leaf[L].size / 272;
            for (int i = 0; i < n && w->city.nev < WORLD_MAXEVENT; i++) {
                const unsigned char *b = d + leaf[L].off + i * 272;
                WEvent *e = &w->city.ev[w->city.nev];
                e->id      = b[0] | (b[1] << 8);
                e->npoly   = b[2];
                e->circuit = b[3];
                e->len100m = b[5];
                if (e->id < 4000 || e->npoly < 3 || e->npoly > WORLD_EVPOLY) continue;
                snprintf(e->reg, sizeof e->reg, "%s", stem);
                e->bb[0] = e->bb[2] = 1e30f; e->bb[1] = e->bb[3] = -1e30f;
                for (int k = 0; k < e->npoly; k++) {
                    memcpy(&e->poly[k][0], b + 8 + k*8,     4);
                    memcpy(&e->poly[k][1], b + 8 + k*8 + 4, 4);
                    if (e->poly[k][0] < e->bb[0]) e->bb[0] = e->poly[k][0];
                    if (e->poly[k][0] > e->bb[1]) e->bb[1] = e->poly[k][0];
                    if (e->poly[k][1] < e->bb[2]) e->bb[2] = e->poly[k][1];
                    if (e->poly[k][1] > e->bb[3]) e->bb[3] = e->poly[k][1];
                }
                e->node0 = e->node1 = 0;
                w->city.nev++;
            }
        }
        free(d);
    }
    char global_path[1024];snprintf(global_path,sizeof global_path,"%s/../GLOBAL/GLOBALB.BUN",troot);
    long global_len=0;unsigned char *global=n2_read_file(global_path,&global_len);
    int known=0;
    for(int i=0;i<w->city.nev;i++) {
        WEvent *e=&w->city.ev[i];memset(&e->info,0,sizeof e->info);
        if(n2_event_info(global,global_len,e->id,&e->info))known+=e->info.kind!=N2_RACE_UNKNOWN;
    }
    /* Some layout variants have no GLOBALB row. Inherit a mode only when
       their complete source path records match a classified layout, and all
       matching definitions agree. Never infer a mode from an ID range. */
    for(int i=0;i<w->city.nev;i++) {
        WEvent *e=&w->city.ev[i];if(e->info.kind!=N2_RACE_UNKNOWN)continue;
        char path[1024];long len=0;
        snprintf(path,sizeof path,"%s/ROUTES%s/Paths%d.bin",troot,e->reg,e->id);
        unsigned char *data=n2_read_file(path,&len);N2Leaf own[2];int nown=0;
        if(data)n2_find_leaves(data,0,len,0x34148,own,&nown,2);
        N2EventInfo match={0};int ambiguous=0;
        for(int j=0;nown==1 && j<w->city.nev;j++) {
            const WEvent *other=w->city.ev+j;
            N2EventInfo info;
            if(strcmp(other->reg,e->reg) || !n2_event_info(global,global_len,other->id,&info) ||
               info.kind==N2_RACE_UNKNOWN)continue;
            snprintf(path,sizeof path,"%s/ROUTES%s/Paths%d.bin",troot,other->reg,other->id);
            long bytes=0;unsigned char *peer=n2_read_file(path,&bytes);N2Leaf ref[2];int nref=0;
            if(peer)n2_find_leaves(peer,0,bytes,0x34148,ref,&nref,2);
            if(nref==1 && own[0].size==ref[0].size && !memcmp(data+own[0].off,peer+ref[0].off,own[0].size)) {
                if(match.kind && (match.kind!=info.kind || match.downhill!=info.downhill))ambiguous=1;
                match=info;
            }
            free(peer);
        }
        free(data);
        if(match.kind && !ambiguous) {
            e->info=match;snprintf(e->info.name,sizeof e->info.name,"%s route variant %d",n2_race_name(match.kind),e->id);known++;
        }
    }
    free(global);
    printf("race events: %d outlines, %d source-classified modes\n",w->city.nev,known);
    return w->city.nev;
}

/* Index of the event with this id, or -1. */
static int ev_by_id(const World *w, int id) {
    for (int i = 0; i < w->city.nev; i++) if (w->city.ev[i].id == id) return i;
    return -1;
}

int world_load_nav(World *w, const char *troot) {
    w->city.career_roads=(CareerRoads){0};
    int cap = 4096, ecap = 4096;
    w->city.nav = (float *)malloc((size_t)cap * 2 * sizeof(float));
    w->city.navedge = (int *)malloc((size_t)ecap * 2 * sizeof(int));
    w->city.nnav = w->city.nnavedge = 0;
    w->city.navbb[0] = w->city.navbb[2] = 1e30f; w->city.navbb[1] = w->city.navbb[3] = -1e30f;

    for (int r = 0; r < w->neighborhood.nreg; r++) {
        const char *rn = w->neighborhood.rgn[r].name;
        const char *stem = strncmp(rn, "STREAM", 6) ? rn : rn + 6;
        char closure_path[1024];long closure_len=0;
        snprintf(closure_path,sizeof closure_path,"%s/ROUTES%s/PathsFreeRoam.bin",troot,stem);
        unsigned char *closure_data=n2_read_file(closure_path,&closure_len);
        if(closure_data)career_roads_read(&w->city.career_roads,closure_data,closure_len);
        free(closure_data);
        for (int fi = 0; fi < 4000; fi++) {          /* Paths<id>.bin ids are sparse */
            char p[1024];
            snprintf(p, sizeof p, "%s/ROUTES%s/Paths%04d.bin", troot, stem, 4000 + fi);
            long len = 0; unsigned char *d = n2_read_file(p, &len);
            if (!d) continue;
            /* remember which race event contributed which nodes: 0x34148 is the
               event's OWN racing line, so the range below IS its corridor seed */
            int evi = ev_by_id(w, 4000 + fi);
            if (evi >= 0) w->city.ev[evi].node0 = w->city.nnav;
            N2Leaf leaf[8]; int nl = 0;
            n2_find_leaves(d, 0, len, 0x00034148u, leaf, &nl, 8);
            for (int L = 0; L < nl; L++) {
                int n = (int)leaf[L].size / 24, prev = -1;
                for (int i = 0; i < n; i++) {
                    float x, y;
                    memcpy(&x, d + leaf[L].off + i*24,     4);
                    memcpy(&y, d + leaf[L].off + i*24 + 4, 4);
                    if (!(x == x && y == y) || x < -1e5f || x > 1e5f ||
                        y < -1e5f || y > 1e5f) { prev = -1; continue; }
                    if (w->city.nnav == cap) { cap *= 2;
                        w->city.nav = (float *)realloc(w->city.nav, (size_t)cap*2*sizeof(float)); }
                    int id = w->city.nnav++;
                    w->city.nav[id*2] = x; w->city.nav[id*2+1] = y;
                    if (x < w->city.navbb[0]) w->city.navbb[0] = x;
                    if (x > w->city.navbb[1]) w->city.navbb[1] = x;
                    if (y < w->city.navbb[2]) w->city.navbb[2] = y;
                    if (y > w->city.navbb[3]) w->city.navbb[3] = y;
                    if (prev >= 0) {
                        float dx = x - w->city.nav[prev*2], dy = y - w->city.nav[prev*2+1];
                        if (dx*dx + dy*dy <= NAV_LINK_MAX*NAV_LINK_MAX) {
                            if (w->city.nnavedge == ecap) { ecap *= 2;
                                w->city.navedge = (int *)realloc(w->city.navedge, (size_t)ecap*2*sizeof(int)); }
                            w->city.navedge[w->city.nnavedge*2]   = prev;
                            w->city.navedge[w->city.nnavedge*2+1] = id;
                            w->city.nnavedge++;
                        }
                    }
                    prev = id;
                }
            }
            if (evi >= 0) w->city.ev[evi].node1 = w->city.nnav;
            free(d);
        }
    }
    w->city.navev   = (int  *)malloc((size_t)(w->city.nnav ? w->city.nnav : 1) * sizeof(int));
    w->city.navopen = (char *)malloc((size_t)(w->city.nnav ? w->city.nnav : 1));
    for (int i = 0; i < w->city.nnav; i++) { w->city.navev[i] = -1; w->city.navopen[i] = 1; }
    for (int e = 0; e < w->city.nev; e++)
        for (int i = w->city.ev[e].node0; i < w->city.ev[e].node1; i++) w->city.navev[i] = e;
    printf("nav graph: %d nodes, %d edges from TRACKS/ROUTES*/Paths*.bin (chunk 0x34148)\n",
           w->city.nnav, w->city.nnavedge);
    if (w->city.nnav) printf("  extent X[%.0f..%.0f] Y[%.0f..%.0f]\n",
                        w->city.navbb[0], w->city.navbb[1], w->city.navbb[2], w->city.navbb[3]);
    return w->city.nnav;
}

/* ---- topological districts (Phase 68) -------------------------------------
   The old bbox zones are GONE: 3D mesh bounds overlap wildly, so a building
   spanning two areas made world_zone_at() chaotic. Districts now come from the
   nav graph's own connectivity.

   FLAGS AUDIT (why this is topological and not read from the data): the 24-byte
   node's +8 u32 is NOT a district id. It is two u16s -- bits 7..15 are never
   set, and the high half is frequently 0xffff, the same "no link" sentinel the
   other slots use. Censused over all 18064 nodes: the low u16 takes 113 values
   (0..112), and EVERY one of them spans essentially the whole city (e.g. value
   0: X[-2986..2520] Y[-2274..3116], a 5507 x 5390 span vs the map's own
   ~5000 x 5300). A geographic id would be compact, so it is not one. It is
   constant in runs and changes at segment boundaries (16,16,16,...,4,4,4), i.e.
   a per-segment road id/class. So there is no baked district code to read, and
   grouping by drivable connectivity is the correct fallback. */
/* ---- routing graph + A* (Phase 70) ---------------------------------------
   The 355 route files are independent polylines, so the within-route edges
   ALONE do not form a city: measured, a BFS from node 0 reaches 9 of 15257
   nodes (0.1%). Routing needs the coincidence welds promoted to real edges --
   two races down the same street produce two node runs at the same coordinates,
   and welding them is what turns the pile of routes into a drivable network.
   Weld radius is the 5 m knee measured in Phase 68. */
#define NAV_WELD 5.0f

const char *world_district_name(const char *tok) {
    /* EXTERNAL ground truth, supplied by the project owner from the in-game
       world map. The codes come from the files; these names do not -- the
       shipped data binds them to no coordinates (Phase 66 audit). */
    if (!strcmp(tok, "SH")) return "Jackson Heights";
    if (!strcmp(tok, "UC")) return "Beacon Hill";
    if (!strcmp(tok, "CN")) return "City Core (North)";
    if (!strcmp(tok, "CS")) return "City Core (South)";
    if (!strcmp(tok, "IP")) return "Coal Harbor";
    return tok;
}

/* Promote welds to edges, then build a CSR adjacency over the whole graph. */
static void nav_build_adj(World *w) {
    int cap = w->city.nnavedge * 2 + 64, ne = w->city.nnavedge;
    int *ea = (int *)malloc((size_t)cap * 2 * sizeof(int));
    for (int e = 0; e < ne; e++) { ea[e*2] = w->city.navedge[e*2]; ea[e*2+1] = w->city.navedge[e*2+1]; }
    {   int nb = w->city.nnav * 2 + 7;
        int *head = (int *)malloc((size_t)nb * sizeof(int));
        int *next = (int *)malloc((size_t)w->city.nnav * sizeof(int));
        for (int i = 0; i < nb; i++) head[i] = -1;
        for (int i = 0; i < w->city.nnav; i++) {
            int cx = (int)floorf(w->city.nav[i*2]/NAV_WELD), cy = (int)floorf(w->city.nav[i*2+1]/NAV_WELD);
            unsigned h = ((unsigned)cx*73856093u) ^ ((unsigned)cy*19349663u);
            int b = (int)(h % (unsigned)nb); next[i] = head[b]; head[b] = i;
        }
        for (int i = 0; i < w->city.nnav; i++) {
            int cx = (int)floorf(w->city.nav[i*2]/NAV_WELD), cy = (int)floorf(w->city.nav[i*2+1]/NAV_WELD);
            for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) {
                unsigned h = ((unsigned)(cx+dx)*73856093u) ^ ((unsigned)(cy+dy)*19349663u);
                for (int j = head[(int)(h % (unsigned)nb)]; j >= 0; j = next[j]) {
                    if (j <= i) continue;
                    float ddx = w->city.nav[i*2]-w->city.nav[j*2], ddy = w->city.nav[i*2+1]-w->city.nav[j*2+1];
                    if (ddx*ddx + ddy*ddy > NAV_WELD*NAV_WELD) continue;
                    if (ne == cap) { cap *= 2; ea = (int *)realloc(ea, (size_t)cap*2*sizeof(int)); }
                    ea[ne*2] = i; ea[ne*2+1] = j; ne++;
                }
            }
        }
        free(head); free(next);
    }
    w->city.adjstart = (int *)calloc((size_t)w->city.nnav + 1, sizeof(int));
    for (int e = 0; e < ne; e++) { w->city.adjstart[ea[e*2]+1]++; w->city.adjstart[ea[e*2+1]+1]++; }
    for (int i = 0; i < w->city.nnav; i++) w->city.adjstart[i+1] += w->city.adjstart[i];
    w->city.nadj = w->city.adjstart[w->city.nnav];
    w->city.adjlist = (int *)malloc((size_t)w->city.nadj * sizeof(int));
    int *fill = (int *)malloc((size_t)w->city.nnav * sizeof(int));
    for (int i = 0; i < w->city.nnav; i++) fill[i] = w->city.adjstart[i];
    for (int e = 0; e < ne; e++) {
        int a = ea[e*2], b = ea[e*2+1];
        w->city.adjlist[fill[a]++] = b; w->city.adjlist[fill[b]++] = a;
    }
    free(fill); free(ea);
    printf("routing graph: %d nodes, %d directed links (%d edges after welding)\n",
           w->city.nnav, w->city.nadj, ne);
}

/* ---- TrackManager: freeroam vs race event (Phase 71) ----------------------
   A race is the event's own route network laid over the shared city graph. The
   corridor is the node run that Paths<id>.bin contributed, grown across the
   coincidence welds (the same street driven by two events produces two node
   runs at identical coordinates, and both are the same road). Everything the
   corridor touches but does not contain is a closed turning: one barrier each. */
#define BAR_HALF   9.0f    /* barrier wall half-width, metres */
#define BAR_REACH 40.0f    /* only test barriers this close to the car */

int world_set_mode(World *w, int mode, int evidx) {
    w->city.nbar = 0; w->city.nmasked = 0;
    if (!w->city.navopen || !w->city.adjstart) return 0;
    if (mode != MODE_RACE_EVENT || evidx < 0 || evidx >= w->city.nev) {
        w->city.mode = MODE_FREEROAM; w->city.active_ev = -1;
        for (int i = 0; i < w->city.nnav; i++) w->city.navopen[i] = 1;
        return 0;
    }
    w->city.mode = MODE_RACE_EVENT; w->city.active_ev = evidx;
    const WEvent *e = &w->city.ev[evidx];
    for (int i = 0; i < w->city.nnav; i++) w->city.navopen[i] = 0;
    for (int i = e->node0; i < e->node1; i++) w->city.navopen[i] = 1;
    /* promote welded twins; chains of coincident nodes are short, so a handful
       of sweeps reaches a fixed point (the loop exits as soon as one is idle). */
    for (int pass = 0; pass < 8; pass++) {
        int changed = 0;
        for (int i = 0; i < w->city.nnav; i++) {
            if (!w->city.navopen[i]) continue;
            for (int k = w->city.adjstart[i]; k < w->city.adjstart[i+1]; k++) {
                int nb = w->city.adjlist[k];
                if (w->city.navopen[nb]) continue;
                float dx = w->city.nav[nb*2]-w->city.nav[i*2], dy = w->city.nav[nb*2+1]-w->city.nav[i*2+1];
                if (dx*dx + dy*dy <= NAV_WELD*NAV_WELD) { w->city.navopen[nb] = 1; changed = 1; }
            }
        }
        if (!changed) break;
    }
    /* every remaining link out of the corridor is a road the race closes */
    for (int i = 0; i < w->city.nnav; i++) {
        if (!w->city.navopen[i]) continue;
        for (int k = w->city.adjstart[i]; k < w->city.adjstart[i+1]; k++) {
            int nb = w->city.adjlist[k];
            if (w->city.navopen[nb]) continue;
            w->city.nmasked++;
            float dx = w->city.nav[nb*2]-w->city.nav[i*2], dy = w->city.nav[nb*2+1]-w->city.nav[i*2+1];
            float d = sqrtf(dx*dx + dy*dy);
            if (d < 1e-3f) continue;
            float mx = w->city.nav[i*2] + dx*0.5f, my = w->city.nav[i*2+1] + dy*0.5f;
            int dup = 0;                       /* one blockade per closed mouth */
            for (int b = 0; b < w->city.nbar && !dup; b++) {
                float ex = w->city.bar[b].x-mx, ey = w->city.bar[b].y-my;
                if (ex*ex + ey*ey < BAR_HALF*BAR_HALF) dup = 1;
            }
            if (dup || w->city.nbar >= WORLD_MAXBARRIER) continue;
            WBarrier *bar = &w->city.bar[w->city.nbar++];
            bar->x = mx; bar->y = my; bar->dx = dx/d; bar->dy = dy/d;
            bar->a = i;  bar->b = nb;
        }
    }
    printf("race event %d (%s, %s, ~%d00 m): corridor nodes %d, "
           "barriers %d, directed links masked %d\n",
           e->id, e->reg, n2_race_name(e->info.kind), e->len100m,
           e->node1 - e->node0, w->city.nbar, w->city.nmasked);
    return w->city.nbar;
}

/* ---- race state: checkpoint gates and laps (Phase 72) ---------------------
   See world.h for where the course order comes from and for the retraction of
   the Phase 71 "0x34146 = checkpoints" note. */
#define GATE_HALF 22.0f   /* ponytail: fixed gate width. The route data carries no
                             road width; 22 m clears the widest measured snap error
                             (23 m) plus a lane either side, and only ONE gate is
                             ever armed so a wide gate cannot mis-fire on a parallel
                             street. Derive per-gate widths from the road mesh if a
                             track ever needs a tighter box. */

/* Start-grid slots for one event, from TrackPosMarkers (chunk 0x34146):
   8-byte 0x11 filler, then 48-byte records — +8 u32 marker-name hash,
   +12 u32 slot, +16/+20/+24 f32 XYZ, +32 u16 heading, +36 u32 track id.
   Events can ship a grid per direction of travel, named Forward/Backward
   StartingPosition (8 slots) and StartLine (not a parking slot). The race runs its own
   gate order, so only the forward grid belongs to it: on a divided road the
   backward grid sits across the median. Unnamed grids keep every slot. */
#define GRID_FORWARD_POSITION 0x8e55c895u  /* "ForwardStartingPosition" */
#define GRID_BACKWARD_POSITION 0x8f90f7bfu /* "BackwardStartingPosition" */
#define LINE_FORWARD_START 0x6a56b90au     /* "ForwardStartLine" */
#define LINE_BACKWARD_START 0xeec70374u    /* "BackwardStartLine" */
#define LINE_FORWARD_FINISH 0xc96cd7fdu    /* "ForwardFinishLine", open courses only */
#define LINE_BACKWARD_FINISH 0xdbe66fa7u   /* "BackwardFinishLine" */
static int race_load_grid_named(const World *w, const char *troot, int evid,
                                float (*out)[3], int cap, unsigned only,float *heading);
static int race_load_grid(const World *w, const char *troot, int evid,
                          WRace *race) {
    int n = race_load_grid_named(w,troot,evid,race->grid,WORLD_MAXGRID,
        w->city.ev[race->ev].backward?GRID_BACKWARD_POSITION:GRID_FORWARD_POSITION,&race->grid_heading);
    race->grid_named=n>0;
    /* no unnamed fallback backward: those slots belong to the outline's own direction */
    return n || w->city.ev[race->ev].backward ? n : race_load_grid_named(w,troot,evid,race->grid,WORLD_MAXGRID,0,&race->grid_heading);
}
static int race_load_grid_named(const World *w, const char *troot, int evid,
                                float (*out)[3], int cap, unsigned only,float *heading) {
    int n = 0;unsigned slots[WORLD_MAXGRID];
    for (int r = 0; r < w->neighborhood.nreg && n < cap; r++) {
        const char *rn = w->neighborhood.rgn[r].name;
        const char *stem = strncmp(rn, "STREAM", 6) ? rn : rn + 6;
        char p[1024];
        snprintf(p, sizeof p, "%s/ROUTES%s/TrackPosMarkersAll.bin", troot, stem);
        long len = 0; unsigned char *d = n2_read_file(p, &len);
        if (!d) continue;
        N2Leaf leaf[4]; int nl = 0;
        n2_find_leaves(d, 0, len, 0x00034146u, leaf, &nl, 4);
        for (int L = 0; L < nl; L++) {
            /* the leaf opens with an 8-byte 0x11 filler run before the records */
            long off = leaf[L].off + 8, end = leaf[L].off + leaf[L].size;
            for (; off + 48 <= end && n < cap; off += 48) {
                unsigned tid, name;
                memcpy(&tid, d + off + 36, 4);
                memcpy(&name, d + off + 8, 4);
                if ((int)tid != evid) continue;
                /* Forward/BackwardStartLine are never parking slots, including
                   the legacy fallback when numbered positions are absent. */
                if(!only && (name==LINE_FORWARD_START || name==LINE_BACKWARD_START))continue;
                if (only && name != only) continue;
                float pos[3];memcpy(pos,d+off+16,sizeof pos);
                if(!isfinite(pos[0]) || !isfinite(pos[1]) || !isfinite(pos[2]))continue;
                unsigned slot;memcpy(&slot,d+off+12,4);
                int at=n;
                if(only) {
                    if(slot>=(unsigned)cap)continue;
                    for(at=0;at<n && slots[at]<slot;at++);
                    if(at<n && slots[at]==slot)continue;
                    memmove(out+at+1,out+at,(n-at)*sizeof *out);
                    memmove(slots+at+1,slots+at,(n-at)*sizeof *slots);
                }
                memcpy(out[at],pos,sizeof pos);slots[at]=slot;
                if(at==0){uint16_t angle;memcpy(&angle,d+off+32,2);*heading=angle*(6.28318530718f/65536.0f);}
                n++;
            }
        }
        free(d);
    }
    return n;
}

#define GRID_DROP 10.0f   /* how far under its marker a grid's road is still taken for the marker's own */
static int wg_unique_road(const N2Scene *scene,float x,float y,float *z);
/* Match terrain-labelled pavement only at the shipped height on a drivable slope.
   Some authored markers have obsolete heights. Preserve a matching road layer;
   otherwise project XY only when the loaded geometry has ONE road layer.
   Stacked roads remain ambiguous instead of guessing by race id/type. */
int world_race_grid_ground(const N2Scene *scene,const WEvent *event,const float grid[3],float *z) {
    if(!scene || !event || !grid || !z || !isfinite(grid[0]) || !isfinite(grid[1]) || !isfinite(grid[2]))return 0;
    float normal[3];int surface=world_ground_pose(scene,grid[0],grid[1],grid[2],z,normal);
    if((surface==WSURF_ROAD || (surface==WSURF_TERRAIN && normal[2]>=.7f)) &&
       fabsf(*z-grid[2])<=(surface==WSURF_TERRAIN?.2f:1))return 1;
    if(wg_unique_road(scene,grid[0],grid[1],z))return 1;
    /* Stacked roads: the first one under the marker, if it hangs close above it. The backward grid of 4201-4203
       is written at 0 over its road at -6.6, with another road at -19 below that. */
    if(surface!=WSURF_ROAD || *z>grid[2] || grid[2]-*z>GRID_DROP || normal[2]<.7f)return 0;
    float above;
    return world_ground_at(scene,grid[0],grid[1],N2_GROUND_HIGHEST,&above)==WSURF_NONE || above<=*z+.25f;
}

/* The start and finish lines of the event's direction: a circuit laps at its start line and has no other,
   an open course ends at its finish line. */
static void race_load_lines(const World *w, const char *troot, int evid, WRace *race) {
    int backward=w->city.ev[race->ev].backward;float line[WORLD_MAXGRID][3],heading=0;
    race->has_start_line=race_load_grid_named(w,troot,evid,line,WORLD_MAXGRID,
        backward?LINE_BACKWARD_START:LINE_FORWARD_START,&heading)>0;
    if(race->has_start_line)memcpy(race->start_line,line[0],sizeof race->start_line);
    race->has_finish_line=!w->city.ev[race->ev].circuit && race_load_grid_named(w,troot,evid,line,WORLD_MAXGRID,
        backward?LINE_BACKWARD_FINISH:LINE_FORWARD_FINISH,&heading)>0;
    if(race->has_finish_line)memcpy(race->finish_line,line[0],sizeof race->finish_line);
}

/* Direction of travel: the outline an event is ordered by, turned round for a backward race. Its lanes and
   starting grid then come from Routes<id>B.bin and the Backward markers. */
static void race_turn_event(WEvent *e,int backward) {
    if(e->backward==(backward!=0))return;
    e->backward=backward!=0;
    for(int k=0;k<e->npoly/2;k++)for(int axis=0;axis<2;axis++) {
        float t=e->poly[k][axis];e->poly[k][axis]=e->poly[e->npoly-1-k][axis];e->poly[e->npoly-1-k][axis]=t;
    }
}
int world_race_start(World *w, const char *troot, int evidx, int maxlaps) {
    return world_race_start_way(w,troot,evidx,maxlaps,0);
}
int world_race_start_way(World *w, const char *troot, int evidx, int maxlaps, int backward) {
    WRace *R = &w->city.race;
    memset(R, 0, sizeof *R);
    if (evidx < 0 || evidx >= w->city.nev) return 0;
    race_turn_event(&w->city.ev[evidx],backward);
    world_set_mode(w, MODE_RACE_EVENT, evidx);
    const WEvent *e = &w->city.ev[evidx];
    R->kind=e->info.kind;
    R->ev = evidx; R->maxlaps = e->circuit ? (maxlaps > 0 ? maxlaps : 2) : 1;

    /* the outline closes (pts[n-1] == pts[0]), so the last vertex is a repeat */
    int np = e->npoly > 1 && e->circuit ? e->npoly - 1 : e->npoly;
    if (np > WORLD_MAXGATE) np = WORLD_MAXGATE;
    for (int k = 0; k < np; k++) {
        /* snap to the nearest node of THIS event's racing line so the gate sits
           on the road rather than on the decimated outline corner */
        int best = -1; float bd = 1e30f;
        for (int i = e->node0; i < e->node1; i++) {
            float dx = w->city.nav[i*2] - e->poly[k][0], dy = w->city.nav[i*2+1] - e->poly[k][1];
            float d2 = dx*dx + dy*dy;
            if (d2 < bd) { bd = d2; best = i; }
        }
        WGate *g = &R->gate[R->ngate];
        g->node = best;
        g->x = best >= 0 ? w->city.nav[best*2]   : e->poly[k][0];
        g->y = best >= 0 ? w->city.nav[best*2+1] : e->poly[k][1];
        /* direction of travel: central difference along the ordered outline */
        int kp = (k - 1 + np) % np, kn = (k + 1) % np;
        if (!e->circuit) { if (k == 0) kp = 0; if (k == np-1) kn = np-1; }
        float dx = e->poly[kn][0] - e->poly[kp][0];
        float dy = e->poly[kn][1] - e->poly[kp][1];
        float d = sqrtf(dx*dx + dy*dy);
        if (d < 1e-3f) { dx = 1; dy = 0; d = 1; }
        g->dx = dx/d; g->dy = dy/d; g->half = GATE_HALF;
        R->ngate++;
    }
    R->ngrid = race_load_grid(w, troot, e->id, R);
    race_load_lines(w, troot, e->id, R);
    R->active = R->ngate > 0;
    R->next = 0; R->lap = 0; R->cleared = 0; R->havep = 0;
    printf("race armed: event %d (%s%s), %d gates from the 0x3414c outline, "
           "%d start-grid slots (0x34146), %d lap(s)\n",
           e->id, n2_race_name(e->info.kind), e->backward?", backward":"", R->ngate, R->ngrid, R->maxlaps);
    return R->ngate;
}

/* The point of a course nearest to (x,y), as a gate across it, and how far along it lies; `heading` leaves
   out the stretches driven the other way. Returns the distance to it. */
static float course_project(const N2Path *path,float px,float py,float half,const float *heading,WGate *gate,float *along) {
    float best=INFINITY,at=0;
    for(int j=0;j<path->n-1;j++) {
        float x=path->xy[2*j],y=path->xy[2*j+1];
        float dx=path->xy[2*j+2]-x,dy=path->xy[2*j+3]-y,d=hypotf(dx,dy);
        if(d<.01f)continue;
        float t=fmaxf(0,fminf(1,((px-x)*dx+(py-y)*dy)/(d*d)));
        float error=hypotf(x+t*dx-px,y+t*dy-py);
        if(error<best && (!heading || dx*cosf(*heading)+dy*sinf(*heading)>0)) {
            best=error;*along=at+t*d;
            *gate=(WGate){.x=x+t*dx,.y=y+t*dy,.dx=dx/d,.dy=dy/d,.half=half,.node=-1};
        }
        at+=d;
    }
    return best;
}

/* The outline is a coarse map line, not a decoded retail checkpoint table.
   Project its runtime gates onto the actual ordered course and use the local
   tangent. Player/opponents then cross the same planes in source course order. */
int world_race_bind_course(WRace *race,const N2Path *path,float half) {
    if(!race || !race->active || race->lap || !path || !path->xy ||
       path->n<2 || path->n>4096 || race->ngate<2 || race->ngate>WORLD_MAXGATE ||
       !isfinite(half) || half<=0)return 0;
    float length=0;
    for(int j=0;j<path->n;j++) {
        if(!isfinite(path->xy[2*j]) || !isfinite(path->xy[2*j+1]))return 0;
        if(j)length+=hypotf(path->xy[2*j]-path->xy[2*j-2],path->xy[2*j+1]-path->xy[2*j-1]);
    }
    if(length<1)return 0;
    struct { WGate gate;float along; } projected[WORLD_MAXGATE+1];int n=0;
    for(int k=0;k<race->ngate;k++) {
        if(!isfinite(race->gate[k].x) || !isfinite(race->gate[k].y) || !isfinite(race->gate[k].half))return 0;
        projected[n].gate=race->gate[k];projected[n].along=0;
        course_project(path,race->gate[k].x,race->gate[k].y,fmaxf(race->gate[k].half,half),NULL,&projected[n].gate,&projected[n].along);
        n++;
    }
    int loop=hypotf(path->xy[0]-path->xy[2*path->n-2],path->xy[1]-path->xy[2*path->n-1])<.01f;
    /* The outline's ends are only where the map line begins and stops, up to hundreds of metres from the
       lines the race is driven between. The authored ones take their place wherever the course passes them. */
    WGate line;float along;const float *facing=race->grid_named && isfinite(race->grid_heading)?&race->grid_heading:NULL;
    if(race->has_start_line && course_project(path,race->start_line[0],race->start_line[1],half,facing,&line,&along)<=half) {
        /* an open course counts nothing before its start; the map line's own first point is not a gate there */
        if(loop && n<WORLD_MAXGATE)memmove(projected+1,projected,(size_t)n++*sizeof *projected);
        else if(!loop) {
            int kept=1;for(int k=1;k<n;k++)if(projected[k].along>along)projected[kept++]=projected[k];
            n=kept;
        }
        projected[0].gate=line;projected[0].along=along;
    }
    if(!loop && race->has_finish_line && course_project(path,race->finish_line[0],race->finish_line[1],half,NULL,&line,&along)<=half &&
       along>projected[0].along+.5f) {
        int kept=1;for(int k=1;k<n;k++)if(projected[k].along<along-.5f)projected[kept++]=projected[k];
        n=kept;projected[n].gate=line;projected[n++].along=along;
    }
    float origin=projected[0].along;
    if(loop)for(int k=0;k<n;k++) {
        projected[k].along-=origin;if(projected[k].along<0)projected[k].along+=length;
    }
    /* Stable insertion sort; gate zero remains the authored start/finish. */
    for(int k=1;k<n;k++) {
        WGate gate=projected[k].gate;float at=projected[k].along;int j=k;
        while(j>0 && projected[j-1].along>at) {projected[j]=projected[j-1];j--;}
        projected[j].gate=gate;projected[j].along=at;
    }
    int total=n;WGate ordered[WORLD_MAXGATE+1];n=0;
    for(int k=0;k<total;k++) {
        if(k && projected[k].along-projected[k-1].along<.5f)continue;
        if(loop && k && length-projected[k].along<.5f)continue;
        ordered[n++]=projected[k].gate;
    }
    if(n<2 || n>WORLD_MAXGATE)return 0;
    memcpy(race->gate,ordered,(size_t)n*sizeof *ordered);race->ngate=n;return 1;
}

void world_race_stop(World *w) { w->city.race.active = 0; }

/* Do segments AB and CD properly straddle each other? */
static int seg_cross(float ax, float ay, float bx, float by,
                     float cx, float cy, float dx, float dy) {
    float d1 = (bx-ax)*(cy-ay) - (by-ay)*(cx-ax);
    float d2 = (bx-ax)*(dy-ay) - (by-ay)*(dx-ax);
    float d3 = (dx-cx)*(ay-cy) - (dy-cy)*(ax-cx);
    float d4 = (dx-cx)*(by-cy) - (dy-cy)*(bx-cx);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}

static int race_progress_update(WRace *R,int circuit,int event_id,float x,float y,int verbose) {
    if (!R->active || R->finished) return 0;
    if (!R->havep) { R->px = x; R->py = y; R->havep = 1; return 0; }
    float px = R->px, py = R->py;
    R->px = x; R->py = y;
    if (px == x && py == y) return 0;

    const WGate *g = &R->gate[R->next];
    /* the gate line: centre +- half across the direction of travel */
    float ax = g->x - (-g->dy)*g->half, ay = g->y - (g->dx)*g->half;
    float bx = g->x + (-g->dy)*g->half, by = g->y + (g->dx)*g->half;
    if (!seg_cross(px, py, x, y, ax, ay, bx, by)) return 0;
    /* and only in the direction of travel, so reversing back out un-scores nothing */
    if ((x-px)*g->dx + (y-py)*g->dy <= 0.0f) return 0;

    int was = R->next;
    if (was == 0) {
        if (R->lap == 0) { R->lap = 1; if(verbose)printf("race: start line crossed, lap 1/%d\n", R->maxlaps); }
        else {
            if(verbose)printf("race: LAP %d complete (%d/%d checkpoints)\n",
                   R->lap, R->cleared, R->ngate - 1);
            R->lap++;
            if (R->lap > R->maxlaps) { R->finished = 1; R->lap = R->maxlaps;
                if(verbose)printf("race: FINISHED event %d after %d lap(s)\n", event_id, R->maxlaps); }
        }
        R->cleared = 0;
    } else {
        R->cleared++;
        if(verbose)printf("race: checkpoint %d/%d cleared at (%.1f, %.1f)  lap %d/%d\n",
               was, R->ngate - 1, g->x, g->y, R->lap, R->maxlaps);
    }
    if (circuit) R->next = (was + 1) % R->ngate;
    else if (was + 1 < R->ngate) R->next = was + 1;
    else { R->finished = 1; if(verbose)printf("race: FINISHED sprint %d\n", event_id); }
    if(R->finished && R->kind==N2_RACE_DRIFT)race_drift_bank(&R->drift);
    return 1;
}

void world_race_begin(WRace *r,float x,float y) {
    if(!r->active || r->ngate<1)return;
    r->lap=1;r->next=r->ngate>1?1:0;r->cleared=0;r->finished=0;r->failed=0;
    r->drift=(RaceDrift){0};
    r->px=x;r->py=y;r->havep=1;
}
int world_race_progress_update(WRace *r,int circuit,float x,float y) {
    return race_progress_update(r,circuit,0,x,y,0);
}
int world_race_update(World *w,float x,float y) {
    WRace *r=&w->city.race;
    if(r->ev<0 || r->ev>=w->city.nev)return 0;
    return race_progress_update(r,w->city.ev[r->ev].circuit,w->city.ev[r->ev].id,x,y,1);
}
float world_race_progress_value(const WRace *r,float x,float y) {
    if(!r->active || r->ngate<1 || r->lap<1)return 0;
    if(r->finished)return (float)(r->maxlaps*r->ngate);
    int prev=(r->next+r->ngate-1)%r->ngate;
    const WGate *a=&r->gate[prev],*b=&r->gate[r->next];
    float dx=b->x-a->x,dy=b->y-a->y,dd=dx*dx+dy*dy;
    float fraction=dd>1e-6f?((x-a->x)*dx+(y-a->y)*dy)/dd:0;
    fraction=fmaxf(0,fminf(.999f,fraction));
    return fmaxf(0,(float)(r->lap-1))*r->ngate+r->cleared+fraction;
}

int world_nav_nearest(const World *w, float x, float y) {
    int best = -1; float bd = 1e30f;
    for (int i = 0; i < w->city.nnav; i++) {
        float dx = w->city.nav[i*2]-x, dy = w->city.nav[i*2+1]-y;
        float d2 = dx*dx + dy*dy;
        if (d2 < bd) { bd = d2; best = i; }
    }
    return best;
}

/* binary min-heap over (f, node) */
typedef struct { float f; int n; } HeapIt;
static void heap_push(HeapIt *h, int *n, HeapIt v) {
    int i = (*n)++; h[i] = v;
    while (i > 0) { int p = (i-1)/2; if (h[p].f <= h[i].f) break;
        HeapIt t = h[p]; h[p] = h[i]; h[i] = t; i = p; }
}
static HeapIt heap_pop(HeapIt *h, int *n) {
    HeapIt top = h[0]; h[0] = h[--(*n)]; int i = 0;
    for (;;) { int l = i*2+1, r = l+1, m = i;
        if (l < *n && h[l].f < h[m].f) m = l;
        if (r < *n && h[r].f < h[m].f) m = r;
        if (m == i) break;
        HeapIt t = h[m]; h[m] = h[i]; h[i] = t; i = m; }
    return top;
}

static int world_route_search(const World *w, int start, int goal, int *out, int cap, float *outdist, int career) {
    if (outdist) *outdist = 0.0f;
    if (!w->city.adjstart || start < 0 || goal < 0 || start >= w->city.nnav || goal >= w->city.nnav) return 0;
    /* Race mode prunes the graph to the active corridor, so a route that would
       cross a barrier is either re-routed inside it or reported unreachable. */
    if (w->city.mode == MODE_RACE_EVENT && w->city.navopen &&
        (!w->city.navopen[start] || !w->city.navopen[goal])) return 0;
    float *g = (float *)malloc((size_t)w->city.nnav * sizeof(float));
    int *came = (int *)malloc((size_t)w->city.nnav * sizeof(int));
    char *closed = (char *)calloc((size_t)w->city.nnav, 1);
    HeapIt *heap = (HeapIt *)malloc((size_t)(w->city.nadj + 16) * sizeof(HeapIt));
    if (!g || !came || !closed || !heap) {
        free(g); free(came); free(closed); free(heap); return 0;
    }
    for (int i = 0; i < w->city.nnav; i++) { g[i] = 1e30f; came[i] = -1; }
    int hn = 0;
    float gx = w->city.nav[goal*2], gy = w->city.nav[goal*2+1];
    g[start] = 0.0f;
    HeapIt s0; s0.n = start;
    s0.f = hypotf(w->city.nav[start*2]-gx, w->city.nav[start*2+1]-gy);
    heap_push(heap, &hn, s0);
    int found = 0;
    while (hn > 0) {
        HeapIt cur = heap_pop(heap, &hn);
        if (cur.n == goal) { found = 1; break; }
        if (closed[cur.n]) continue;
        closed[cur.n] = 1;
        for (int k = w->city.adjstart[cur.n]; k < w->city.adjstart[cur.n+1]; k++) {
            int nb = w->city.adjlist[k];
            if (closed[nb]) continue;
            if(career && career_roads_cross(&w->city.career_roads,
                    w->city.nav+cur.n*2,w->city.nav+nb*2))continue;
            if (w->city.mode == MODE_RACE_EVENT && !w->city.navopen[nb]) continue;  /* barrier */
            float dx = w->city.nav[nb*2]-w->city.nav[cur.n*2], dy = w->city.nav[nb*2+1]-w->city.nav[cur.n*2+1];
            float ng = g[cur.n] + hypotf(dx, dy);
            if (ng >= g[nb]) continue;
            g[nb] = ng; came[nb] = cur.n;
            HeapIt it; it.n = nb;
            it.f = ng + hypotf(w->city.nav[nb*2]-gx, w->city.nav[nb*2+1]-gy);
            if (hn < w->city.nadj + 15) heap_push(heap, &hn, it);
        }
    }
    int n = 0;
    if (found) {
        int chain[8192], c = 0;
        for (int v = goal; v >= 0 && c < 8192; v = came[v]) chain[c++] = v;
        for (int i = c-1; i >= 0 && n < cap; i--) out[n++] = chain[i];
        if (outdist) *outdist = g[goal];
    }
    free(g); free(came); free(closed); free(heap);
    return n;
}

/* Keep the existing route when a destination has no barrier-free approach. */
int world_route(const World *w,int start,int goal,int *out,int cap,float *outdist) {
    int career=w->city.mode==MODE_FREEROAM && w->city.career_roads.count>0 &&
               w->city.career_roads.selection<=-2 &&
               w->city.career_roads.selection>=-6;
    int n=world_route_search(w,start,goal,out,cap,outdist,career);
    return n || !career?n:world_route_search(w,start,goal,out,cap,outdist,0);
}

/* The nearest node on the same side of every closed road. */
int world_nav_nearest_open(const World *w,const float at[2]) {
    int best=-1; float bd=1e30f;
    for(int i=0;i<w->city.nnav;i++) {
        const float *n=w->city.nav+i*2;
        float d=(n[0]-at[0])*(n[0]-at[0])+(n[1]-at[1])*(n[1]-at[1]);
        if(d<bd && !career_roads_cross(&w->city.career_roads,at,n)) { bd=d; best=i; }
    }
    return best;
}
/* Whether one place can be reached from another without passing a closed road, and how far it is. */
int world_route_open(const World *w,const float from[2],const float to[2],float *outdist) {
    int node;
    return world_route_search(w,world_nav_nearest_open(w,from),world_nav_nearest_open(w,to),&node,1,outdist,1)>0;
}

/* Nearest-neighbour semantic transfer (Phase 69): give every nav node the area
   code of the TRN_ terrain mesh it sits on.

   WHY THIS AND NOT BBOXES: 3D mesh bounds overlap, so "which box is the car in"
   was ambiguous (Phase 66). A nav node is a POINT, and a point has exactly one
   NEAREST terrain chunk, so the assignment is unique and stable.

   The 5 area codes are the artists' own, straight out of the asset names
   (TRN_SH_/TRN_UC_/TRN_CN_/TRN_CS_/TRN_IP_) -- not invented, not clustered. */
#define TRN_CELL 128.0f

static int wd_slot(World *w, const char *tok) {
    for (int i = 0; i < w->city.ndist; i++) if (!strcmp(w->city.dist[i].tok, tok)) return i;
    if (w->city.ndist >= WORLD_MAXDIST) return -1;
    WDistrict *d = &w->city.dist[w->city.ndist];
    snprintf(d->tok, sizeof d->tok, "%s", tok);
    d->n = 0; d->cx = d->cy = 0; d->medz = 0;
    d->bb[0] = d->bb[2] = 1e30f; d->bb[1] = d->bb[3] = -1e30f;
    return w->city.ndist++;
}
static int cmp_f(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : (x > y);
}

int world_build_districts(World *w) {
    w->city.ndist = 0;
    if (w->city.nnav <= 0) return 0;

    int cap = 4096, nt = 0;
    float *tc = (float *)malloc((size_t)cap * 3 * sizeof(float));   /* x, y, z */
    int   *ta = (int *)malloc((size_t)cap * sizeof(int));           /* district slot */
    for (int i = 0; i < w->neighborhood.scene.count; i++) {
        const char *nm = w->neighborhood.scene.meshes[i].sname;
        if (strncmp(nm, "TRN_", 4)) continue;
        const char *a = nm + 4;
        if (!isalpha((unsigned char)a[0]) || !isalpha((unsigned char)a[1]) || a[2] != '_') continue;
        char tok[4]; tok[0]=a[0]; tok[1]=a[1]; tok[2]=0; tok[3]=0;
        int k = wd_slot(w, tok); if (k < 0) continue;
        float bb[6]; n2_mesh_bbox(&w->neighborhood.scene.meshes[i], bb);
        if (nt == cap) { cap *= 2;
            tc = (float *)realloc(tc, (size_t)cap*3*sizeof(float));
            ta = (int *)realloc(ta, (size_t)cap*sizeof(int)); }
        tc[nt*3] = (bb[0]+bb[1])*0.5f; tc[nt*3+1] = (bb[2]+bb[3])*0.5f;
        tc[nt*3+2] = (bb[4]+bb[5])*0.5f; ta[nt] = k; nt++;
    }
    if (!nt) { free(tc); free(ta); return 0; }

    float gx0=1e30f, gy0=1e30f, gx1=-1e30f, gy1=-1e30f;
    for (int i = 0; i < nt; i++) {
        if (tc[i*3] < gx0) gx0 = tc[i*3];
        if (tc[i*3] > gx1) gx1 = tc[i*3];
        if (tc[i*3+1] < gy0) gy0 = tc[i*3+1];
        if (tc[i*3+1] > gy1) gy1 = tc[i*3+1];
    }
    int gw = (int)((gx1-gx0)/TRN_CELL) + 1, gh = (int)((gy1-gy0)/TRN_CELL) + 1;
    if (gw < 1) gw = 1;
    if (gh < 1) gh = 1;
    int *head = (int *)malloc((size_t)gw*gh*sizeof(int));
    int *nxt  = (int *)malloc((size_t)nt*sizeof(int));
    for (int i = 0; i < gw*gh; i++) head[i] = -1;
    for (int i = 0; i < nt; i++) {
        int cx = (int)((tc[i*3]-gx0)/TRN_CELL), cy = (int)((tc[i*3+1]-gy0)/TRN_CELL);
        if (cx < 0) cx = 0;
        if (cx >= gw) cx = gw-1;
        if (cy < 0) cy = 0;
        if (cy >= gh) cy = gh-1;
        nxt[i] = head[cy*gw+cx]; head[cy*gw+cx] = i;
    }

    w->city.navcomp = (int *)malloc((size_t)w->city.nnav * sizeof(int));
    float *zs = (float *)malloc((size_t)nt * sizeof(float));
    for (int i = 0; i < w->city.nnav; i++) {
        float x = w->city.nav[i*2], y = w->city.nav[i*2+1];
        int cx = (int)((x-gx0)/TRN_CELL), cy = (int)((y-gy0)/TRN_CELL);
        int best = -1; float bd = 1e30f;
        for (int ring = 0; ring <= 10 && best < 0; ring++) {
            for (int dy = -ring; dy <= ring; dy++) for (int dx = -ring; dx <= ring; dx++) {
                if (ring && abs(dx) != ring && abs(dy) != ring) continue;
                int ax = cx+dx, ay = cy+dy;
                if (ax < 0 || ay < 0 || ax >= gw || ay >= gh) continue;
                for (int j = head[ay*gw+ax]; j >= 0; j = nxt[j]) {
                    float ddx = tc[j*3]-x, ddy = tc[j*3+1]-y;
                    float dd = ddx*ddx + ddy*ddy;
                    if (dd < bd) { bd = dd; best = j; }
                }
            }
        }
        int k = best >= 0 ? ta[best] : -1;
        w->city.navcomp[i] = k;
        if (k < 0) continue;
        WDistrict *d = &w->city.dist[k];
        d->n++; d->cx += x; d->cy += y;
        if (x < d->bb[0]) d->bb[0] = x;
        if (x > d->bb[1]) d->bb[1] = x;
        if (y < d->bb[2]) d->bb[2] = y;
        if (y > d->bb[3]) d->bb[3] = y;
    }
    for (int k = 0; k < w->city.ndist; k++) {
        if (w->city.dist[k].n) { w->city.dist[k].cx /= w->city.dist[k].n; w->city.dist[k].cy /= w->city.dist[k].n; }
        int nzs = 0;
        for (int i = 0; i < nt; i++) if (ta[i] == k) zs[nzs++] = tc[i*3+2];
        if (nzs) { qsort(zs, (size_t)nzs, sizeof(float), cmp_f); w->city.dist[k].medz = zs[nzs/2]; }
    }
    free(tc); free(ta); free(head); free(nxt); free(zs);
    return w->city.ndist;
}

int world_district_at(const World *w, float x, float y, float maxdist) {
    /* world_build_districts() returns early (leaving navcomp NULL) when a region
       has nav nodes but no district-tokened terrain -- L4RB names its ground
       TRN_RDP_ and TRN_ROADDRAG_, three-letter tokens the slot parser skips. No
       districts means no district here. */
    if (!w->city.navcomp) return -1;
    int best = -1; float bd = maxdist*maxdist;
    for (int i = 0; i < w->city.nnav; i++) {
        float dx = w->city.nav[i*2]-x, dy = w->city.nav[i*2+1]-y;
        float d2 = dx*dx + dy*dy;
        if (d2 < bd) { bd = d2; best = i; }
    }
    return best >= 0 ? w->city.navcomp[best] : -1;
}

/* The one layer-selection rule (was inlined in n2_ground_z_ref; lifted here so
   the same pick can also report the surface category). Identical arithmetic:
   ROAD/TERRAIN only, barycentric coverage with the -0.01 edge tolerance, and
   the reference key that biases UP-steps by 3x so a curb lip above the car
   never beats the road just below it. */
/* Exact early-out for the barycentric tests in wg_pick/wws_pick: weights
   >= -0.01 that sum to 1 keep an accepted point within 2% of the triangle's
   span outside its XY bounds, so a 5% + 1 cm margin skips only rejects. */
static int wg_tri_far(const float *a, const float *b, const float *c, float x, float y) {
    float x0=fminf(a[0],fminf(b[0],c[0])), x1=fmaxf(a[0],fmaxf(b[0],c[0]));
    float y0=fminf(a[1],fminf(b[1],c[1])), y1=fmaxf(a[1],fmaxf(b[1],c[1]));
    float mx=.05f*(x1-x0)+.01f, my=.05f*(y1-y0)+.01f;
    return x<x0-mx || x>x1+mx || y<y0-my || y>y1+my;
}
/* The same test for a whole mesh: each triangle's box and margin lie within
   the mesh's, so a far mesh holds only triangles wg_tri_far would skip. */
static int wg_mesh_far(int mesh, float x, float y) {
    if (!g_grid.bounds) return 0;
    const float *b = g_grid.bounds[mesh];
    float mx=.05f*(b[2]-b[0])+.01f, my=.05f*(b[3]-b[1])+.01f;
    return x<b[0]-mx || x>b[2]+mx || y<b[1]-my || y>b[3]+my;
}
static int wg_pick(const N2Scene *s, const int *srcmap, float x, float y, float refz,
                   float *outz, float outn[3], WGroundHit *hit) {
    float best = 0.0f, bestkey = 1e30f; int found = 0, bestcat = WSURF_NONE;
    int highest = (refz >= N2_GROUND_HIGHEST);
    for (int m = 0; m < s->count; m++) {
        int mc = s->meshes[m].cat;
        if (mc != N2_ROAD && mc != N2_TERRAIN) continue;
        const N2Mesh *me = &s->meshes[m];
        if (me->ground_disabled) continue;
        const int *cand = NULL;
        int ncand = wg_tri_cands(srcmap ? srcmap[m] : -1, me, x, y, &cand);
        for (int i = 0, n = ncand < 0 ? me->nidx/3 : ncand; i < n; i++) {
            int t = (ncand < 0 ? i : cand[i]) * 3;
            const float *a = me->verts + me->idx[t]*5;
            const float *b = me->verts + me->idx[t+1]*5;
            const float *c = me->verts + me->idx[t+2]*5;
            if (wg_tri_far(a, b, c, x, y)) continue;
            float d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1]);
            if (d > -1e-9f && d < 1e-9f) continue;
            float u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1])) / d;
            float v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1])) / d;
            float w = 1.0f - u - v;
            if (u < -0.01f || v < -0.01f || w < -0.01f) continue;
            float z = u*a[2] + v*b[2] + w*c[2];
            float key;
            if (highest) key = -z;
            else { float dz = z - refz; key = dz >= 0 ? dz*3.0f : -dz; }
            if (!found || key < bestkey) {
                bestkey = key; best = z; found = 1;
                bestcat = (mc == N2_ROAD) ? WSURF_ROAD : WSURF_TERRAIN;
                if (hit) {
                    hit->mesh = srcmap ? srcmap[m] : m;
                    hit->tri = t / 3;
                    hit->cat = bestcat;
                    hit->z = z;
                }
                if (outn) {
                    float e1x=b[0]-a[0], e1y=b[1]-a[1], e1z=b[2]-a[2];
                    float e2x=c[0]-a[0], e2y=c[1]-a[1], e2z=c[2]-a[2];
                    float nx=e1y*e2z-e1z*e2y;
                    float ny=e1z*e2x-e1x*e2z;
                    float nz=e1x*e2y-e1y*e2x;
                    float nl=sqrtf(nx*nx+ny*ny+nz*nz);
                    if (nl > 1e-9f) {
                        if (nz < 0) { nx=-nx; ny=-ny; nz=-nz; }
                        outn[0]=nx/nl; outn[1]=ny/nl; outn[2]=nz/nl;
                    }
                }
                if (hit) {
                    float *hn = hit->normal;
                    if (outn) { hn[0]=outn[0]; hn[1]=outn[1]; hn[2]=outn[2]; }
                    else {
                        float e1x=b[0]-a[0], e1y=b[1]-a[1], e1z=b[2]-a[2];
                        float e2x=c[0]-a[0], e2y=c[1]-a[1], e2z=c[2]-a[2];
                        float nx=e1y*e2z-e1z*e2y;
                        float ny=e1z*e2x-e1x*e2z;
                        float nz=e1x*e2y-e1y*e2x;
                        float nl=sqrtf(nx*nx+ny*ny+nz*nz);
                        if (nl > 1e-9f) {
                            if (nz < 0) { nx=-nx; ny=-ny; nz=-nz; }
                            hn[0]=nx/nl; hn[1]=ny/nl; hn[2]=nz/nl;
                        } else { hn[0]=0.0f; hn[1]=0.0f; hn[2]=1.0f; }
                    }
                }
            }
        }
    }
    if (found) *outz = best;
    return found ? bestcat : WSURF_NONE;
}

/* Reuse the normal coverage calculation, restricted to roads. Coplanar
   material slices are one layer; distinct decks cannot repair a stale marker. */
static int wg_unique_road(const N2Scene *scene,float x,float y,float *z) {
    float low=INFINITY,high=-INFINITY;int begin=0,end=scene->count,indexed=0;
    if(scene->meshes==g_grid.meshes && g_grid.start) {
        int cx=(int)((x-g_grid.x0)/GCELL),cy=(int)((y-g_grid.y0)/GCELL);
        if(cx<0 || cy<0 || cx>=g_grid.gw || cy>=g_grid.gh)return 0;
        int cell=cy*g_grid.gw+cx;begin=g_grid.start[cell];end=g_grid.start[cell+1];indexed=1;
    }
    for(int k=begin;k<end;k++) {
        int id=indexed?g_grid.list[k]:k;
        if(scene->meshes[id].cat!=N2_ROAD)continue;
        N2Scene one={scene->meshes+id,1,1};float top,bottom;
        if(!wg_pick(&one,NULL,x,y,N2_GROUND_HIGHEST,&top,NULL,NULL))continue;
        if(!wg_pick(&one,NULL,x,y,-1e6f,&bottom,NULL,NULL))continue;
        low=fminf(low,bottom);high=fmaxf(high,top);
        if(high-low>.25f)return 0;
    }
    if(!isfinite(high))return 0;*z=high;return 1;
}

static int wg_at(const N2Scene *s, float x, float y, float fallback,
                 float *outz, float outn[3], WGroundHit *hit) {
    /* `fallback` is the caller's current Z at every callsite, so it doubles as
       the layer reference: pick the surface nearest it, not the highest deck
       overhead (Phase 73). A sentinel fallback (|z| huge) means "no reference". */
    float refz = (fallback > -2000.0f && fallback < 4000.0f) ? fallback
                                                             : N2_GROUND_HIGHEST;
    *outz = fallback;
    if (outn) { outn[0]=0.0f; outn[1]=0.0f; outn[2]=1.0f; }
    if (hit) { hit->mesh=-1; hit->tri=-1; hit->cat=WSURF_NONE; hit->z=fallback;
               hit->normal[0]=0.0f; hit->normal[1]=0.0f; hit->normal[2]=1.0f; }
    if (s->meshes != g_grid.meshes)                        /* not the loaded world */
        return wg_pick(s, NULL, x, y, refz, outz, outn, hit);
    int cx = (int)((x - g_grid.x0) / GCELL), cy = (int)((y - g_grid.y0) / GCELL);
    if (cx < 0 || cy < 0 || cx >= g_grid.gw || cy >= g_grid.gh) return WSURF_NONE;
    /* borrow the cell's meshes into a scratch scene and reuse the exact scan */
    static N2Mesh scratch[512];
    static int srcmap[512];
    N2Scene sub = { scratch, 0, 512 };
    int c = cy*g_grid.gw + cx;
    for (int k = g_grid.start[c]; k < g_grid.start[c+1] && sub.count < 512; k++) {
        int src = g_grid.list[k];
        if (wg_mesh_far(src, x, y)) continue;
        srcmap[sub.count] = src;
        scratch[sub.count++] = s->meshes[src];
    }
    return wg_pick(&sub, srcmap, x, y, refz, outz, outn, hit);
}

/* Count only the exposed height of a pavement skirt. Follow reachable
   ROAD/TERRAIN support from the body to the contact so grade changes can
   bury the face, while disconnected decks and unsupported bodies keep it. */
static int world_wall_buried(const N2Scene *scene,float x,float y,float z,
                             float fx,float fy,float top) {
    if(scene->meshes!=g_grid.meshes)return 0;
    WGroundHit body;float ground;
    if(wg_at(scene,x,y,z,&ground,NULL,&body)==WSURF_NONE ||
       fabsf(ground-z)>PHYS_RIDE_REACH_UP || body.normal[2]<.7f)return 0;
    /* ponytail: half-metre support samples; sub-sample gaps need surface adjacency. */
    int steps=fmaxf(1,ceilf(hypotf(fx-x,fy-y)/.5f));
    for(int k=1;k<=steps;k++) {
        float t=(float)k/steps;WGroundHit floor;
        if(!world_wheel_support(scene,x+t*(fx-x),y+t*(fy-y),ground,
             PHYS_RIDE_REACH_UP,PHYS_RIDE_REACH_UP,&floor,NULL,NULL) || floor.normal[2]<.7f)return 0;
        ground=floor.z;
    }
    return top-ground<WALL_MIN_FACE_SPAN;
}

/* Reachable ROAD/TERRAIN contact covering (x,y) inside [wz-down,
   wz+up]. Same coverage test and the same grid fast path as wg_pick; only the
   acceptance rule differs, so this cannot select a surface the wheel cannot
   reach. The nearest covering triangle overall is recorded separately in
   *nearest, whether or not it is reachable, so a rejection stays attributable. */
static int wws_pick(const N2Scene *s, const int *srcmap, float x, float y,
                    float wz, float up, float down, WGroundHit *hit,
                    WGroundHit *nearest, float *neard) {
    int bestcat = WSURF_NONE; float bestkey = 1e30f;
    for (int m = 0; m < s->count; m++) {
        int mc = s->meshes[m].cat;
        if (mc != N2_ROAD && mc != N2_TERRAIN) continue;
        const N2Mesh *me = &s->meshes[m];
        if (me->ground_disabled) continue;
        const int *cand = NULL;
        int ncand = wg_tri_cands(srcmap ? srcmap[m] : -1, me, x, y, &cand);
        for (int i = 0, n = ncand < 0 ? me->nidx/3 : ncand; i < n; i++) {
            int t = (ncand < 0 ? i : cand[i]) * 3;
            const float *a = me->verts + me->idx[t]*5;
            const float *b = me->verts + me->idx[t+1]*5;
            const float *c = me->verts + me->idx[t+2]*5;
            if (wg_tri_far(a, b, c, x, y)) continue;
            float d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1]);
            if (d > -1e-9f && d < 1e-9f) continue;
            float u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1])) / d;
            float v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1])) / d;
            float w = 1.0f - u - v;
            if (u < -0.01f || v < -0.01f || w < -0.01f) continue;
            float z = u*a[2] + v*b[2] + w*c[2];
            int cat = (mc == N2_ROAD) ? WSURF_ROAD : WSURF_TERRAIN;
            float dz = z - wz, ad = dz < 0 ? -dz : dz;
            if (ad < *neard) {                       /* remember for diagnostics */
                *neard = ad;
                if (nearest) { nearest->mesh = srcmap ? srcmap[m] : m; nearest->tri = t/3;
                               nearest->cat = cat; nearest->z = z;
                               nearest->normal[0]=0; nearest->normal[1]=0; nearest->normal[2]=1; }
            }
            if (dz > up || dz < -down) continue;     /* candidate, not contact */
            /* Prefer a rising ramp over its overlapping baked floor, only
               inside the actual face and within unchanged upward travel.
               Flat stacked layers and extrapolated mesh seams keep nearest
               contact selection, including the existing landing response. */
            float e1x=b[0]-a[0],e1y=b[1]-a[1],e1z=b[2]-a[2];
            float e2x=c[0]-a[0],e2y=c[1]-a[1],e2z=c[2]-a[2];
            float nx=e1y*e2z-e1z*e2y,ny=e1z*e2x-e1x*e2z,nz=e1x*e2y-e1y*e2x;
            float nl=sqrtf(nx*nx+ny*ny+nz*nz);
            /* Nearly vertical pavement skirts remain walls, never tyre support. */
            if (fabsf(nz)<.30f*nl) continue;
            int ramp = fabsf(nz)>=.30f*nl && fabsf(nx)+fabsf(ny)>fabsf(nz)*.005f;
            float key=dz>0 && ramp && u>=0 && v>=0 && w>=0 ? -dz : ad;
            if (bestcat != WSURF_NONE && key >= bestkey) continue;
            bestcat = cat; bestkey = key;
            if (hit) {
                hit->mesh = srcmap ? srcmap[m] : m; hit->tri = t/3;
                hit->cat = cat; hit->z = z;
                if (nl > 1e-9f) { if (nz < 0) { nx=-nx; ny=-ny; nz=-nz; }
                                  hit->normal[0]=nx/nl; hit->normal[1]=ny/nl; hit->normal[2]=nz/nl; }
                else { hit->normal[0]=0; hit->normal[1]=0; hit->normal[2]=1; }
            }
        }
    }
    return bestcat;
}

int world_ride_gather(const N2Scene *scene,const float pos[3],float heading,
                      const float vel[2],float old_heading,const PhysRideState *ride,
                      PhysRideSupport *support,WGroundHit hit[4],
                      WGroundHit cand[4],int verdict[4]) {
    float co=cosf(heading),sn=sinf(heading);
    float down=ride?phys_ride_reach_down(ride,1.0f/60.0f):PHYS_RIDE_REACH_DOWN;
    float seed_z=pos[2],pitch=0,roll=0;
    if(!ride) {
        /* Placement has no chassis plane yet. Start from a reachable centre
           surface so a long wheelbase on a grade is not queried as level.
           Each wheel must still find real geometry within normal travel. */
        WGroundHit centre;
        if(world_wheel_support(scene,pos[0],pos[1],pos[2],PHYS_RIDE_REACH_UP,
                                down,&centre,NULL,NULL)!=WSURF_NONE &&
           fabsf(centre.normal[2])>1e-6f) {
            float p=-(centre.normal[0]*co+centre.normal[1]*sn)/centre.normal[2];
            float r=(centre.normal[0]*sn-centre.normal[1]*co)/centre.normal[2];
            if(centre.normal[2]>=.30f) {
                seed_z=centre.z;pitch=p;roll=r;
            }
        }
    }
    int count=0;
    support->pitch_limit=support->roll_limit=0;
    for(int k=0;k<4;k++) {
        float ax=support->ax[k],ay=support->ay[k];
        float wz=ride?phys_ride_wheel_z(ride,support,k):seed_z+ax*pitch+ay*roll;
        WGroundHit local;
        WGroundHit *h=hit?&hit[k]:&local;
        support->valid[k]=world_wheel_support(scene,pos[0]+co*ax-sn*ay,
            pos[1]+sn*ax+co*ay,wz,PHYS_RIDE_REACH_UP,down,
            h,cand?&cand[k]:NULL,verdict?&verdict[k]:NULL)!=WSURF_NONE;
        support->z[k]=support->valid[k]?h->z:wz;
        support->vz[k]=support->valid[k]?phys_ride_support_vz(h->normal,vel,
            old_heading,heading,ax,ay,1.0f/60.0f):0;
        if(support->valid[k] && h->normal[2]>=.30f) {
            float p=fabsf((h->normal[0]*co+h->normal[1]*sn)/h->normal[2]);
            float r=fabsf((-h->normal[0]*sn+h->normal[1]*co)/h->normal[2]);
            support->pitch_limit=fmaxf(support->pitch_limit,p);
            support->roll_limit=fmaxf(support->roll_limit,r);
        }
        count+=support->valid[k];
    }
    return count;
}

int world_wheel_support(const N2Scene *s, float x, float y, float wheel_z,
                        float reach_up, float reach_down,
                        WGroundHit *hit, WGroundHit *cand, int *verdict) {
    WGroundHit near; float neard = 1e30f;
    near.mesh=-1; near.tri=-1; near.cat=WSURF_NONE; near.z=wheel_z;
    near.normal[0]=0; near.normal[1]=0; near.normal[2]=1;
    if (hit) { hit->mesh=-1; hit->tri=-1; hit->cat=WSURF_NONE; hit->z=wheel_z;
               hit->normal[0]=0; hit->normal[1]=0; hit->normal[2]=1; }
    int cat;
    if (s->meshes != g_grid.meshes)
        cat = wws_pick(s, NULL, x, y, wheel_z, reach_up, reach_down, hit, &near, &neard);
    else {
        int cx = (int)((x - g_grid.x0) / GCELL), cy = (int)((y - g_grid.y0) / GCELL);
        if (cx < 0 || cy < 0 || cx >= g_grid.gw || cy >= g_grid.gh) {
            if (cand) *cand = near;
            if (verdict) *verdict = WWS_NOCOVER;
            return WSURF_NONE;
        }
        static N2Mesh scratch[512];
        static int srcmap[512];
        N2Scene sub = { scratch, 0, 512 };
        int c = cy*g_grid.gw + cx;
        for (int k = g_grid.start[c]; k < g_grid.start[c+1] && sub.count < 512; k++) {
            int src = g_grid.list[k]; if (wg_mesh_far(src, x, y)) continue;
            srcmap[sub.count] = src; scratch[sub.count++] = s->meshes[src];
        }
        cat = wws_pick(&sub, srcmap, x, y, wheel_z, reach_up, reach_down, hit, &near, &neard);
    }
    if (cand) *cand = near;                  /* attribution, reachable or not */
    if (cat != WSURF_NONE) { if (verdict) *verdict = WWS_CONTACT; return cat; }
    /* No contact: say WHY, and hand the caller the candidate it refused. */
    if (hit && near.mesh >= 0) *hit = near;
    if (verdict) *verdict = near.mesh < 0 ? WWS_NOCOVER
                          : (near.z > wheel_z ? WWS_ABOVE : WWS_BELOW);
    return WSURF_NONE;
}

static void wgs_mesh(const N2Mesh *m, int mi, const float p[3], const float q[3],
                     float *best, WGroundHit *hit) {
    if (m->ground_disabled || (m->cat != N2_ROAD && m->cat != N2_TERRAIN)) return;
    /* Exact early-out: a hit lies on p..q AND inside the triangle, so XY
     * bounds separated by more than float noise can never produce one. */
    float sx0=fminf(p[0],q[0])-1e-3f, sx1=fmaxf(p[0],q[0])+1e-3f;
    float sy0=fminf(p[1],q[1])-1e-3f, sy1=fmaxf(p[1],q[1])+1e-3f;
    for (int t=0; t+2<m->nidx; t+=3) {
        const float *a=m->verts+m->idx[t]*5, *b=m->verts+m->idx[t+1]*5,
                    *c=m->verts+m->idx[t+2]*5;
        if ((a[0]<sx0&&b[0]<sx0&&c[0]<sx0) || (a[0]>sx1&&b[0]>sx1&&c[0]>sx1) ||
            (a[1]<sy0&&b[1]<sy0&&c[1]<sy0) || (a[1]>sy1&&b[1]>sy1&&c[1]>sy1)) continue;
        /* Double intermediates keep centimetre-scale tests stable at city
         * coordinates thousands of metres from the origin. */
        double ex=b[0]-a[0], ey=b[1]-a[1], ez=b[2]-a[2];
        double fx=c[0]-a[0], fy=c[1]-a[1], fz=c[2]-a[2];
        double nx=ey*fz-ez*fy, ny=ez*fx-ex*fz, nz=ex*fy-ey*fx;
        if (fabs(nz)<1e-9) continue;
        if (m->wall_policy && nz*nz<.09*(nx*nx+ny*ny+nz*nz)) continue;
        if (nz<0) {nx=-nx;ny=-ny;nz=-nz;}
        double d0=(nx*(p[0]-a[0])+ny*(p[1]-a[1])+nz*(p[2]-a[2]))/nz;
        double d1=(nx*(q[0]-a[0])+ny*(q[1]-a[1])+nz*(q[2]-a[2]))/nz;
        if (d0<0 || d1>=0) continue;
        double f=d0/(d0-d1);
        if (f>=*best) continue;
        double x=p[0]+(q[0]-p[0])*f, y=p[1]+(q[1]-p[1])*f;
        double det=ex*fy-ey*fx;
        double u=((x-a[0])*fy-(y-a[1])*fx)/det;
        double v=(ex*(y-a[1])-ey*(x-a[0]))/det;
        if (u<0 || v<0 || u+v>1) continue;
        *best=(float)f;
        if (hit) {
            double len=sqrt(nx*nx+ny*ny+nz*nz);
            hit->mesh=mi;hit->tri=t/3;
            hit->cat=m->cat==N2_ROAD?WSURF_ROAD:WSURF_TERRAIN;
            hit->z=(float)(p[2]+(q[2]-p[2])*f);
            hit->normal[0]=(float)(nx/len);hit->normal[1]=(float)(ny/len);
            hit->normal[2]=(float)(nz/len);
        }
    }
}

float world_ground_sweep(const N2Scene *s, const float from[3],
                         const float to[3], WGroundHit *hit) {
    float best=1;
    if (hit) { memset(hit,0,sizeof *hit);hit->mesh=hit->tri=-1; }
    if (!s || !s->meshes) return best;
    if (s->meshes!=g_grid.meshes) {
        for(int i=0;i<s->count;i++)wgs_mesh(&s->meshes[i],i,from,to,&best,hit);
    } else {
        int x0=(int)floorf((fminf(from[0],to[0])-g_grid.x0)/GCELL);
        int x1=(int)floorf((fmaxf(from[0],to[0])-g_grid.x0)/GCELL);
        int y0=(int)floorf((fminf(from[1],to[1])-g_grid.y0)/GCELL);
        int y1=(int)floorf((fmaxf(from[1],to[1])-g_grid.y0)/GCELL);
        if(x0<0)x0=0;if(y0<0)y0=0;
        if(x1>=g_grid.gw)x1=g_grid.gw-1;if(y1>=g_grid.gh)y1=g_grid.gh-1;
        /* Traverse all source indices, without a capped scratch scene. */
        for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++) {
            int cell=y*g_grid.gw+x;
            for(int k=g_grid.start[cell];k<g_grid.start[cell+1];k++) {
                int i=g_grid.list[k];wgs_mesh(&s->meshes[i],i,from,to,&best,hit);
            }
        }
    }
    return best;
}

/* Finite triangle distance: plane-only queries would also block doorways. */
static float camera_tri_distance(const float p[3],const float *a,const float *b,
                                 const float *c) {
    float ab[3],ac[3],n[3];
    for(int k=0;k<3;k++){ab[k]=b[k]-a[k];ac[k]=c[k]-a[k];}
    n[0]=ab[1]*ac[2]-ab[2]*ac[1];n[1]=ab[2]*ac[0]-ab[0]*ac[2];
    n[2]=ab[0]*ac[1]-ab[1]*ac[0];
    float nn=0,d=0;for(int k=0;k<3;k++){nn+=n[k]*n[k];d+=(p[k]-a[k])*n[k];}
    if(nn<1e-16f)return INFINITY;
    const float *v[3]={a,b,c};int inside=1;float best=INFINITY;
    for(int e=0;e<3;e++) {
        const float *u=v[e],*w=v[(e+1)%3];float edge[3],q[3],ee=0,t=0;
        for(int k=0;k<3;k++){edge[k]=w[k]-u[k];q[k]=p[k]-u[k];ee+=edge[k]*edge[k];t+=q[k]*edge[k];}
        float side=(edge[1]*q[2]-edge[2]*q[1])*n[0]+
                   (edge[2]*q[0]-edge[0]*q[2])*n[1]+
                   (edge[0]*q[1]-edge[1]*q[0])*n[2];
        if(side<0)inside=0;
        t=ee>0?fmaxf(0,fminf(1,t/ee)):0;float dd=0;
        for(int k=0;k<3;k++){float x=q[k]-t*edge[k];dd+=x*x;}
        best=fminf(best,dd);
    }
    return sqrtf(inside?d*d/nn:best);
}

float world_camera_clip(const N2Scene *s,const float (*bounds)[4],
                         const float anchor[3],float eye[3],float radius) {
    float delta[3],length=0,best=1;
    for(int k=0;k<3;k++){delta[k]=eye[k]-anchor[k];length+=delta[k]*delta[k];}
    length=sqrtf(length);
    if(!s || length<1e-5f || radius<=0)return 1;
    /* ponytail: reuse resident XY bounds; add a spatial index only if measured
       camera-query cost warrants one. No separate collision mesh ownership. */
    for(int mi=0;mi<s->count;mi++) {
        const N2Mesh*m=&s->meshes[mi];
        if(m->cat==N2_SKY || m->cat==N2_GLOW || n2_world_effect_only(m))continue;
        /* Visible structures remain camera-solid when BUN replaces body walls. */
        int visible=m->cat!=N2_COLLISION && (m->cat==N2_ROAD || m->cat==N2_TERRAIN ||
            m->scen==N2_SC_BUILDING || m->scen==N2_SC_WALL || m->scen==N2_SC_STRUCT);
        if(bounds && (fmaxf(anchor[0],eye[0])+radius<bounds[mi][0] ||
           fminf(anchor[0],eye[0])-radius>bounds[mi][2] ||
           fmaxf(anchor[1],eye[1])+radius<bounds[mi][1] ||
           fminf(anchor[1],eye[1])-radius>bounds[mi][3]))continue;
        for(int pass=0;pass<2;pass++) {
          const float *verts=pass?m->wall_verts:m->verts;
          const uint16_t *idx=pass?m->wall_idx:m->idx;
          int count=pass?m->wall_nidx:m->nidx;
          if (!verts || !idx || (pass && m->wall_policy==1) ||
              (!pass && m->wall_policy && !visible)) continue;
          for(int ti=0;ti+2<count;ti+=3) {
            const float*a=verts+5*idx[ti],*b=verts+5*idx[ti+1],*c=verts+5*idx[ti+2];
            int outside=0;
            for(int k=0;k<3;k++)
                if(fmaxf(anchor[k],eye[k])+radius<fminf(a[k],fminf(b[k],c[k])) ||
                   fminf(anchor[k],eye[k])-radius>fmaxf(a[k],fmaxf(b[k],c[k])))outside=1;
            if(outside)continue;
            float t=0;
            /* Distance is 1-Lipschitz: clearance steps cannot tunnel through
               faces, edges or corners, regardless of triangle winding. */
            for(int it=0;it<64 && t<best;it++) {
                float p[3];for(int k=0;k<3;k++)p[k]=anchor[k]+delta[k]*t;
                float gap=camera_tri_distance(p,a,b,c)-radius;
                if(gap<=.0001f){best=t;break;}
                t+=gap/length;
                if(it==63 && t<best)best=t; /* conservative grazing contact */
            }
          }
        }
    }
    for(int k=0;k<3;k++)eye[k]=anchor[k]+delta[k]*best;
    return best;
}

int world_ground_at(const N2Scene *s, float x, float y, float fallback, float *outz) {
    return wg_at(s, x, y, fallback, outz, NULL, NULL);
}

int world_ground_below(const N2Scene *s, float x, float y, float z) {
    /* the scan takes the surface nearest the height asked for, so ask from well under the car */
    float ground;
    return (wg_at(s, x, y, z, &ground, NULL, NULL) != WSURF_NONE && ground <= z + 1) ||
           (wg_at(s, x, y, z - 20, &ground, NULL, NULL) != WSURF_NONE && ground <= z + 1);
}
int world_ground_pose(const N2Scene *s, float x, float y, float fallback,
                      float *outz, float outn[3]) {
    return wg_at(s, x, y, fallback, outz, outn, NULL);
}

int world_ground_hit(const N2Scene *s, float x, float y, float fallback,
                     WGroundHit *hit) {
    float z = fallback, n[3] = {0,0,1};
    return wg_at(s, x, y, fallback, &z, n, hit);
}

int world_ground_patch_normal(const N2Scene *s, float x, float y, float heading,
                              float front, float rear, float halftrack,
                              const WGroundHit *centre, float outn[3]) {
    if (!s || !centre || centre->cat == WSURF_NONE || front <= 0.05f ||
        rear >= -0.05f || halftrack <= 0.05f) return 0;
    float fx=cosf(heading), fy=sinf(heading), lx=-fy, ly=fx;
    float px[4]={x+fx*front, x+fx*rear, x+lx*halftrack, x-lx*halftrack};
    float py[4]={y+fy*front, y+fy*rear, y+ly*halftrack, y-ly*halftrack};
    float dist[4]={front,-rear,halftrack,halftrack};
    WGroundHit h[4];
    float maxslope = centre->cat == WSURF_ROAD ? 0.55f : 0.85f;
    for (int i=0;i<4;i++) {
        int cat=world_ground_hit(s,px[i],py[i],centre->z,&h[i]);
        if (cat != centre->cat) return 0;
        if (fabsf(h[i].z-centre->z) > 0.20f+dist[i]*maxslope) return 0;
    }
    float span=front-rear;
    float zlong=(h[0].z*(-rear)+h[1].z*front)/span;
    float zlat=0.5f*(h[2].z+h[3].z);
    float centre_tol=centre->cat == WSURF_ROAD ? 0.35f : 0.75f;
    if (fabsf(zlong-centre->z)>centre_tol || fabsf(zlat-centre->z)>centre_tol ||
        fabsf(zlong-zlat)>centre_tol) return 0;
    float along=(h[0].z-h[1].z)/span;
    float across=(h[2].z-h[3].z)/(2.0f*halftrack);
    outn[0]=-along*fx-across*lx;
    outn[1]=-along*fy-across*ly;
    outn[2]=1.0f;
    float len=sqrtf(outn[0]*outn[0]+outn[1]*outn[1]+1.0f);
    outn[0]/=len; outn[1]/=len; outn[2]/=len;
    return 1;
}

float world_ground_z(const N2Scene *s, float x, float y, float fallback) {
    float z = fallback;
    world_ground_at(s, x, y, fallback, &z);
    return z;
}

void world_ground_selftest(void) {
    /* Two stacked decks with different normals: reference Z must select one
       triangle and return that SAME triangle's height and orientation. */
    float lower_v[15]={0,0,0,0,0, 2,0,0,0,0, 0,2,0,0,0};
    float upper_v[15]={0,0,10,0,0, 2,0,11,0,0, 0,2,10,0,0};
    uint16_t tri[3]={0,1,2};
    N2Mesh m[2]; memset(m,0,sizeof m);
    m[0].verts=lower_v; m[0].nverts=3; m[0].idx=tri; m[0].nidx=3; m[0].cat=N2_ROAD;
    m[1].verts=upper_v; m[1].nverts=3; m[1].idx=tri; m[1].nidx=3; m[1].cat=N2_ROAD;
    N2Scene s={m,2,2}; float z=0,n[3]; WGroundHit hit;
    assert(world_ground_pose(&s,0.25f,0.25f,0.0f,&z,n)==WSURF_ROAD);
    assert(fabsf(z)<1e-6f && fabsf(n[2]-1.0f)<1e-6f);
    assert(world_ground_pose(&s,0.25f,0.25f,10.0f,&z,n)==WSURF_ROAD);
    assert(world_ground_hit(&s,0.25f,0.25f,10.0f,&hit)==WSURF_ROAD);
    assert(hit.mesh==1 && hit.tri==0 && fabsf(hit.z-z)<1e-6f);
    assert(fabsf(hit.normal[0]-n[0])<1e-6f &&
           fabsf(hit.normal[1]-n[1])<1e-6f &&
           fabsf(hit.normal[2]-n[2])<1e-6f);
    assert(z>10.0f && z<11.0f && n[0]<-0.4f && n[2]>0.8f);

    /* A noisy centre-triangle normal must not pitch the entire chassis when
       the footprint itself lies on one coherent shallow road plane. */
    { float pv[20]={-5,-5,-0.5f,0,0, 5,-5,0.5f,0,0,
                     5, 5, 0.5f,0,0, -5,5,-0.5f,0,0};
      uint16_t pi[6]={0,1,2,0,2,3};
      N2Mesh pm; memset(&pm,0,sizeof pm);
      pm.verts=pv; pm.nverts=4; pm.idx=pi; pm.nidx=6; pm.cat=N2_ROAD;
      N2Scene ps={&pm,1,1};
      WGroundHit centre={0,0,WSURF_ROAD,0.0f,{0.6f,0.0f,0.8f}};
      float pn[3]={0,0,1};
      assert(world_ground_patch_normal(&ps,0,0,0,1.2f,-1.2f,0.7f,
                                       &centre,pn));
      assert(fabsf(pn[0]+0.0995037f)<1e-4f && fabsf(pn[1])<1e-5f &&
             fabsf(pn[2]-0.995037f)<1e-4f);
    }
}

/* Guardrail/fence collision (Phase 58). Rails are NOT separate meshes with a
   boundary flag -- they are near-vertical triangles baked into large ROAD/
   TERRAIN meshes (measured: 6 of 109 tris in one road chunk). So collide them
   per-triangle: in the car's grid cell, any ground-mesh triangle whose face is
   near-vertical (|Nz|<0.30 -- steep enough to be a wall, not the drivable ~10
   deg tarmac whose Nz~0.98) is a rail. Treat its XY projection as a segment and
   push the car circle (radius r) back out along the horizontal face normal if
   it crosses, while the car's Z sits within the rail's height span. Returns 1
   if it pushed. */
static float seg_d2(float px,float py,float ax,float ay,float bx,float by,float *ox,float *oy){
    float dx=bx-ax, dy=by-ay, L2=dx*dx+dy*dy;
    float t = L2>1e-9f ? ((px-ax)*dx+(py-ay)*dy)/L2 : 0.0f;
    if (t<0) t=0; else if (t>1) t=1;
    *ox=ax+t*dx; *oy=ay+t*dy;
    float ex=px-*ox, ey=py-*oy; return ex*ex+ey*ey;
}
/* M113 census: every triangle that PASSES world_wall_push's near-vertical and
 * height tests -- the candidate rail population the car actually met -- bucketed
 * by source category and by the triangle's own Z span. Diagnostic; it never
 * influences the push. Enabled by world_rail_census. */
/* Measured barrier-face height band. Above (M113): genuine rails 1.778-1.833 m,
 * false hillside faces 3.389 m and up. Below (M119): the drag surface's own mesh
 * seams are 0.097-0.425 m -- 96840 such candidates on one sprint run, all under
 * half a metre, none of them a barrier. A rail is a knee-high-or-taller wall, so
 * take the empty band between 0.425 and 1.778 m. */
#define WALL_RAIL_MIN_H 0.75f
#define WALL_RAIL_MAX_H 2.5f
int  world_rail_census = 0;
long world_rc_cand[2][8];      /* [0]=ROAD [1]=TERRAIN, by Z-span bucket */
long world_rc_push[2][8];      /* same, restricted to triangles that pushed */
float world_rc_min[2] = { 1e30f, 1e30f }, world_rc_max[2] = { -1e30f, -1e30f };
static int wrc_bucket(float zs) {
    if (zs < 0.5f) return 0; if (zs < 1.0f) return 1; if (zs < 1.5f) return 2;
    if (zs < 2.0f) return 3;  if (zs < 3.0f) return 4; if (zs < 5.0f) return 5;
    if (zs < 10.0f) return 6; return 7;
}

int world_wall_push(const N2Scene *s, float *pos, float r, WRailHit *hit) {
    if (s->meshes != g_grid.meshes) return 0;
    int cx = (int)((pos[0]-g_grid.x0)/GCELL), cy = (int)((pos[1]-g_grid.y0)/GCELL);
    if (cx < 0 || cy < 0 || cx >= g_grid.gw || cy >= g_grid.gh) return 0;
    int c = cy*g_grid.gw + cx, pushed = 0;
    for (int k = g_grid.start[c]; k < g_grid.start[c+1]; k++) {
        const N2Mesh *m = &s->meshes[g_grid.list[k]];
        if (m->wall_policy) continue;
        for (int t = 0; t+2 < m->nidx; t += 3) {
            const float *a=m->verts+m->idx[t]*5, *b=m->verts+m->idx[t+1]*5, *cc=m->verts+m->idx[t+2]*5;
            float e1x=b[0]-a[0],e1y=b[1]-a[1],e1z=b[2]-a[2], e2x=cc[0]-a[0],e2y=cc[1]-a[1],e2z=cc[2]-a[2];
            float nx=e1y*e2z-e1z*e2y, ny=e1z*e2x-e1x*e2z, nz=e1x*e2y-e1y*e2x;
            float L=sqrtf(nx*nx+ny*ny+nz*nz); if (L<1e-6f) continue;
            if (fabsf(nz/L) >= 0.30f) continue;                 /* not a wall face */
            float zlo=a[2],zhi=a[2];                            /* rail height span */
            if(b[2]<zlo)zlo=b[2]; if(cc[2]<zlo)zlo=cc[2]; if(b[2]>zhi)zhi=b[2]; if(cc[2]>zhi)zhi=cc[2];
            if (pos[2] < zlo-0.5f || pos[2] > zhi+0.5f) continue;   /* car not at rail height */
            /* A rail is a LOW barrier. |nz| alone also selects hillsides: the
               L4RA route's near-vertical faces are 3.389-44.343 m tall and one
               9.4 m slope pushed the car 36 times, while every genuine road-side
               barrier met on L4RB measured 1.778-1.833 m. Nothing lies between
               those ranges across ~16000 candidate triangles, so cap the face
               height; the geometry decides, not the mesh's category. Taller
               vertical faces are buildings or terrain, which collide_walls and
               the ground query already own. */
            if (world_rail_census) {   /* population BEFORE the height cap */
                int ci = (m->cat == N2_ROAD) ? 0 : 1;
                float zs = zhi - zlo;
                world_rc_cand[ci][wrc_bucket(zs)]++;
                if (zs < world_rc_min[ci]) world_rc_min[ci] = zs;
                if (zs > world_rc_max[ci]) world_rc_max[ci] = zs;
            }
            if (zhi - zlo > WALL_RAIL_MAX_H) continue;
            /* ...and a face too SHORT to be a barrier is a seam in the surface:
               nz says vertical, but a 10 cm sliver in the drag strip pushed the
               car 1464 times on one sprint (TRN_RDP_DRAG1_01_CHOP_B1_R2 tri 40,
               nz 0.000, Z 2.12..2.22). Geometry only -- no names, no categories. */
            if (zhi - zlo < WALL_RAIL_MIN_H) continue;
            if (phys_wall_face_height(a,b,cc) < WALL_RAIL_MIN_H) continue;
            /* nearest point on the tri's longest XY edge (its footprint line) */
            float ox,oy, best=1e30f, bx=0,by=0;
            float d0=seg_d2(pos[0],pos[1],a[0],a[1],b[0],b[1],&ox,&oy); if(d0<best){best=d0;bx=ox;by=oy;}
            float d1=seg_d2(pos[0],pos[1],b[0],b[1],cc[0],cc[1],&ox,&oy); if(d1<best){best=d1;bx=ox;by=oy;}
            float d2=seg_d2(pos[0],pos[1],cc[0],cc[1],a[0],a[1],&ox,&oy); if(d2<best){best=d2;bx=ox;by=oy;}
            if (world_rail_census && best < r*r)
                world_rc_push[(m->cat == N2_ROAD) ? 0 : 1][wrc_bucket(zhi - zlo)]++;
            if (best >= r*r) continue;
            if (hit && !pushed) { hit->mesh = g_grid.list[k]; hit->tri = t/3;
                                  hit->nz = nz/L; hit->zlo = zlo; hit->zhi = zhi;
                                  hit->edged = sqrtf(best); }
            float hx=pos[0]-bx, hy=pos[1]-by;
            float hl = sqrtf(hx*hx+hy*hy); if (hl<1e-6f){ hx=nx; hy=ny; hl=sqrtf(hx*hx+hy*hy); if(hl<1e-6f)continue; }
            pos[0] = bx + hx/hl*r; pos[1] = by + hy/hl*r;        /* shove back to r */
            pushed = 1;
        }
    }
    return pushed;
}

int world_body_wall_push(const N2Scene *s,float *pos,float vel[2],float heading,
                         const float bb[6],float z0,float z1,WRailHit *hit) {
    if (s->meshes != g_grid.meshes) return 0;
    /* A body can touch a wall in the next cell while its centre is still in
       this one. Query its whole footprint, including long traffic vehicles. */
    float reach=bb?hypotf(fmaxf(fabsf(bb[0]),fabsf(bb[3])),
                         fmaxf(fabsf(bb[1]),fabsf(bb[4]))):1.3f;
    if(!isfinite(reach) || reach<=0)reach=1.3f;
    int x0=(int)floorf((pos[0]-reach-g_grid.x0)/GCELL),x1=(int)floorf((pos[0]+reach-g_grid.x0)/GCELL);
    int y0=(int)floorf((pos[1]-reach-g_grid.y0)/GCELL),y1=(int)floorf((pos[1]+reach-g_grid.y0)/GCELL);
    x0=x0<0?0:x0;y0=y0<0?0:y0;
    x1=x1>=g_grid.gw?g_grid.gw-1:x1;y1=y1>=g_grid.gh?g_grid.gh-1:y1;
    int pushed=0;
    for(int cy=y0;cy<=y1;cy++)for(int cx=x0;cx<=x1;cx++)
    for(int k=g_grid.start[cy*g_grid.gw+cx];k<g_grid.start[cy*g_grid.gw+cx+1];k++) {
        int mi=g_grid.list[k];PhysWallContact c;
        /* Terrain also contains tall retaining walls. The narrow phase clips
           to actual body height and rejects thin sloping curbs; the legacy
           rail census's height ceiling must not remove these solid faces. */
        if(!collide_body_mesh_wall(pos,vel,heading,bb,z0,z1,s,mi,
                                   WALL_MIN_FACE_SPAN,INFINITY,&c))continue;
        if(hit&&!pushed) {
            const N2Mesh *m=&s->meshes[mi];int q=c.tri*3;
            const float *verts=m->wall_verts?m->wall_verts:m->verts;
            const uint16_t *idx=m->wall_verts?m->wall_idx:m->idx;
            const float *a=verts+idx[q]*5,*b=verts+idx[q+1]*5,*d=verts+idx[q+2]*5;
            float e1x=b[0]-a[0],e1y=b[1]-a[1],e1z=b[2]-a[2];
            float e2x=d[0]-a[0],e2y=d[1]-a[1],e2z=d[2]-a[2];
            float nx=e1y*e2z-e1z*e2y,ny=e1z*e2x-e1x*e2z,nz=e1x*e2y-e1y*e2x;
            float len=sqrtf(nx*nx+ny*ny+nz*nz);
            hit->mesh=mi;hit->tri=c.tri;hit->nz=len>1e-9f?nz/len:0;
            hit->zlo=fminf(a[2],fminf(b[2],d[2]));
            hit->zhi=fmaxf(a[2],fmaxf(b[2],d[2]));hit->edged=c.dist;
        }
        pushed=1;
    }
    return pushed;
}

int world_body_walls_move(const N2Scene *s,const float old[3],float pos[3],
        float vel[2],float heading,const float bb[6],float z0,float z1,float dz,
        const float obst[][4],const float obz[][2],int nobst,const int *src,
        PhysWallContact *contacts,int max_contacts,WRailHit *rail,int *rail_count) {
    float dx=pos[0]-old[0],dy=pos[1]-old[1];
    int steps=(int)ceilf(hypotf(dx,dy)/.25f),walls=0,rails=0;
    if(steps<1)steps=1;
    dx/=steps;dy/=steps;pos[0]=old[0];pos[1]=old[1];
    for(int k=0;k<steps;k++) {
        pos[0]+=dx;pos[1]+=dy;
        float a=dz*k/steps,b=dz*(k+1)/steps;
        float lo=z0+fminf(a,b),hi=z1+fmaxf(a,b);
        float before[2]={vel[0],vel[1]};
        if(obst && src)walls+=collide_body_walls(pos,vel,heading,bb,obst,obz,nobst,
            lo,hi,s,src,contacts && walls<max_contacts?contacts+walls:NULL,
            walls<max_contacts?max_contacts-walls:0);
        WRailHit hit={.mesh=-1};
        if(world_body_wall_push(s,pos,vel,heading,bb,lo,hi,rail?&hit:NULL)) {
            if(rail && !rails)*rail=hit;
            rails++;
        }
        /* Subsequent substeps advance along the contacted face, never resume
           the original into-wall displacement after a collision correction. */
        float nx=vel[0]-before[0],ny=vel[1]-before[1],nn=nx*nx+ny*ny;
        float inward=dx*nx+dy*ny;
        if(nn>1e-12f && inward<0){dx-=inward*nx/nn;dy-=inward*ny/nn;}
    }
    if(rail_count)*rail_count=rails;
    return walls;
}

int world_wall_clear_at(const N2Scene *s, float x, float y, float z, float r) {
    float probe[3]={x,y,z},vel[2]={0},bb[6]={-r,-r,0,r,r,1};
    return !world_body_wall_push(s,probe,vel,0,bb,z-.5f,z+.5f,NULL);
}
