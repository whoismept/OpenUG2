#include "data_path.h"
/* nfsu2.h — single-header loader for NFSU2 track assets.
 * Ports the reverse-engineered .BUN chunk format + DXT1 texture decode to C.
 * Public domain, stdlib only. See README for the format notes.
 */
#ifndef NFSU2_H
#define NFSU2_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <ctype.h>
#include "asset_chunks.h"

/* One drawable submesh: interleaved [px,py,pz,u,v] verts + u16 triangle list. */
enum { N2_ROAD = 0, N2_TERRAIN = 1, N2_OTHER = 2, N2_SKY = 3, N2_GLOW = 4,
       N2_COLLISION = 5, /* local invisible authored wall; never a draw mesh */
       /* car mesh classes, from material name */
       N2_CAR_BODY = 10, N2_CAR_GLASS = 11, N2_CAR_LIGHT = 12,
       N2_CAR_TIRE = 13, N2_CAR_MISC = 14, N2_CAR_BRAKELIGHT = 15, N2_CAR_MECH = 16,
       N2_CAR_INTERIOR = 17 };

/* Placement belongs to the source part, independently of each slice's material. */
enum { N2_MOUNT_BODY = 0, N2_MOUNT_WHEEL, N2_MOUNT_FRONT_BRAKE, N2_MOUNT_REAR_BRAKE };

enum { N2_SKY_SUNRISE = 0, N2_SKY_SUNSET = 1, N2_SKY_NIGHT = 2 };
#define N2_TEX_SFX_FLARE_GLOWA 0x17e5ebd2u
#define N2_TEX_SFX_LIGHT_BEAMA 0x2e95ce7cu

/* The shipped SKYDOME object is authored with the sunrise pair. Retail also
 * ships matching sunset/night dome+cap pairs in LOC4; choosing a profile
 * changes only those two structurally proven source keys. */
static int n2_sky_profile_parse(const char *name) {
    if (!name) return -1;
    if (!strcmp(name, "sunrise")) return N2_SKY_SUNRISE;
    if (!strcmp(name, "sunset"))  return N2_SKY_SUNSET;
    if (!strcmp(name, "night"))   return N2_SKY_NIGHT;
    return -1;
}
static uint32_t n2_sky_remap_key(int profile, uint32_t source_key) {
    static const uint32_t dome[] = {0x2414a01eu, 0x27f186b7u, 0x8a9a05cfu};
    static const uint32_t cap[]  = {0x5fb8bcd1u, 0x3e6947eau, 0xb0eb9302u};
    if (profile < N2_SKY_SUNRISE || profile > N2_SKY_NIGHT) return source_key;
    if (source_key == dome[N2_SKY_SUNRISE]) return dome[profile];
    if (source_key == cap[N2_SKY_SUNRISE])  return cap[profile];
    return source_key;
}
typedef struct {
    float   *verts;   /* nverts*5 floats: pos.xyz, uv; when authored_normals is set,
                         followed by nverts*3 normal floats in the same allocation. */
    unsigned char authored_normals;
    unsigned char *vcol; /* 4 bytes/vertex: RGBA prelight from the source stream
                            (world meshes, 24B stride, colour @ off 12). NULL for
                            car meshes and any stream without it. */
    int      nverts;
    uint16_t *idx;
    int      nidx;
    int      cat;     /* N2_ROAD / N2_TERRAIN / N2_OTHER, from material name */
    uint32_t texkey;  /* car meshes: bound TPK diffuse key (0x134012), 0 if none */
    unsigned char mat_exact; /* world meshes: texkey belongs to this exact
                                0x134B02 range, or to a true single-slot object.
                                Zero marks a conservative whole-object fallback:
                                its texture may draw, but never make unrelated
                                geometry cutout/blended/additive. */
    unsigned char draw_mode; /* Optional wheel draw override. Parser callers use
                               zero, retaining the draw caller's texture mode. */
    int      trim;    /* car BODY meshes only: 1 = plastic bumper/skirt (verified
                          real per-part name tokens, e.g. GOLF_KIT00_FRONT_BUMPER_A),
                          duller/broader specular than the metallic paint panels */
    uint32_t namekey; /* car meshes: hash of the part name with any trailing
                          _A.._D LOD suffix stripped, so every tier of one part
                          shares a key. 0 = unnamed. Drives n2_car_dedupe_lod. */
    int      vkind;   /* car meshes: 0 = no variant token, 1 = KITnn, 2 = STYLEnn */
    int      vnum;    /* the nn of that token */
    uint32_t famkey;  /* namekey with the variant token ALSO removed, so
                          KIT00_FRONT_BUMPER and KIT05_FRONT_BUMPER — the stock
                          part and its aftermarket replacement — collide. Drives
                          the kit override in n2_car_apply_config. */
    unsigned char scen; /* track meshes: N2_SC_* semantic class from the asset
                           name in this object's own 0x134011 chunk */
    char sname[32];     /* track meshes: that asset name (e.g. XO_StreetLightC_1a_00) */
    unsigned char vrepair; /* 1 = this mesh kept its good geometry after corrupt
                              source vertices were excluded (M133) */
    char aname[28];        /* instance asset name (27 chars + terminator) */
    unsigned char inst;    /* mesh was placed from an instance matrix */
    /* car meshes only (M135): a stable id shared by every GPU slice emitted
       from ONE 0x80134010 object occurrence, whether or not that object was
       split into several meshes by n2_walk_car. Distinct from namekey, which
       groups the SAME part across LOD tiers/instances (so different tierid,
       matching namekey) -- tierid is what lets n2_car_dedupe_lod score and
       keep/drop one whole tier's slice set atomically instead of resolving
       each split slice independently. 0 = not a car mesh / not tier-tracked. */
    uint32_t tierid;
    uint32_t car_material; /* trusted 0x134013 hash; 0 for absent/mixed/invalid data */
    long car_source; /* payload offset of the owning car object, for its attachments */
    unsigned char car_mount; /* N2_MOUNT_*; shared by every slice of a car part */
    float wheel_face, wheel_brake; /* prepared wheel offsets from its centre */
    unsigned char car_part; /* independent modification slot + 1, or zero */
    unsigned char car_under; /* hood underside, retained beneath replacement skins */
    unsigned char car_door;  /* 1 left, 2 right: a door, its inner panel or the mirror on it (not the sill) */
    /* Optional gameplay boundary derived after world placement. Rendering and
       ground queries retain the original mesh. Owned by this scene member. */
    float *wall_verts;
    uint16_t *wall_idx;
    int wall_nverts, wall_nidx;
    uint32_t world_model_key; /* source model identity, independent of truncated names */
    uint32_t world_base_model_key; /* first authored LOD key, even if its model is missing */
    unsigned char wall_policy; /* 0 original, 1 removed, 2 replacement only */
    unsigned char ground_disabled; /* non-driving surface; retain its draw category */
    float wall_height; /* model-wide replacement height; zero for exact local edits */
    /* Source-marked knockdown panel; all material slices share the placement id. */
    uint64_t placement_id; /* All world placement slices, including fixed scenery. */
    uint64_t prop_id;
    float prop_angle;
    float prop_offset[3]; /* Applied debris translation, relative to the source placement. */
    unsigned prop_revision;
    unsigned char prop_broken;
} N2Mesh;

/* Which door a car part belongs to, from its name: DOOR_LEFT, DOOR_PANEL_LEFT and LEFT_SIDE_MIRROR
   swing with the left door (likewise right); DOOR_SILL stays on the body. */
static unsigned char n2_car_door_of(const char *part) {
    if (!part || strstr(part, "_DOOR_SILL")) return 0;
    if (strstr(part, "_DOOR_LEFT") || strstr(part, "_DOOR_PANEL_LEFT") || strstr(part, "_LEFT_SIDE_MIRROR")) return 1;
    if (strstr(part, "_DOOR_RIGHT") || strstr(part, "_DOOR_PANEL_RIGHT") || strstr(part, "_RIGHT_SIDE_MIRROR")) return 2;
    return 0;
}
static int n2_world_body_disabled(const N2Mesh *m) {
    return m->wall_policy == 1 || (m->wall_policy == 2 && !m->wall_verts);
}
static uint64_t n2_world_source_id(const N2Mesh *m) {
    if (m->placement_id) return m->placement_id;
    uint64_t h = UINT64_C(1469598103934665603);
    const void *data[] = {m->sname, &m->texkey, m->verts, m->idx};
    size_t sizes[] = {sizeof m->sname, sizeof m->texkey,
        (size_t)m->nverts * 5 * sizeof(float), (size_t)m->nidx * sizeof(uint16_t)};
    for (int k = 0; k < 4; k++) {
        const unsigned char *p = (const unsigned char *)data[k];
        for (size_t n = 0; n < sizes[k]; n++) { h ^= p[n]; h *= UINT64_C(1099511628211); }
    }
    return h ? h : 1;
}

#include "car_config.h"
#include "race.h"

/* KIT00 supplies the base car; KITnn and independent STYLEnn choices replace
 * selected families. N2CarConfig lives in car_config.h so ImGui can share it.
 * Separate spoiler/exhaust/scoop libraries are assembled by car_mod.h after
 * this parser selects the car-local parts. */

typedef struct {
    N2Mesh *meshes;
    int     count, cap;
} N2Scene;

/* Total order for exact mesh payload identity. World dedup first groups by
 * world-space bbox, then uses this to distinguish different material slices
 * that share one source vertex pool and happen to have equal counts. */
static int n2_mesh_content_cmp(const N2Mesh *a, const N2Mesh *b) {
    /* Coincident placements with different impact ownership are not duplicates. */
    if (a->prop_id != b->prop_id) return a->prop_id < b->prop_id ? -1 : 1;
    if (a->texkey != b->texkey) return a->texkey < b->texkey ? -1 : 1;
    if (a->nidx != b->nidx) return a->nidx < b->nidx ? -1 : 1;
    if (a->nverts != b->nverts) return a->nverts < b->nverts ? -1 : 1;
    if (a->mat_exact != b->mat_exact) return a->mat_exact < b->mat_exact ? -1 : 1;
    if (!!a->idx != !!b->idx) return a->idx ? 1 : -1;
    if (!!a->verts != !!b->verts) return a->verts ? 1 : -1;
    if (!!a->vcol != !!b->vcol) return a->vcol ? 1 : -1;
    int c = 0;
    if (a->idx && a->nidx > 0)
        c = memcmp(a->idx, b->idx, (size_t)a->nidx * sizeof *a->idx);
    if (!c && a->verts && a->nverts > 0)
        c = memcmp(a->verts, b->verts,
                   (size_t)a->nverts * 5 * sizeof *a->verts);
    if (!c && a->vcol && a->nverts > 0)
        c = memcmp(a->vcol, b->vcol, (size_t)a->nverts * 4);
    return c < 0 ? -1 : c > 0 ? 1 : 0;
}

static int n2_mesh_same_content(const N2Mesh *a, const N2Mesh *b) {
    return a && b && n2_mesh_content_cmp(a, b) == 0;
}

/* Decoded RGB texture (3 bytes/pixel, top-left origin).
 *
 * ALPHA. `alpha` is a separate w*h plane, non-NULL only when the source
 * actually carries transparency AND that transparency says something -- a plane
 * that is 255 everywhere is freed, so an opaque asset uploads as GL_RGB and
 * renders exactly as it did before alpha was decoded at all. Sources, all of
 * them world as well as car:
 *   P8    palette entries are BGRA; channel 3 is the alpha.
 *   DXT1  one-bit transparency, and ONLY in the c0 <= c1 block mode, where
 *         palette index 3 means transparent. The c0 > c1 mode is fully opaque.
 *   DXT3  the block's 4-bit explicit alpha plane.
 *   DXT5  not produced by these assets; no decoder path exists.
 * `afmt` records which of those produced the plane (0 none, 1 DXT1, 3 DXT3,
 * 8 P8). Consumers must treat alpha == NULL as fully opaque. */
typedef struct { int w, h; unsigned char *rgb; unsigned char *alpha;
    /* Optional raw S3TC block copy (base mip only) for a direct GPU upload
       via glCompressedTexImage2D; rgb/alpha stay populated as the portable
       fallback. Set only by n2_load_car_tex_by_key for straight DXT1/DXT3
       slots. dxtfmt: 0 = none (use rgb), 1 = DXT1, 3 = DXT3. */
    unsigned char *dxt; int dxtlen, dxtfmt;
    int afmt;   /* source alpha format: 0 none, 1 DXT1 1-bit, 3 DXT3, 8 P8 */
    /* AUTHORED DRAW METADATA (M135), read directly from the TPK record when a
     * full 0x4c-byte record prefix is present; 0 otherwise (n2_tex_mode then
     * reports N2_DRAW_OPAQUE, the existing de-facto behaviour). Offsets and
     * the four measured byte combinations were INDEPENDENTLY re-derived and
     * verified against this repo's own STREAML4RA.BUN, not copied from any
     * external reference:
     *   OBJ_RAILING     (order,usage,blend,wz)=(0,1,0,1) -> cutout (matches
     *     its own decoded pixels: a chain-link cutout with a mostly-black
     *     background and a 1-bit-alpha metal frame)
     *   ARC_WAREHOUSE_WALL06_RA, ARC_SUBWAY_FLOOR_01, ARK_DETAIL01,
     *     ARK_WALLCORRIN (four unrelated opaque wall/floor textures)
     *                     (0,0,0,1) -> opaque
     * order: draw order (0 opaque layer, 5..7 transparent -- not itself
     *   consulted by n2_tex_mode; usage/blend already determine the mode).
     * usage: 0 none, 1 cutout (alpha test), 2 blending.
     * blend: 0 none, 1 ordinary src/1-src, 2 additive.
     * wz:    1 write depth (opaque/cutout), 0 do not (blended/additive). */
    unsigned char order, usage, blend, wz; } N2Tex;

/* Derived draw-mode classification -- NOT a raw stored field, computed from
 * usage/blend exactly as measured (see the N2Tex comment above). */
enum { N2_DRAW_OPAQUE = 0, N2_DRAW_CUTOUT = 1, N2_DRAW_BLEND = 2, N2_DRAW_ADD = 3 };
static int n2_tex_mode(const N2Tex *t) {
    if (t->usage == 1) return N2_DRAW_CUTOUT;
    if (t->usage == 2 && t->blend == 1) return N2_DRAW_BLEND;
    if (t->blend == 2) return N2_DRAW_ADD;
    return N2_DRAW_OPAQUE;
}
/* Authored transparency is safe only when the mesh-to-material association is
 * structural. This is separate from n2_tex_mode: that function decodes what a
 * texture wants; this function decides whether this particular world mesh has
 * proven ownership of that texture. */
static int n2_world_draw_mode(const N2Mesh *m, int authored) {
    return m && m->mat_exact ? authored : N2_DRAW_OPAQUE;
}

/* SFX_LIGHT_BEAMA is an additive light shaft (source descriptor 7,2,2,0),
   not a physical shop fixture. Require exact submesh material ownership;
   a guessed whole-object texture must never remove its solid geometry. */
static int n2_world_effect_only(const N2Mesh *m) {
    return m && m->mat_exact && m->texkey == N2_TEX_SFX_LIGHT_BEAMA;
}

/* Keep conservative whole-object fallbacks out of batches owned by an exact
 * material range, even when both currently resolve to OPAQUE. Provenance is
 * part of the batch contract so later material state cannot leak across it. */
static int n2_world_batch_material_group(const N2Mesh *m, int effective_mode) {
    return effective_mode * 2 + (m && m->mat_exact ? 1 : 0);
}

/* ---- file I/O ---- */
static unsigned char *n2_read_file(const char *path, long *out_len) {
    FILE *f = n2_data_fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *buf = (unsigned char *)malloc(n > 0 ? (size_t)n : 1);
    if (buf && fread(buf, 1, n, f) != (size_t)n) { free(buf); buf = NULL; }
    fclose(f);
    if (out_len) *out_len = n;
    return buf;
}

static uint32_t n2_u32(const unsigned char *p) {
    return asset_chunk_u32(p);
}

/* Skip the run of 0x11 filler bytes that prefixes a vertex/leaf payload. */
static int n2_skip_filler(const unsigned char *p, int n) {
    int i = 0; while (i < n && p[i] == 0x11) i++; return i;
}

/* The marker can also be the first bytes of a vertex float. Choose the
   filler boundary when up to three float bytes were consumed. Do not reinterpret
   empty/all-filler or incompatible layouts. Other leaf
   formats keep their existing padding rules. */
static int n2_vertex_filler(const unsigned char *p, int n, int stride) {
    int pad=n2_skip_filler(p,n);
    if(pad<n) {
        int extra=(stride-(n-pad)%stride)%stride;
        if(extra<=3 && extra<=pad)pad-=extra;
    }
    return pad;
}

/* Shipped district point-light source (0x135003, 96-byte records). This is
 * render metadata only: it never enters collision, ground or navigation. */
typedef struct {
    float pos[3], r_in, r_out;
    uint32_t rgba;
} N2LightSrc;

static int n2_light_same(const N2LightSrc *a, const N2LightSrc *b) {
    return a->rgba == b->rgba && a->pos[0] == b->pos[0] &&
           a->pos[1] == b->pos[1] && a->pos[2] == b->pos[2] &&
           a->r_in == b->r_in && a->r_out == b->r_out;
}

static int n2_light_walk(const unsigned char *d, long beg, long end,
                         N2LightSrc *out, int cap, int *count) {
    for (long o = beg; o < end;) {
        if (end - o < 8) return 0;
        uint32_t magic = n2_u32(d + o), size = n2_u32(d + o + 4);
        long payload = o + 8;
        if ((uint64_t)size > (uint64_t)(end - payload)) return 0;
        long next = payload + (long)size;
        if (magic == 0x00135003u) {
            const unsigned char *p = d + payload;
            int skip = n2_skip_filler(p, (int)size);
            long body = (long)size - skip;
            /* One malformed leaf must not erase valid light leaves elsewhere
               in the same STREAM bundle. Reject this leaf as a unit. */
            if (body % 96 != 0) { o = next; continue; }
            for (long r = 0; r < body; r += 96) {
                const unsigned char *q = p + skip + r;
                if (q[7] != 1) continue;
                N2LightSrc light;
                memcpy(&light.rgba, q + 0x0c, 4);
                memcpy(&light.pos[0], q + 0x10, 4);
                memcpy(&light.pos[1], q + 0x14, 4);
                memcpy(&light.pos[2], q + 0x18, 4);
                memcpy(&light.r_out, q + 0x1c, 4);
                memcpy(&light.r_in, q + 0x30, 4);
                if (!isfinite(light.pos[0]) || !isfinite(light.pos[1]) ||
                    !isfinite(light.pos[2]) || !isfinite(light.r_out) ||
                    !isfinite(light.r_in) || fabsf(light.pos[0]) > 60000.0f ||
                    fabsf(light.pos[1]) > 60000.0f ||
                    fabsf(light.pos[2]) > 60000.0f || light.r_out <= 0.0f ||
                    light.r_out > 5000.0f || light.r_in < 0.0f ||
                    light.r_in > light.r_out) continue;
                int duplicate = 0;
                for (int i = 0; i < *count; i++)
                    if (n2_light_same(out + i, &light)) { duplicate = 1; break; }
                if (duplicate) continue;
                if (*count >= cap) return 0;
                out[(*count)++] = light;
            }
        } else if (magic && (magic >> 28) == 8) {
            if (!n2_light_walk(d, payload, next, out, cap, count)) return 0;
        }
        o = next;
    }
    return 1;
}

static int n2_load_light_sources(const unsigned char *d, long len,
                                 N2LightSrc *out, int cap) {
    if (!d || len < 0 || !out || cap <= 0) return 0;
    N2LightSrc *tmp = (N2LightSrc *)malloc((size_t)cap * sizeof *tmp);
    if (!tmp) return 0;
    int count = 0;
    int ok = n2_light_walk(d, 0, len, tmp, cap, &count);
    if (ok && count) memcpy(out, tmp, (size_t)count * sizeof *out);
    free(tmp);
    return ok ? count : 0;
}

/* ---- mesh extraction ---- */
static void n2_push_mesh(N2Scene *s, N2Mesh m) {
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 64;
        s->meshes = (N2Mesh *)realloc(s->meshes, s->cap * sizeof(N2Mesh));
    }
    s->meshes[s->count++] = m;
}

/* Collect leaf chunk (start,size) pairs of a given magic within [beg,end). */
typedef struct { long off; uint32_t size; } N2Leaf;
typedef struct { uint32_t want; N2Leaf *out; int *count,cap; } N2LeafWalk;
static int n2_leaf_chunk(const unsigned char *d,uint32_t tag,long beg,long end,void *context) {
    (void)d;
    N2LeafWalk *w=(N2LeafWalk *)context;
    if(*w->count>=w->cap)return 0;
    if(tag==w->want) {
        w->out[*w->count]=(N2Leaf){beg,(uint32_t)(end-beg)};(*w->count)++;
        return 0;
    }
    return (tag>>28)==8;
}
static void n2_find_leaves(const unsigned char *d, long beg, long end,
                           uint32_t want, N2Leaf *out, int *n, int cap) {
    N2LeafWalk walk={want,out,n,cap};
    asset_chunks_walk(d,beg,end,n2_leaf_chunk,&walk);
}

/* Retail track definitions: recursive GLOBALB 0x34201, 296-byte records.
   The race flags at +148 distinguish modes independently of outline closure. */
static int n2_event_info(const unsigned char *data,long len,int id,N2EventInfo *out) {
    if(!data || len<8 || !out)return 0;
    N2Leaf leaves[8];int count=0;
    n2_find_leaves(data,0,len,0x34201u,leaves,&count,8);
    for(int l=0;l<count;l++) {
        if(leaves[l].size%296)continue;
        for(long at=leaves[l].off;at<leaves[l].off+leaves[l].size;at+=296) {
            const unsigned char *b=data+at;
            if(n2_u32(b+140)!=(uint32_t)id || !memchr(b,0,64))continue;
            uint32_t flags=n2_u32(b+148), length=n2_u32(b+152);
            if(length>100000)continue;
            N2EventInfo info={0};memcpy(info.name,b,64);info.flags=flags;info.length=(int)length;
            info.kind=flags&8192 ? N2_RACE_URL : flags&2048 ? N2_RACE_STREETX :
                flags&8 ? N2_RACE_DRIFT : flags&2 ? N2_RACE_DRAG :
                flags&1 ? N2_RACE_CIRCUIT : flags&4 ? N2_RACE_SPRINT : N2_RACE_UNKNOWN;
            info.downhill=info.kind==N2_RACE_DRIFT && n2_u32(b+128)==1;
            *out=info;return 1;
        }
    }
    return 0;
}

/* substring search within an unterminated byte run */
static int n2_contains(const unsigned char *hay, long n, const char *needle) {
    long m = (long)strlen(needle);
    for (long i = 0; i + m <= n; i++)
        if (memcmp(hay + i, needle, m) == 0) return 1;
    return 0;
}

/* case-insensitive substring search: retail's world-object material names
 * are NOT uniformly cased like the ROAD/TERRAIN/SKY prefixes below — e.g.
 * "XO_BulbAOrange_1a_00", "XB_CasinoF_Neon_1a_LL_00" — so glow/neon/flare
 * detection can't reuse the uppercase-run scan those checks rely on. */
static int n2_icontains(const unsigned char *hay, long n, const char *needle) {
    long m = (long)strlen(needle);
    for (long i = 0; i + m <= n; i++) {
        long k = 0;
        while (k < m) {
            unsigned char a = hay[i+k], b = (unsigned char)needle[k];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) break;
            k++;
        }
        if (k == m) return 1;
    }
    return 0;
}

/* Classify a 0x80134010 mesh by the material name in its first 0x134011 leaf.
 * Names look like TRN_ROADA_CHOP_*, TRN_TERRAINA_*, XO_TRAFFICCONE_* ... */
/* The semantic asset-name classifier, declared early so the category test can
 * defer to it; defined with the rest of the scenery classification below. */
enum { N2_SC_NONE = 0, N2_SC_TERRAIN, N2_SC_BUILDING, N2_SC_PROP,
       N2_SC_TREE, N2_SC_WALL, N2_SC_STRUCT, N2_SC_OTHER };
static int n2_scen_class(const char *nm);

/* U2's validated object-header name, after filler. Binary matrix/bounds
   bytes before this field must not supply identity or surface semantics. */
static const unsigned char *n2_header_name(const unsigned char *p,long bytes,long *length) {
    long start=0;while(start<bytes && p[start]==0x11)start++;
    if(bytes-start<=0xa4)return NULL;
    start+=0xa4;long end=start;
    while(end<bytes && p[end]) {
        unsigned char c=p[end];
        if(!(c=='_' || (c>='A' && c<='Z') || (c>='a' && c<='z') || (c>='0' && c<='9')))return NULL;
        end++;
    }
    if(end==start || end==bytes)return NULL;
    *length=end-start;return p+start;
}

static int n2_mesh_category(const unsigned char *d, long beg, long end) {
    N2Leaf mat[4]; int nm = 0;
    n2_find_leaves(d, beg, end, 0x00134011u, mat, &nm, 4);
    for (int k = 0; k < nm; k++) {
        const unsigned char *p = d + mat[k].off; long s = mat[k].size;
        long length;const unsigned char *name=n2_header_name(p,s,&length);
        if(name){p=name;s=length;} /* short/unknown headers retain legacy scanning */
        /* neon signs, bulbs, lens flares: real light *emitters*, distinct
         * from opaque fixtures (StreetLightCbWALL, LightPoleB, TrafficLightC
         * are the pole/housing mesh — matching bare LIGHT/LAMP would also
         * catch those and wrongly make solid poles additive-transparent).
         * Checked case-insensitively: unlike SKY/ROAD/TERRAIN below, retail
         * casing for these is inconsistent per-region (mixed vs. upper). */
        if (n2_icontains(p, s, "NEON") || n2_icontains(p, s, "GLOW") ||
            n2_icontains(p, s, "FLARE") || n2_icontains(p, s, "BULB"))
            return N2_GLOW;
        for (long i = 0; i + 5 < s; i++) {
            /* start of an uppercase A-Z name run */
            if (p[i] >= 'A' && p[i] <= 'Z') {
                long j = i;
                while (j < s && (p[j]=='_' || (p[j]>='A'&&p[j]<='Z') || (p[j]>='0'&&p[j]<='9'))) j++;
                if (j - i >= 5) {
                    const unsigned char *n = p + i; long L = j - i;
                    /* SKY is deliberately narrow. XB_SKYDOMEB and
                       XB_FACTORYSKYLIGHT are ordinary authored structures;
                       the former broad substring match moved them into the
                       camera/depth-write-off sky pass. */
                    if ((L == 7 && !memcmp(n, "SKYDOME", 7)) ||
                        (L >= 4 && !memcmp(n, "SKY_", 4))) return N2_SKY;
                    char sn[40]; int cl = (int)(L < 39 ? L : 39);
                    memcpy(sn,n,(size_t)cl);sn[cl]=0;int sc=n2_scen_class(sn);
                    /* ROAD in roadside furniture is not pavement. Inserting
                       those props into the ground grid also turns small signs
                       into fixed rails, bypassing the existing prop policy. */
                    if(sc==N2_SC_PROP || sc==N2_SC_TREE)return N2_OTHER;
                    if (n2_contains(n, L, "ROAD")) return N2_ROAD;
                    if (n2_contains(n, L, "TERRAIN")) return N2_TERRAIN;
                    /* RDP_ is the shipped road-paint/pavement family: RDP_LANEA,
                       RDP_ROADSTRIP, RDP_AIRPORT_* are the textures real roads
                       already wear, and TRN_RDP_RUNWAY_/TRN_RDP_DRAG_ are the
                       paved runway and drag surfaces. They carry no "ROAD" token
                       in the name, so the literal test above left them TERRAIN
                       and M114 gave a paved runway dirt handling (L4RB peak 161
                       -> 81 km/h). Paved is a road surface; the generic TRN_
                       ground below is not. */
                    if (L >= 7 && !memcmp(n, "TRN_RDP", 7)) return N2_ROAD;
                    /* The airport apron the runway feeds into: paved concrete,
                       driven continuously with the runway (measured: L4RB left
                       TRN_RDP_RUNWAY at f302 straight onto
                       TRN_CONCRETE_01_CHOP_A3_4 and dropped into the dirt
                       profile mid-apron). Concrete slabs only -- TRN_FOUNDATION_,
                       TRN_GRASS_, TRN_TRAINTRACKS_ and every unknown ground stay
                       terrain. */
                    if (L >= 12 && !memcmp(n, "TRN_CONCRETE", 12)) return N2_ROAD;
                    /* Authored drag grids also sit on paved parking lots.
                       These are driveable pavement, not off-road terrain. */
                    if (L >= 15 && !memcmp(n, "TRN_PARKINGLOT_", 15)) return N2_ROAD;
                    /* Ground whose asset name does not spell "TERRAIN". L4RB's
                       ground is TRN_RDP_RUNWAY_/TRN_GRASS_/TRN_CONCRETE_/
                       TRN_FOUNDATION_/TRN_TRAINTRACKS_, so the literal test left
                       it N2_OTHER -- invisible to world_ground_z, which then
                       returns the caller's own Z. Measured: the car drove at
                       z -12.087 while TRN_RDP_RUNWAY_KT_CHOP_A2_3 lay at z 0.009
                       directly beneath it, i.e. 12.1 m UNDER the airport, which
                       is why the terminal read as a detached prop overhead and
                       the world read as an empty plane. Defer to the SAME
                       semantic classifier the loader already tags meshes with
                       instead of adding another name rule; ROAD and SKY keep
                       their precedence above. */
                    if (sc == N2_SC_TERRAIN) return N2_TERRAIN;
                    return N2_OTHER;
                }
                i = j;
            }
        }
    }
    return N2_OTHER;
}

/* Extract one (vertex,index) leaf pair. stride = 24 (scenery, uv@16) or 36
 * (car, normal@12 uv@28). cull_skybox drops huge shells (tracks only). */
/* Widest authored coordinate in the shipped bundles is ~13 km; the corrupt
   values retail leaves behind measure ~1e38. 60000 separates them by 33 orders
   of magnitude and matches the existing absurd-span guard below. */
#define N2_VERT_SANE 60000.0f
static void n2_add_pair(const unsigned char *d, N2Leaf vtx, N2Leaf idx,
                        int cat, N2Scene *scene,
                        int stride, int uvoff, int coloff, int cull_skybox, uint32_t texkey,
                        const float *mtx, long istart, long icount, unsigned char draw_mode) {
    const unsigned char *vb = d + vtx.off;
    int vlen = (int)vtx.size;
    int pad = n2_vertex_filler(vb, vlen, stride);
    int body = vlen - pad;
    if (body <= 0 || body % stride) return;
    int n = body / stride;
    const unsigned char *rec = vb + pad;

    /* Per-vertex sanity (M133). Retail leaves a few vertices uninitialised --
       NaN, or a ~1e38 coordinate -- inside otherwise perfectly good objects.
       The old guard measured the bbox over ALL vertices and threw the WHOLE
       object away when any one of them was corrupt, which silently deleted 150
       shipped L4RA objects and 14 on L4RB: every XS_WARN* road sign, every
       XS_MEDIANPOLE* median pole, the XS_SPEED* speed signs and the
       XO_AIRPORT_*SIGN set. They are real geometry at real authored transforms
       and only a handful of their vertices are broken.
       Mark the broken vertices instead. Triangles that reference one are
       dropped below; the rest of the object is emitted normally, so the sign
       survives and the garbage spike never reaches the GPU. */
    unsigned char vbad_small[512];
    unsigned char *vbad = n <= (int)sizeof vbad_small
                        ? vbad_small : (unsigned char *)malloc((size_t)n);
    if (!vbad) return;
    memset(vbad, 0, (size_t)n);
    int nbad = 0;
    if (cull_skybox) {
        float mn[3] = {1e30f,1e30f,1e30f}, mx[3] = {-1e30f,-1e30f,-1e30f};
        for (int i = 0; i < n; i++) {
            int corrupt = 0;
            for (int c = 0; c < 3; c++) {
                float v; memcpy(&v, rec + i*stride + c*4, 4);
                /* NaN fails every comparison; VERT_SANE is far outside anything
                   the shipped world authors (its widest asset spans ~13 km) and
                   far below the ~1e38 uninitialised values actually observed. */
                if (v != v || v > N2_VERT_SANE || v < -N2_VERT_SANE) corrupt = 1;
            }
            if (corrupt) { vbad[i] = 1; nbad++; continue; }
            for (int c = 0; c < 3; c++) {
                float v; memcpy(&v, rec + i*stride + c*4, 4);
                if (v < mn[c]) mn[c] = v; if (v > mx[c]) mx[c] = v;
            }
        }
#ifdef N2_NO_VERTEX_REPAIR
        /* A/B control build: the pre-M133 rule -- one corrupt vertex discards
           the whole object. Used only to produce same-pose before captures. */
        if (nbad) { if (vbad != vbad_small) free(vbad); return; }
#endif
        if (nbad == n) { if (vbad != vbad_small) free(vbad); return; }
        float span = 0;
        for (int c = 0; c < 3; c++) if (mx[c]-mn[c] > span) span = mx[c]-mn[c];
        /* the skybox is dropped by material name now; keep only an absurd-span
           safety, measured over the SANE vertices, so big city ground and
           buildings (thousands of units across) still draw. */
        if (span >= 60000.0f) { if (vbad != vbad_small) free(vbad); return; }
    }

    N2Mesh m; memset(&m, 0, sizeof(m));
    m.cat = cat; m.texkey = texkey; m.nverts = n;
    m.draw_mode = draw_mode;
    m.authored_normals = stride == 36 && uvoff == 28 && !mtx;
    m.verts = (float *)malloc((size_t)n * (m.authored_normals ? 8 : 5) * sizeof(float));
    /* Both streams can carry D3DCOLOR prelight: world@12, car@24.
       Detailed cars leave car colour unused; textureless traffic uses it. */
    if (coloff >= 0) m.vcol = (unsigned char *)malloc((size_t)n * 4);
    /* M133-R: every allocation this function owns is checked before use, and
       every early return below frees exactly what was owned at that point —
       a partially built mesh is never pushed to the scene. */
    if (!m.verts || (coloff >= 0 && !m.vcol)) {
        free(m.verts); free(m.vcol);
        if (vbad != vbad_small) free(vbad);
        return;
    }
    for (int i = 0; i < n; i++) {
        float px, py, pz;
        memcpy(&px, rec+i*stride,   4);
        memcpy(&py, rec+i*stride+4, 4);
        memcpy(&pz, rec+i*stride+8, 4);
        if (mtx) {   /* place local-space geometry into the world (track props) */
            m.verts[i*5+0] = px*mtx[0]+py*mtx[4]+pz*mtx[8] +mtx[12];
            m.verts[i*5+1] = px*mtx[1]+py*mtx[5]+pz*mtx[9] +mtx[13];
            m.verts[i*5+2] = px*mtx[2]+py*mtx[6]+pz*mtx[10]+mtx[14];
        } else { m.verts[i*5+0]=px; m.verts[i*5+1]=py; m.verts[i*5+2]=pz; }
        memcpy(m.verts + i*5 + 3, rec + i*stride + uvoff, 8);
        if (m.authored_normals) memcpy(m.verts + n*5 + i*3, rec + i*stride + 12, 12);
        if (m.vcol) {
            /* The prelight slot is a D3DCOLOR: little-endian ARGB, so the bytes
               sit in memory as B,G,R,A. Copying the run straight through as
               RGBA swapped red and blue. It hid for years because 58.7% of
               L4RA's 7.36M prelight vertices are neutral grey (R==G==B, which
               the swap leaves untouched); it only shows on saturated baked
               colour, where it turned the traffic lights' red lens purple and
               the amber lens teal, green being its own mirror. The remaining
               coloured vertices also skewed 2.06:1 toward blue, which no
               warm-lit night city does. */
            const unsigned char *pc = rec + i*stride + coloff;
            m.vcol[i*4+0] = pc[2]; m.vcol[i*4+1] = pc[1];
            m.vcol[i*4+2] = pc[0]; m.vcol[i*4+3] = pc[3];
        }
    }
    /* the index leaf carries the same 0x11 filler prefix as the vertex leaf
       (as whole 0x1111 u16 words). Skipping it is essential: when the filler is
       not a multiple of 6 bytes (e.g. 4 or 8), leaving it in shifts the triangle
       grouping and shears every mesh — car wheels into urchins, buildings into
       loose planes. */
    const unsigned char *ib0 = d + idx.off; int ibytes = (int)idx.size, ip = 0;
    while (ip + 2 <= ibytes && ib0[ip] == 0x11 && ib0[ip+1] == 0x11) ip += 2;
    const unsigned char *ib = ib0 + ip;
    int nidx = (ibytes - ip) / 2;
    /* icount >= 0 restricts this draw to one 0x134B02 submesh's slice of the
       index buffer (its own material). Ranges are in u16s past the filler.
       m.verts/m.vcol are already allocated and filled by this point, so a
       rejection here must free them explicitly rather than just returning. */
    if (icount >= 0) {
        if (istart < 0 || istart >= nidx) {
            free(m.verts); free(m.vcol);
            if (vbad != vbad_small) free(vbad);
            return;
        }
        if (istart + icount > nidx) icount = nidx - istart;
        if (icount < 3) {
            free(m.verts); free(m.vcol);
            if (vbad != vbad_small) free(vbad);
            return;
        }
        ib += istart * 2;
        nidx = (int)icount;
    }
    m.idx = (uint16_t *)malloc((size_t)nidx * sizeof(uint16_t));
    if (!m.idx) {
        free(m.verts); free(m.vcol);
        if (vbad != vbad_small) free(vbad);
        return;
    }
    m.nidx = 0;
    for (int i = 0; i + 2 < nidx; i += 3) {
        uint16_t a = (uint16_t)(ib[i*2]     | ib[i*2+1]     << 8);
        uint16_t b = (uint16_t)(ib[(i+1)*2] | ib[(i+1)*2+1] << 8);
        uint16_t c = (uint16_t)(ib[(i+2)*2] | ib[(i+2)*2+1] << 8);
        if (a < n && b < n && c < n && !vbad[a] && !vbad[b] && !vbad[c]) {
            m.idx[m.nidx++] = a; m.idx[m.nidx++] = b; m.idx[m.nidx++] = c;
        }
    }
    if (m.nidx == 0) {
        free(m.verts); free(m.idx); free(m.vcol);
        if (vbad != vbad_small) free(vbad);
        return;
    }
    /* M133-R: repair using the ORIGINAL per-source-vertex mask, still alive —
       not rediscovered from m.verts[i*5] (transformed X only), which is blind
       to a corrupt Y or Z and would let it through into the mesh bounds, the
       ground grid and the GPU batch. A corrupt vertex is left in the array
       (indices reference it) but no triangle uses it; park it on the first
       vertex the mask itself calls good, so the bbox/grid/batch never see the
       spike. nbad == n was already rejected above, so a good vertex exists. */
    m.vrepair = nbad ? 1 : 0;
    if (nbad) {
        static const char *pr2 = (const char *)1;
        if (pr2 == (const char *)1) pr2 = getenv("OPENUG2_REPAIR_PROBE");
        if (pr2) fprintf(stderr, "REPAIRED verts %d bad %d tris %d at (%.1f %.1f %.1f)\n",
                         n, nbad, m.nidx/3, mtx?mtx[12]:0.0f, mtx?mtx[13]:0.0f,
                         mtx?mtx[14]:0.0f);
        int good = -1;
        for (int i = 0; i < n; i++) if (!vbad[i]) { good = i; break; }
        if (good >= 0)
            for (int i = 0; i < n; i++)
                if (vbad[i]) memcpy(m.verts + i*5, m.verts + good*5, 3*sizeof(float));
    }
    if (vbad != vbad_small) free(vbad);
    n2_push_mesh(scene, m);
}

/* Pick a track mesh's diffuse key from its 0x134012 slot list. Road/terrain use
 * the LAST slot (their own surface texture; missing -> asphalt/grass fallback,
 * never an earlier grass base slot). Props/buildings prefer the last slot that
 * actually RESOLVES (is in `keys`) — a building often lists a detail slot last
 * that lives in an unshipped pack, with the real facade in an earlier slot. */
static uint32_t n2_mesh_texkey_cat(const unsigned char *d, long beg, long end,
                               int cat, const uint32_t *keys, int nkeys) {
    N2Leaf t12[4]; int n12 = 0;
    n2_find_leaves(d, beg, end, 0x00134012u, t12, &n12, 4);
    uint32_t last = 0, lastres = 0;
    for (int a = 0; a < n12; a++) {
        const unsigned char *p = d + t12[a].off; long ls = t12[a].size;
        for (long b = 0; b + 4 <= ls; b += 4) {
            uint32_t v = n2_u32(p + b); if (!v) continue;
            last = v;
            for (int c = 0; c < nkeys; c++) if (keys[c] == v) { lastres = v; break; }
        }
    }
    if (cat == N2_ROAD || cat == N2_TERRAIN) return last;
    return lastres ? lastres : last;
}

/* A 0x80134010 object's 4x4 world transform, from its 0x134011 header (after
 * that header's own 0x11 filler): row-major, translation in row 3 (+0x40..+0x7f).
 * Track props are modelled in local space and placed by this matrix — without it
 * every building piles at the origin. Fills identity + returns 0 on miss. */
static int n2_obj_matrix(const unsigned char *d, long beg, long end, float *m) {
    for (int i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
    N2Leaf h[2]; int nh = 0;
    n2_find_leaves(d, beg, end, 0x00134011u, h, &nh, 2);
    if (!nh) return 0;
    const unsigned char *p = d + h[0].off; int s = (int)h[0].size;
    int pad = n2_skip_filler(p, s);
    if (pad + 0x40 + 64 > s) return 0;
    for (int i = 0; i < 16; i++) memcpy(&m[i], p + pad + 0x40 + i*4, 4);
    if (m[15] < 0.5f || m[15] > 1.5f) {          /* not a sane affine matrix */
        for (int i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
        return 0;
    }
    return 1;
}

/* Walk to every 0x80134010 mesh, classify it, extract its vtx/idx pairs. `keys`
 * is the set of texture keys resolvable for this region (local TPK + shared
 * pack), used to pick each mesh's diffuse slot. */
/* Scenery semantics (Phase 65). EVERY track mesh object carries its own asset
 * name in its 0x134011 material chunk -- verified: 10735 of 10735 objects in
 * STREAML4RA are named. So each mesh gets an EXACT name, read straight from its
 * own chunk. (A spatial join against the 0x80034100 solid bboxes was tried and
 * rejected: those bboxes are huge overlapping chunk regions, so 9507 of 10475
 * meshes were claimed by >1 solid -- avg 5.2 -- which would mislabel collisions.)
 * Prefix census for L4RA: TRN 4248, XB 2405, XO 1458, XS 759, XW 739, XT 454,
 * ZPM 166, PAN 51, UC 43, XV 32. */
static int n2_scen_class(const char *nm) {
    if (!nm || !nm[0]) return N2_SC_NONE;
    /* Drift's painted floor markers overlap the paved track, sometimes 2 cm
       below it. They render normally but cannot replace physical road support. */
    if (!strncmp(nm,"TRN_",4) && strstr(nm,"_DRIFTMARKER")) return N2_SC_OTHER;
    if (!strncmp(nm, "TRN", 3) || !strncmp(nm, "PAN", 3)) return N2_SC_TERRAIN;
    if (!strncmp(nm, "XB",  2)) return N2_SC_BUILDING;   /* buildings/barriers */
    if (!strncmp(nm, "XO", 2)) {
        /* The object family also contains full industrial buildings. */
        const unsigned char *name=(const unsigned char *)nm;long len=(long)strlen(nm);
        if (n2_icontains(name,len,"INDUSTRIALOFFICES") || n2_icontains(name,len,"INDUSTRIALSHED") ||
            n2_icontains(name,len,"GASSTATION")) return N2_SC_BUILDING;
        /* Authored obstacle roles also occur in the object family. Do not
           confuse wall-mounted lights with the walls they illuminate. */
        if (strstr(nm,"GUARD") || strstr(nm,"BARRIER") || strstr(nm,"FENCE") ||
            strstr(nm,"RAILING") || (strstr(nm,"WALL") && !strstr(nm,"LIGHT")))
            return N2_SC_WALL;
        return N2_SC_PROP;                             /* poles, cans, barrels */
    }
    if (!strncmp(nm, "XT",  2)) return N2_SC_TREE;
    if (!strncmp(nm, "XW",  2)) return N2_SC_WALL;       /* walls / fences */
    if (!strncmp(nm, "XS",  2) || !strncmp(nm, "XV", 2)) return N2_SC_STRUCT;
    return N2_SC_OTHER;
}
static const char *n2_scen_name(int sc) {
    static const char *n[] = { "-", "TERRAIN", "BUILDING", "PROP",
                               "TREE", "WALL", "STRUCT", "OTHER" };
    return (sc >= 0 && sc <= N2_SC_OTHER) ? n[sc] : "?";
}

/* Asset name of a track mesh object, from its own 0x134011 chunk. */
static void n2_mesh_name(const unsigned char *d, long beg, long end,
                         char *out, int cap) {
    if(cap<=0)return;
    out[0] = 0;
    N2Leaf mt[4]; int nm = 0;
    n2_find_leaves(d, beg, end, 0x00134011u, mt, &nm, 4);
    for (int k = 0; k < nm; k++) {
        const unsigned char *p = d + mt[k].off; long s = mt[k].size;
        long length;const unsigned char *name=n2_header_name(p,s,&length);
        if(name) {
            int n=(int)(length<cap-1?length:cap-1);
            memcpy(out,name,(size_t)n);out[n]=0;return;
        }
        for (long i = 0; i + 4 < s; i++) {
            int ch = p[i];
            if ((ch>='A'&&ch<='Z') || (ch>='a'&&ch<='z')) {
                long j = i;
                while (j < s && (p[j]=='_' || (p[j]>='A'&&p[j]<='Z') ||
                                 (p[j]>='a'&&p[j]<='z') || (p[j]>='0'&&p[j]<='9'))) j++;
                if (j - i >= 5) { int L = (int)(j-i); if (L > cap-1) L = cap-1;
                    memcpy(out, p+i, L); out[L] = 0; return; }
                i = j;
            }
        }
    }
}

/* ---- --vista-census (Milestone 76): measured backdrop-impostor evidence ----
 * Same traversal boundaries as n2_walk_meshes. For every object it measures the
 * world-space geometry the renderer would actually draw, so impostor detection
 * can rest on measurement instead of spelling. Diagnostic; the classifier below
 * is what the parser consults. */
typedef struct {
    float xyspan, zspan;      /* world AABB extents */
    long  tris;
    float dom[3];             /* area-weighted mean normal, normalized */
    float planarity;          /* area-weighted mean |dot(n_i, dom)|: 1 = one flat sheet */
    float area;
} N2Geom;

/* The small roadside signs carry XYZ/normal/D3DCOLOR/UV (36 bytes), unlike
   ordinary 24-byte prelit world streams. Require the source vertex count and
   exact padded buffer length; never infer this from apparent corrupt floats. */
static int n2_road_sign(const char *name) {
    /* Source traffic-sign families, independent of placement and selected LOD.
       XS also contains shops and gantries, which are not light roadside props. */
    static const char *const prefixes[]={"XS_WARN","XS_SPEED","XS_NOPARK",
        "XS_SIGNALAHEAD","XS_DONOT","XS_YEILD","XS_SLOWTRAFFIC",
        "XS_CURVYRD","XS_FREEWAYENDS","XS_35FT","XS_MEDIANPOLE","XS_CHEVRON"};
    if(!name)return 0;
    size_t n=strlen(name);
    for(unsigned i=0;i<sizeof prefixes/sizeof prefixes[0];i++) {
        size_t len=strlen(prefixes[i]);
        if(n>=len && n2_icontains((const unsigned char *)name,(long)len,prefixes[i]))return 1;
    }
    return 0;
}
static int n2_world_vertex_stride(const unsigned char *d,long beg,long end,N2Leaf vtx) {
    char name[40];n2_mesh_name(d,beg,end,name,sizeof name);
    if(!n2_road_sign(name))return 24;
    N2Leaf header[1];int count=0;n2_find_leaves(d,beg,end,0x134900u,header,&count,1);
    if(!count || header[0].size>INT32_MAX)return 24;
    int hp=n2_skip_filler(d+header[0].off,(int)header[0].size);
    if(header[0].size-(unsigned)hp<56)return 24;
    uint32_t n=n2_u32(d+header[0].off+hp+52);
    if(!n || n>65535 || (uint64_t)n*36>vtx.size)return 24;
    if(vtx.size>INT32_MAX)return 24;
    unsigned pad=vtx.size-n*36;
    if(n2_vertex_filler(d+vtx.off,(int)vtx.size,36)!=(int)pad)return 24;
    return 36;
}

/* Measure one 0x80134010 object exactly as n2_walk_meshes would build it:
 * every 0x134B01/0x134B03 leaf pair, stride 24, placed by the object matrix. */
static int n2_obj_geom(const unsigned char *d, long beg, long end,
                       const float *m, N2Geom *g) {
    memset(g, 0, sizeof *g);
    float mn[3] = {1e30f,1e30f,1e30f}, mx[3] = {-1e30f,-1e30f,-1e30f};
    double nsum[3] = {0,0,0}, asum = 0;
    N2Leaf vtx[64], idx[64]; int nv = 0, ni = 0;
    n2_find_leaves(d, beg, end, 0x00134B01u, vtx, &nv, 64);
    n2_find_leaves(d, beg, end, 0x00134B03u, idx, &ni, 64);
    int pairs = nv < ni ? nv : ni;
    if (!pairs) return 0;

    /* two passes over each pair: positions first (bbox), then triangles */
    for (int k = 0; k < pairs; k++) {
        const unsigned char *vb = d + vtx[k].off;
        int pad = n2_vertex_filler(vb, (int)vtx[k].size, 24), body = (int)vtx[k].size - pad;
        if (body <= 0 || body % 24) continue;
        int n = body / 24; const unsigned char *rec = vb + pad;
        float *wp = (float *)malloc((size_t)n * 3 * sizeof(float));
        if (!wp) continue;
        for (int i = 0; i < n; i++) {
            float px, py, pz;
            memcpy(&px, rec+i*24,   4);
            memcpy(&py, rec+i*24+4, 4);
            memcpy(&pz, rec+i*24+8, 4);
            wp[i*3+0] = px*m[0]+py*m[4]+pz*m[8] +m[12];
            wp[i*3+1] = px*m[1]+py*m[5]+pz*m[9] +m[13];
            wp[i*3+2] = px*m[2]+py*m[6]+pz*m[10]+m[14];
            for (int c = 0; c < 3; c++) {
                if (wp[i*3+c] < mn[c]) mn[c] = wp[i*3+c];
                if (wp[i*3+c] > mx[c]) mx[c] = wp[i*3+c];
            }
        }
        const unsigned char *ib0 = d + idx[k].off;
        int ibytes = (int)idx[k].size, ip = 0;
        while (ip + 2 <= ibytes && ib0[ip] == 0x11 && ib0[ip+1] == 0x11) ip += 2;
        const unsigned char *ib = ib0 + ip;
        int nidx = (ibytes - ip) / 2;
        for (int t = 0; t + 2 < nidx; t += 3) {
            unsigned a = (unsigned)(ib[t*2] | ib[t*2+1] << 8);
            unsigned b = (unsigned)(ib[(t+1)*2] | ib[(t+1)*2+1] << 8);
            unsigned c = (unsigned)(ib[(t+2)*2] | ib[(t+2)*2+1] << 8);
            if ((int)a >= n || (int)b >= n || (int)c >= n) continue;
            float e1[3], e2[3], nr[3];
            for (int j = 0; j < 3; j++) { e1[j] = wp[b*3+j]-wp[a*3+j];
                                          e2[j] = wp[c*3+j]-wp[a*3+j]; }
            nr[0] = e1[1]*e2[2]-e1[2]*e2[1];
            nr[1] = e1[2]*e2[0]-e1[0]*e2[2];
            nr[2] = e1[0]*e2[1]-e1[1]*e2[0];
            float len = sqrtf(nr[0]*nr[0]+nr[1]*nr[1]+nr[2]*nr[2]);
            if (len < 1e-9f) continue;                 /* degenerate sliver */
            float ar = len * 0.5f;
            for (int j = 0; j < 3; j++) nsum[j] += (double)(nr[j]/len) * ar;
            asum += ar; g->tris++;
        }
        free(wp);
    }
    if (mn[0] > mx[0] || asum <= 0) return 0;
    float sx = mx[0]-mn[0], sy = mx[1]-mn[1];
    g->xyspan = sx > sy ? sx : sy;
    g->zspan  = mx[2]-mn[2];
    g->area   = (float)asum;
    double dl = sqrt(nsum[0]*nsum[0]+nsum[1]*nsum[1]+nsum[2]*nsum[2]);
    if (dl < 1e-12) return 1;                          /* normals cancel: a shell */
    for (int j = 0; j < 3; j++) g->dom[j] = (float)(nsum[j]/dl);
    /* |mean normal| / total area is already the area-weighted coherence: a single
       flat sheet keeps its full length, a closed shell cancels to ~0. */
    g->planarity = (float)(dl / asum);
    return 1;
}

/* Confirmed vista-impostor families, measured across all eight shipped bundles
 * (see --vista-census). These are the backdrop asset families, NOT a substring
 * net: each is anchored so it cannot swallow an ordinary asset that merely
 * contains the letters. PANARAMA is retail's own misspelling of "panorama". */
static int n2_vista_family(const char *nm) {
    /* NOT PAN_: those keep their own unconditional cull in n2_walk_meshes. The
       census proves 27 of the 38 PAN_ assets are small modelled backdrop blocks
       (spans 69..2265 m, planarity down to 0.005 -- closed shells, not sheets),
       so routing them through a size test would put them all back in the world. */
    if (!strncmp(nm, "TRN_PANARAMA", 12)) return 1;           /* L4RB/L4RG naming */
    { size_t L = strlen(nm);                                  /* ..._WORLD_LOD tail */
      if (L >= 10 && !strcmp(nm + L - 10, "_WORLD_LOD")) return 1; }
    return 0;
}

/* A backdrop impostor is a confirmed-family asset that ALSO measures as a giant
 * billboard: city-scale footprint, a real vertical wall of geometry, and near-
 * planar (one dominant normal). Both halves are required -- family alone would
 * trust spelling, geometry alone would eat legitimate large terrain sheets. */
#define N2_VISTA_XY     3000.0f   /* footprint larger than any real ground sheet */
#define N2_VISTA_Z       300.0f   /* a backdrop is a tall wall, terrain is not */
/* Measured: the three leaking backdrops sit at 0.707/0.759/0.904. The nearest
   non-family object at this scale is SKYDOME at 0.637 (a closed shell, whose
   normals cancel), so 0.65 separates sheet from shell with the sample's own gap. */
#define N2_VISTA_PLANAR    0.65f
static int n2_is_vista_impostor(const char *nm, const N2Geom *g) {
    return n2_vista_family(nm) && g->xyspan >= N2_VISTA_XY &&
           g->zspan >= N2_VISTA_Z && g->planarity >= N2_VISTA_PLANAR;
}

/* Backdrop-impostor ATLASES, keyed by texture rather than by spelling. Three
 * impostor objects carry no usable 0x134011 name -- retail left one as
 * "OBJECT01" and two whose name leaf is not ASCII at all -- so neither the PAN_
 * prefix nor n2_vista_family can see them and they reached the world as solid
 * geometry. The worst of them lays TRN_COASTROADLOD_A_DM across the
 * conservatory park at z 0..35 (a 1016 x 365 m sheet that reads on screen as a
 * river running into the greenhouse) with an ARC_PANARAMABUILDINGS billboard
 * standing in it; at 1016 m of span it is far under N2_VISTA_XY, so the
 * measured test cannot reach it either.
 * Census over all eight shipped bundles (28985 objects,
 * tools/impostor_atlas_census.py): 89 objects bind one of these six atlases and
 * every one of them is an impostor; the only five records that are not already
 * PAN_* / TRN_PANARAMA* are those three leftovers (L4RA and its L4RD twin ship
 * two of them each) -- no false positive to trade off. Keys are the FNV name
 * hash, identical in every bundle that ships the texture (verified on all
 * eight). */
static int n2_impostor_atlas(const uint32_t *slot, int nslot) {
    static const uint32_t atlas[6] = {
        0x0801e3a1u,   /* TRN_COASTROADLOD_A_DM   */
        0x531cd2dbu,   /* TRN_TREELINEA_DM        */
        0x5db83e34u,   /* TRN_FREEWAYLOD_A_DM     */
        0xb83ca1b6u,   /* TRN_TREES_FENCES_LOD_A_ */
        0xea9eb4a8u,   /* ARC_PANARAMABUILDINGSB_ */
        0xea9f4109u,   /* ARC_PANARAMABUILDINGSC_ */
    };
    for (int i = 0; i < nslot; i++)
        for (int a = 0; a < 6; a++) if (slot[i] == atlas[a]) return 1;
    return 0;
}

/* The one PAN_ asset that is not a billboard: the map's WATER SURFACE. PAN_OCEAN
 * measures 10021 m of footprint against 13 m of Z, planarity 1.000 and a
 * dominant normal of exactly +Z (PAN_OCEAN_B98 in L4RF: 3278 m, 0 m, 1.000).
 * Culling it by prefix is why the canals and the bay render as empty void down
 * to the fog colour. Every other PAN_ asset measured over the eight bundles is a
 * vertical wall or a closed shell; the nearest horizontal one is a
 * PAN_INDUSTRIALNORTHBRIDGE_C fragment at 234 m, so the footprint floor
 * separates them with the sample's own gap. */
#define N2_SHEET_XY   1000.0f
#define N2_SHEET_Z      50.0f
static int n2_is_ground_sheet(const N2Geom *g) {
    return g->xyspan >= N2_SHEET_XY && g->zspan <= N2_SHEET_Z &&
           g->planarity >= 0.99f && g->dom[2] >= 0.99f;
}

/* ---- M102 fallback census -------------------------------------------------
 * Records WHY each ROAD/TERRAIN object took the per-submesh path or the old
 * single-last-slot fallback. Pure bookkeeping: it reads the same values the
 * validation already computed and never influences emission. Off unless
 * n2_m102 is set before the load. */
enum { N2_FB_OK = 0, N2_FB_NOREC, N2_FB_MULTILEAF, N2_FB_MALFORMED,
       N2_FB_BADSLOT, N2_FB_NCAT };
typedef struct {
    char     name[32];
    int      cat, nslot, nsub, nleaf, ntri;
    uint32_t key, slot0;
    float    bb[6];               /* x0 x1 y0 y1 z0 z1, world space */
    long     b02off; uint32_t b02size;   /* M104: the raw leaves, for stride probing */
    long     b03off; uint32_t b03size;
    long     avail;               /* usable u16 indices in B03, post-filler */
    uint32_t slots[16];
} N2FbRec;
static int  n2_m102 = 0;
static long n2_m102_obj[N2_FB_NCAT], n2_m102_tri[N2_FB_NCAT], n2_m102_idx[N2_FB_NCAT];
#define N2_FB_MAXS 16
static N2FbRec n2_m102_s[N2_FB_NCAT][N2_FB_MAXS];
static int  n2_m102_ns[N2_FB_NCAT];
static long n2_m102_risk[N2_FB_NCAT], n2_m102_risktri[N2_FB_NCAT];
static long n2_m102_bad[3];   /* cat5 split: 0 mat_id range, 1 empty slot, 2 unresolved key */
static long n2_m102_rng_res, n2_m102_rng_unres;   /* emitted ranges, by key source */
static void n2_m102_note2(N2FbRec *r, const unsigned char *d, long beg, long end,
                          const uint32_t *slot, int nslot, N2Leaf i0) {
    N2Leaf sm[8]; int nsm = 0;
    n2_find_leaves(d, beg, end, 0x00134B02u, sm, &nsm, 8);
    r->b02off = nsm ? sm[0].off : -1; r->b02size = nsm ? sm[0].size : 0;
    r->b03off = i0.off; r->b03size = i0.size;
    const unsigned char *ib0 = d + i0.off; int ib = (int)i0.size, ip = 0;
    while (ip + 2 <= ib && ib0[ip] == 0x11 && ib0[ip+1] == 0x11) ip += 2;
    r->avail = (ib - ip) / 2;
    for (int k = 0; k < 16; k++) r->slots[k] = k < nslot ? slot[k] : 0;
}
static void n2_m102_note(int why, const char *anm, int cat, int nslot, int nsub,
                         int nleaf, long nidx, uint32_t key, uint32_t slot0,
                         const unsigned char *d, N2Leaf v0, const float *mtx) {
    n2_m102_obj[why]++; n2_m102_idx[why] += nidx; n2_m102_tri[why] += nidx / 3;
    if (nslot > 1 && key != slot0) { n2_m102_risk[why]++; n2_m102_risktri[why] += nidx/3; }
    if (n2_m102_ns[why] >= N2_FB_MAXS) return;
    N2FbRec *r = &n2_m102_s[why][n2_m102_ns[why]++];
    snprintf(r->name, sizeof r->name, "%.31s", anm);
    r->cat = cat; r->nslot = nslot; r->nsub = nsub; r->nleaf = nleaf;
    r->ntri = (int)(nidx / 3); r->key = key; r->slot0 = slot0;
    r->bb[0]=r->bb[2]=r->bb[4]= 1e30f;
    r->bb[1]=r->bb[3]=r->bb[5]=-1e30f;
    const unsigned char *vb = d + v0.off; int vlen = (int)v0.size;
    int pad = n2_vertex_filler(vb, vlen, 24);
    const unsigned char *rec = vb + pad; int n = (vlen - pad) / 24;
    for (int i = 0; i < n; i++) {
        float px, py, pz;
        memcpy(&px, rec + i*24 + 0, 4); memcpy(&py, rec + i*24 + 4, 4);
        memcpy(&pz, rec + i*24 + 8, 4);
        float wx = px*mtx[0]+py*mtx[4]+pz*mtx[8] +mtx[12];
        float wy = px*mtx[1]+py*mtx[5]+pz*mtx[9] +mtx[13];
        float wz = px*mtx[2]+py*mtx[6]+pz*mtx[10]+mtx[14];
        if (wx<r->bb[0])r->bb[0]=wx; if (wx>r->bb[1])r->bb[1]=wx;
        if (wy<r->bb[2])r->bb[2]=wy; if (wy>r->bb[3])r->bb[3]=wy;
        if (wz<r->bb[4])r->bb[4]=wz; if (wz>r->bb[5])r->bb[5]=wz;
    }
}

/* Declared here because n2_walk_meshes' per-submesh road path (M101) needs
 * them; the definitions stay with the car material code further down. */
typedef struct { uint32_t start, count, mat, matid; } N2Sub;
static int n2_mesh_submeshes(const unsigned char *d, long beg, long end,
                             N2Sub *out, int cap);
static int n2_mesh_texslots(const unsigned char *d, long beg, long end,
                            uint32_t *out, int cap);
static uint32_t n2_resolve_key(uint32_t v, const uint32_t *keys, int nkeys);

/* A texture slot usually names a diffuse map. A few name a MATERIAL that never
 * carries one, and those must not take the "substitute the object's sibling
 * key" fallback below: there is no art to approximate, so the substitute is
 * always the wrong picture rather than a near-enough one.
 *
 * HEADLIGHTGLOW is the light-pool card on street fixtures -- the soft cone a
 * lamp throws onto the ground. Measured on STREAML4RA: 210 submeshes across
 * 132 object kinds carry it, and NO TPK record for it exists in any shipped
 * pack (all five STREAM*.BUN, LOC4DYNTEX.BIN, GLOBALB.BUN). On XO_LightWallA
 * the fallback handed its 16-triangle cone the fixture's OWN lens texture
 * (OBJ_SHOEBOX, a bright disc over a dark housing) stretched across a 2.8 m
 * card, which is the pale disc the player reported as a "moon" standing in
 * the road. The name is pinned to this hash by world_instance_test.
 *
 * ponytail: a named constant, not a detector. The other 270 unresolved
 * submeshes DO name real textures (ARC_*, SGN_*, LOD_*) that merely live in a
 * pack this bundle does not ship, and for those the sibling fallback is a
 * reasonable wall-for-wall guess -- dropping them would punch holes in
 * buildings. Add a constant here only for a material proven to have no art. */
#define N2_MAT_HEADLIGHTGLOW 0x3394fe62u
static int n2_slot_is_lightpool(uint32_t slotkey) {
    return slotkey == N2_MAT_HEADLIGHTGLOW;
}

/* M132: when set, vista/LOD impostors are EMITTED into this scene instead of
 * being dropped on the floor. They still never reach the ordinary world scene,
 * so ground, collision, navigation and spawn selection are untouched -- those
 * all query the world scene. NULL restores the old discard exactly. */
static N2Scene *n2_vista_out = NULL;
static long n2_vista_objs = 0, n2_vista_pan = 0, n2_vista_fam = 0;
/* M133 object-level accounting: every 0x80134010 the walk sees ends in exactly
   one bucket, so "source object" -> "scene mesh" can be reconciled. */
static long n2_obj_seen = 0, n2_obj_vista = 0, n2_obj_emit = 0, n2_obj_nomesh = 0,
            n2_obj_nopair = 0;

static void n2_walk_meshes(const unsigned char *d, long beg, long end, N2Scene *scene0,
                           const uint32_t *keys, int nkeys) {
    long o = beg;
    while (o + 8 <= end) {
        uint32_t magic = n2_u32(d + o), size = n2_u32(d + o + 4);
        long ds = o + 8;
        if (magic == 0x80134010u) {
            N2Scene *scene = scene0;   /* redirected below for vista impostors */
            n2_obj_seen++;
            int obj_before = scene0->count;
            int cat = n2_mesh_category(d, ds, ds + size);
            char anm[40]; n2_mesh_name(d, ds, ds + size, anm, sizeof anm);
            int sc = n2_scen_class(anm);
            /* PAN_ objects are panorama vista impostors: huge flat backdrop
               billboards (spans to ~4300, placed at the map edge / below ground,
               Z down to -955) that retail draws only as a far horizon ring. Drawn
               as solid world geometry they loom through the city as giant angled
               planes -- the "scattered planes / explosion". The buildings and
               terrain they back are placed correctly (verified: transformed
               centroids form the coherent city that matches the nav graph), so
               cull only the impostors. ponytail: cull, not a backdrop-ring pass --
               re-add far-plane billboards if the empty horizon ever matters. */
            float objm[16]; n2_obj_matrix(d, ds, ds + size, objm);   /* world placement */
            uint32_t slot[64];
            int nslot = n2_mesh_texslots(d, ds, ds + size, slot, 64);
            if (!strncmp(anm, "PAN", 3)) {
                /* ...except the water surface, which wears the same prefix and
                   is ordinary world ground. n2_is_ground_sheet measures that
                   apart instead of spelling it. */
                N2Geom og;
                int sheet = n2_obj_geom(d, ds, ds + size, objm, &og) &&
                            n2_is_ground_sheet(&og);
                if (!sheet) {
                    if (!n2_vista_out) { n2_obj_vista++; o = ds + size; continue; }  /* dropped */
                    scene = n2_vista_out; n2_vista_objs++; n2_vista_pan++;
                }
            }
            uint32_t tk = n2_mesh_texkey_cat(d, ds, ds + size, cat, keys, nkeys);
            { /* M133 diagnostic: how many 0x134011 headers does this object
                 carry, and what translation does each one hold? Name matching
                 is diagnostic only and never reaches production behaviour. */
              static const char *probe = (const char *)1;
              if (probe == (const char *)1) probe = getenv("OPENUG2_OBJ_PROBE");
              if (probe && anm[0] && strstr(anm, probe)) {
                  N2Leaf hh[8]; int nhh = 0;
                  n2_find_leaves(d, ds, ds + size, 0x00134011u, hh, &nhh, 8);
                  fprintf(stderr, "OBJPROBE %-30s headers=%d  used T=(%.3f %.3f %.3f)\n",
                          anm, nhh, objm[12], objm[13], objm[14]);
                  N2Leaf sl[4]; int nsl = 0;
                  n2_find_leaves(d, ds, ds + size, 0x00134012u, sl, &nsl, 4);
                  for (int q = 0; q < nsl; q++) {
                      const unsigned char *pp = d + sl[q].off; long ls = sl[q].size;
                      fprintf(stderr, "OBJPROBE   slot-leaf %d size %ld words:", q, ls);
                      for (long b = 0; b + 4 <= ls && b < 64; b += 4)
                          fprintf(stderr, " %08x", n2_u32(pp + b));
                      fprintf(stderr, "\n");
                  }
                  for (int q = 0; q < nhh; q++) {
                      const unsigned char *pp = d + hh[q].off; int ss = (int)hh[q].size;
                      int pd = n2_skip_filler(pp, ss);
                      if (pd + 0x40 + 64 > ss) { fprintf(stderr, "OBJPROBE   leaf %d size %d: too small\n", q, ss); continue; }
                      float t[4];
                      for (int c = 0; c < 4; c++) memcpy(&t[c], pp + pd + 0x40 + (12+c)*4, 4);
                      fprintf(stderr, "OBJPROBE   leaf %d size %5d T=(%.3f %.3f %.3f) w=%.3f\n",
                              q, ss, t[0], t[1], t[2], t[3]);
                  }
              } }
            /* Backdrop impostors the PAN_ prefix above does not catch: retail
               names the same job TRN_PANARAMA* / *_WORLD_LOD in some bundles, so
               they were reaching the world as ordinary opaque TERRAIN and walling
               the camera in (Milestone 75). Family test first -- it is free, and
               the geometry measure below allocates. */
            if (scene == scene0) {
                N2Geom vg;
                int impostor = n2_impostor_atlas(slot, nslot) ||
                    (n2_vista_family(anm) &&
                     n2_obj_geom(d, ds, ds + size, objm, &vg) &&
                     n2_is_vista_impostor(anm, &vg));
                if (impostor) {
                    if (!n2_vista_out) { n2_obj_vista++; o = ds + size; continue; }  /* dropped */
                    scene = n2_vista_out; n2_vista_objs++; n2_vista_fam++;
                }
            }
            N2Leaf vtx[64], idx[64]; int nv = 0, ni = 0;
            n2_find_leaves(d, ds, ds + size, 0x00134B01u, vtx, &nv, 64);
            n2_find_leaves(d, ds, ds + size, 0x00134B03u, idx, &ni, 64);
            int pairs = nv < ni ? nv : ni;
            /* the skybox shell is kept now (Phase 21: rendered camera-locked,
               depth-write off) so its absurd span must skip the size-safety
               cull that still guards every other category. */
            int cull = (cat != N2_SKY);
            /* Per-submesh materials for world objects (Milestone 101/M135-S).
             * An object lists SEVERAL 0x134012 slots and its single 0x134B02 leaf
             * partitions the index buffer into ranges, each naming its slot by
             * mat_id -- the same linkage the car path already uses. Binding one
             * key per object (the last slot) put a 64x64 intersection tile over
             * a whole carriageway whose geometry is 91% lane/shoulder strips
             * (M100, TRN_SH_ROADA_CHOP_A13_R7: mat_id 2 owns 9 of 105 indices).
             * Emit one mesh per range instead. Anything that does not verify --
             * no records, several index leaves, a mat_id out of range, an empty
             * or unresolved slot, or ranges that do not chain from 0 -- falls
             * straight through to the unchanged single-mesh path below. */
            int sub_ok = 0;
            N2Sub sub[64]; int nsub = 0;
            int fb_why = -1; long fb_idx = 0, fb_chain = 0;   /* M102 census only */
            if (cat != N2_GLOW && pairs == 1) {
                nsub  = n2_mesh_submeshes(d, ds, ds + size, sub, 64);
                if (nsub > 0 && nslot > 0) {
                    const unsigned char *ib0 = d + idx[0].off;
                    int ibytes = (int)idx[0].size, ip = 0;
                    while (ip + 2 <= ibytes && ib0[ip] == 0x11 && ib0[ip+1] == 0x11) ip += 2;
                    long avail = (ibytes - ip) / 2;
                    sub_ok = 1;
                    long chain = 0;
                    for (int a = 0; a < nsub && sub_ok; a++) {
                        if (sub[a].mat >= (uint32_t)nslot)
                            { sub_ok = 0; fb_why = N2_FB_BADSLOT; if (n2_m102) n2_m102_bad[0]++; }
                        else if (!slot[sub[a].mat])
                            { sub_ok = 0; fb_why = N2_FB_BADSLOT; if (n2_m102) n2_m102_bad[1]++; }
                        else if ((long)sub[a].start != chain)
                            { sub_ok = 0; fb_why = N2_FB_MALFORMED; }   /* contiguous */
                        else if (sub[a].count < 3) { sub_ok = 0; fb_why = N2_FB_MALFORMED; }
                        else if (chain + (long)sub[a].count > avail)
                            { sub_ok = 0; fb_why = N2_FB_MALFORMED; }
                        else chain += (long)sub[a].count;
                    }
                    /* The records partition every WHOLE triangle; the leaf may
                       carry one spare u16 of alignment padding (measured: avail%3
                       is 0 or 1, never 2). Require the partition to end exactly
                       at the last whole triangle so a short chain can never
                       silently drop geometry. */
                    if (sub_ok && chain != avail - avail % 3)
                        { sub_ok = 0; fb_why = N2_FB_MALFORMED; }
                    fb_chain = chain;
                }
            }
            if (n2_m102 && (cat == N2_ROAD || cat == N2_TERRAIN)) {
                /* usable indices across every pair, post-filler */
                for (int k = 0; k < pairs; k++) {
                    const unsigned char *ib0 = d + idx[k].off;
                    int ibytes = (int)idx[k].size, ip = 0;
                    while (ip + 2 <= ibytes && ib0[ip] == 0x11 && ib0[ip+1] == 0x11) ip += 2;
                    fb_idx += (ibytes - ip) / 2;
                }
                int why = N2_FB_OK;
                if (sub_ok) why = N2_FB_OK;
                else if (fb_why >= 0) why = fb_why;
                else if (pairs != 1) why = N2_FB_MULTILEAF;
                else {
                    N2Leaf sm[8]; int nsm = 0;
                    n2_find_leaves(d, ds, ds + size, 0x00134B02u, sm, &nsm, 8);
                    why = (nsm == 0) ? N2_FB_NOREC
                        : (nsm  > 1) ? N2_FB_MULTILEAF : N2_FB_MALFORMED;
                }
                if (pairs > 0) {
                    int ns0 = n2_m102_ns[why];
                    n2_m102_note(why, anm, cat, nslot, nsub, pairs,
                                 sub_ok ? fb_chain : fb_idx, tk,
                                 nslot ? slot[0] : 0, d, vtx[0], objm);
                    if (n2_m102_ns[why] > ns0)
                        n2_m102_note2(&n2_m102_s[why][ns0], d, ds, ds + size,
                                      slot, nslot, idx[0]);
                }
            }
            if (sub_ok) {
                for (int a = 0; a < nsub; a++) {
                    int before = scene->count;
                    /* Resolvability is a PER-SUBMESH question (M103). A record's
                       own slot key wins whenever this region's TPK set can supply
                       it; a slot that lives in a pack we do not ship falls back to
                       the object's `last` key for THAT RANGE ONLY, which is
                       exactly what the whole object used to get. Geometry and the
                       index partition are identical either way -- only the key
                       differs -- so nothing is dropped or duplicated. */
                    uint32_t authored = slot[sub[a].mat];
                    /* A light-pool card has no diffuse map anywhere to fall
                       back to; emitting it means painting a sibling texture
                       across it. Drop the range instead. */
                    if (n2_slot_is_lightpool(authored)) continue;
                    /* SKYDOME's two proven slots live in shared LOC4, so they
                       are intentionally absent from the region-local key set.
                       Preserve those authored keys for world_bind_textures to
                       resolve later; applying the generic regional fallback
                       here collapsed dome+cap onto one texture. */
                    uint32_t sk = cat == N2_SKY
                                ? authored : n2_resolve_key(authored, keys, nkeys);
                    int exact = sk != 0;
                    if (!sk) { sk = tk; if (n2_m102) n2_m102_rng_unres++; }
                    else if (n2_m102) n2_m102_rng_res++;
                    int stride=n2_world_vertex_stride(d,ds,ds+size,vtx[0]);
                    n2_add_pair(d, vtx[0], idx[0], cat, scene, stride, stride==36?28:16, stride==36?24:12, cull,
                                  sk, objm,
                                  (long)sub[a].start, (long)sub[a].count,
                                  (unsigned char)N2_DRAW_OPAQUE);
                    for (int m2 = before; m2 < scene->count; m2++) {
                        scene->meshes[m2].mat_exact = (unsigned char)exact;
                        scene->meshes[m2].scen = (unsigned char)sc;
                        snprintf(scene->meshes[m2].sname, sizeof scene->meshes[m2].sname,
                                 "%.31s", anm);
                    }
                }
            } else {
                int exact_single_slot = nslot == 1 && slot[0] != 0;
                for (int k = 0; k < pairs; k++) {
                    int before = scene->count;
                    int stride=n2_world_vertex_stride(d,ds,ds+size,vtx[k]);
                    n2_add_pair(d, vtx[k], idx[k], cat, scene, stride, stride==36?28:16, stride==36?24:12, cull,
                                  tk, objm, 0, -1,
                                  (unsigned char)N2_DRAW_OPAQUE);
                    for (int m2 = before; m2 < scene->count; m2++) {
                        scene->meshes[m2].mat_exact =
                            (unsigned char)exact_single_slot;
                        scene->meshes[m2].scen = (unsigned char)sc;
                        snprintf(scene->meshes[m2].sname,
                                 sizeof scene->meshes[m2].sname, "%.31s", anm);
                    }
                }
            }
            if (scene != scene0) n2_obj_vista++;          /* routed to the vista scene */
            else if (scene0->count > obj_before) n2_obj_emit++;
            else {
                n2_obj_nomesh++;
                if (!pairs) n2_obj_nopair++;
                static const char *pr = (const char *)1;
                if (pr == (const char *)1) pr = getenv("OPENUG2_EMPTY_PROBE");
                if (pr)
                    fprintf(stderr, "EMPTYOBJ %-30s cat %d scen %s leafpairs %d "
                            "T=(%.1f %.1f %.1f)\n", anm[0]?anm:"?", cat,
                            n2_scen_name(sc), pairs, objm[12], objm[13], objm[14]);
            }
        } else if (magic != 0 && (magic >> 28) == 8) {
            n2_walk_meshes(d, ds, ds + size, scene0, keys, nkeys);
        }
        o = ds + size;
    }
}

/* ---- --transform-audit (Milestone 74): GL-free placement forensics ----
 * Mirrors n2_walk_meshes' traversal boundaries exactly (same magics, same
 * recursion rule, same leaf finder, same 24B/uv@16 vertex convention) but
 * builds no scene: it prints each object's placement evidence so the current
 * transform convention can be checked against the alternatives. Diagnostic
 * only -- nothing here is on the render path. */
typedef struct {
    int quota[3];          /* remaining prints: 0 terrain/road, 1 XB, 2 prop */
    int nobj, nmtx;        /* objects seen / with a matrix that passed w-check */
    int n11_hist[5];       /* how many 0x134011 leaves each object owns (4+ = [4]) */
    int nested;            /* objects containing a nested 0x80134010 */
    int bycls[8], mtxbycls[8];
    int rot3x3, trans_only, ident;   /* 3x3 is rotated/scaled / pure translation / full identity */
    float maxdet;
} N2Audit;

static void n2_aabb_local(const unsigned char *d, N2Leaf v, float *mn, float *mx,
                          int *nvert, long *vtxoff) {
    mn[0]=mn[1]=mn[2]=1e30f; mx[0]=mx[1]=mx[2]=-1e30f; *nvert = 0;
    const unsigned char *vb = d + v.off;
    int pad = n2_vertex_filler(vb, (int)v.size, 24), body = (int)v.size - pad;
    *vtxoff = v.off + pad;
    if (body <= 0 || body % 24) return;
    int n = body / 24; const unsigned char *rec = vb + pad;
    for (int i = 0; i < n; i++)
        for (int c = 0; c < 3; c++) {
            float f; memcpy(&f, rec + i*24 + c*4, 4);
            if (f < mn[c]) mn[c] = f; if (f > mx[c]) mx[c] = f;
        }
    *nvert = n;
}

/* AABB of the local box's 8 corners under a transform. conv 0 = current
 * (row-vector: v*M, translation m[12..14]); conv 1 = transposed (M*v,
 * translation m[3,7,11]). */
static void n2_aabb_xform(const float *lmn, const float *lmx, const float *m,
                          int conv, float *mn, float *mx) {
    mn[0]=mn[1]=mn[2]=1e30f; mx[0]=mx[1]=mx[2]=-1e30f;
    for (int k = 0; k < 8; k++) {
        float p[3] = { (k&1)?lmx[0]:lmn[0], (k&2)?lmx[1]:lmn[1], (k&4)?lmx[2]:lmn[2] }, w[3];
        if (conv == 0) {
            w[0] = p[0]*m[0]+p[1]*m[4]+p[2]*m[8] +m[12];
            w[1] = p[0]*m[1]+p[1]*m[5]+p[2]*m[9] +m[13];
            w[2] = p[0]*m[2]+p[1]*m[6]+p[2]*m[10]+m[14];
        } else {
            w[0] = p[0]*m[0]+p[1]*m[1]+p[2]*m[2] +m[3];
            w[1] = p[0]*m[4]+p[1]*m[5]+p[2]*m[6] +m[7];
            w[2] = p[0]*m[8]+p[1]*m[9]+p[2]*m[10]+m[11];
        }
        for (int c = 0; c < 3; c++) { if (w[c]<mn[c]) mn[c]=w[c]; if (w[c]>mx[c]) mx[c]=w[c]; }
    }
}

static void n2_audit_meshes(const unsigned char *d, long beg, long end, N2Audit *a) {
    long o = beg;
    while (o + 8 <= end) {
        uint32_t magic = n2_u32(d + o), size = n2_u32(d + o + 4);
        long ds = o + 8;
        if (magic == 0x80134010u) {
            char anm[40]; n2_mesh_name(d, ds, ds + size, anm, sizeof anm);
            int sc = n2_scen_class(anm);
            float m[16]; int has = n2_obj_matrix(d, ds, ds + size, m);
            N2Leaf h[2]; int n11 = 0;
            n2_find_leaves(d, ds, ds + size, 0x00134011u, h, &n11, 2);
            /* an object is "nested" if a child 0x80134010 lives inside it */
            int nest = 0;
            for (long q = ds; q + 8 <= ds + size; ) {
                uint32_t mg = n2_u32(d+q), sz = n2_u32(d+q+4);
                if (mg == 0x80134010u) { nest = 1; break; }
                if (mg != 0 && (mg >> 28) == 8) { q += 8; continue; }   /* descend */
                q += 8 + sz;
            }
            N2Leaf vtx[64], idx[64]; int nv = 0, ni = 0;
            n2_find_leaves(d, ds, ds + size, 0x00134B01u, vtx, &nv, 64);
            n2_find_leaves(d, ds, ds + size, 0x00134B03u, idx, &ni, 64);

            /* is the 3x3 anything other than identity? If placement were only
               ever a translation, the rotation half would be read from the
               wrong offset (or not stored here at all). */
            { float dev = 0;
              for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) {
                  float e = m[r*4+c] - (r == c ? 1.0f : 0.0f);
                  if (e < 0) e = -e; if (e > dev) dev = e; }
              float det = m[0]*(m[5]*m[10]-m[6]*m[9]) - m[1]*(m[4]*m[10]-m[6]*m[8])
                        + m[2]*(m[4]*m[9]-m[5]*m[8]);
              if (det > a->maxdet) a->maxdet = det;
              if (dev > 1e-3f) a->rot3x3++;
              else if (m[12] || m[13] || m[14]) a->trans_only++;
              else a->ident++; }

            a->nobj++; a->nmtx += has; a->nested += nest;
            a->n11_hist[n11 > 4 ? 4 : n11]++;
            if (sc >= 0 && sc < 8) { a->bycls[sc]++; a->mtxbycls[sc] += has; }

            int b = (sc == N2_SC_TERRAIN) ? 0 : (sc == N2_SC_BUILDING) ? 1 :
                    (sc == N2_SC_PROP || sc == N2_SC_STRUCT || sc == N2_SC_WALL) ? 2 : -1;
            if (b >= 0 && a->quota[b] > 0 && nv > 0) {
                a->quota[b]--;
                float lmn[3], lmx[3], cmn[3], cmx[3], tmn[3], tmx[3];
                int nvert; long voff;
                n2_aabb_local(d, vtx[0], lmn, lmx, &nvert, &voff);
                n2_aabb_xform(lmn, lmx, m, 0, cmn, cmx);
                n2_aabb_xform(lmn, lmx, m, 1, tmn, tmx);
                printf("\n%-28s %-8s objoff=0x%08lx vtxoff=0x%08lx nvert=%d "
                       "leaves(11/4B01/4B03)=%d/%d/%d nested=%d\n",
                       anm[0] ? anm : "(unnamed)", n2_scen_name(sc), o, voff, nvert,
                       n11, nv, ni, nest);
                printf("  local   AABB   x[%9.2f %9.2f] y[%9.2f %9.2f] z[%9.2f %9.2f]\n",
                       lmn[0], lmx[0], lmn[1], lmx[1], lmn[2], lmx[2]);
                printf("  matrix present=%d   m[12..14]=(%10.2f %10.2f %10.2f)  "
                       "m[3,7,11]=(%10.2f %10.2f %10.2f)\n",
                       has, m[12], m[13], m[14], m[3], m[7], m[11]);
                printf("  world(current) x[%9.2f %9.2f] y[%9.2f %9.2f] z[%9.2f %9.2f]\n",
                       cmn[0], cmx[0], cmn[1], cmx[1], cmn[2], cmx[2]);
                printf("  world(transp)  x[%9.2f %9.2f] y[%9.2f %9.2f] z[%9.2f %9.2f]\n",
                       tmn[0], tmx[0], tmn[1], tmx[1], tmn[2], tmx[2]);
            }
        } else if (magic != 0 && (magic >> 28) == 8) {
            n2_audit_meshes(d, ds, ds + size, a);
        }
        o = ds + size;
    }
}

static void n2_transform_audit(const unsigned char *d, long len, const char *rn) {
    N2Audit a; memset(&a, 0, sizeof a);
    a.quota[0] = a.quota[1] = a.quota[2] = 3;
    printf("transform-audit: %s (%ld MB)\n", rn, len >> 20);
    n2_audit_meshes(d, 0, len, &a);
    printf("\n-- summary --------------------------------------------------\n");
    printf("objects=%d  matrix-passed-w-check=%d (%.1f%%)  nested 0x80134010=%d\n",
           a.nobj, a.nmtx, a.nobj ? 100.0*a.nmtx/a.nobj : 0.0, a.nested);
    printf("0x134011 leaves per object: 0=%d 1=%d 2=%d 3=%d 4+=%d\n",
           a.n11_hist[0], a.n11_hist[1], a.n11_hist[2], a.n11_hist[3], a.n11_hist[4]);
    printf("3x3: rotated/scaled=%d  translation-only=%d  full identity=%d  max det=%.4f\n",
           a.rot3x3, a.trans_only, a.ident, a.maxdet);
    for (int c = 1; c <= N2_SC_OTHER; c++)
        if (a.bycls[c]) printf("  %-9s objects=%5d  with matrix=%5d (%.1f%%)\n",
                               n2_scen_name(c), a.bycls[c], a.mtxbycls[c],
                               100.0*a.mtxbycls[c]/a.bycls[c]);
}

static void n2_census_walk(const unsigned char *d, long beg, long end,
                           const char *rn, float thresh, int *nobj, int *nbig) {
    long o = beg;
    while (o + 8 <= end) {
        uint32_t magic = n2_u32(d + o), size = n2_u32(d + o + 4);
        long ds = o + 8;
        if (magic == 0x80134010u) {
            char anm[40]; n2_mesh_name(d, ds, ds + size, anm, sizeof anm);
            (*nobj)++;
            float m[16]; n2_obj_matrix(d, ds, ds + size, m);
            N2Geom g;
            if (n2_obj_geom(d, ds, ds + size, m, &g) && g.xyspan >= thresh) {
                (*nbig)++;
                int cat = n2_mesh_category(d, ds, ds + size);
                /* order must match the enum at the top: ROAD=0 TERRAIN=1 OTHER=2 SKY=3 GLOW=4 */
                static const char *cn[] = { "ROAD","TERRAIN","OTHER","SKY","GLOW" };
                uint32_t cslot[64];
                int ncslot = n2_mesh_texslots(d, ds, ds + size, cslot, 64);
                printf("%-11s %-28s %-7s %-8s %8.0f %8.0f %7ld  "
                       "dom(%5.2f %5.2f %5.2f) planar %.3f  %s\n",
                       rn, anm[0] ? anm : "(unnamed)",
                       (cat >= 0 && cat <= 4) ? cn[cat] : "?",
                       n2_scen_name(n2_scen_class(anm)),
                       g.xyspan, g.zspan, g.tris,
                       g.dom[0], g.dom[1], g.dom[2], g.planarity,
                       !strncmp(anm, "PAN", 3)
                         ? (n2_is_ground_sheet(&g) ? "PAN_ ground sheet (retained)"
                                                   : "PAN_ (culled by prefix)") :
                       n2_impostor_atlas(cslot, ncslot) ? "IMPOSTOR (atlas, culled)" :
                       n2_is_vista_impostor(anm, &g) ? "IMPOSTOR (culled)" :
                         (n2_vista_family(anm) ? "family, geometry-failed" : "retained"));
            }
        } else if (magic != 0 && (magic >> 28) == 8) {
            n2_census_walk(d, ds, ds + size, rn, thresh, nobj, nbig);
        }
        o = ds + size;
    }
}

static void n2_vista_census(const unsigned char *d, long len, const char *rn,
                            float thresh, int hdr) {
    if (hdr)
        printf("%-11s %-28s %-7s %-8s %8s %8s %7s  %-24s %-12s %s\n",
               "region","asset name","cat","class","XYspan","Zspan","tris",
               "dominant normal","planarity","verdict");
    int nobj = 0, nbig = 0;
    n2_census_walk(d, 0, len, rn, thresh, &nobj, &nbig);
    fprintf(stderr, "  %s: %d objects, %d over %.0f m\n", rn, nobj, nbig, thresh);
}

/* Parse a STREAM .BUN into categorized world-space meshes. Returns mesh count. */
static int n2_load_scene(const unsigned char *d, long len, N2Scene *scene,
                         const uint32_t *keys, int nkeys) {
    memset(scene, 0, sizeof(*scene));
    n2_walk_meshes(d, 0, len, scene, keys, nkeys);
    return scene->count;
}

/* Classify a car 0x80134010 mesh by its material name (part name). */
static int n2_car_category(const unsigned char *d, long beg, long end) {
    N2Leaf mat[4]; int nm = 0;
    n2_find_leaves(d, beg, end, 0x00134011u, mat, &nm, 4);
    for (int k = 0; k < nm; k++) {
        const unsigned char *p = d + mat[k].off; long s = mat[k].size;
        for (long i = 0; i + 5 < s; i++) {
            if (p[i] >= 'A' && p[i] <= 'Z') {
                long j = i;
                while (j < s && (p[j]=='_' || (p[j]>='A'&&p[j]<='Z') || (p[j]>='0'&&p[j]<='9'))) j++;
                if (j - i >= 5) {
                    const unsigned char *n = p + i; long L = j - i;
                    if (n2_contains(n,L,"WINDOW") || n2_contains(n,L,"GLASS")) return N2_CAR_GLASS;
                    /* no diffuse texture exists anywhere in the extracted data
                       for ANY light part (verified: not this car's own TPK, not
                       the shared CARS/TEXTURES.BIN, not any file under GLOBAL —
                       exhaustive search) — housings are chrome+lens by material
                       colour, same treatment as glass. BRAKE first: "BRAKELIGHT"
                       contains "LIGHT" too. */
                    if (n2_contains(n,L,"BRAKE") && n2_contains(n,L,"LIGHT"))  return N2_CAR_BRAKELIGHT;
                    if (n2_contains(n,L,"LIGHT") || n2_contains(n,L,"LAMP"))   return N2_CAR_LIGHT;
                    /* Two shipped cars (IMPREZAWRX/LANCEREVO8) store the
                       28-byte name as FRONT_WHEE, with the final L truncated.
                       Keep that authored wheel family out of BODY so the
                       production renderer can bind/instance the real tire. */
                    if (n2_contains(n,L,"TIRE") || n2_contains(n,L,"WHEEL") ||
                        n2_contains(n,L,"FRONT_WHEE") || n2_contains(n,L,"REAR_WHEE"))
                        return N2_CAR_TIRE;
                    /* mechanical compartment detail (engine bay, exhaust pipe):
                       unpainted metal/plastic, not glossy body shell — checked
                       before the generic KIT/BODY catch-all below, since these
                       names also contain "KIT##" and would otherwise match it.
                       Parts that already carry their own texture (e.g. GOLF's
                       engine bay atlas) still use it unchanged; this only
                       changes the flat-colour FALLBACK for cars where the part
                       has no texture of its own (e.g. Miata's engine bay). */
                    if (n2_contains(n,L,"ENGINE") || n2_contains(n,L,"EXHAUST")) return N2_CAR_MECH;
                    if (n2_contains(n,L,"BASE") || n2_contains(n,L,"BODY") ||
                        n2_contains(n,L,"KIT")  || n2_contains(n,L,"STYLE"))   return N2_CAR_BODY;
                    return N2_CAR_MISC;
                }
                i = j;
            }
        }
    }
    return N2_CAR_MISC;
}

/* Locate the KITnn / STYLEnn token inside an extracted name run.
 * Returns 1 = KITnn, 2 = STYLEnn, 0 = neither, and reports the token span so
 * the family key can cut it out. KITW (widebody) fails the digit test and is
 * handled as an always-skip below, not here. */
static int n2_name_variant(const unsigned char *n, long L, int *num,
                           long *tok_at, long *tok_len) {
    for (long q = 0; q + 4 < L; q++)
        if (n[q]=='K'&&n[q+1]=='I'&&n[q+2]=='T'&&
            n[q+3]>='0'&&n[q+3]<='9'&&n[q+4]>='0'&&n[q+4]<='9') {
            *num = (n[q+3]-'0')*10 + (n[q+4]-'0');
            *tok_at = q; *tok_len = 5; return 1;
        }
    for (long q = 0; q + 6 < L; q++)
        if (memcmp(n+q,"STYLE",5)==0 && n[q+5]>='0'&&n[q+5]<='9' && n[q+6]>='0'&&n[q+6]<='9') {
            *num = (n[q+5]-'0')*10 + (n[q+6]-'0');
            *tok_at = q; *tok_len = 7; return 2;
        }
    return 0;
}

/* Enumerate the actual KITnn/STYLEnn variants authored by this car.  The
 * geometry archive is the source of truth: hard-coding KIT01/02 made the
 * debug/customisation path silently hide the other shipped kits (MIATA has
 * KIT01..KIT29).  This is deliberately a byte scan rather than a second tree
 * walk; the tokens only occur in the material-name leaves and the final list
 * is de-duplicated/sorted before it reaches the UI. */
static int n2_car_variant_numbers(const unsigned char *d, long len, int kind,
                                  int *out, int cap) {
    if (!d || len <= 0 || !out || cap <= 0) return 0;
    int n = 0;
    for (long i = 0; i + (kind == 1 ? 5 : 7) < len; i++) {
        int match = kind == 1
                  ? d[i]=='K' && d[i+1]=='I' && d[i+2]=='T'
                  : d[i]=='S' && d[i+1]=='T' && d[i+2]=='Y' && d[i+3]=='L' && d[i+4]=='E';
        long p = i + (kind == 1 ? 3 : 5);
        if (!match || d[p] < '0' || d[p] > '9' ||
            d[p+1] < '0' || d[p+1] > '9') continue;
        int v = (d[p]-'0')*10 + d[p+1]-'0', seen = 0;
        for (int q = 0; q < n; q++) if (out[q] == v) { seen = 1; break; }
        if (seen || n >= cap) continue;
        out[n++] = v;
    }
    for (int i = 1; i < n; i++) {
        int v = out[i], j = i;
        while (j > 0 && out[j-1] > v) { out[j] = out[j-1]; j--; }
        out[j] = v;
    }
    return n;
}

/* A wide body is one shell with both bumpers and the skirts in it, and has its own doors, panels and sills. */
static int n2_wide_covers(const char *name) {
    return strstr(name,"_BODY") || strstr(name,"_DOOR") || strstr(name,"_FRONT_BUMP") || strstr(name,"_REAR_BUMP") || strstr(name,"_SKIRT");
}
static int n2_wide_number(const char *name) {   /* nn of KITWnn, 0 of any other name */
    const char *w=strstr(name,"KITW");
    return w && w[4]>='0' && w[4]<='9' && w[5]>='0' && w[5]<='9'?(w[4]-'0')*10+w[5]-'0':0;
}
static int n2_car_part(const char *name) {
    if(n2_wide_number(name))return N2_PART_WIDE;
    if(strstr(name,"_FRONT_BUMP"))return N2_PART_FRONT;
    if(strstr(name,"_REAR_BUMP"))return N2_PART_REAR;
    if(strstr(name,"_SKIRT"))return N2_PART_SKIRT;
    if(strstr(name,"_HOOD"))return N2_PART_HOOD;
    if(strstr(name,"_HEADLIGH"))return N2_PART_HEADLIGHT;
    if(strstr(name,"_BRAKELIG"))return N2_PART_TAILLIGHT;
    if(strstr(name,"_ENGINE"))return N2_PART_ENGINE;
    if(strstr(name,"_TRUNK_AUDIO"))return N2_PART_AUDIO;
    if(strstr(name,"_EXHAUST"))return N2_PART_EXHAUST;
    if(strstr(name,"_SPOILER"))return N2_PART_SPOILER;
    return -1;
}

/* Car names are uppercase. The generic world-name reader also accepts
 * lowercase and can mistake binary header bytes for a name (HUMMER KIT16). */
static void n2_car_mesh_name(const unsigned char *d,long beg,long end,char out[64]) {
    out[0]=0;N2Leaf leaves[4];int count=0;
    n2_find_leaves(d,beg,end,0x00134011u,leaves,&count,4);
    for(int k=0;k<count;k++) {
        const unsigned char *p=d+leaves[k].off;long size=leaves[k].size;
        for(long i=0;i+5<size;i++)if(p[i]>='A' && p[i]<='Z') {
            long j=i;
            while(j<size && (p[j]=='_' || (p[j]>='A'&&p[j]<='Z') || (p[j]>='0'&&p[j]<='9')))j++;
            /* Some wide-body records put a short uppercase token (e.g.
               AP7XC) before the actual G35_KITW03_BODY_A name. A car part
               name always has a separator; do not promote that token into a
               mesh name and accidentally render every unselected KITW body. */
            if(j-i>=5 && memchr(p+i,'_',(size_t)(j-i))) {
                int n=j-i<63?(int)(j-i):63;memcpy(out,p+i,(size_t)n);out[n]=0;return;
            }
            i=j;
        }
    }
}

/* Classify a car mesh against the active profile.
 * Returns 1 = skip outright. Otherwise reports the variant token and the
 * family key (name minus that token minus any _A.._D LOD suffix) so
 * n2_car_apply_config can let an aftermarket part shadow the stock one.
 *
 * A car GEOMETRY.BIN overlays every customization option at once, so the
 * walk keeps only what the profile can use: the shared/un-tokened parts,
 * KIT00 (the base car), the selected KITnn, and the selected STYLEnn. */
static int n2_car_is_variant(const unsigned char *d, long beg, long end,
                             const N2CarConfig *cfg,
                             int *out_kind, int *out_num, uint32_t *out_fam) {
    if (out_kind) *out_kind = 0;
    if (out_num)  *out_num  = 0;
    if (out_fam)  *out_fam  = 0;
    char name[64];n2_car_mesh_name(d,beg,end,name);
    const unsigned char *n=(const unsigned char *)name;long L=strlen(name);
    int wide=n2_wide_number(name),wide_on=cfg->parts[N2_PART_WIDE];
    if(strstr(name,"DECAL") || (wide_on?n2_wide_covers(name) && wide+1!=wide_on:wide))return 1;
    if(!wide && (strstr(name,"KITW") || strstr(name,"WIDE")))return 1;
    int num=0;long ta=0,tl=0;
    int kind=n2_name_variant(n,L,&num,&ta,&tl);
    if(wide) {kind=1;num=wide;ta=strstr(name,"KITW")-name;tl=6;}
    int part=n2_car_part(name),choice=part>=0?cfg->parts[part]:0;
    if(choice>=1000)return 1;
    if(choice>0) {
        int wanted_kind=(choice-1)/100+1,wanted_num=(choice-1)%100;
        if(kind && !(kind==1 && num==0) && (kind!=wanted_kind || num!=wanted_num))return 1;
    } else {
        if(kind==1 && num!=0 && num!=cfg->body_kit)return 1;
        /* A hood choice cannot also select matching light/engine styles.
         * Untyped libraries retain the legacy hood_style selector. */
        if(kind==2 && (num!=cfg->hood_style || (part>=0 && part!=N2_PART_HOOD)))return 1;
    }
    if(out_kind)*out_kind=kind;
    if(out_num)*out_num=num;
    if(out_fam && L>=5) {
        long e=L;if(e>=2 && n[e-2]=='_' && n[e-1]>='A' && n[e-1]<='D')e-=2;
        uint32_t h=2166136261u;
        for(long q=0;q<e;q++) {if(kind && q>=ta && q<ta+tl)continue;h^=n[q];h*=16777619u;}
        *out_fam=h?h:1u;
    }
    return 0;
}

/* Let selected aftermarket parts shadow their stock counterparts.
 * KIT00 supplies the whole car; a selected KITnn or STYLEnn supplies a few
 * replacement families. Wherever both provide the same family, drop KIT00's.
 * Runs before the LOD collapse, so the winner still picks its best tier. */
static void n2_car_apply_config(N2Scene *s, const N2CarConfig *cfg) {
    (void)cfg; /* the parser already filtered every independent selection */
    int n = s->count;
    char *drop = (char *)calloc((size_t)(n ? n : 1), 1);
    if (!drop) return;                                /* OOM: keep everything */
    /* Mark first, compact after. Removing inline while scanning would move the
       anchor mesh out from under the loop (swap-with-last can relocate i
       itself), which silently skips shadowing and leaves both the stock and
       the aftermarket part drawn on top of each other. */
    for (int i = 0; i < n; i++) {
        int sel = (s->meshes[i].vkind == 1 && s->meshes[i].vnum != 0)
               || (s->meshes[i].vkind == 2);
        if (!sel || !s->meshes[i].famkey) continue;
        for (int j = 0; j < n; j++)
            if (j != i && s->meshes[j].vkind == 1 && s->meshes[j].vnum == 0 &&
                (s->meshes[j].famkey == s->meshes[i].famkey ||
                 ((s->meshes[i].car_part==N2_PART_HEADLIGHT+1 ||
                   s->meshes[i].car_part==N2_PART_TAILLIGHT+1 ||
                   (s->meshes[i].car_part==N2_PART_HOOD+1 &&
                    !s->meshes[i].car_under && !s->meshes[j].car_under)) &&
                   s->meshes[i].car_part==s->meshes[j].car_part)))
                drop[j] = 1;
    }
    int w = 0;
    for (int i = 0; i < n; i++) {
        if (drop[i]) { free(s->meshes[i].verts); free(s->meshes[i].idx); free(s->meshes[i].vcol); continue; }
        if (w != i) s->meshes[w] = s->meshes[i];
        w++;
    }
    s->count = w;
    free(drop);
}

/* LOD family key: FNV-1a of the part name with any trailing _A.._D suffix
 * stripped, so every tier of one part hashes alike.
 *
 * Car geometry stores each part several times at descending detail. MOST
 * families spell the tier as a suffix (BASE_A/_B/_C, BODY_A.._D, WHEEL_A..),
 * but NOT all: the name field is a fixed-width buffer, and parts with long
 * names have the suffix truncated off entirely — MIATA_KIT00_HEADLIGHT_LEFT_
 * and both side mirrors are byte-identical across all three of their tiers
 * (verified by raw hex dump). So a suffix test alone cannot see those, which
 * is why they kept rendering stacked. Hashing the stripped name groups both
 * spellings; n2_car_dedupe_lod then resolves each group spatially. */
static uint32_t n2_car_name_key(const unsigned char *d, long beg, long end) {
    char name[64]; n2_car_mesh_name(d,beg,end,name);
    size_t L=strlen(name);
    if(!L)return 0;
    if(L>=2 && name[L-2]=='_' && name[L-1]>='A' && name[L-1]<='D')L-=2;
    uint32_t h=2166136261u;
    for(size_t q=0;q<L;q++){h^=(unsigned char)name[q];h*=16777619u;}
    return h?h:1u;
}

static void n2_mesh_bbox(const N2Mesh *m, float *bb) {
    bb[0]=bb[2]=bb[4] = 1e30f; bb[1]=bb[3]=bb[5] = -1e30f;
    for (int v = 0; v < m->nverts; v++) {
        const float *p = m->verts + v*5;
        for (int c = 0; c < 3; c++) {
            if (p[c] < bb[2*c])   bb[2*c]   = p[c];
            if (p[c] > bb[2*c+1]) bb[2*c+1] = p[c];
        }
    }
}

/* Intersection volume as a fraction of the SMALLER box. 0 when disjoint, or
 * when either box is degenerate (a flat quad has zero volume) — that case
 * errs toward keeping both meshes, which is the safe direction. */
static float n2_bbox_overlap(const float *a, const float *b) {
    float ov = 1.0f, va = 1.0f, vb = 1.0f;
    for (int c = 0; c < 3; c++) {
        float lo = a[2*c]   > b[2*c]   ? a[2*c]   : b[2*c];
        float hi = a[2*c+1] < b[2*c+1] ? a[2*c+1] : b[2*c+1];
        if (hi <= lo) return 0.0f;
        ov *= hi - lo;
        va *= a[2*c+1] - a[2*c];
        vb *= b[2*c+1] - b[2*c];
    }
    float mn = va < vb ? va : vb;
    return mn > 1e-9f ? ov / mn : 0.0f;
}

/* Collapse each LOD family to its highest-detail tier.
 *
 * Two meshes are the same part only if they share a name key AND their
 * bounding boxes genuinely overlap. Both halves matter, and a fleet sweep
 * proved why neither alone is safe:
 *   - name alone is wrong: truncation makes L/R pairs collide (LANCEREVO8 and
 *     IMPREZAWRX both have SIX meshes reading "..._KIT00_HEADLIGHT_"), and on
 *     HUMMER/GOLF/MUSTANGGT/NAVIGATOR some same-named DOOR_PANEL / DOOR_SILL /
 *     BRAKELIGHT nodes are distinct parts sitting apart. Deduping those by
 *     name would delete real geometry. The overlap gate keeps them: the
 *     anchor only absorbs meshes sharing its space, so the right-hand
 *     headlight simply starts its own group.
 *   - file order is wrong: keeping the first occurrence loses detail, because
 *     the tiers are NOT always stored best-first. Seven parts across the fleet
 *     (GOLF/PEUGOT/RSX roofs, CIVIC/RX8 brakelights, SUPRA/FOCUS skirts) store
 *     a later tier with MORE vertices than the one named _A.
 * Hence: group spatially, then keep max vertex count.
 *
 * COMPLETE-TIER SELECTION (M135). The unit of the decision above this line was
 * always "the part," but it used to be scored and dropped per emitted MESH,
 * not per source object. Since n2_walk_car (M135) now splits a car object by
 * material class as well as by texture, two tiers of the same part need not
 * split into the same slices -- a lower tier can lack a glass slice entirely.
 * Comparing meshes independently either orphans the winning tier's unmatched
 * slice (its derived namekey almost never collides with anything, so it is
 * simply never compared against anything and is dropped or kept in isolation)
 * or, worse, lets a LOSING tier's unmatched slice survive untouched next to
 * the winner, producing a visible duplicate. So the comparison unit here is
 * the TIER (every slice sharing one n2_walk_car-assigned tierid): one union
 * bounding box, one score, kept or dropped as a whole. Scored by SUMMED
 * INDEX COUNT across a tier's slices, not summed vertex count -- n2_add_pair
 * duplicates the entire source vertex array per split slice, so a heavily
 * split tier would otherwise win purely for having more slices, independent
 * of how much triangle detail it actually contributes. Tie-break: exactly the
 * old rule, transplanted -- the earlier-encountered tier in the forward scan
 * wins ties (strictly-greater-only replaces the running best).
 *
 * SPATIAL ANCHOR (M135-R hardening). Family membership below is decided
 * against the group's FIRST tier (`a`), fixed for the whole inner scan --
 * never against whichever tier currently holds `best`. See the comment at
 * the loop itself for why a shifting anchor is a real bug, not just a style
 * preference: it lets a spatially-unrelated third tier get pulled into (and
 * dropped from) a group purely because the running best changed. */
#define N2_LOD_OVERLAP 0.4f
static void n2_car_dedupe_lod(N2Scene *s) {
    int n = s->count;
    if (n < 2) return;
    float (*bb)[6] = (float (*)[6])malloc((size_t)n * sizeof *bb);
    char *drop = (char *)calloc((size_t)n, 1);
    if (!bb || !drop) { free(bb); free(drop); return; }   /* OOM: keep everything */
    for (int i = 0; i < n; i++) n2_mesh_bbox(&s->meshes[i], bb[i]);

    typedef struct { uint32_t tierid; int rep; float bb[6]; long score; } N2CarTier;
    N2CarTier *tiers = (N2CarTier *)malloc((size_t)n * sizeof *tiers);
    if (!tiers) { free(bb); free(drop); return; }        /* OOM: keep everything */
    int nt = 0;
    for (int i = 0; i < n; i++) {
        uint32_t tid = s->meshes[i].tierid;
        int t = -1;
        for (int q = 0; q < nt; q++) if (tiers[q].tierid == tid) { t = q; break; }
        if (t < 0) {
            t = nt++;
            tiers[t].tierid = tid; tiers[t].rep = i; tiers[t].score = 0;
            for (int c = 0; c < 6; c++) tiers[t].bb[c] = bb[i][c];
        } else {
            if (s->meshes[i].nidx > s->meshes[tiers[t].rep].nidx) tiers[t].rep = i;
            for (int c = 0; c < 3; c++) {
                if (bb[i][2*c]   < tiers[t].bb[2*c])   tiers[t].bb[2*c]   = bb[i][2*c];
                if (bb[i][2*c+1] > tiers[t].bb[2*c+1]) tiers[t].bb[2*c+1] = bb[i][2*c+1];
            }
        }
        tiers[t].score += s->meshes[i].nidx;
    }
    char *tdrop = (char *)calloc((size_t)nt, 1);
    if (!tdrop) { free(bb); free(drop); free(tiers); return; }   /* OOM: keep everything */
    for (int a = 0; a < nt; a++) {
        if (tdrop[a] || !s->meshes[tiers[a].rep].namekey) continue;
        int best = a;
        /* Family membership (M135-R hardening) is decided against tier `a`'s
           OWN namekey/bbox, fixed for this whole group -- never against
           whichever tier currently holds `best`. `best` only tracks the
           highest-scoring survivor so far; using ITS bbox as the anchor
           would make membership order/score-dependent: if a<->b overlap and
           b<->c overlap but a and c do NOT, re-anchoring on b after b beats a
           would wrongly let c join (and lose to) the group through b, even
           though the group's actual anchor (a) has nothing to do with c.
           Proven with a 3-tier A/B/C regression fixture (fixture F) where B
           has the highest score: A is correctly replaced by B, but C survives
           untouched because it never overlaps A, regardless of B's bbox. */
        for (int c = a + 1; c < nt; c++) {
            if (tdrop[c]) continue;
            if (s->meshes[tiers[c].rep].namekey != s->meshes[tiers[a].rep].namekey) continue;
            if (n2_bbox_overlap(tiers[a].bb, tiers[c].bb) < N2_LOD_OVERLAP) continue;
            if (tiers[c].score > tiers[best].score) { tdrop[best] = 1; best = c; }
            else tdrop[c] = 1;
        }
    }
    for (int i = 0; i < n; i++) {
        uint32_t tid = s->meshes[i].tierid;
        for (int t = 0; t < nt; t++)
            if (tiers[t].tierid == tid) { if (tdrop[t]) drop[i] = 1; break; }
    }
    free(tiers); free(tdrop);

    int w = 0;
    for (int i = 0; i < n; i++) {
        if (drop[i]) { free(s->meshes[i].verts); free(s->meshes[i].idx); free(s->meshes[i].vcol); continue; }
        if (w != i) s->meshes[w] = s->meshes[i];
        w++;
    }
    s->count = w;
    free(bb); free(drop);
}

/* FULLROOF is the closed-panel alternative to ROOF's sunroof assembly.
 * Four stock cars contain both; drawing both puts opaque triangles over the
 * glass. Keep FULLROOF only when this variant has no ROOF counterpart. */
static void n2_car_source_name(const unsigned char *d,long len,
                               const N2Mesh *m,char out[64]) {
    out[0]=0;
    long off=m->car_source;
    if(off<8 || off>len)return;
    uint32_t size=n2_u32(d+off-4);
    if(size>(uint32_t)(len-off))return;
    n2_car_mesh_name(d,off,off+size,out);
}
static void n2_car_select_roof(const unsigned char *d,long len,N2Scene *s) {
    char *drop=(char *)calloc((size_t)(s->count?s->count:1),1);
    if(!drop)return;
    for(int i=0;i<s->count;i++) {
        const N2Mesh *m=s->meshes+i;
        char name[64];n2_car_source_name(d,len,m,name);
        if(!strstr(name,"_FULLROOF_"))continue;
        for(int j=0;j<s->count;j++) {
            const N2Mesh *other=s->meshes+j;
            if(other->vkind!=m->vkind || other->vnum!=m->vnum)continue;
            char alternative[64];n2_car_source_name(d,len,other,alternative);
            if(strstr(alternative,"_ROOF_") && !strstr(alternative,"_FULLROOF_"))
                {drop[i]=1;break;}
        }
    }
    int w=0;
    for(int i=0;i<s->count;i++) {
        N2Mesh *m=s->meshes+i;
        if(drop[i]){free(m->verts);free(m->idx);free(m->vcol);}
        else {if(w!=i)s->meshes[w]=*m;w++;}
    }
    s->count=w;free(drop);
}

/* Plastic trim within N2_CAR_BODY: bumpers and rocker skirts are moulded
 * polyurethane, not the metal body shell, and carry their own name tokens
 * (verified real, fleet-wide: MIATA/GOLF/HUMMER/350Z/SKYLINE all have
 * <CAR>_KIT00_FRONT_BUMPER_*, REAR_BUMPER_*, SKIRT_* — the stock KIT00 set
 * that survives n2_car_is_variant). Used to dial back specular/gloss so
 * they read as a duller material than the painted panels around them. */
static int n2_car_is_trim(const unsigned char *d, long beg, long end) {
    N2Leaf mat[4]; int nm = 0;
    n2_find_leaves(d, beg, end, 0x00134011u, mat, &nm, 4);
    for (int k = 0; k < nm; k++) {
        const unsigned char *p = d + mat[k].off; long s = mat[k].size;
        if (n2_contains(p, s, "BUMPER") || n2_contains(p, s, "SKIRT")) return 1;
    }
    return 0;
}

/* Soft-top vs painted roof: the shipped data draws no distinction (M111).
 * Every car has a *_KIT00_ROOF_* part -- hardtops included -- and on all five
 * cars measured (HUMMER, MIATA, MUSTANGGT, 350Z, ECLIPSE) the roof's 0x134012
 * slot list is a subset of its own *_KIT00_BODY_* slots, i.e. the same body
 * texture keys. There is no material, texture or naming discriminator to key a
 * canvas rule on, so ROOF is treated as ordinary body panel and rendered from
 * its own material like every other body mesh. The previous name-substring rule
 * forced (0.035, 0.032, 0.030) on all of them, which is where the black Hummer
 * roof came from. */

/* <CAR>_SKIN1 names the car's badge and trim atlas in every geometry file, but no
 * TEXTURES.BIN record carries that key: 0 of the 54 shipped cars. Unresolved, the
 * ECLIPSE lettering on the tail panel drew as bare dark plastic. The art is there,
 * under other keys, as the colour 512x512 sheet beside its grey masks. CARSKIN is
 * body paint, so it never takes the atlas. Set by the caller before loading a car. */
static uint32_t g_car_skin_slot, g_car_skin_atlas;
/* The two tail-lamp slots are the same keys in every car (45 uses on ECLIPSE,
 * SUPRA and RX7 alike) and are never a TEXTURES.BIN record either: the off and
 * the lit lens. They take the car's red 4:1 lamp sheets, dimmer one first. */
#define N2_SLOT_LAMP_OFF 0xd947f346u
#define N2_SLOT_LAMP_ON  0x02b52399u
static uint32_t g_car_lamp_off, g_car_lamp_on;
static uint32_t n2_car_skin_key(uint32_t slot, uint32_t material) {
    if (!slot) return 0;
    if (slot == N2_SLOT_LAMP_OFF) return g_car_lamp_off;
    if (slot == N2_SLOT_LAMP_ON) return g_car_lamp_on;
    return slot == g_car_skin_slot && material != 0xd6d6080au ? g_car_skin_atlas : 0;
}

/* Find this mesh's bound diffuse: scan its 0x134012 texture-slot list (8-byte
 * entries: key + 0) for a key present in the car's TPK (keys[]). 0 if none. */
static uint32_t n2_mesh_texkey(const unsigned char *d, long beg, long end,
                               const uint32_t *keys, int nkeys) {
    if (!nkeys) return 0;
    N2Leaf t12[4]; int n12 = 0;
    n2_find_leaves(d, beg, end, 0x00134012u, t12, &n12, 4);
    for (int a = 0; a < n12; a++) {
        const unsigned char *p = d + t12[a].off; long ls = t12[a].size;
        for (long b = 0; b + 4 <= ls; b += 4) {
            uint32_t v = n2_u32(p + b);
            for (int c = 0; c < nkeys; c++) if (v == keys[c]) return v;
        }
    }
    return 0;
}

/* Every key in a mesh's 0x134012 slot list, BY SLOT INDEX (8-byte entries:
 * key + 0), including keys this car's TPK can't resolve — the index is what
 * a 0x134B02 record's mat_id refers to, so gaps must keep their position. */
static int n2_mesh_texslots(const unsigned char *d, long beg, long end,
                            uint32_t *out, int cap) {
    N2Leaf t12[4]; int n12 = 0, n = 0;
    n2_find_leaves(d, beg, end, 0x00134012u, t12, &n12, 4);
    for (int a = 0; a < n12; a++) {
        const unsigned char *p = d + t12[a].off; long ls = t12[a].size;
        for (long b = 0; b + 8 <= ls && n < cap; b += 8) out[n++] = n2_u32(p + b);
    }
    return n;
}

static uint32_t n2_resolve_key(uint32_t v, const uint32_t *keys, int nkeys) {
    if (!v) return 0;
    for (int i = 0; i < nkeys; i++) if (keys[i] == v) return v;
    return 0;   /* absent from supplied packs — caller falls back to paint */
}

/* One 0x134B02 record = one material slice of the index buffer. Layout,
 * decoded from MIATA_KIT00_FRONT_BUMPER_A and cross-checked on BODY_A
 * (60 bytes, after the usual 0x11 filler):
 *   +0  bbox min xyz (3 floats)      +12 index count
 *   +16 bbox max xyz (3 floats)      +28 mat_id  = index into the 0x134012
 *                                                  slot list above
 *   +32 matid: positional index into   +52 index start
 *       the object's own 0x134013
 *       material-hash list (M135; see n2_mesh_matslots / n2_mat_class)
 * The starts/counts chain exactly across the buffer (0->39->1065->1083 =
 * 1143 = the whole index list), which is what confirms the field roles.
 * matid is NOT the same field as mat_id at +28: BODY_A's last record has
 * mat_id 1 but matid 2, and BODY_A only HAS two texture slots (its 0x134013
 * list, separately, has more entries -- verified: GOLF_KIT00_BODY_A's own
 * 0x134013 is [0fedee40, a7366ae6, d6d6080a, 010cb64a, 02a05578], and its
 * dominant 534-index submesh selects matid=2 -> 0xd6d6080a, which is
 * n2_str_hash("CARSKIN") bit for bit. GOLF_BASE_A's 0x134013 list separately
 * contains 0x471a1dca == n2_str_hash("WINDSHIELD") at index 4, selected by
 * three of its submeshes -- one wide front-facing pane plus a mirrored L/R
 * pair, none of which resolve a texture key (glass has none to resolve),
 * exactly the shape real automotive glass would produce. Checked across
 * every one of GOLF's 608 objects / 2171 submesh records: every matid is
 * in-bounds for its own object's 0x134013 list (2171/2171, 100%). */
static int n2_mesh_submeshes(const unsigned char *d, long beg, long end,
                             N2Sub *out, int cap) {
    N2Leaf sm[4]; int nsm = 0;
    n2_find_leaves(d, beg, end, 0x00134B02u, sm, &nsm, 4);
    if (nsm != 1) return 0;                     /* only the simple case */
    const unsigned char *p = d + sm[0].off; long ls = sm[0].size;
    /* This leaf's filler is whole 0x1111 u16 words, exactly like the index leaf.
     * n2_skip_filler eats single 0x11 bytes, so a record whose first bbox float
     * merely ENDS in 0x11 lost one data byte and the leaf then failed body%60
     * (measured: 12 L4RA objects, every one 60k-1 after the byte skip; skipping
     * in pairs gives 60k for all of them -- M104). Local to this leaf; the
     * global n2_skip_filler is unchanged because the vertex and index leaves
     * depend on its current behaviour. */
    int pad = 0;
    while (pad + 2 <= (int)ls && p[pad] == 0x11 && p[pad+1] == 0x11) pad += 2;
    long body = ls - pad;
    if (body <= 0 || body % 60 || body / 60 > cap) return 0;
    int n = (int)(body / 60);
    for (int i = 0; i < n; i++) {
        const unsigned char *q = p + pad + i*60;
        out[i].count = n2_u32(q + 12);
        out[i].mat   = n2_u32(q + 28);
        out[i].matid = n2_u32(q + 32);
        out[i].start = n2_u32(q + 52);
    }
    return n;
}

/* Car-only structural validation of a submesh partition (M135), independent
 * of n2_mesh_submeshes so world/road callers of that function are completely
 * unaffected. Requires: the first range starts at index 0; every later range
 * starts exactly where the previous one ended (no gap, no overlap); every
 * range holds at least one whole triangle; after the last range, at most two
 * orphan indices may remain. Those cannot form a triangle and n2_add_pair's
 * whole-object path already discards the same tail. Requiring byte-for-byte
 * equality rejected real GOLF_KIT00_TRUNK_A (585 useful indices + one orphan)
 * and smeared its small badge texture over the whole trunk. A tail of three or
 * more still means a complete triangle went unclaimed and is rejected. Any
 * other violation falls back to the whole-object path. */
static int n2_car_submesh_partition_ok(const N2Sub *sub, int nsub, long total_idx) {
    if (nsub <= 0 || total_idx <= 0) return 0;
    long want = 0;
    for (int k = 0; k < nsub; k++) {
        if (sub[k].count < 3 || sub[k].count % 3) return 0;
        if ((long)sub[k].start != want) return 0;
        long end = (long)sub[k].start + (long)sub[k].count;
        if (end > total_idx) return 0;
        want = end;
    }
    return total_idx - want < 3;
}

/* Every key in a car object's own 0x134013 list, BY POSITION (8-byte entries:
 * hash + 0, second word unused) -- the list a 0x134B02 record's matid indexes.
 * Values are meaningful across DIFFERENT objects (the same material always
 * hashes the same), but POSITION within the list is per-object, exactly like
 * 0x134012's texture slots, so gaps/order must be kept exactly as stored. */
static int n2_mesh_matslots(const unsigned char *d, long beg, long end,
                            uint32_t *out, int cap) {
    N2Leaf t13[4]; int n13 = 0, n = 0;
    n2_find_leaves(d, beg, end, 0x00134013u, t13, &n13, 4);
    for (int a = 0; a < n13; a++) {
        const unsigned char *p = d + t13[a].off; long ls = t13[a].size;
        for (long b = 0; b + 8 <= ls && n < cap; b += 8) out[n++] = n2_u32(p + b);
    }
    return n;
}

/* Material hashes are recomputed from names found in the local archives:
 * h = 0xFFFFFFFF; for each byte c: h = h*33 + c.
 * WINDSHIELD/CARSKIN were first checked against GOLF material slices;
 * TRAFFICWINDOWS and WINDOWMASK against the full stock fleet. */
#define N2_MAT_WINDSHIELD 0x471a1dcau
#define N2_MAT_TRAFFICWINDOWS 0x1ff8c329u
#define N2_MAT_WINDOWMASK 0x3ed70c43u
#define N2_MAT_CARSKIN    0xd6d6080au
/* DECAL: source alpha-shaped cards, including HUMMER's tow hooks. */
#define N2_MAT_DECAL      0x02a05578u

/* Third material, identified by MEASUREMENT rather than by cracking its name
 * (the hash is one-way; "DULLPLASTIC" == 0x0fedee40 and "MOLDINGS" ==
 * 0x12c9453c do fall out of the same hash and confirm the convention, but this
 * one does not match any candidate tried). What the geometry says, per-submesh
 * vertex bbox, MIATA / GOLF / 350Z:
 *   BASE_A     sub2  480 idx  x[-1.34,+0.51] y[-0.72,+0.72] z[+0.16,+1.02]
 *                    -- full cabin width, floor to roofline: the interior tub
 *   BASE_A     sub0   12 idx  x[-0.63,-0.32] y[+0.09,+0.58] z[+0.53,+0.96]
 *                    -- a small off-centre panel at wheel height
 *   FRONT_WHEEL sub2  48 idx  x/z +-0.29     y[+0.04,+0.19]  -- rim inner face
 *   TRUNK       sub1  30 idx  x[-1.88,-1.29] z[+0.56,+0.69]  -- lid inner face
 * and, decisively, it appears on NO outward panel on any car checked: not the
 * hood, front bumper, door, trunk outer, headlight or skirt, all of which carry
 * CARSKIN there instead. Every occurrence is a surface only visible through an
 * opening. Treating it as unpainted interior is what the placement supports;
 * the actual authored name remains unknown. */
#define N2_MAT_INTERIOR   0x010cb64au
/* Four stock cars also use the literal INTERIOR name hash on their cabin. */
#define N2_MAT_INTERIOR_NAMED 0x2787edabu

/* Independently recomputed with h=h*33+c, starting at UINT32_MAX.
 * Wheel source ranges place RUBBER on the tyre, MAG* on the spokes and
 * DULLPLASTIC on small inserts. Names do not establish retail shader values. */
#define N2_MAT_RUBBER      0x78743ca1u
#define N2_MAT_MAGSILVER   0x22719fa9u
#define N2_MAT_MAGCHROME   0xfd102a92u
#define N2_MAT_MAGGUNMETAL 0x12049251u   /* the face of a fifth of the wheel designs: every Rota, Momo 1, Konig 2, BBS 3 */
#define N2_MAT_DULLPLASTIC 0x0fedee40u
#define N2_MAT_CHROME      0x54949afdu
#define N2_MAT_MOLDINGS    0x12c9453cu
#define N2_MAT_GRILL       0x02dddad9u
/* Shared plate material/texture names: LICENSEPLATE and LICENSE_PLATE. */
#define N2_MAT_LICENSEPLATE 0x4c95c6f8u
#define N2_TEX_LICENSEPLATE 0x029a22f7u
#define N2_MAT_HEADLIGHT   0x9c645529u
#define N2_MAT_HEADLIGHTGLASS 0xa6348ee3u

/* Tail-light assembly materials, cracked with the same h=h*33+c convention and
 * verified against the ten constants above. A tail light is NOT one part: over
 * eight cars' BRAKELIGHT objects the per-submesh material census reads
 *   BRAKELIGHT       596 submeshes  78867 indices   <- the lit lens
 *   BRAKELIGHTGLASS  347            21576           <- clear outer cover
 *   MOLDINGS         343            36819           <- black trim
 *   CARSKIN          120            31059           <- body-coloured surround
 *   f7fc7674         117            12288           <- see below
 *   CLEARPLASTIC     110             5442
 *   CHROME            90            14481
 *   ALUMINUM          35             1602
 *   CARBONFIBRE       12             2196
 * so more than half of the geometry is not the lens, and painting the whole
 * object with the lens emission is what made a tail light read as a flat red
 * sticker with its trim and chrome glowing too. */
#define N2_MAT_BRAKELIGHT      0x05bc3a3cu
#define N2_MAT_BRAKELIGHTGLASS 0xd79597d6u
#define N2_MAT_CLEARPLASTIC    0x33a26cb6u
#define N2_MAT_ALUMINUM        0x2e65e067u
#define N2_MAT_CARBONFIBRE     0x721aff7cu

/* Driver and DECAL cards need holes with depth write. Some DECAL atlases
 * carry pixel alpha despite opaque TPK flags. CARSKIN stays paint coverage. */
static int n2_car_cutout(int cat, int texmode,uint32_t material) {
    return material==N2_MAT_DECAL || (cat==N2_CAR_INTERIOR && texmode!=N2_DRAW_OPAQUE);
}
/* Decal slices (panel gaps, fuel cap, handles, badges) lie on the paint as soft-edged artwork: they are blended
 * over the finished body with their own alpha. Cutting them at half alpha loses every thin line and breaks the
 * rest into dots. */
static int n2_car_blended_decal(int cat,uint32_t material) {
    return material==N2_MAT_DECAL && cat!=N2_CAR_INTERIOR;
}
/* Unresolved material name. It is the only lens on Miata, but coexists
 * with BRAKELIGHT on Golf and also occurs in Supra headlights. Its role
 * cannot be inferred globally from the hash alone. */
#define N2_MAT_BRAKELIGHT_B    0xf7fc7674u

/* Which slice of a tail-light assembly actually emits. 0 means the loader could
 * not trust a single material for the mesh (absent/mixed/invalid), and that
 * keeps the previous whole-object behaviour rather than risking a dark lamp. */
static int n2_brakelight_lens(uint32_t mat) {
    return mat == 0 || mat == N2_MAT_BRAKELIGHT || mat == N2_MAT_BRAKELIGHT_B;
}

/* Use the explicit red lens when the assembly provides one. The unknown
 * fallback material also covers auxiliary surfaces on those assemblies.
 * ponytail: small scene scan; cache assembly roles if profiling warrants it. */
static int n2_car_tail_lens(const N2Scene *car, int index) {
    const N2Mesh *m=car->meshes+index;
    if(m->car_material!=N2_MAT_BRAKELIGHT_B)return n2_brakelight_lens(m->car_material);
    for(int i=0;i<car->count;i++)
        if(car->meshes[i].tierid==m->tierid &&
           car->meshes[i].car_material==N2_MAT_BRAKELIGHT)return 0;
    return 1;
}

static int n2_car_dark_trim(uint32_t mat) {
    return mat==N2_MAT_DULLPLASTIC || mat==N2_MAT_MOLDINGS ||
           mat==N2_MAT_RUBBER || mat==N2_MAT_WINDOWMASK || mat==N2_MAT_GRILL;
}

/* Bare metal also occurs on bumpers, badges and lamp housings. */
static int n2_car_metal_trim(uint32_t mat) {
    return mat==N2_MAT_CHROME || mat==N2_MAT_ALUMINUM ||
           mat==N2_MAT_MAGCHROME || mat==N2_MAT_MAGSILVER || mat==N2_MAT_MAGGUNMETAL;
}

/* The transparent outer cover of a lamp unit, front or rear. It must not be
 * drawn as opaque geometry: it sits IN FRONT of the lit lens, so an opaque
 * cover hides the lamp it is supposed to reveal (measured: shading the 350Z's
 * BRAKELIGHTGLASS as ordinary dark plastic blacked out both of its tail
 * lights). The head-lamp side already had this pass; the rear materials are
 * BRAKELIGHTGLASS and, on cars that ship no BRAKELIGHTGLASS at all such as the
 * CIVIC, CLEARPLASTIC -- the two transparent names in the material set. */
static int n2_lamp_clear_cover(int cat, uint32_t mat) {
    if (cat == N2_CAR_LIGHT)      return mat == N2_MAT_HEADLIGHTGLASS ||
                                         mat == N2_MAT_CLEARPLASTIC;
    if (cat == N2_CAR_BRAKELIGHT) return mat == N2_MAT_BRAKELIGHTGLASS ||
                                         mat == N2_MAT_CLEARPLASTIC;
    return 0;
}

/* HEADLIGHTGLASS is the outer lens on stock and STYLE lamps (Miata/Golf).
 * Hashes above use the same h=h*33+c convention as wheel materials. */
static int n2_headlight_emitter(const N2Scene *car,int index) {
    const N2Mesh *m=car->meshes+index;
    if(m->cat!=N2_CAR_LIGHT || n2_lamp_clear_cover(m->cat,m->car_material) ||
       n2_car_dark_trim(m->car_material) || m->car_material==N2_MAT_CHROME)return 0;
    if(m->car_material==N2_MAT_HEADLIGHT)return 1;
    /* Some stock assemblies (Miata/RX7/Hummer) have no HEADLIGHT hash.
     * Keep their legacy emitter; only suppress it beside an explicit bulb.
     * ponytail: small scene scan; cache assembly roles if profiling warrants it. */
    for(int i=0;i<car->count;i++)
        if(car->meshes[i].tierid==m->tierid &&
           car->meshes[i].car_material==N2_MAT_HEADLIGHT)return 0;
    return 1;
}

/* Indexed bounds exclude other materials' vertices in a shared vertex pool.
 * Prefer the headlamp cover's outward surface so a halo is not buried inside
 * its housing. Missing lamps stay absent; even a small lens is sufficient. */
static void n2_car_light_anchors(const N2Scene *car, float out[4][4]) {
    float lo[4][3],hi[4][3]; int priority[4]={0};
    memset(out,0,16*sizeof(float));
    for(int b=0;b<4;b++)for(int a=0;a<3;a++){lo[b][a]=1e30f;hi[b][a]=-1e30f;}
    for(int i=0;i<car->count;i++) {
        const N2Mesh *m=car->meshes+i;
        if(m->cat!=N2_CAR_LIGHT && m->cat!=N2_CAR_BRAKELIGHT)continue;
        int rank=m->car_material==N2_MAT_HEADLIGHTGLASS?2:1;
        for(int j=0;j<m->nidx;j++) {
            if(m->idx[j]>=m->nverts)continue;
            const float *p=m->verts+5*m->idx[j];
            int b=(m->cat==N2_CAR_BRAKELIGHT?2:0)+(p[1]<0);
            if(rank<priority[b])continue;
            if(rank>priority[b])for(int a=0;a<3;a++){lo[b][a]=1e30f;hi[b][a]=-1e30f;}
            priority[b]=rank;
            for(int a=0;a<3;a++){lo[b][a]=fminf(lo[b][a],p[a]);hi[b][a]=fmaxf(hi[b][a],p[a]);}
        }
    }
    for(int b=0;b<4;b++)if(priority[b]) {
        for(int a=0;a<3;a++)out[b][a]=(lo[b][a]+hi[b][a])*.5f;
        out[b][0]=b<2?hi[b][0]+.015f:lo[b][0]-.015f;
        out[b][3]=1;
    }
}

/* Classify one submesh's material hash. `fallback` is the object-level
 * category from n2_car_category, used whenever the hash is 0 (absent/out of
 * bounds -- n2_mesh_submeshes and the matid bounds check both fail safe to
 * this), or has no proven mapping below. This is the ONLY
 * thing that lets a same-texture BODY+WINDSHIELD object split correctly: the
 * pre-existing texture-key split cannot see this distinction at all. */
static int n2_mat_class(uint32_t hash, int fallback) {
    if (hash == N2_MAT_LICENSEPLATE) return N2_CAR_MECH; /* unpainted textured metal */
    if (hash == N2_MAT_WINDSHIELD || hash == N2_MAT_TRAFFICWINDOWS) return N2_CAR_GLASS;
    if (hash == N2_MAT_CARSKIN)    return N2_CAR_BODY;
    if (hash == N2_MAT_INTERIOR || hash == N2_MAT_INTERIOR_NAMED) return N2_CAR_INTERIOR;
    return fallback;
}

/* Parse 36-byte car vertices and validated material/index partitions.
 * Retain distinct materials even when their category and diffuse key match:
 * painted shells and dark grille inserts otherwise become one painted mesh. */
typedef struct {
    N2Scene *scene;
    const uint32_t *keys;
    int nkeys;
    const N2CarConfig *cfg;
    int prelight;
} N2CarWalk;
/* A wheel's brake marker gives its depth inside the authored outer face. */
static float n2_brake_marker(const unsigned char *d,long beg,long end) {
    N2Leaf leaf[4];int n=0;n2_find_leaves(d,beg,end,0x0013401Au,leaf,&n,4);
    for(int i=0;i<n;i++) {
        long at=leaf[i].off,stop=at+leaf[i].size;
        while(at+4<=stop && n2_u32(d+at)==0x11111111u)at+=4;
        for(;at+80<=stop;at+=80)if(n2_u32(d+at)==0xEA8DFB05u) {
            float y;memcpy(&y,d+at+68,4);
            return isfinite(y) && y>0 && y<1?y:0;
        }
    }
    return 0;
}
static int n2_car_chunk(const unsigned char *d,uint32_t tag,long ds,long end,void *context) {
    N2CarWalk *walk=(N2CarWalk *)context;
    N2Scene *scene=walk->scene;
    const uint32_t *keys=walk->keys;
    int nkeys=walk->nkeys;
    const N2CarConfig *cfg=walk->cfg;
    long s=end-ds;
    if(tag==0x80134010u) {
        int vkind = 0, vnum = 0; uint32_t vfam = 0;
        if (n2_car_is_variant(d, ds, ds + s, cfg, &vkind, &vnum, &vfam)) return 0;
        int cat = n2_car_category(d, ds, ds + s);
        char part[64]; n2_car_mesh_name(d, ds, ds + s, part);
        int part_slot=n2_car_part(part);
        if(part_slot==N2_PART_HEADLIGHT)cat=N2_CAR_LIGHT;
        if(part_slot==N2_PART_TAILLIGHT)cat=N2_CAR_BRAKELIGHT;
        int mount = cat == N2_CAR_TIRE ? N2_MOUNT_WHEEL : N2_MOUNT_BODY;
        if (cat != N2_CAR_BRAKELIGHT) {
            /* FRONT_BRAKE is truncated to FRONT_BRAK on long car names. */
            if (strstr(part, "_FRONT_BRAK")) mount = N2_MOUNT_FRONT_BRAKE;
            else if (strstr(part, "_REAR_BRAKE")) mount = N2_MOUNT_REAR_BRAKE;
        }
        int brake = mount == N2_MOUNT_FRONT_BRAKE || mount == N2_MOUNT_REAR_BRAKE;
        if (brake)
            cat = N2_CAR_MECH;
        int trim = cat == N2_CAR_BODY && n2_car_is_trim(d, ds, ds + s);
                    uint32_t nk2 = n2_car_name_key(d, ds, ds + s);   /* LOD family, resolved after the walk */
        uint32_t tk = n2_mesh_texkey(d, ds, ds + s, keys, nkeys);
        N2Leaf vtx[64], idx[64]; int nv = 0, ni = 0;
        n2_find_leaves(d, ds, ds + s, 0x00134B01u, vtx, &nv, 64);
        n2_find_leaves(d, ds, ds + s, 0x00134B03u, idx, &ni, 64);
        int pairs = nv < ni ? nv : ni;

        /* Per-submesh material routing. One object can mix materials: a
           bumper is mostly body paint with a small badge patch, and its
           0x134012 list carries a key per material. Binding the ONE key
           we can resolve to the whole object smears the badge atlas over
           the entire panel (MIATA's front bumper: the badge owns 18 of
           1143 indices, 1.6%, but was painting 100% of it dark). So when
           the records actually resolve to different textures, emit one
           mesh per record instead. */
        uint32_t slots[16]; int nslot = n2_mesh_texslots(d, ds, ds + s, slots, 16);
        uint32_t mslots[32]; int nmslot = n2_mesh_matslots(d, ds, ds + s, mslots, 32);
        N2Sub sub[32]; int nsub = pairs == 1 ? n2_mesh_submeshes(d, ds, ds + s, sub, 32) : 0;
        /* Validate the partition structurally before trusting a split at
           all (M135): first range at 0, contiguous, in-bounds, ending at
           the decoded index buffer's own end. Mirrors n2_add_pair's own
           paired-0x1111 filler convention for the index leaf so this
           checks the SAME triangle count n2_add_pair will actually see. */
        long total_idx = 0;
        if (nsub > 1) {
            const unsigned char *ib0 = d + idx[0].off;
            int ibytes = (int)idx[0].size, ip = 0;
            while (ip + 2 <= ibytes && ib0[ip] == 0x11 && ib0[ip+1] == 0x11) ip += 2;
            total_idx = (ibytes - ip) / 2;
        }
        int part_ok = nsub > 1 && n2_car_submesh_partition_ok(sub, nsub, total_idx);
        /* Classification (which class a submesh's matid names) does not
           need a validated multi-record PARTITION -- it only needs
           sub[k].matid to be in range, which is already individually
           bounds-checked below regardless of start/count. Partition
           validity only matters for trusting per-submesh index RANGES
           well enough to actually SPLIT the geometry. So classification
           is trusted whenever nsub==1 (a single record IS the whole
           object -- trivially "whole," nothing to partition) or when
           nsub>1 AND part_ok (a validated multi-record partition).
           A malformed multi-record partition (nsub>1, !part_ok) keeps
           the conservative cat-based fallback for classification too --
           a corrupt start/count strongly suggests the whole record is
           suspect, so its matid is not trusted either (M135-R item 4:
           "ensure material classification works without requiring
           nsub > 1", scoped to the case that's actually safe). */
        int trust_cls = nsub == 1 || part_ok;
        uint32_t subtex[32], submat[32]; int matcls[32];
        int differ = 0, clsdiffer = 0, matdiffer = 0, big = 0;
        for (int k = 0; k < (trust_cls ? nsub : 0); k++) {
            subtex[k] = sub[k].mat < (uint32_t)nslot
                      ? (brake ? slots[sub[k].mat]
                               : n2_resolve_key(slots[sub[k].mat], keys, nkeys)) : 0;
            uint32_t mh = sub[k].matid < (uint32_t)nmslot ? mslots[sub[k].matid] : 0;
            if (!subtex[k] && sub[k].mat < (uint32_t)nslot)
                subtex[k] = n2_car_skin_key(slots[sub[k].mat], mh);
            submat[k] = mh;
            if (submat[k] != submat[0]) matdiffer = 1;
            matcls[k] = n2_mat_class(mh, cat);
            if (subtex[k] != subtex[0]) differ = 1;
            if (matcls[k] != matcls[0]) clsdiffer = 1;
            if (sub[k].count > sub[big].count) big = k;
        }
        /* Whole-object category when NOT splitting: matcls[0] whenever
           classification is trusted (it is then, by construction,
           uniform across every submesh reaching this branch -- if it
           disagreed AND part_ok held, the split branch below would have
           been taken instead), else the original name-based cat. This is
           what lets a single-submesh WINDSHIELD-material object with a
           non-GLASS name (real on GOLF, see the M135-R census note at
           n2_mat_class) resolve to GLASS without ever needing to split. */
        int wholecat = (trust_cls && nsub >= 1) ? matcls[0] : cat;
        /* Brake discs reference shared GLOBALB textures absent from the
           per-car key list. Retain only validated slot ownership; the
           runtime resolves the exact key locally or in the shared pack. */
        if (brake && trust_cls && nsub >= 1 && !differ) tk = subtex[0];
        if (!tk && !brake && trust_cls && nsub >= 1 && !differ) tk = subtex[0];
        /* One 0x80134010 occurrence, split or not, shares one tierid so
           n2_car_dedupe_lod can score and drop/keep its whole slice set
           atomically instead of resolving each split slice on its own. */
        static uint32_t g_car_tierid_next = 1;
        uint32_t tierid = g_car_tierid_next++;
        float brake_marker = n2_brake_marker(d,ds,end);
        if (part_ok && nsub > 1 && (differ || clsdiffer || matdiffer)) {
            for (int k = 0; k < nsub; k++) {
                int before = scene->count;
                n2_add_pair(d, vtx[0], idx[0], matcls[k], scene, 36, 28,
                            walk->prelight ? 24 : -1, 0,
                            subtex[k], NULL, sub[k].start, sub[k].count,
                            (unsigned char)N2_DRAW_OPAQUE);
                if (scene->count > before) {
                    scene->meshes[before].trim = trim;
                    scene->meshes[before].car_material = submat[k];
                    scene->meshes[before].car_source = ds;
                    scene->meshes[before].wheel_brake = brake_marker;
                    scene->meshes[before].car_part=(unsigned char)(part_slot+1);
                    scene->meshes[before].car_under=strstr(part,"_HOOD_UNDER")!=NULL;
                    scene->meshes[before].car_door=n2_car_door_of(part);
                    /* The dominant slice keeps the plain family key so it
                       still dedupes against LOD tiers that never split
                       (a lower tier can lack the badge slot entirely, so
                       it stays whole); the small extra slices get their
                       own keys and only ever match the same slice of
                       another tier. Complete-tier selection (tierid,
                       scored by total index count) is what actually
                       protects an unmatched slice now; namekey is only
                       the cross-tier family grouping. */
                    scene->meshes[before].namekey =
                        k == big ? nk2 : nk2 ^ (0x9e3779b9u * (sub[k].mat + 1));
                    scene->meshes[before].vkind = vkind;
                    scene->meshes[before].vnum = vnum;
                    scene->meshes[before].famkey = vfam;
                    scene->meshes[before].tierid = tierid;
                    scene->meshes[before].car_mount = (unsigned char)mount;
                }
            }
        } else {
            for (int k = 0; k < pairs; k++) {   /* car parts have identity transforms */
                int before = scene->count;
                n2_add_pair(d, vtx[k], idx[k], wholecat, scene, 36, 28,
                              walk->prelight ? 24 : -1, 0,
                              tk, NULL, 0, -1,
                              (unsigned char)N2_DRAW_OPAQUE);
                if (scene->count > before) {
                    scene->meshes[before].trim = trim;
                    scene->meshes[before].car_material = trust_cls && nsub && !matdiffer ? submat[0] : 0;
                    scene->meshes[before].car_source = ds;
                    scene->meshes[before].wheel_brake = brake_marker;
                    scene->meshes[before].car_part=(unsigned char)(part_slot+1);
                    scene->meshes[before].car_under=strstr(part,"_HOOD_UNDER")!=NULL;
                    scene->meshes[before].car_door=n2_car_door_of(part);
                    scene->meshes[before].namekey = nk2;
                    scene->meshes[before].vkind = vkind;
                    scene->meshes[before].vnum = vnum;
                    scene->meshes[before].famkey = vfam;
                    scene->meshes[before].tierid = tierid;
                    scene->meshes[before].car_mount = (unsigned char)mount;
                }
            }
        }
        return 0; /* object decoder owns its nested material/vertex leaves */
    }
    return (tag>>28)==8;
}
static void n2_walk_car(const unsigned char *d, long beg, long end, N2Scene *scene,
                        const uint32_t *keys, int nkeys, const N2CarConfig *cfg,
                        int prelight) {
    N2CarWalk walk={scene,keys,nkeys,cfg,prelight};
    asset_chunks_walk(d,beg,end,n2_car_chunk,&walk);
}
/* A socket is owned by a retained source object. Material slices and LOD
 * copies may repeat it; disagreeing transforms reject the attachment. */
static int n2_car_socket_frame(const unsigned char *d,long len,const N2Scene *s,
                               uint32_t key,float out[16],int scaled) {
    int found=0;
    for(int i=0;i<s->count;i++) {
        long off=s->meshes[i].car_source;
        if(off<8 || off>len)continue;
        int seen=0;for(int j=0;j<i;j++)if(s->meshes[j].car_source==off)seen=1;
        if(seen)continue;
        uint32_t size=n2_u32(d+off-4);if((long)size>len-off)return -1;
        N2Leaf leaf[4];int nl=0;n2_find_leaves(d,off,off+size,0x0013401au,leaf,&nl,4);
        for(int l=0;l<nl;l++) {
            const unsigned char *p=d+leaf[l].off;long bytes=leaf[l].size;
            int pad=n2_skip_filler(p,(int)bytes);p+=pad;bytes-=pad;
            if(bytes%80)return -1;
            for(long at=0;at<bytes;at+=80)if(n2_u32(p+at)==key) {
                float m[16];memcpy(m,p+at+16,sizeof m);
                for(int a=0;a<16;a++)if(!isfinite(m[a]))return -1;
                if(fabsf(m[3])+fabsf(m[7])+fabsf(m[11])+fabsf(m[15]-1)>1e-4f)return -1;
                float basis[12];memcpy(basis,m,sizeof basis);
                if(scaled)for(int a=0;a<3;a++) {
                    float n=hypotf(hypotf(m[a*4],m[a*4+1]),m[a*4+2]);
                    if(!isfinite(n) || n<1e-6f)return -1;
                    for(int k=0;k<3;k++)basis[a*4+k]/=n;
                }
                for(int a=0;a<3;a++)for(int b=a;b<3;b++) {
                    float dot=0;for(int k=0;k<3;k++)dot+=basis[a*4+k]*basis[b*4+k];
                    if(fabsf(dot-(a==b?1.f:0.f))>.002f)return -1;
                }
                if(found) {for(int a=0;a<16;a++)if(fabsf(out[a]-m[a])>1e-5f)return -1;}
                else {memcpy(out,m,sizeof m);found=1;}
            }
        }
    }
    return found;
}
static int n2_car_socket(const unsigned char *d,long len,const N2Scene *s,
                         uint32_t key,float out[16]) {
    return n2_car_socket_frame(d,len,s,key,out,0);
}

/* Sockets are validated orthonormal by n2_car_socket. Rotate normals with
 * positions, without translation; reflected sockets also reverse winding. */
static void n2_car_transform(N2Mesh *mesh,const float m[16],int exhaust) {
    for(int v=0;v<mesh->nverts;v++) {
        float *p=mesh->verts+v*5;
        float x=exhaust?p[2]:p[0],y=p[1],z=exhaust?-p[0]:p[2];
        for(int a=0;a<3;a++)p[a]=x*m[a]+y*m[4+a]+z*m[8+a]+m[12+a];
        if(mesh->authored_normals) {
            p=mesh->verts+mesh->nverts*5+v*3;
            x=exhaust?p[2]:p[0];y=p[1];z=exhaust?-p[0]:p[2];
            for(int a=0;a<3;a++)p[a]=x*m[a]+y*m[4+a]+z*m[8+a];
        }
    }
    float det=m[0]*(m[5]*m[10]-m[6]*m[9])-m[4]*(m[1]*m[10]-m[2]*m[9])+m[8]*(m[1]*m[6]-m[2]*m[5]);
    if(det<0)for(int j=0;j+2<mesh->nidx;j+=3) {
        uint16_t tmp=mesh->idx[j+1];mesh->idx[j+1]=mesh->idx[j+2];mesh->idx[j+2]=tmp;
    }
}

/* Exhaust geometry is authored with its outlet facing -X and up +Z.
 * Bumper sockets use outward +Z and up +X: source (x,y,z) -> (z,y,-x).
 * Measured on the stock source meshes and socket bases, independently of
 * exporter object pivots. Run after kit/LOD selection, once per fresh load.
 * Missing/invalid/ambiguous sockets leave the source geometry intact. */
static int n2_car_attach_exhaust(const unsigned char *d, long len, N2Scene *s) {
    float socket[2][16];
    int have[2]={n2_car_socket(d,len,s,0xbcf8a18bu,socket[0]),
                 n2_car_socket(d,len,s,0xbd7cf15eu,socket[1])}, ne=0;
    if(have[0]<0 || have[1]<0)return -1;
    long exhaust_source=0;
    for(int i=0;i<s->count;i++) {
        const N2Mesh *m=s->meshes+i;
        if(m->car_part!=N2_PART_EXHAUST+1)continue;
        if(exhaust_source && exhaust_source!=m->car_source)return -1;
        exhaust_source=m->car_source;ne++;
    }
    if(!ne)return 0;
    int ns=have[0]+have[1];if(!ns)return -1;
    N2Mesh *placed=(N2Mesh *)calloc((size_t)ne*ns,sizeof *placed);
    if(!placed)return -1;
    int n=0,used=0,original=s->count,total=s->count+ne*(ns-1);
    N2Mesh *grown=NULL;
    for(int side=0;side<2;side++)if(have[side]) {
        const float *m=socket[side];
        for(int i=0;i<s->count;i++)if(s->meshes[i].car_source==exhaust_source) {
            const N2Mesh *src=s->meshes+i;N2Mesh *dst=placed+n++;
            *dst=*src;
            dst->verts=(float *)malloc((size_t)src->nverts*(src->authored_normals?8:5)*sizeof(float));
            dst->idx=(uint16_t *)malloc((size_t)src->nidx*sizeof(uint16_t));
            dst->vcol=src->vcol?(unsigned char *)malloc((size_t)src->nverts*4):NULL;
            if(!dst->verts || !dst->idx || (src->vcol&&!dst->vcol))goto failed;
            memcpy(dst->verts,src->verts,(size_t)src->nverts*(src->authored_normals?8:5)*sizeof(float));
            memcpy(dst->idx,src->idx,(size_t)src->nidx*sizeof(uint16_t));
            if(src->vcol)memcpy(dst->vcol,src->vcol,(size_t)src->nverts*4);
            n2_car_transform(dst,m,1);
        }
    }
    /* Prepare every copy before replacing any source slice. */
    grown=(N2Mesh *)realloc(s->meshes,(size_t)total*sizeof *grown);
    if(!grown)goto failed;
    s->meshes=grown;s->cap=total;
    for(int i=0;i<original;i++)if(s->meshes[i].car_source==exhaust_source) {
        free(s->meshes[i].verts);free(s->meshes[i].idx);free(s->meshes[i].vcol);
        s->meshes[i]=placed[used++];
    }
    while(used<n)s->meshes[s->count++]=placed[used++];
    free(placed);return ns;
failed:
    for(int i=0;i<n;i++){free(placed[i].verts);free(placed[i].idx);free(placed[i].vcol);}
    free(placed);return -1;
}

/* Stock spoilers, like library spoilers, are authored around their mount.
 * Apply the selected trunk's marker once on a fresh scene, after LOD selection. */
static void n2_car_attach_spoiler(const unsigned char *d,long len,N2Scene *s) {
    int needed=0;
    for(int i=0;i<s->count;i++)needed |= s->meshes[i].car_part==N2_PART_SPOILER+1;
    if(!needed)return;
    float t[16];
    if(n2_car_socket(d,len,s,0xc93b73fdu,t)!=1)return;
    for(int i=0;i<s->count;i++)
        if(s->meshes[i].car_part==N2_PART_SPOILER+1)
            n2_car_transform(s->meshes+i,t,0);
}

static int n2_load_car_colored(const unsigned char *d, long len, N2Scene *scene,
                       const uint32_t *keys, int nkeys, const N2CarConfig *cfg,
                       int prelight) {
    static const N2CarConfig stock = {0};
    if (!cfg) cfg = &stock;
    memset(scene, 0, sizeof(*scene));
    n2_walk_car(d, 0, len, scene, keys, nkeys, cfg, prelight);
    n2_car_apply_config(scene, cfg);   /* aftermarket parts shadow stock ones */
    n2_car_dedupe_lod(scene);          /* collapse each LOD family to its best tier */
    n2_car_select_roof(d,len,scene);
    n2_car_attach_spoiler(d,len,scene);
    if(n2_car_attach_exhaust(d,len,scene)<0)
        fprintf(stderr,"car exhaust: unresolved attachment; keeping source geometry\n");
    return scene->count;
}
static int n2_load_car(const unsigned char *d, long len, N2Scene *scene,
                       const uint32_t *keys, int nkeys, const N2CarConfig *cfg) {
    return n2_load_car_colored(d,len,scene,keys,nkeys,cfg,0);
}

/* A WHEELS library contains several size variants per STYLE. Keep the first
 * complete source tier, not just its first material slice, and never stack
 * the other sizes. n2_load_car has already selected LODs. No index filtering.
 * ponytail: preserves the existing first-size choice; explicit rim sizing
 * belongs to the later modification UI, not this coverage fix. */
static int n2_rim_select_tier(N2Scene *s) {
    if (!s || s->count<=0 || !s->meshes || !s->meshes[0].tierid) return 0;
    uint32_t tier=s->meshes[0].tierid;
    int w=0;
    for (int i=0;i<s->count;i++) {
        if (s->meshes[i].tierid!=tier) {
            free(s->meshes[i].verts); free(s->meshes[i].idx); free(s->meshes[i].vcol);
        } else {
            if (w!=i) s->meshes[w]=s->meshes[i];
            w++;
        }
    }
    s->count=w;
    return s->count;
}

/* A style comes in sizes, <brand>_STYLEnn_<rim inches>_<tyre inches>; the first is a 15 inch rim in a 23 inch tyre.
 * Keep the one whose tyre is nearest the car's own (radius in m), with the largest rim made for that tyre: what the
 * story cars wear (Celica and 3000GT 19_25, Eclipse 18_24, 350Z, GTO and TT 20_26). Untagged names keep the first. */
static int n2_rim_select_size(const unsigned char *d,N2Scene *s,float tyre) {
    if(!d || !s || s->count<=0 || !s->meshes)return 0;
    int best=0,best_rim=0;float best_off=1e30f;
    for(int i=0;i<s->count;i++) {
        const N2Mesh *m=s->meshes+i;char name[64]="";int rim=0,inch=0;
        if(m->car_source)n2_car_mesh_name(d,m->car_source,m->car_source+n2_u32(d+m->car_source-4),name);
        const char *style=strstr(name,"STYLE");
        if(!style || sscanf(style,"STYLE%*2d_%2d_%2d",&rim,&inch)!=2)continue;
        float off=fabsf((float)inch*.0127f-tyre);
        if(off<best_off-1e-4f || (off<best_off+1e-4f && rim>best_rim)){best=i;best_off=off;best_rim=rim;}
    }
    uint32_t tier=s->meshes[best].tierid;int w=0;
    if(!tier)return 0;
    for(int i=0;i<s->count;i++) {
        if(s->meshes[i].tierid!=tier){free(s->meshes[i].verts);free(s->meshes[i].idx);free(s->meshes[i].vcol);continue;}
        if(w!=i)s->meshes[w]=s->meshes[i];
        w++;
    }
    return s->count=w;
}

/* Stock and library wheels share this source-to-hub transform: turn the
 * source's +Y backing inward and centre its width. Split slices retain the
 * same full vertex pool, so each gets the same transform. Call once per load. */
static void n2_prepare_wheel_mesh(N2Mesh *m) {
    if (!m || !m->verts || m->nverts<=0) return;
    m->car_mount=N2_MOUNT_WHEEL; /* includes selected aftermarket library slices */
    float bb[6]; n2_mesh_bbox(m,bb);
    float ymid=0.5f*(bb[2]+bb[3]);
    m->wheel_face=ymid;
    m->wheel_brake=m->wheel_brake!=0 ? ymid-m->wheel_brake : ymid-0.092f;
    for (int v=0;v<m->nverts;v++) {
        m->verts[v*5] = -m->verts[v*5];
        m->verts[v*5+1] = ymid-m->verts[v*5+1];
        if(m->authored_normals) {
            float *n=m->verts+m->nverts*5+v*3;n[0]=-n[0];n[1]=-n[1];
        }
    }
}

/* GPU-only wheel refinement: two subdivisions turn a 20-sided tyre into 80
 * sides; three turn a seven-sided inner barrel into 56. Flat INTERIOR backing
 * faces stay intact (the replacement annulus is already round). Interpolate
 * along the axle-centred arc. Source geometry remains the profile authority.
 * On success the caller owns out->verts/idx; failure leaves out untouched. */
static int n2_round_wheel_tyre(const N2Mesh *source, N2Mesh *out) {
    if (!source || !out || source==out || source->car_mount!=N2_MOUNT_WHEEL ||
        (source->car_material!=N2_MAT_RUBBER && source->car_material!=N2_MAT_INTERIOR) || source->vcol ||
        !source->verts || !source->idx || source->nverts<=0 ||
        source->nidx<=0 || source->nidx%3) return 0;
    N2Mesh work=*source;
    int interior=source->car_material==N2_MAT_INTERIOR;
    int owned=0;
    for (int pass=0;pass<(interior?3:2);pass++) {
        if (work.nidx>INT32_MAX/4 || work.nverts>65535-work.nidx) {
            if (owned) { free(work.verts); free(work.idx); }
            return 0;
        }
        float *verts=(float *)malloc((size_t)(work.nverts+work.nidx)*5*sizeof(float));
        uint16_t *idx=(uint16_t *)malloc((size_t)work.nidx*4*sizeof(uint16_t));
        uint32_t *edges=(uint32_t *)malloc((size_t)work.nidx*sizeof(uint32_t));
        uint16_t *mids=(uint16_t *)malloc((size_t)work.nidx*sizeof(uint16_t));
        int ok=verts && idx && edges && mids, nv=work.nverts, ne=0, ni=0;
        if (ok) memcpy(verts,work.verts,(size_t)work.nverts*5*sizeof(float));
        for (int j=0;ok && j<work.nidx;j+=3) {
            if (interior) {
                for (int k=0;k<3;k++) if (work.idx[j+k]>=work.nverts) ok=0;
                if (!ok) break;
                float y=work.verts[5*work.idx[j]+1];
                if (fabsf(y-work.verts[5*work.idx[j+1]+1])<1e-6f &&
                    fabsf(y-work.verts[5*work.idx[j+2]+1])<1e-6f) {
                    for (int k=0;k<3;k++) idx[ni++]=work.idx[j+k];
                    continue;
                }
            }
            int mid[3];
            for (int k=0;ok && k<3;k++) {
                int a=work.idx[j+k], b=work.idx[j+(k+1)%3];
                if (a>=work.nverts || b>=work.nverts) { ok=0; break; }
                uint32_t key=((uint32_t)(a<b?a:b)<<16)|(uint32_t)(a<b?b:a);
                /* ponytail: linear edge reuse for low-poly tyres; hash edges
                 * if denser source tyres make load time measurable. */
                int e=0; while(e<ne && edges[e]!=key) e++;
                if (e==ne) {
                    const float *p=work.verts+5*a, *q=work.verts+5*b;
                    float ra=hypotf(p[0],p[2]), rb=hypotf(q[0],q[2]);
                    if (!(ra>1e-6f && rb>1e-6f)) { ok=0; break; }
                    float dot=(p[0]/ra)*(q[0]/rb)+(p[2]/ra)*(q[2]/rb);
                    if (!(dot>0.5f)) { ok=0; break; } /* ambiguous/long arcs */
                    float x=p[0]/ra+q[0]/rb, z=p[2]/ra+q[2]/rb;
                    float scale=(ra+rb)*0.5f/hypotf(x,z), *v=verts+5*nv;
                    for (int c=0;c<5;c++) v[c]=(p[c]+q[c])*0.5f;
                    v[0]=x*scale; v[2]=z*scale;
                    for (int c=0;c<5;c++) if (!isfinite(v[c])) ok=0;
                    edges[ne]=key; mids[ne++]=(uint16_t)nv++;
                }
                mid[k]=mids[e];
            }
            if (!ok) break;
            int a=work.idx[j], b=work.idx[j+1], c=work.idx[j+2];
            const int tri[]={a,mid[0],mid[2], mid[0],b,mid[1],
                             mid[2],mid[1],c, mid[0],mid[1],mid[2]};
            for (int k=0;k<12;k++) idx[ni++]=(uint16_t)tri[k];
        }
        free(edges); free(mids);
        if (owned) { free(work.verts); free(work.idx); }
        if (!ok || !ne) { free(verts); free(idx); return 0; }
        work.verts=verts; work.idx=idx; work.nverts=nv; work.nidx=ni; owned=1;
        work.authored_normals=0; /* topology changed: derive normals at upload */
    }
    *out=work;
    return 1;
}

/* Replace only the broad inboard backing quad with an open annulus. Keep any
 * authored barrel triangles in the same material slice. The hole follows the
 * matching tyre's inner edge; missing attribution/ambiguous geometry stays as-is.
 * This is a presentation replacement, not recovered retail geometry. Call after
 * wheel orientation, before upload; the original vertex pool/bounds stay intact. */
static int n2_open_wheel_backing(N2Scene *s, int mi) {
    enum { SEGMENTS = 64 };
    if (!s || mi<0 || mi>=s->count) return 0;
    N2Mesh *m=s->meshes+mi;
    if (m->car_material!=N2_MAT_INTERIOR || !m->verts || !m->idx ||
        m->vcol || m->nverts<=0 || m->nverts>65535-2*SEGMENTS ||
        m->nidx<6 || m->nidx>INT32_MAX-6*SEGMENTS || m->nidx%3) return 0;
    float inner=1e30f, outer=0;
    for (int i=0;i<s->count;i++) {
        const N2Mesh *t=s->meshes+i;
        if (t->tierid!=m->tierid || t->car_source!=m->car_source ||
            t->car_material!=N2_MAT_RUBBER) continue;
        if (!t->verts || !t->idx) return 0;
        for (int j=0;j<t->nidx;j++) {
            if (t->idx[j]>=t->nverts) return 0;
            const float *v=t->verts+5*t->idx[j];
            float r=hypotf(v[0],v[2]);
            if (!isfinite(r)) return 0;
            inner=fminf(inner,r); outer=fmaxf(outer,r);
        }
    }
    if (!(inner>0 && inner<outer)) return 0;
    float bb[6]; n2_mesh_bbox(m,bb);
    float eps=outer*0.001f;
    int face[2], nf=0;
    for (int j=0;j<m->nidx;j+=3) {
        for (int k=0;k<3;k++) if (m->idx[j+k]>=m->nverts) return 0;
        const float *a=m->verts+5*m->idx[j], *b=m->verts+5*m->idx[j+1],
                    *c=m->verts+5*m->idx[j+2];
        float area=(b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]);
        if (fabsf(a[1]-b[1])>eps || fabsf(a[1]-c[1])>eps ||
            a[1]>bb[2]+0.05f*(bb[3]-bb[2]) || fabsf(area)<outer*outer) continue;
        if (nf==2) return 0;
        face[nf++]=j;
    }
    if (nf!=2) return 0;
    float lo[2]={1e30f,1e30f}, hi[2]={-1e30f,-1e30f};
    const float *a=m->verts+5*m->idx[face[0]], *b=m->verts+5*m->idx[face[0]+1],
                *c=m->verts+5*m->idx[face[0]+2];
    float winding=(b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]);
    for (int f=0;f<2;f++) for (int k=0;k<3;k++) {
        const float *v=m->verts+5*m->idx[face[f]+k];
        if (fabsf(v[1]-a[1])>eps) return 0;
        for (int q=0;q<2;q++) { lo[q]=fminf(lo[q],v[q*2]); hi[q]=fmaxf(hi[q],v[q*2]); }
    }
    /* Require a centred rectangle, rather than cutting arbitrary large faces. */
    for (int q=0;q<2;q++)
        if (fabsf(lo[q]+hi[q])>outer*0.02f || hi[q]-lo[q]<1.8f*outer) return 0;
    float uv[4][2]; int corners=0, facecorners[2]={0,0};
    for (int f=0;f<2;f++) for (int k=0;k<3;k++) {
        const float *v=m->verts+5*m->idx[face[f]+k];
        int x=fabsf(v[0]-lo[0])<=eps?0:fabsf(v[0]-hi[0])<=eps?1:-1;
        int z=fabsf(v[2]-lo[1])<=eps?0:fabsf(v[2]-hi[1])<=eps?1:-1;
        if (x<0 || z<0) return 0;
        int corner=x+2*z;
        if ((corners&(1<<corner)) &&
            (fabsf(uv[corner][0]-v[3])>1e-5f || fabsf(uv[corner][1]-v[4])>1e-5f)) return 0;
        uv[corner][0]=v[3]; uv[corner][1]=v[4]; corners|=1<<corner;
        facecorners[f]|=1<<corner;
    }
    int shared=facecorners[0]&facecorners[1];
    if (corners!=15 || (shared!=6 && shared!=9)) return 0;
    outer=fminf(outer,fminf(fminf(-lo[0],hi[0]),fminf(-lo[1],hi[1])));
    /* The polygon's edges, not just its vertices, must clear the tyre opening. */
    inner/=cosf(3.14159265f/SEGMENTS);
    if (inner>=outer) return 0;
    int nv=m->nverts+2*SEGMENTS, ni=m->nidx-6+6*SEGMENTS;
    float *verts=(float *)malloc((size_t)nv*5*sizeof(float));
    uint16_t *idx=(uint16_t *)malloc((size_t)ni*sizeof(uint16_t));
    if (!verts || !idx) { free(verts); free(idx); return 0; }
    memcpy(verts,m->verts,(size_t)m->nverts*5*sizeof(float));
    for (int k=0;k<SEGMENTS;k++) for (int ring=0;ring<2;ring++) {
        float angle=2*3.14159265f*k/SEGMENTS, r=ring?outer:inner;
        float *v=verts+5*(m->nverts+2*k+ring);
        v[0]=r*cosf(angle); v[1]=a[1]; v[2]=r*sinf(angle);
        float u=(v[0]-lo[0])/(hi[0]-lo[0]), w=(v[2]-lo[1])/(hi[1]-lo[1]);
        for (int q=0;q<2;q++)
            v[3+q]=(1-w)*((1-u)*uv[0][q]+u*uv[1][q])+w*((1-u)*uv[2][q]+u*uv[3][q]);
    }
    int n=0;
    for (int j=0;j<m->nidx;j+=3) if (j!=face[0] && j!=face[1])
        for (int k=0;k<3;k++) idx[n++]=m->idx[j+k];
    for (int k=0;k<SEGMENTS;k++) {
        int p=m->nverts+2*k, q=m->nverts+2*((k+1)%SEGMENTS);
        const int tri[]={p,p+1,q+1,p,q+1,q};
        for (int j=0;j<6;j+=3) {
            idx[n++]=(uint16_t)tri[j];
            idx[n++]=(uint16_t)tri[j+(winding>0?1:2)];
            idx[n++]=(uint16_t)tri[j+(winding>0?2:1)];
        }
    }
    free(m->verts); free(m->idx);
    m->verts=verts; m->idx=idx; m->nverts=nv; m->nidx=ni;
    m->authored_normals=0; /* generated backing has a different vertex pool */
    return 1;
}

/* Orient every material slice of a stock wheel together, then open its backing.
 * Returns a representative of the stock tier (all its slices must be drawn).
 * Call once per fresh car load, including a kit reload. */
static int n2_car_prepare_wheels(N2Scene *s) {
    int stock = -1;
    for (int i=0;i<s->count;i++) {
        N2Mesh *m=&s->meshes[i];
        if (m->car_mount != N2_MOUNT_WHEEL || m->nverts <= 0) continue;
        n2_prepare_wheel_mesh(m);
        if (stock<0 || m->nidx>s->meshes[stock].nidx) stock=i;
    }
    for (int i=0;i<s->count;i++) if (s->meshes[i].car_mount==N2_MOUNT_WHEEL)
        n2_open_wheel_backing(s,i);
    return stock;
}

static void n2_free_scene(N2Scene *s) {
    for (int i = 0; i < s->count; i++) {
        free(s->meshes[i].verts); free(s->meshes[i].idx); free(s->meshes[i].vcol);
        free(s->meshes[i].wall_verts); free(s->meshes[i].wall_idx);
    }
    free(s->meshes); memset(s, 0, sizeof(*s));
}

/* ---- AI racing-line path (ROUTES.../Paths...bin, chunk 0x34148) ---- */
/* 24-byte records: x(f32) y(f32) then unknown; a smooth 2D centerline. */
typedef struct { float *xy; int n; } N2Path;
static int n2_load_path(const unsigned char *d, long len, N2Path *p) {
    p->xy = NULL; p->n = 0;
    N2Leaf leaf[8]; int nl = 0;
    n2_find_leaves(d, 0, len, 0x00034148u, leaf, &nl, 8);
    if (!nl) return 0;
    int n = (int)leaf[0].size / 24;
    p->xy = (float *)malloc((size_t)n * 2 * sizeof(float));
    int c = 0;
    for (int i = 0; i < n; i++) {
        float x, y;
        memcpy(&x, d + leaf[0].off + i*24,     4);
        memcpy(&y, d + leaf[0].off + i*24 + 4, 4);
        if (x==x && y==y && x>-1e6f && x<1e6f && y>-1e6f && y<1e6f) {
            p->xy[c*2] = x; p->xy[c*2+1] = y; c++;
        }
    }
    p->n = c;
    return c;
}

/* Index of the racing-line waypoint nearest (x,y) — a car's progress metric. */
static int n2_nearest_wp(const N2Path *p, float x, float y) {
    int best = 0; float bd = 1e30f;
    for (int i = 0; i < p->n; i++) {
        float dx=p->xy[i*2]-x, dy=p->xy[i*2+1]-y, d=dx*dx+dy*dy;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

/* Ground height at (x,y): the road/terrain triangle surface under the point
 * (barycentric z), or `fallback` if none covers it. Brute force over track
 * triangles — fine for ~10k tris/frame.
 *
 * Layer selection (Phase 73): when `refz` is a real reference height (a car's
 * current Z), pick the covering surface NEAREST it, not the globally highest.
 * "Highest wins" teleports a car driving under an overpass — or past a mesh
 * whose roof/hillside also covers the XY — straight up onto that upper deck
 * (measured: a 19.4 m single-frame pop on the L4RA lap). Nearest-to-reference
 * keeps the car on the surface it is actually on: a ramp climb still tracks
 * because Z rises continuously, but a deck 15 m overhead is no longer chosen.
 * Pass refz = N2_GROUND_HIGHEST to get the old highest-wins behaviour. */
#define N2_GROUND_HIGHEST 1e30f
static float n2_ground_z_ref(N2Scene *s, float x, float y, float fallback, float refz) {
    float best = 0.0f, bestkey = 1e30f; int found = 0;
    int highest = (refz >= N2_GROUND_HIGHEST);
    for (int m = 0; m < s->count; m++) {
        /* road + terrain ONLY: SKY (the skydome spans every XY up to Z~8000)
           and GLOW must be excluded or the query returns a point on the dome
           and launches the car kilometres into the air. */
        if (s->meshes[m].ground_disabled ||
            (s->meshes[m].cat != N2_ROAD && s->meshes[m].cat != N2_TERRAIN)) continue;
        N2Mesh *me = &s->meshes[m];
        for (int t = 0; t + 2 < me->nidx; t += 3) {
            float *a = me->verts + me->idx[t]*5;
            float *b = me->verts + me->idx[t+1]*5;
            float *c = me->verts + me->idx[t+2]*5;
            float d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1]);
            if (d > -1e-9f && d < 1e-9f) continue;
            float u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1])) / d;
            float v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1])) / d;
            float w = 1.0f - u - v;
            if (u < -0.01f || v < -0.01f || w < -0.01f) continue;
            float z = u*a[2] + v*b[2] + w*c[2];
            /* key: highest-wins uses -z (smaller = higher); reference mode uses
               distance to refz, but bias UP-steps so a surface far above the car
               never beats a road just below it (a curb lip vs the overpass). */
            float key;
            if (highest) key = -z;
            else { float dz = z - refz; key = dz >= 0 ? dz*3.0f : -dz; }
            if (!found || key < bestkey) { bestkey = key; best = z; found = 1; }
        }
    }
    return found ? best : fallback;
}
static float n2_ground_z(N2Scene *s, float x, float y, float fallback) {
    return n2_ground_z_ref(s, x, y, fallback, N2_GROUND_HIGHEST);
}

/* ---- per-car dimension profile (Phase 63) ----------------------------------
 * Everything the loaded car's own geometry states about its running gear, so no
 * absolute constant is ever applied to a vehicle.
 *
 * WHAT THE DATA ACTUALLY HAS (audited across all 31 shipped cars):
 *   - N2_CAR_TIRE mesh  -> EXACT wheel radius, width, and hub Z.  Hub Z measures
 *     0.000 on every car (max |dev| 0.019 on AMBULANCE): the wheel is modelled
 *     at the body's model origin, so ride height == wheel radius.
 *   - Body AABB         -> EXACT length / width / height.
 *
 * WHAT IT DOES NOT HAVE (verified, do not go looking again):
 *   - No WHEEL_FRONT_LEFT / _REAR_RIGHT dummy nodes. Cars ship ONE wheel part
 *     (<CAR>_KIT00_FRONT_WHEEL_A/B/C = LOD tiers), no per-corner variants.
 *   - FRONT_BRAKE and REAR_BRAKE exist but are ALSO modelled at the origin
 *     (measured centres (+0.010,-0.005,0.000) and (-0.007,-0.006,0.000) on TT),
 *     so they carry no axle position either.
 *   => wheelbase and track width are NOT stored anywhere in GEOMETRY.BIN. They
 *      are derived below from this car's own measured body extents. That is a
 *      derivation, not a reading -- flagged so nobody mistakes it for ground
 *      truth. The arch-cutout geometry was tried as a source and rejected: the
 *      detector also fires on cabin floor/interior openings (TT gave 12 "arch"
 *      runs, not 2), so it is not reliable enough to place wheels with.
 *
 * 2 of 31 cars (IMPREZAWRX, LANCEREVO8) ship no tyre mesh at all; they fall back
 * to the fleet-median radius/body-length ratio applied to THEIR OWN body length,
 * so even the fallback scales with the individual car. */
typedef struct {
    char  name[32];
    int   has_tire;      /* 0 = radius came from the body-length ratio, not a tyre */
    float wheel_r;       /* EXACT from the tyre mesh (or car-derived if !has_tire) */
    float wheel_rx;      /* tyre half-extent along model X (diagnostic/rolling radius) */
    float wheel_rz;      /* tyre half-extent along model Z (vertical contact radius) */
    float wheel_w;       /* EXACT tyre width */
    float hub_z;         /* EXACT hub centre Z in model space (0.000 fleet-wide) */
    float body[6];       /* EXACT body AABB: x0,x1,y0,y1,z0,z1 */
    float ride;          /* = wheel_r: hub sits at model origin, tyre flush */
    float wheelbase;     /* DERIVED from body length */
    float track_f;       /* DERIVED from body width */
    float track_r;       /* DERIVED from body width */
    float clearance;     /* EXACT once ride is known: ride + body z0 */
    float fender_drop;   /* DERIVED: body lowering that leaves FENDER_GAP over the tyres (car_fender_drop) */
} N2CarProfile;

/* Fallback ratios, used ONLY by the 2 of 31 cars that ship no tyre mesh.
 * Data-first audit for those two (IMPREZAWRX, LANCEREVO8), all verified:
 *   - no FRONT_WHEEL part of any kind in their GEOMETRY.BIN;
 *   - their "base" dirs CARS/IMPREZA and CARS/LANCER hold ONLY VINYLS.BIN --
 *     no geometry, so there is nothing to inherit a radius from;
 *   - their PARTS_ANIMATIONS.bin holds only ZAM_ door/hood/trunk animations.
 * So no wheel radius exists for them anywhere in the game files, and a
 * derivation is unavoidable. The best available signal is each car's OWN brake
 * disc (it physically sits inside the rim): median wheelR/brakeR = 2.087 over
 * the 27 cars shipping both (spread 1.83..2.85, the high end being SUVs).
 * Result is then clamped so the car's own body cannot clip the road. */
#define N2_R_PER_BRAKE 2.087f
#define N2_R_PER_LEN   0.0726f   /* last resort: no tyre AND no brake disc */

/* Radius of a car's brake disc, measured in its own X-Z plane from the raw
 * GEOMETRY.BIN (the walker drops brake parts into N2_CAR_MECH, so the name is
 * only available here). 0 if the car ships none. Feeds the tyre-less fallback. */
static float n2_car_brake_radius(const unsigned char *d, long beg, long end) {
    long o = beg;
    while (o + 8 <= end) {
        uint32_t m = n2_u32(d+o), s = n2_u32(d+o+4); long ds = o+8;
        if (m == 0x80134010u) {
            N2Leaf mt[4]; int nm = 0; char nm2[128]; nm2[0] = 0;
            n2_find_leaves(d, ds, ds+s, 0x00134011u, mt, &nm, 4);
            for (int k = 0; k < nm && !nm2[0]; k++) {
                const unsigned char *q = d + mt[k].off; long sz = mt[k].size;
                for (long i = 0; i + 5 < sz; i++) {
                    if (q[i] >= 'A' && q[i] <= 'Z') { long j = i;
                        while (j < sz && (q[j]=='_' || (q[j]>='A'&&q[j]<='Z') || (q[j]>='0'&&q[j]<='9'))) j++;
                        if (j-i >= 5) { int L = (int)(j-i); if (L > 127) L = 127;
                            memcpy(nm2, q+i, L); nm2[L] = 0; break; }
                        i = j; }
                }
            }
            if (nm2[0] && strstr(nm2, "BRAKE") && !strstr(nm2, "BRAKELIGHT")) {
                N2Leaf v[64]; int nv = 0;
                n2_find_leaves(d, ds, ds+s, 0x00134B01u, v, &nv, 64);
                if (nv > 0) {
                    const unsigned char *vb = d + v[0].off; int vl = (int)v[0].size;
                    int pad = n2_vertex_filler(vb, vl, 36), body = vl - pad;
                    if (body > 0 && body % 36 == 0) {
                        int n = body/36; const unsigned char *rec = vb + pad;
                        float x0=1e30f,x1=-1e30f,z0=1e30f,z1=-1e30f;
                        for (int i = 0; i < n; i++) { float x,z;
                            memcpy(&x, rec+i*36, 4); memcpy(&z, rec+i*36+8, 4);
                            if(x<x0)x0=x; if(x>x1)x1=x; if(z<z0)z0=z; if(z>z1)z1=z; }
                        return 0.25f*((x1-x0)+(z1-z0));
                    }
                }
            }
        } else if (m && (m>>28) == 8) {
            float r = n2_car_brake_radius(d, ds, ds+s);
            if (r > 0.0f) return r;
        }
        o = ds + s;
    }
    return 0.0f;
}

static void n2_car_profile(const N2Scene *s, const char *name,
                           float frontf, float rearf, float trackf,
                           float brake_r, N2CarProfile *p) {
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", name ? name : "?");
    float b0[3] = { 1e30f, 1e30f, 1e30f }, b1[3] = { -1e30f, -1e30f, -1e30f };
    float t0[3] = { 1e30f, 1e30f, 1e30f }, t1[3] = { -1e30f, -1e30f, -1e30f };
    int ntv = 0;
    for (int i = 0; i < s->count; i++) {
        if(s->meshes[i].car_material==N2_MAT_LICENSEPLATE)continue; /* visual attachment */
        int tire = s->meshes[i].cat == N2_CAR_TIRE;
        for (int q = 0; q < s->meshes[i].nverts; q++) {
            const float *v = s->meshes[i].verts + q*5;
            for (int a = 0; a < 3; a++) {
                if (tire) { if (v[a] < t0[a]) t0[a] = v[a]; if (v[a] > t1[a]) t1[a] = v[a]; }
                else      { if (v[a] < b0[a]) b0[a] = v[a]; if (v[a] > b1[a]) b1[a] = v[a]; }
            }
            if (tire) ntv++;
        }
    }
    if (b0[0] > b1[0]) { b0[0]=b0[1]=b0[2]=0; b1[0]=b1[1]=b1[2]=0; }
    p->body[0]=b0[0]; p->body[1]=b1[0];
    p->body[2]=b0[1]; p->body[3]=b1[1];
    p->body[4]=b0[2]; p->body[5]=b1[2];
    if (ntv) {                                  /* exact, from this car's tyre */
        p->has_tire = 1;
        p->wheel_rx = 0.5f * (t1[0]-t0[0]);
        p->wheel_rz = 0.5f * (t1[2]-t0[2]);
        p->wheel_r  = 0.5f * (p->wheel_rx + p->wheel_rz);
        p->wheel_w  = t1[1]-t0[1];
        p->hub_z    = 0.5f * (t0[2]+t1[2]);
    } else {                                    /* car-derived, never absolute */
        p->has_tire = 0;
        /* prefer this car's own brake disc; else its own body length */
        p->wheel_r  = brake_r > 0.01f ? brake_r * N2_R_PER_BRAKE
                                      : (b1[0]-b0[0]) * N2_R_PER_LEN;
        /* hard no-clip guarantee from the car's OWN body: ride == wheel_r, and
           clearance = ride + body z0, so r must exceed -z0 or the shell scrapes
           the road. 2 cm margin keeps the sills clear of camber. */
        float rmin = -b0[2] + 0.02f;
        if (p->wheel_r < rmin) p->wheel_r = rmin;
        p->wheel_rx = p->wheel_r;
        p->wheel_rz = p->wheel_r;
        p->wheel_w  = p->wheel_r * 0.62f;       /* fleet-median width/radius */
        p->hub_z    = 0.0f;
    }
    p->ride      = p->wheel_r;                  /* hub at origin => flush tyre */
    p->wheelbase = (b1[0]*frontf) - (b0[0]*rearf);
    p->track_f   = 2.0f * b1[1] * trackf;
    p->track_r   = p->track_f;
    p->clearance = p->ride + b0[2];
}

/* UG2 GLOBALB: chunk 0x34600, eight 0x11 filler bytes, then 0x890-byte
 * car records. Container framing is shared; this record layout is UG2-specific.
 * Never locate records by searching texture/UI payloads for a path string. */
#define N2_GLOBAL_CAR_STRIDE 0x890

typedef struct { long beg,end; int tables,valid; } N2GlobalCarTable;
static int n2_global_car_table_visit(const unsigned char *g,uint32_t tag,
                                      long payload,long end,void *ctx) {
    N2GlobalCarTable *t=(N2GlobalCarTable *)ctx;
    if(tag==0x00034600u) {
        t->tables++;
        if(end-payload<8+N2_GLOBAL_CAR_STRIDE ||
           (end-payload-8)%N2_GLOBAL_CAR_STRIDE) {t->valid=0;return 0;}
        for(int i=0;i<8;i++)if(g[payload+i]!=0x11)t->valid=0;
        t->beg=payload+8;t->end=end;
    }
    return (tag>>28)==8;
}
static int n2_global_car_table(const unsigned char *g,long glen,N2GlobalCarTable *t) {
    if(!t)return 0;
    *t=(N2GlobalCarTable){0,0,0,1};
    return asset_chunks_walk(g,0,glen,n2_global_car_table_visit,t) &&
           t->valid && t->tables==1;
}
static long n2_global_car_record(const unsigned char *g,long glen,const char *carname) {
    N2GlobalCarTable t;
    if(!carname || !n2_global_car_table(g,glen,&t))return -1;
    long found=-1;
    for(long at=t.beg;at<t.end;at+=N2_GLOBAL_CAR_STRIDE) {
        const char *name=(const char *)g+at,*path=name+0x40;
        if(!memchr(name,0,32) || !name[0] || !memchr(path,0,32))return -1;
        char expected[32];int n=snprintf(expected,sizeof expected,"CARS\\%s\\GEOMETRY.BIN",name);
        if(n<=0 || n>=(int)sizeof expected || strcmp(path,expected))return -1;
        if(!strcmp(name,carname)) {
            if(found>=0)return -1; /* ambiguous table: never choose a duplicate */
            found=at;
        }
    }
    return found;
}

/* Source dimensions/inertia for diagnostics and subsequent dynamics work.
 * No render bounds, contact footprint or handling constants are replaced here.
 * The four wheel entries stay in source index order. Wheel Z is the hub height
 * above the body origin (the Stage5 contact mount Z). */
typedef struct { float x,y,z,radius,width,outer; } N2WheelShapeAttr;
typedef struct {
    long record_offset;
    float mass_tonnes,body[3],inertia[3]; /* L/W/H metres; Ixx/Iyy/Izz tonne*m^2 */
    N2WheelShapeAttr wheel[4];
} N2CarShapeAttr;
static int n2_global_car_shape(const unsigned char *g,long glen,const char *name,
                                N2CarShapeAttr *out) {
    if(!out)return 0;
    long at=n2_global_car_record(g,glen,name);
    if(at<0)return 0;
    N2CarShapeAttr a={0};a.record_offset=at;
    memcpy(&a.mass_tonnes,g+at+0x220,4);
    if(!isfinite(a.mass_tonnes) || a.mass_tonnes<=0)return 0;
    memcpy(a.body,g+at+0x224,sizeof a.body);
    for(int k=0;k<3;k++) {
        memcpy(&a.inertia[k],g+at+0x230+20*k,4);
        if(!isfinite(a.body[k]) || a.body[k]<=0 ||
           !isfinite(a.inertia[k]) || a.inertia[k]<=0)return 0;
    }
    for(int k=0;k<4;k++) {
        long w=at+0x120+0x30*k;
        if(n2_u32(g+w+0x18)!=(uint32_t)k)return 0;
        N2WheelShapeAttr *v=&a.wheel[k];
        memcpy(&v->x,g+w,4);memcpy(&v->y,g+w+4,4);memcpy(&v->z,g+w+8,4);
        memcpy(&v->radius,g+w+0x10,4);memcpy(&v->width,g+w+0x14,4);
        memcpy(&v->outer,g+w+0x1c,4);
        if(!isfinite(v->outer))v->outer=0;
        if(!isfinite(v->x) || !isfinite(v->y) || !isfinite(v->z) || !isfinite(v->radius) ||
           v->radius<=0 || !isfinite(v->width) || v->width<=0)return 0;
    }
    *out=a;return 1;
}

typedef struct { float front_axle, rear_axle, front_track, rear_track; } N2WheelAttr;
static int n2_global_wheel_attr(const unsigned char *g, long glen,
                                const char *carname, N2WheelAttr *w) {
    if (!w) return 0;
    N2CarShapeAttr shape;
    if (!n2_global_car_shape(g,glen,carname,&shape)) return 0;
    for (int k=0;k<4;k+=2) {
        const N2WheelShapeAttr *a=&shape.wheel[k], *b=&shape.wheel[k+1];
        if (fabsf(a->x-b->x)>0.001f || fabsf(a->y+b->y)>0.001f) return 0;
        /* Source body dimensions also admit long/wide traffic vehicles. */
        if (fabsf(a->x)>fmaxf(2.5f,shape.body[0]*0.5f+a->radius) ||
            fabsf(a->y)>fmaxf(1.3f,shape.body[1]*0.5f+a->width)) return 0;
    }
    float fx=shape.wheel[0].x, rx=shape.wheel[2].x;
    float fy=fabsf(shape.wheel[0].y), ry=fabsf(shape.wheel[2].y);
    if (!(fx>0.3f && rx< -0.3f && fy>0.4f && ry>0.4f)) return 0;
    w->front_axle = fx; w->rear_axle = rx;
    w->front_track = 2.0f * fy; w->rear_track = 2.0f * ry;
    return 1;
}

/* Stock and upgraded powertrain data from the same 0x890-byte GLOBALB car
 * record. Values remain in source units; physics.c maps them to the arcade
 * model. Four gearbox blocks, a master gain curve and three upgrade curves are
 * stored per car. Stock engine input combines the primary and secondary
 * nine-sample curves; torque units and the steering label remain
 * interpretations; exposing source values does not recover the original solver. */
typedef struct {
    float final_drive, reverse, forward[6];
    int gear_count;
} N2GearboxAttr;

typedef struct {
    float mass_tonnes;
    float idle_rpm, redline_rpm, limiter_rpm;
    float torque[9], torque_gain[4][9];
    N2GearboxAttr gearbox[4];
    float rear_drive, steer_ratio;
} N2PhysicsAttr;

static int n2_global_physics_attr(const unsigned char *g,long glen,
                                  const char *carname,N2PhysicsAttr *a) {
    static const int gb_at[4]={0x2c0,0x460,0x4a0,0x4e0};
    static const int gain_at[4]={0x530,0x570,0x5b0,0x5f0};
    if(!a)return 0;
    long record=n2_global_car_record(g,glen,carname);
    if(record<0)return 0; /* the table reader guarantees a complete record */
#define N2_PA_F(dst,off) memcpy(&(dst),g+record+(off),4)
    memset(a,0,sizeof *a);
    N2_PA_F(a->mass_tonnes,0x220);
    N2_PA_F(a->idle_rpm,0x300);N2_PA_F(a->redline_rpm,0x304);
    N2_PA_F(a->limiter_rpm,0x308);
    /* Stock record composition includes the secondary curve even when no
       performance packages are selected. Both arrays share the same knots. */
    for(int i=0;i<9;i++) {
        float primary,secondary;
        memcpy(&primary,g+record+0x310+4*i,4);
        memcpy(&secondary,g+record+0x334+4*i,4);
        if(!isfinite(primary)||primary<0||primary>5||
           !isfinite(secondary)||secondary<0||secondary>5)return 0;
        a->torque[i]=primary+secondary;
    }
    N2_PA_F(a->steer_ratio,0x380);
    for(int level=0;level<4;level++) {
        N2GearboxAttr *box=a->gearbox+level;int at=gb_at[level];
        N2_PA_F(box->final_drive,at+0x08);N2_PA_F(box->reverse,at+0x20);
        memcpy(&box->gear_count,g+record+at+0x18,4);
        memcpy(box->forward,g+record+at+0x28,sizeof box->forward);
        memcpy(a->torque_gain[level],g+record+gain_at[level],
               sizeof a->torque_gain[level]);
    }
    N2_PA_F(a->rear_drive,0x2d0);
#undef N2_PA_F
    if(!isfinite(a->mass_tonnes)||a->mass_tonnes<.3f||a->mass_tonnes>20 ||
       !isfinite(a->idle_rpm)||!isfinite(a->redline_rpm)||!isfinite(a->limiter_rpm)||
       a->idle_rpm<400||a->redline_rpm<=a->idle_rpm||
       a->limiter_rpm<=a->redline_rpm||a->limiter_rpm>20000 ||
       !isfinite(a->rear_drive)||a->rear_drive<-.01f||a->rear_drive>1.01f ||
       !isfinite(a->steer_ratio)||a->steer_ratio<.05f||a->steer_ratio>3)return 0;
    for(int i=0;i<9;i++) {
        if(!isfinite(a->torque[i])||a->torque[i]<0||a->torque[i]>5)return 0;
        for(int level=0;level<4;level++)
            if(!isfinite(a->torque_gain[level][i])||
               a->torque_gain[level][i]<0||a->torque_gain[level][i]>5)return 0;
    }
    for(int level=0;level<4;level++) {
        N2GearboxAttr *box=a->gearbox+level;
        if(box->gear_count<3||box->gear_count>6||
           !isfinite(box->final_drive)||box->final_drive<.1f||box->final_drive>15||
           !isfinite(box->reverse)||box->reverse>-.1f||box->reverse< -15)return 0;
        for(int i=0;i<box->gear_count;i++)
            if(!isfinite(box->forward[i])||box->forward[i]<.1f||box->forward[i]>15||
               (i&&box->forward[i]>=box->forward[i-1]))return 0;
    }
    return 1;
}

/* ---- DXT1 / BC1 decode ---- */
static void n2_rgb565(uint16_t c, unsigned char *o) {
    int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
    o[0] = (r << 3) | (r >> 2); o[1] = (g << 2) | (g >> 4); o[2] = (b << 3) | (b >> 2);
}
/* alf: optional w*h output. DXT1 carries one-bit transparency ONLY in the
   c0 <= c1 mode, where palette index 3 means "transparent black"; in the
   c0 > c1 mode every index is opaque. Anything else would be inventing a
   chroma key out of black pixels. */
static void n2_dxt1(const unsigned char *src, int w, int h, unsigned char *out,
                    unsigned char *alf) {
    int bi = 0;
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4) {
            uint16_t c0 = src[bi] | src[bi+1] << 8, c1 = src[bi+2] | src[bi+3] << 8;
            uint32_t bits = n2_u32(src + bi + 4); bi += 8;
            unsigned char pal[4][3];
            n2_rgb565(c0, pal[0]); n2_rgb565(c1, pal[1]);
            for (int j = 0; j < 3; j++) {
                if (c0 > c1) { pal[2][j] = (2*pal[0][j]+pal[1][j])/3; pal[3][j] = (pal[0][j]+2*pal[1][j])/3; }
                else         { pal[2][j] = (pal[0][j]+pal[1][j])/2; pal[3][j] = 0; }
            }
            for (int py = 0; py < 4; py++)
                for (int px = 0; px < 4; px++) {
                    int x = bx+px, y = by+py; if (x >= w || y >= h) continue;
                    int idx = (bits >> (2*(py*4+px))) & 3;
                    memcpy(out + (y*w+x)*3, pal[idx], 3);
                    if (alf) alf[y*w+x] = (c0 <= c1 && idx == 3) ? 0 : 255;
                }
        }
}

/* alf: optional w*h output for the block's 4-bit explicit alpha (may be NULL) */
static void n2_dxt3(const unsigned char *src, int w, int h, unsigned char *out,
                    unsigned char *alf) {
    int bi = 0;
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4) {
            /* 8-byte 4-bit alpha, then 8-byte DXT1 colour */
            uint16_t c0 = src[bi+8] | src[bi+9] << 8, c1 = src[bi+10] | src[bi+11] << 8;
            uint32_t bits = n2_u32(src + bi + 12);
            unsigned char pal[4][3];
            n2_rgb565(c0, pal[0]); n2_rgb565(c1, pal[1]);
            for (int j = 0; j < 3; j++) {
                pal[2][j] = (2*pal[0][j]+pal[1][j])/3;
                pal[3][j] = (pal[0][j]+2*pal[1][j])/3;
            }
            for (int py = 0; py < 4; py++)
                for (int px = 0; px < 4; px++) {
                    int x = bx+px, y = by+py; if (x >= w || y >= h) continue;
                    int idx = (bits >> (2*(py*4+px))) & 3;
                    memcpy(out + (y*w+x)*3, pal[idx], 3);
                    if (alf) {
                        int a4 = (src[bi + (py*4+px)/2] >> (((py*4+px)&1)*4)) & 15;
                        alf[y*w+x] = (unsigned char)(a4 * 17);
                    }
                }
            bi += 16;
        }
}

/* DXT5/BC3: 8-byte interpolated alpha (2 endpoints + 3-bit indices), then the
 * 8-byte DXT1 colour block. alf optional. */
static void n2_dxt5(const unsigned char *src, int w, int h, unsigned char *out,
                    unsigned char *alf) {
    int bi = 0;
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4) {
            int a0 = src[bi], a1 = src[bi+1], al[8];
            al[0] = a0; al[1] = a1;
            if (a0 > a1) for (int k = 1; k <= 6; k++) al[k+1] = ((7-k)*a0 + k*a1)/7;
            else { for (int k = 1; k <= 4; k++) al[k+1] = ((5-k)*a0 + k*a1)/5; al[6]=0; al[7]=255; }
            uint64_t abits = 0; for (int k = 0; k < 6; k++) abits |= (uint64_t)src[bi+2+k] << (8*k);
            uint16_t c0 = src[bi+8] | src[bi+9] << 8, c1 = src[bi+10] | src[bi+11] << 8;
            uint32_t bits = n2_u32(src + bi + 12);
            unsigned char pal[4][3];
            n2_rgb565(c0, pal[0]); n2_rgb565(c1, pal[1]);
            for (int j = 0; j < 3; j++) {
                pal[2][j] = (2*pal[0][j]+pal[1][j])/3; pal[3][j] = (pal[0][j]+2*pal[1][j])/3;
            }
            for (int py = 0; py < 4; py++)
                for (int px = 0; px < 4; px++) {
                    int x = bx+px, y = by+py; if (x >= w || y >= h) continue;
                    int pi = py*4+px;
                    memcpy(out + (y*w+x)*3, pal[(bits >> (2*pi)) & 3], 3);
                    if (alf) alf[y*w+x] = (unsigned char)al[(abits >> (3*pi)) & 7];
                }
            bi += 16;
        }
}

/* JDLZ decompress (EA NFS). Writes up to out_cap bytes; returns bytes written. */
static int n2_jdlz(const unsigned char *s, int slen, unsigned char *out, int out_cap) {
    if (slen < 16 || memcmp(s, "JDLZ", 4)) return 0;
    int usize = (int)n2_u32(s + 8);
    if (usize > out_cap) usize = out_cap;
    int op = 0, ip = 16, flags1 = 1, flags2 = 1;
    while (ip < slen && op < usize) {
        if (flags1 == 1) flags1 = s[ip++] | 0x100;
        if (flags2 == 1) flags2 = s[ip++] | 0x100;
        if (flags1 & 1) {
            int len, dist;
            if (flags2 & 1) { len = (s[ip+1] | ((s[ip] & 0xF0) << 4)) + 3; dist = (s[ip] & 0x0F) + 1; }
            else            { dist = (s[ip+1] | ((s[ip] & 0xE0) << 3)) + 17; len = (s[ip] & 0x1F) + 3; }
            ip += 2;
            for (int k = 0; k < len && op < usize; k++) { out[op] = out[op - dist]; op++; }
            flags2 >>= 1;
        } else out[op++] = s[ip++];
        flags1 >>= 1;
    }
    return op;
}

/* ---- EA "HUFF" (EAC canonical-Huffman, methods 30FBh..35FBh) ----
 * Used by CARS/ * /VINYLS.BIN blobs ("HUFF" wrapper + EAC stream). Format per
 * Martin Korth's documentation (problemkaputt.de/psx-spx.htm, "CDROM File
 * Compression EA Methods (Huffman)"), reimplemented from the spec:
 * big-endian bitstream; header = u16 method + optional 3B + u24 size + u8
 * escape; canonical code widths until the Kraft sum fills the code space;
 * symbols delta-assigned over not-yet-used values; ESC = {varlen 0: EOS-bit
 * or raw literal; varlen n: repeat previous byte n times}. */

typedef struct { const unsigned char *b; long len, pos; } N2Bits;
static uint32_t n2_bits(N2Bits *s, int n) {
    uint32_t v = 0;
    while (n-- > 0) {
        if (s->pos >= s->len * 8) return v << (n + 1);   /* starved: zeros */
        v = v << 1 | ((s->b[s->pos >> 3] >> (7 - (s->pos & 7))) & 1);
        s->pos++;
    }
    return v;
}
static uint32_t n2_huff_varlen(N2Bits *s) {
    int num = 2;
    while (n2_bits(s, 1) == 0 && num < 24) num++;
    return n2_bits(s, num) + (1u << num) - 4;
}

/* Decompress one EAC Huffman stream into out. Returns bytes written (0=fail). */
static long n2_huff(const unsigned char *src, long slen, unsigned char *out, long cap) {
    N2Bits s = { src, slen, 0 };
    uint32_t method = n2_bits(&s, 16);
    if ((method & 0xF0FF) != 0x30FB) return 0;
    if (method & 0x100) n2_bits(&s, 24);
    long dsize = (long)n2_bits(&s, 24);
    if (dsize <= 0 || dsize > cap) return 0;
    int esc = (int)n2_bits(&s, 8);
    int numcodes[17] = {0}, width = 0, total = 0;
    uint32_t code = 0;
    while (width < 16 && (code << (16 - width)) < 0x10000u) {
        uint32_t n = n2_huff_varlen(&s);
        width++;
        if (n > 256) return 0;
        numcodes[width] = (int)n; total += (int)n;
        code = code * 2 + n;
    }
    if (total < 1 || total > 256) return 0;
    unsigned char vals[256], defined[256];
    memset(defined, 0, sizeof defined);
    int dat = 0xFF;
    for (int i = 0; i < total; i++) {
        long n = (long)n2_huff_varlen(&s) + 1;
        if (n > 256) return 0;
        while (n > 0) {
            dat = (dat + 1) & 0xFF;
            if (!defined[dat]) n--;
        }
        defined[dat] = 1; vals[i] = (unsigned char)dat;
    }
    /* canonical decode tables */
    uint32_t first_code[18]; int first_idx[18];
    uint32_t c = 0; int idx = 0;
    for (int w = 1; w <= width; w++) {
        first_code[w] = c; first_idx[w] = idx;
        c = (c + (uint32_t)numcodes[w]) << 1; idx += numcodes[w];
    }
    long op = 0;
    while (op < dsize && s.pos < s.len * 8) {
        uint32_t v = 0; int w = 0, sym = -1;
        while (w < width) {
            v = v << 1 | n2_bits(&s, 1); w++;
            if (v - first_code[w] < (uint32_t)numcodes[w]) {
                sym = vals[first_idx[w] + (int)(v - first_code[w])]; break;
            }
        }
        if (sym < 0) return 0;                    /* corrupt tree/stream */
        if (sym != esc) { out[op++] = (unsigned char)sym; continue; }
        uint32_t n = n2_huff_varlen(&s);
        if (n == 0) {
            if (n2_bits(&s, 1) == 1) break;       /* end of stream */
            out[op++] = (unsigned char)n2_bits(&s, 8);
        } else {
            unsigned char prev = op ? out[op-1] : 0;
            while (n-- > 0 && op < dsize) out[op++] = prev;
        }
    }
    if (op != dsize) return 0;
    if ((method & 0xFEFF) == 0x32FB) {            /* optional delta filters */
        unsigned char x = 0;
        for (long i = 0; i < dsize; i++) { x = (unsigned char)(x + out[i]); out[i] = x; }
    } else if ((method & 0xFEFF) == 0x34FB) {
        unsigned char x = 0, y = 0;
        for (long i = 0; i < dsize; i++) { x = (unsigned char)(x + out[i]);
                                           y = (unsigned char)(y + x); out[i] = y; }
    }
    return op;
}

/* Locate the car TPK offset-slot table (0x33310003, 24-byte records) inside the
 * 0xb3310000 header block. Returns the payload pointer + size, or NULL. */
static const unsigned char *n2_tpk_slots(const unsigned char *d, long len, uint32_t *outsz) {
    long hoff = -1;
    for (long i = 0; i + 4 < len; i++)
        if (d[i]==0 && d[i+1]==0 && d[i+2]==0x31 && d[i+3]==0xb3) { hoff = i + 8; break; }
    if (hoff < 0) return NULL;
    uint32_t hsz = n2_u32(d + hoff - 4); long hend = hoff + hsz, o = hoff;
    while (o + 8 <= hend) {
        uint32_t m = n2_u32(d + o), s = n2_u32(d + o + 4);
        if (m == 0x33310003u) { *outsz = s; return d + o + 8; }
        o += 8 + s;
    }
    return NULL;
}

/* All texture keys present in the car TPK (offset-slot table). Returns count. */
static int n2_car_tex_keys(const unsigned char *d, long len, uint32_t *keys, int maxk) {
    uint32_t sz; const unsigned char *p = n2_tpk_slots(d, len, &sz);
    if (!p) return 0;
    int n = 0;
    for (uint32_t i = 0; i + 0x18 <= sz && n < maxk; i += 0x18) keys[n++] = n2_u32(p + i);
    return n;
}

/* Byte size of a full mip chain for a w×h texture (bpb = 8 DXT1 / 16 DXT3). */
static int n2_mipbytes2(int w, int h, int bpb) {
    int t = 0;
    for (;;) {
        int bw = w < 4 ? 1 : w/4, bh = h < 4 ? 1 : h/4;
        t += bw*bh*bpb;
        if (w == 1 && h == 1) break;
        if (w > 1) w /= 2; if (h > 1) h /= 2;
    }
    return t;
}
static int n2_mipbytes(int s, int bpb) { return n2_mipbytes2(s, s, bpb); }

/* Both car payload wrappers must retain DXT1's authored one-bit alpha, just
 * like the compressed GPU upload. Opaque images retain the RGB fallback. */
static int n2_car_dxt1(const unsigned char *src, N2Tex *t) {
    long n=(long)t->w*t->h;
    t->rgb=(unsigned char *)malloc(n*3);
    t->alpha=(unsigned char *)malloc(n);
    if (!t->rgb || !t->alpha) {
        free(t->rgb);free(t->alpha);t->rgb=t->alpha=NULL;return 0;
    }
    n2_dxt1(src,t->w,t->h,t->rgb,t->alpha);t->afmt=1;
    for(long i=0;i<n;i++)if(t->alpha[i]!=255)return 1;
    free(t->alpha);t->alpha=NULL;return 1;
}

/* The 24-byte NAME a car-pack slot carries in the 144-byte record at the end of
 * its HUFF payload. This is the whole vinyl catalogue: 1783 named designs per
 * car (SKYLINE_WILD_059_MASK, MIATA_FLAME_014_MASK, GOLF_AEM_SCORPION ...),
 * named exactly like the retail vinyl menu's own categories. It does not show up
 * in `strings` because the record is inside the compressed stream, which is why
 * VINYLS.BIN read as 1786 anonymous keys. Returns 0 and leaves `out` empty when
 * the slot is absent, is not HUFF-wrapped, or its record fails validation. */
static int n2_car_tex_name_by_key(const unsigned char *d, long len, uint32_t key,
                                  char *out, int cap) {
    if (cap > 0) out[0] = 0;
    uint32_t sz; const unsigned char *p = n2_tpk_slots(d, len, &sz);
    if (!p || cap < 25) return 0;
    for (uint32_t i = 0; i + 0x18 <= sz; i += 0x18) {
        if (n2_u32(p + i) != key) continue;
        int absoff = (int)n2_u32(p + i + 4), enc = (int)n2_u32(p + i + 8),
            dec = (int)n2_u32(p + i + 12);
        if (dec <= 144 || enc < 20 || absoff < 0 || (long)absoff + enc > len) return 0;
        if (memcmp(d + absoff, "HUFF", 4)) return 0;
        unsigned char *raw = (unsigned char *)malloc(dec);
        if (!raw) return 0;
        int ok = n2_huff(d + absoff + 16, enc - 16, raw, dec) == dec &&
                 n2_u32(raw + dec - 144 + 0x18) == key;
        if (ok) {
            memcpy(out, raw + dec - 144, 24); out[24] = 0;
            for (int c = 0; c < 24; c++)
                if (out[c] && (out[c] < 32 || out[c] > 126)) { out[c] = 0; break; }
            ok = out[0] != 0;
        }
        free(raw);
        return ok;
    }
    return 0;
}

/* Decode ONE car texture through its offset-slot table and embedded header. */
static int n2_load_car_tex_by_key(const unsigned char*d,long len,uint32_t key,N2Tex*t);

/* Point <CAR>_SKIN1 at this car's colour atlas: of the 512x512 sheets, the one
 * with the most chroma, because the rest are grey masks. The lamp slots take the
 * two reddest 4:1 sheets. */
static void n2_car_skin_use(const char *car, const unsigned char *d, long len) {
    g_car_skin_slot = g_car_skin_atlas = g_car_lamp_off = g_car_lamp_on = 0;
    if (!car || !d) return;
    char name[96];
    snprintf(name, sizeof name, "%s_SKIN1", car);
    uint32_t keys[512], slot = 0xFFFFFFFFu;
    for (const char *p = name; *p; p++) slot = slot * 33 + (unsigned char)toupper((unsigned char)*p);
    int count = n2_car_tex_keys(d, len, keys, 512);
    long best = 0, lamp_red[2] = { 0, 0 }, lamp_bright[2] = { 0, 0 };
    uint32_t lamp[2] = { 0, 0 };
    for (int i = 0; i < count; i++) {
        N2Tex t;
        if (!n2_load_car_tex_by_key(d, len, keys[i], &t)) continue;
        if (t.w == 512 && t.h == 512 && t.rgb) {
            long chroma = 0;
            for (long p = 0; p < 512L * 512; p += 7) {
                const unsigned char *c = t.rgb + p * 3;
                chroma += abs(c[0] - c[1]) + abs(c[1] - c[2]);
            }
            if (chroma > best) { best = chroma; g_car_skin_atlas = keys[i]; }
        } else if (t.rgb && t.w == t.h * 4 && t.w >= 64) {
            long red = 0, bright = 0, n = (long)t.w * t.h;
            for (long p = 0; p < n; p++) {
                const unsigned char *c = t.rgb + p * 3;
                red += c[0] - (c[1] + c[2]) / 2;
                bright += c[0];
            }
            red /= n; bright /= n;
            if (red > 40 && red > lamp_red[1]) {
                int slot_i = red > lamp_red[0] ? 0 : 1;
                if (!slot_i) { lamp[1] = lamp[0]; lamp_red[1] = lamp_red[0]; lamp_bright[1] = lamp_bright[0]; }
                lamp[slot_i] = keys[i]; lamp_red[slot_i] = red; lamp_bright[slot_i] = bright;
            }
        }
        free(t.rgb); free(t.alpha); free(t.dxt);
    }
    if (g_car_skin_atlas) g_car_skin_slot = slot;
    if (lamp[0] && lamp[1]) {
        int dim = lamp_bright[0] <= lamp_bright[1] ? 0 : 1;
        g_car_lamp_off = lamp[dim]; g_car_lamp_on = lamp[!dim];
    } else g_car_lamp_off = g_car_lamp_on = lamp[0];
}

static int n2_load_car_tex_from_slots(const unsigned char *d,long len,
        const unsigned char *p,uint32_t sz,uint32_t key,N2Tex *t) {
    memset(t,0,sizeof *t);
    if(!p) return 0;
    int absoff = 0, enc = 0, dec = 0; uint32_t hfe = 0;
    for (uint32_t i = 0; i + 0x18 <= sz; i += 0x18)
        if (n2_u32(p + i) == key) {
            absoff = (int)n2_u32(p + i + 4); enc = (int)n2_u32(p + i + 8);
            dec = (int)n2_u32(p + i + 12);
            hfe = n2_u32(p + i + 16);   /* +0x10: header_from_end (was mis-read as RefCount) */
            break;
        }
    if (dec <= 0 || dec > 256*1024*1024 || enc < 0 || absoff < 0 || (long)absoff + enc > len) return 0;
    unsigned char *raw = (unsigned char *)malloc(dec);
    if (!raw) return 0;
    if (enc >= 20 && memcmp(d + absoff, "HUFF", 4) == 0) {
        /* "HUFF"-wrapped blob (16-byte wrapper + EAC Huffman stream) — used
           by every VINYLS.BIN slot and by some TEXTURES.BIN slots. If the
           payload carries a vinyl record it's decoded here; otherwise it's
           raw DXT and falls through to the square solver below. */
        if (n2_huff(d + absoff + 16, enc - 16, raw, dec) != dec)
            { free(raw); return 0; }
        /* HUFF payload = pixel data (base level only) + a 144-byte trailing
           record: name[24], key u32 @+0x18 (validates the slot), w,h u16s
           @+0x38, format u32 @+0x84 — ASCII "DXT1"/"DXT3", or a code
           (0x29 etc.) for P8-style palette indices (vinyls). */
        if (dec >= 144) {
            const unsigned char *rec = raw + dec - 144;
            int w = rec[0x38] | rec[0x39] << 8, h = rec[0x3a] | rec[0x3b] << 8;
            uint32_t fmt = n2_u32(rec + 0x84);
            if (w >= 8 && h >= 8 && w <= 2048 && h <= 2048 &&
                n2_u32(rec + 0x18) == key && ((rec[0] >= 'A' && rec[0] <= 'Z') || (rec[0] >= '0' && rec[0] <= '9'))) {   /* 350Z_... */
                long n = (long)w * h;
                if (fmt == 0x31545844) {                         /* "DXT1" */
                    long blocks=(long)((w+3)/4)*((h+3)/4)*8;
                    if (blocks + 144 > dec) { free(raw); return 0; }
                    t->w = w; t->h = h;
                    if (!n2_car_dxt1(raw,t)) { free(raw); return 0; }
                    t->dxtlen = (int)blocks; t->dxtfmt = 1;        /* base-level blocks */
                    t->dxt = (unsigned char *)malloc(t->dxtlen);
                    memcpy(t->dxt, raw, t->dxtlen);
                    free(raw); return 1;
                }
                if (fmt == 0x33545844 && n + 144 <= dec) {          /* "DXT3" */
                    t->w = w; t->h = h;
                    t->rgb = (unsigned char *)malloc(n * 3);
                    t->alpha = (unsigned char *)malloc(n);
                    n2_dxt3(raw, w, h, t->rgb, t->alpha);
                    t->dxtlen = (int)n; t->dxtfmt = 3;
                    t->dxt = (unsigned char *)malloc(t->dxtlen);
                    memcpy(t->dxt, raw, t->dxtlen);
                    free(raw); return 1;
                }
                /* Palette indices (vinyls): 256 B G R A colours follow the mip chain, where the record's two
                   file offsets (+0x24 pixels, +0x28 palette) say. The byte count of the pixels ends 64 bytes
                   earlier and reads as an all-zero palette. */
                uint32_t pal = n2_u32(rec + 0x28) - n2_u32(rec + 0x24);
                if (n + 144 <= dec && (long)pal >= n && (long)pal + 1024 + 144 <= dec) {
                    t->w = w; t->h = h;
                    t->rgb = (unsigned char *)malloc(n * 3);
                    t->alpha = (unsigned char *)malloc(n);
                    for (long i = 0; i < n; i++) {
                        const unsigned char *c = raw + pal + 4 * raw[i];
                        t->rgb[i*3] = c[2]; t->rgb[i*3+1] = c[1]; t->rgb[i*3+2] = c[0]; t->alpha[i] = c[3];
                    }
                    free(raw); return 1;
                }
            }
        }
    } else if (n2_jdlz(d + absoff, enc, raw, dec) != dec) {
        free(raw); return 0;
    }
    /* Exact format from the embedded texture header (independent RE), replacing
       the old square-dimension size guess. The info header sits header_from_end
       (slot +0x10) bytes before the payload end; P = dec - header_from_end +
       0x88 lands on it. key @P+0 validates the slot, w/h are u16 @P+0x20/0x22,
       and the byte @P+0x26 is the exact ImageCompressionType. */
    long P = (long)dec - (long)hfe + 0x88;
    if (P < 0 || P + 0x28 > dec) { free(raw); return 0; }
    if (n2_u32(raw + P) != key) { free(raw); return 0; }          /* header sanity */
    int tw = raw[P+0x20] | raw[P+0x21] << 8;
    int th = raw[P+0x22] | raw[P+0x23] << 8;
    unsigned fmt = raw[P+0x26];
    if (tw < 1 || th < 1 || tw > 4096 || th > 4096) { free(raw); return 0; }
    long n = (long)tw * th;
    t->w = tw; t->h = th;
    /* Same texture-info fields as world TPKs, relative to BinKey here
       (world records include a 24-byte name before it). MIATA_TIRE and
       PLAYERWIRE_STYLE02_WHEEL both store usage=1, blend=0, writeZ=1;
       their wheel-sized backing quad uses the atlas's transparent corners. */
    if (P + 0x34 <= dec) {
        t->order=raw[P+0x2d];t->usage=raw[P+0x31];
        t->blend=raw[P+0x32];t->wz=raw[P+0x33];
    }
    if (fmt == 0x20) {                    /* uncompressed BGRA: no compressed upload */
        if (n*4 > P) { free(raw); return 0; }
        t->rgb = (unsigned char *)malloc(n*3);
        t->alpha = (unsigned char *)malloc(n);
        for (long q = 0; q < n; q++) {    /* B,G,R,A -> RGB + alpha plane */
            t->rgb[q*3]   = raw[q*4+2]; t->rgb[q*3+1] = raw[q*4+1];
            t->rgb[q*3+2] = raw[q*4];   t->alpha[q]   = raw[q*4+3];
        }
        free(raw); return 1;              /* dxtfmt stays 0 -> RGBA upload path */
    }
    if (fmt == 0x22) {                    /* DXT1 */
        if ((long)((tw+3)/4)*((th+3)/4)*8 > P || !n2_car_dxt1(raw,t))
            { free(raw); return 0; }
        t->dxtfmt = 1;
    } else if (fmt == 0x24) {             /* DXT3 */
        t->rgb = (unsigned char *)malloc(n*3); t->alpha = (unsigned char *)malloc(n);
        n2_dxt3(raw, tw, th, t->rgb, t->alpha); t->dxtfmt = 3;
    } else if (fmt == 0x26) {             /* DXT5 */
        t->rgb = (unsigned char *)malloc(n*3); t->alpha = (unsigned char *)malloc(n);
        n2_dxt5(raw, tw, th, t->rgb, t->alpha); t->dxtfmt = 5;
    } else {                              /* palettised (0x08/0x80/0x81) / unknown */
        fprintf(stderr, "car tex %08x: unhandled format 0x%02x (%dx%d) skipped\n", key, fmt, tw, th);
        free(raw); return 0;
    }
    /* Keep the whole compressed mip chain (base..1x1) for the GPU fast path;
       the header sits right after it, so cap at P. */
    int bpb = (t->dxtfmt == 1) ? 8 : 16;
    t->dxtlen = n2_mipbytes2(tw, th, bpb);
    if (t->dxtlen > (int)P) t->dxtlen = (int)P;
    t->dxt = (unsigned char *)malloc(t->dxtlen);
    memcpy(t->dxt, raw, t->dxtlen);
    free(raw);
    return 1;
}

/* Existing public helper retains its original first-package contract. */
static int n2_load_car_tex_by_key(const unsigned char*d,long len,uint32_t key,N2Tex*t) {
    uint32_t size=0;const unsigned char*slots=n2_tpk_slots(d,len,&size);
    return n2_load_car_tex_from_slots(d,len,slots,size,key,t);
}

/* Find a named texture in the file's local TPK and decode it. Returns 1 on hit. */
static int n2_load_texture(const unsigned char *d, long len, const char *name, N2Tex *t) {
    memset(t, 0, sizeof *t);   /* all outputs defined on success AND failure */
    /* TPK header block marker: magic 0xb3310000 (LE bytes 00 00 31 b3) */
    long hdr = -1;
    for (long i = 0; i + 4 < len; i++)
        if (d[i]==0x00 && d[i+1]==0x00 && d[i+2]==0x31 && d[i+3]==0xb3) { hdr = i; break; }
    if (hdr < 0) return 0;
    /* pixel block 0xb3320000 (LE 00 00 32 b3) after the header */
    long pix = -1;
    for (long i = hdr; i + 4 < len; i++)
        if (d[i]==0x00 && d[i+1]==0x00 && d[i+2]==0x32 && d[i+3]==0xb3) { pix = i + 8; break; }
    if (pix < 0) return 0;
    long hbeg = hdr + 8, hsize = n2_u32(d + hdr + 4);
    long nlen = (long)strlen(name);
    for (long i = hbeg; i + 0x3c < hbeg + hsize; i++) {
        if (memcmp(d + i, name, nlen) == 0 && d[i + nlen] == 0) {
            uint32_t off = n2_u32(d + i + 0x24);
            uint16_t w = d[i+0x38] | d[i+0x39] << 8, hh = d[i+0x3a] | d[i+0x3b] << 8;
            if (w == 0 || hh == 0 || w > 2048 || hh > 2048) return 0;
            t->w = w; t->h = hh;
            t->rgb = (unsigned char *)malloc((long)w * hh * 3);
            t->alpha = NULL;
            n2_dxt1(d + pix + off, w, hh, t->rgb, NULL);
            return 1;
        }
    }
    return 0;
}

/* Rough "is this decoded image just noise?" test: mean abs colour difference of
 * horizontally-spaced sampled pixels. Real textures are locally coherent; a
 * wrong format/swizzle decodes to high-frequency rainbow. Used to reject a
 * texture we can't decode correctly (e.g. a swizzled surface) so it falls back
 * instead of binding garbage. */
/* CONTRAST alone is not the test, and using it alone was throwing away real
 * assets. Measured over STREAML4RA's 1119 decoded textures: 21 tripped the >55
 * contrast rule, and dumping all 21 showed only FOUR are actually mis-decoded
 * (SFX_LIGHT_BEAMA and three barrier/beam surfaces -- rainbow confetti, since
 * traced to the pixel base handled by n2_tpk_pixel_base). The
 * other seventeen decode perfectly and are exactly the assets you would expect
 * to be high-contrast at a 4-pixel sample stride: neon shop signs (VICTOR,
 * ROYALE, PARKING, BURGER KING, W HARPER), a Chinese shop sign, an "M" letter
 * panel, an LV badge, a cherry-blossom cutout and a terracotta roof tile --
 * that last one scored the HIGHEST contrast of all 21 (109) purely because its
 * ridges happen to alternate on the sample stride. Those seventeen signs then
 * lost their texture and their batch was dropped by main.c's
 * "!b->tex && b->texkey" gate, so they rendered without their faces.
 *
 * Two further terms, both measured on those 21:
 *   coherent  the fraction of horizontal edges whose per-channel deltas share a
 *             sign. A real edge moves the channels together (a lit pixel is lit
 *             in all three); a wrong swizzle moves them independently. The four
 *             mis-decodes score 0.37/0.40/0.41/0.48, every genuine sign 0.54..1.00
 *             -- except one neon tube at 0.29, which the palette term rescues.
 *   palette   distinct 5-bit colours per pixel. Confetti needs a big palette
 *             (0.097..0.122); the neon tube uses eight colours (0.008).
 * All three must agree before a texture is discarded, so this rule is strictly
 * narrower than the old one: nothing that used to bind can stop binding. */
static int n2_tex_noise(const N2Tex *t) {
    long sum = 0, cnt = 0;
    for (int y = 0; y < t->h; y += 4)
        for (int x = 0; x + 4 < t->w; x += 4) {
            const unsigned char *a = t->rgb + ((long)y*t->w + x)*3, *b = a + 12;
            sum += abs(a[0]-b[0]) + abs(a[1]-b[1]) + abs(a[2]-b[2]); cnt++;
        }
    if (!cnt || (sum / (cnt*3)) <= 55) return 0;

    unsigned char seen[1 << 12] = {0};   /* 2^15 quantised colours, one bit each */
    long edges = 0, coherent = 0, colours = 0, pixels = 0;
    for (int y = 0; y < t->h; y++) {
        const unsigned char *r = t->rgb + (long)y*t->w*3;
        for (int x = 0; x < t->w; x++) {
            const unsigned char *a = r + x*3;
            unsigned q = (unsigned)(a[0] >> 3) << 10 | (unsigned)(a[1] >> 3) << 5 | (a[2] >> 3);
            if (!(seen[q >> 3] & (1u << (q & 7)))) { seen[q >> 3] |= (unsigned char)(1u << (q & 7)); colours++; }
            pixels++;
            if (x + 1 >= t->w) continue;
            const unsigned char *b = a + 3;
            int d0 = b[0]-a[0], d1 = b[1]-a[1], d2 = b[2]-a[2];
            int m = abs(d0); if (abs(d1) > m) m = abs(d1); if (abs(d2) > m) m = abs(d2);
            if (m <= 16) continue;          /* flat: carries no hue evidence */
            edges++;
            int up = (d0 > 4) + (d1 > 4) + (d2 > 4);
            int dn = (d0 < -4) + (d1 < -4) + (d2 < -4);
            if (!up || !dn) coherent++;     /* channels agree on the direction */
        }
    }
    if (!edges || !pixels) return 0;
    return coherent * 100 < edges * 52 && colours * 1000 > pixels * 50;
}

/* A STREAM TPK opened once for repeated by-hash lookups. A region can have MANY
 * 0xb3310000 header blocks (each paired with a following 0x33320002 pixel block);
 * a single O(len) pass records them all, so a huge shared "master" region can be
 * mmap'd and queried without re-scanning it per texture. */
typedef struct { long hbeg, hsize, dbase; } N2TpkBlk;
typedef struct { N2TpkBlk *blk; int nblk; } N2Tpk;
/* Pixel data starts on a 128-byte file boundary, reached by 0x11 filler. A first
 * palette entry or DXT block can begin with 0x11 too: InGameCommon's first block
 * opens with RGBA 11 11 11 7f, and a plain filler skip consumed those three bytes,
 * shifting every record in the block. Step back to the boundary inside the run.
 * A block with no boundary in that run keeps its position. */
static long n2_tpk_pixel_base(const unsigned char *d, long pbase, long room) {
    long base = pbase + n2_skip_filler(d + pbase, (int)room);
    long aligned = base & ~127L;
    return aligned >= pbase ? aligned : base;
}
/* TPK rejection fixes adapted from luigiazoreng/OpenUG2 (MIT), addbcbe/55a53e5. */
static N2Tpk n2_tpk_open(const unsigned char *d, long len) {
    N2Tpk t; t.blk = NULL; t.nblk = 0; int cap = 0;
    long ph = -1; uint32_t phs = 0;
    for (long i = 0; i + 8 < len; i++) {
        if (d[i]==0 && d[i+1]==0 && d[i+2]==0x31 && d[i+3]==0xb3) {    /* header 0xb3310000 */
            ph = i + 8; phs = n2_u32(d + i + 4);
        } else if (ph >= 0 && d[i]==0x02 && d[i+1]==0x00 && d[i+2]==0x32 && d[i+3]==0x33) {
            long pbase = i + 8, room = len - pbase;       /* pixels 0x33320002 */
            /* Validate the file-controlled span before readers form hbeg+hsize. */
            if (ph > len || (uint64_t)phs > (uint64_t)(len - ph)) {
                ph = -1;
                continue;
            }
            if (room > 0x40000000) room = 0x40000000;
            if (t.nblk == cap) { cap = cap ? cap*2 : 64;
                t.blk = (N2TpkBlk *)realloc(t.blk, (size_t)cap*sizeof(N2TpkBlk)); }
            t.blk[t.nblk].hbeg = ph; t.blk[t.nblk].hsize = (long)phs;
            t.blk[t.nblk].dbase = n2_tpk_pixel_base(d, pbase, room);
            t.nblk++; ph = -1;
        }
    }
    return t;
}
/* Collect every record hash (@+0x18) across all blocks. Returns the count. The records are the 0x7c-byte rows
 * of the block's 0x33310004 leaf. Only a block without one is searched for names: read that way every pack lost
 * records, a byte of the hash table before them passing for a name's first letter (151 of STREAML4RA's 1836:
 * window lights, signs, the asphalt of the speedway), and their surfaces took another texture of the object. */
static int n2_tpk_keys(const unsigned char *d, N2Tpk t, uint32_t *keys, int maxk) {
    int n = 0;
    for (int b = 0; b < t.nblk && n < maxk; b++) {
        long hbeg = t.blk[b].hbeg, hend = hbeg + t.blk[b].hsize;
        int table = 0;
        for (long p = hbeg; p + 8 <= hend;) {
            uint32_t tag = n2_u32(d + p), size = n2_u32(d + p + 4);
            if (size > (uint64_t)(hend - p - 8)) break;
            if (tag == 0x33310004u && size && size % 0x7c == 0) {
                table = 1;
                for (long r = p + 8; r < p + 8 + (long)size && n < maxk; r += 0x7c) keys[n++] = n2_u32(d + r + 0x24);
            }
            p += 8 + (long)size;
        }
        if (table) continue;
        for (long i = hbeg; i + 0x40 < hend && n < maxk; i++) {
            if (!((d[i] >= 'A' && d[i] <= 'Z') ||
                  (d[i] >= '0' && d[i] <= '9'))) continue;
            if (d[i+0x17] != 0) continue;                 /* 24-byte name null-terminated */
            keys[n++] = n2_u32(d + i + 0x18);
            i += 0x7b;                                    /* next 0x7c record */
        }
    }
    return n;
}

/* Format dispatch (M135-R, PROVEN): +0x3e is an explicit format tag, not a
 * size guess. Independently verified (scratchpad/m135/tex_format_census.c)
 * against 2309 real world-texture records across three files
 * (STREAML4RA.BUN, STREAML4RB.BUN, LOC4DYNTEX.BIN) with ZERO contradictions:
 * P8=0x08 (36/36), DXT1=0x22 (2033/2033), DXT3=0x24 (240/240). DXT5 (0x26)
 * and BGRA8 (0x20) are named here for completeness (an external reference
 * claims those values) but NEVER seen on real world data -- those two belong
 * to the car TEXTURES.BIN offset-slot path (n2_load_car_tex_by_key), which
 * has its own, separately-proven compression byte. No world record exists to
 * prove a DXT5/BGRA8 decoder against here, so a record tagged with either is
 * rejected rather than guessed at, same as a genuinely unknown tag. */
enum { N2_TEXFMT_BGRA8 = 0x20, N2_TEXFMT_P8 = 0x08, N2_TEXFMT_DXT1 = 0x22,
       N2_TEXFMT_DXT3 = 0x24, N2_TEXFMT_DXT5 = 0x26 };
/* Decode one texture by its record hash, searching all blocks. Fields (Nikki's
 * layout minus a 0x0C name-pad prefix): +0x18 BinKey +0x24 Offset
 * +0x28 PaletteOffset +0x2c Size +0x30 PaletteSize +0x38 W(u16) +0x3a H(u16)
 * +0x3e format tag. PaletteSize is still cross-checked as a corruption guard
 * (a record tagged P8 but lacking a real palette is contradictory, not P8). */
static int n2_tpk_decode(const unsigned char *d, long len, N2Tpk t, uint32_t hash, N2Tex *tex) {
    /* every output field defined on BOTH paths, so a failed decode can never
       leave a caller reading a stale alpha/dxt pointer from a reused struct */
    memset(tex, 0, sizeof *tex);
    for (int b = 0; b < t.nblk; b++) {
        long hbeg = t.blk[b].hbeg, hend = hbeg + t.blk[b].hsize, dbase = t.blk[b].dbase;
        if (dbase < 0 || dbase > len) continue;
        /* File offsets are uint32_t, and long is only 32 bits on Windows. */
        uint64_t available = (uint64_t)(len - dbase);
        for (long i = hbeg; i + 0x40 < hend; i++) {
            if (!((d[i] >= 'A' && d[i] <= 'Z') ||
                  (d[i] >= '0' && d[i] <= '9'))) continue;
            if (n2_u32(d + i + 0x18) != hash) continue;
            /* A rejected candidate's draw flags must not reach a short record. */
            memset(tex, 0, sizeof *tex);
            uint32_t off = n2_u32(d + i + 0x24), paloff = n2_u32(d + i + 0x28);
            uint32_t palsz = n2_u32(d + i + 0x30);   /* Size (+0x2c) no longer read here --
                                                          format now comes from the +0x3e tag */
            int w = d[i+0x38] | d[i+0x39]<<8, hh = d[i+0x3a] | d[i+0x3b]<<8;
            if (w<=0 || hh<=0 || w>4096 || hh>4096) continue;
            unsigned char fmt = d[i+0x3e];
            int is_bgra = fmt == N2_TEXFMT_BGRA8 && palsz < 1024;
            int is_p8   = fmt == N2_TEXFMT_P8   && palsz >= 1024;
            int is_dxt1 = fmt == N2_TEXFMT_DXT1 && palsz <  1024;
            int is_dxt3 = fmt == N2_TEXFMT_DXT3 && palsz <  1024;
            if (!is_bgra && !is_p8 && !is_dxt1 && !is_dxt3) continue;   /* unknown/contradictory tag */
            tex->w = w; tex->h = hh; tex->rgb = (unsigned char *)malloc((long)w*hh*3);
            tex->dxt = NULL; tex->dxtlen = 0; tex->dxtfmt = 0;
            /* order/usage/blend/wz: the last field read is wz at +0x4b, so a
             * full 0x4c-byte record prefix must be present before touching any
             * of them. Left at their memset-0 default (-> N2_DRAW_OPAQUE, the
             * only behaviour this format ever had before M135) otherwise. */
            if (i + 0x4c <= hend) {
                tex->order = d[i+0x45]; tex->usage = d[i+0x49];
                tex->blend = d[i+0x4a]; tex->wz    = d[i+0x4b];
            }
            /* M132-R2: alpha is DECODED, not discarded. The palettes are BGRA
               and the DXT blocks carry real alpha; throwing it away was why a
               panorama sheet rendered as an opaque black-edged slab. It is only
               RETAINED when it says something -- an all-255 plane is freed, so
               every opaque road and building keeps the exact RGB upload and the
               exact rendering it had before. */
            unsigned char *alf = (unsigned char *)malloc((long)w*hh);
            tex->alpha = NULL;
            tex->afmt = 0;
            if (is_bgra) {
                if ((uint64_t)off + (uint64_t)w * hh * 4 > available) {
                    free(tex->rgb); free(alf); continue;
                }
                const unsigned char *pixels = d + dbase + off;
                for (long p = 0; p < (long)w * hh; p++) {
                    tex->rgb[p*3] = pixels[p*4+2];
                    tex->rgb[p*3+1] = pixels[p*4+1];
                    tex->rgb[p*3+2] = pixels[p*4];
                    if (alf) alf[p] = pixels[p*4+3];
                }
            } else if (is_p8) {
                /* Tagged P8 AND has a real palette (checked above); still
                 * bounds-check the actual palette/index bytes -- a record
                 * whose declared offsets don't fit the file is corrupt, not
                 * decodable, regardless of what its tag claims. */
                if ((uint64_t)paloff + 1024 > available || (uint64_t)off + (long)w*hh > available) {
                    free(tex->rgb); free(alf); continue;
                }
                const unsigned char *pal = d + dbase + paloff, *ix = d + dbase + off;
                for (long p = 0; p < (long)w*hh; p++) {   /* P8: BGRA palette -> RGB */
                    const unsigned char *c = pal + (long)ix[p]*4;
                    tex->rgb[p*3]=c[2]; tex->rgb[p*3+1]=c[1]; tex->rgb[p*3+2]=c[0];
                    if (alf) alf[p] = c[3];
                }
                tex->afmt = 8;                      /* P8 */
            } else {
                /* Block-count-based length, not a flat w*h/2 guess: DXT1 is
                 * 8 bytes/block, DXT3 is 16 -- half the previous check's
                 * assumed size, so a truncated DXT3 buffer between w*h/2 and
                 * w*h bytes used to pass this test and then read past the end
                 * inside n2_dxt3. blocks_x/y use ceil-to-4 so a non-multiple-
                 * of-4 dimension (the source data is not guaranteed aligned)
                 * still gets a correct, slightly-padded block count. */
                long dxt3 = is_dxt3;   /* format choice: from the proven +0x3e tag, not size */
                long bx = ((long)w + 3) / 4, by = ((long)hh + 3) / 4;
                long need = bx * by * (dxt3 ? 16 : 8);
                if ((uint64_t)off + need > available) { free(tex->rgb); free(alf); continue; }
                if (dxt3) { n2_dxt3(d + dbase + off, w, hh, tex->rgb, alf); tex->afmt = 3; }
                else      { n2_dxt1(d + dbase + off, w, hh, tex->rgb, alf); tex->afmt = 1; }
            }
            if (alf) {
#ifdef N2_NO_WORLD_ALPHA
                free(alf);        /* A/B control build: pre-M132-R2 behaviour */
#else
                int meaningful = 0;
                for (long p = 0; p < (long)w*hh; p++) if (alf[p] != 255) { meaningful = 1; break; }
                if (meaningful) tex->alpha = alf; else free(alf);
#endif
            }
            return 1;
        }
    }
    /* Rejected candidates may have freed pixels while retaining their metadata. */
    memset(tex, 0, sizeof *tex);
    return 0;
}

/* Sorts idx[0..n) back-to-front by dist[idx[i]] descending (farthest first),
 * for correct alpha-blended draw order (M135-R): a nearer translucent
 * surface must be drawn AFTER a farther one so it blends over it, not under
 * it. Deterministic tie-break: the smaller original index wins, so two
 * batches at equal distance always draw in the same relative order run to
 * run (no flicker from an unstable sort). GL-free and renderer-agnostic on
 * purpose -- it only touches plain index/float arrays, not N2Batch or any
 * GL type, so it can be driven directly from a synthetic test without
 * pulling in render.h's GL headers (see tools/car_material_test.c).
 * ponytail: O(n^2) insertion sort -- translucent batch counts per frame are
 * in the tens to low hundreds, not worth a heap/qsort comparator for; switch
 * to qsort with an (index,dist) pair struct if this ever profiles hot. */
static void n2_sort_back_to_front(int *idx, int n, const float *dist) {
    for (int i = 1; i < n; i++) {
        int cur = idx[i]; float cd = dist[cur];
        int j = i - 1;
        while (j >= 0 && (dist[idx[j]] < cd ||
               (dist[idx[j]] == cd && idx[j] > cur))) {
            idx[j+1] = idx[j]; j--;
        }
        idx[j+1] = cur;
    }
}

#endif /* NFSU2_H */
