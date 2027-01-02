/* GPS arrow mesh, route sampling and camera placement.
 * Geometry and material slots come from the player's InGameCommon.bun.
 * Camera placement and rendering are host choices.
 * Define GPS_MARKER_NO_GPU for geometry and route tests without a renderer.
 */
#ifndef OPENUG2_GPS_MARKER_H
#define OPENUG2_GPS_MARKER_H

#include "nfsu2.h"
#include "career_roads.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GPS_MARKER_BUNDLE        "GLOBAL/InGameCommon.bun"
#define GPS_MARKER_SOLID         "MARKER_GPS_AID"     /* [data] */
#define GPS_MARKER_AHEAD_M       8.0f /* camera-forward depth */
#define GPS_MARKER_HEIGHT_M      2.5f /* camera-up offset */
#define GPS_MARKER_PITCH_DEG      0.0f
#define GPS_MARKER_SCALE         1.0f /* source model scale */

/* Route guidance tuning: metres and seconds. */
/* Host choice: aim 40 metres ahead, independent of speed. */
#define GPS_LOOKAHEAD_M 40.0f
#define GPS_OFF_ROUTE_M 30.0f
#define GPS_RETRY_MOVE_M 30.0f

typedef struct {
    int segment;
    float fraction, solve_x, solve_y;
    float speed;   /* m/s */
    const CareerRoads *closures;   /* parts of the route on the far side of one are not where the car is; may be NULL */
} GpsRouteState;

typedef struct { float x, y, distance, remaining; int segment; } GpsRouteSample;

/* Project onto the remaining route, including deviation when driving backwards.
   Degenerate links are harmless; paths with invalid indices fail closed. */
static int gps_route_sample(GpsRouteState *s,const float *xy,int nn,const int *path,int count,
                            float x,float y,GpsRouteSample *out) {
    if (!s || !xy || !path || !out || count<2 || nn<1 ||
        !isfinite(x) || !isfinite(y) || !isfinite(s->speed)) return 0;
    for(int i=0;i<count;i++) {
        if(path[i]<0 || path[i]>=nn) return 0;
        size_t k=(size_t)path[i]*2;
        if(!isfinite(xy[k]) || !isfinite(xy[k+1])) return 0;
    }
    float best=1e30f,bt=0; int bi=s->segment,found=0;
    if(bi<0 || bi>=count-1) { bi=0; s->segment=0; s->fraction=0; }
    for(int i=0;i<count-1;i++) {
        size_t a=(size_t)path[i]*2,b=(size_t)path[i+1]*2;
        float dx=xy[b]-xy[a],dy=xy[b+1]-xy[a+1],len2=dx*dx+dy*dy;
        float t=len2>1e-8f?((x-xy[a])*dx+(y-xy[a+1])*dy)/len2:0;
        t=fmaxf(0,fminf(1,t));
        float ex=x-(xy[a]+t*dx),ey=y-(xy[a+1]+t*dy),d=ex*ex+ey*ey;
        if(i<s->segment) continue;
        if(i==s->segment && t<s->fraction) t=s->fraction;
        ex=x-(xy[a]+t*dx);ey=y-(xy[a+1]+t*dy);d=ex*ex+ey*ey;
        if(d<best && !career_roads_cross(s->closures,(float[2]){x,y},(float[2]){xy[a]+t*dx,xy[a+1]+t*dy})) {best=d;bi=i;bt=t;found=1;}
    }
    if(!found) return 0;
    s->segment=bi;s->fraction=bt;
    size_t a=(size_t)path[bi]*2,b=(size_t)path[bi+1]*2;
    float px=xy[a]+bt*(xy[b]-xy[a]),py=xy[a+1]+bt*(xy[b+1]-xy[a+1]);
    float left=GPS_LOOKAHEAD_M,remaining=0,tx=px,ty=py; int picked=0;
    for(int i=bi;i<count-1;i++) {
        size_t end=(size_t)path[i+1]*2; float dx=xy[end]-px,dy=xy[end+1]-py,len=sqrtf(dx*dx+dy*dy);
        remaining+=len;
        if(!picked) {
            int last=len>1e-6f && left<=len; float f=last?left/len:1,ax=px+dx*f,ay=py+dy*f;
            /* On the way round a closure, aim at the last place before the line there crosses it. */
            int behind=career_roads_cross(s->closures,(float[2]){x,y},(float[2]){ax,ay});
            if(!behind) {tx=ax;ty=ay;}
            picked=last || behind; left-=len;
        }
        px=xy[end];py=xy[end+1];
    }
    *out=(GpsRouteSample){tx,ty,sqrtf(best),remaining,bi}; return 1;
}

/* Only the MARKER_GPS_AID ranges, centred vertically. */
typedef struct {
    N2Scene  scene;
    float    bb_min[3], bb_max[3];   /* source bounds, before recentring */
    int      tris;
    uint32_t texkey;                 /* first range's diffuse key, 0 if none */
} GpsMarkerGeom;

static void gps_marker_geom_free(GpsMarkerGeom *g) {
    if (!g) return;
    n2_free_scene(&g->scene);
    memset(g, 0, sizeof *g);
}

/* The generic world loader substitutes its last resolved texture when no
   pack-key set is supplied. Recover this solid's exact range/slot bindings. */
static int gps_marker_bind_ranges(GpsMarkerGeom *g,const uint32_t *slots,int ns,
        const N2Sub *ranges,int nr) {
    if(!g || !slots || !ranges || !g->scene.meshes || nr!=g->scene.count || nr<=0 || ns<=0)return 0;
    uint32_t chain=0;
    for(int i=0;i<nr;i++) {
        if(ranges[i].mat>=(uint32_t)ns || !slots[ranges[i].mat] ||
           ranges[i].count!=(uint32_t)g->scene.meshes[i].nidx || ranges[i].start!=chain)return 0;
        if(ranges[i].count>UINT32_MAX-chain)return 0;
        chain+=ranges[i].count;
    }
    for(int i=0;i<nr;i++)g->scene.meshes[i].texkey=slots[ranges[i].mat];
    return 1;
}
typedef struct { GpsMarkerGeom *g; int matches,valid; } GpsMarkerBindings;
static int gps_marker_bind_chunk(const unsigned char *data,uint32_t tag,long beg,long end,void *context) {
    GpsMarkerBindings *b=context;
    if(tag!=0x80134010u)return (tag>>28)==8;
    char name[128];n2_mesh_name(data,beg,end,name,sizeof name);
    if(strcmp(name,GPS_MARKER_SOLID))return 0;
    b->matches++;uint32_t slots[64];N2Sub ranges[64];
    int ns=n2_mesh_texslots(data,beg,end,slots,64),nr=n2_mesh_submeshes(data,beg,end,ranges,64);
    b->valid=gps_marker_bind_ranges(b->g,slots,ns,ranges,nr);return 0;
}

typedef struct { long begin,end; int matches; } GpsMarkerChunk;
static int gps_marker_check_chunk(const unsigned char *data,uint32_t tag,long beg,long end,void *context) {
    GpsMarkerChunk *c=context;
    if(tag==0x80134010u) {
        /* Validate children before the shared name reader traverses them. */
        return 1;
    }
    (void)data; (void)beg; (void)end; (void)c;
    return (tag>>28)==8;
}
static int gps_marker_find_chunk(const unsigned char *data,uint32_t tag,long beg,long end,void *context) {
    GpsMarkerChunk *c=context;
    if(tag!=0x80134010u)return (tag>>28)==8;
    char name[128]; n2_mesh_name(data,beg,end,name,sizeof name);
    if(!strcmp(name,GPS_MARKER_SOLID)) { c->begin=beg-8; c->end=end; c->matches++; }
    return 0;
}

/* Extract the solid from the bundle bytes. Returns the triangle count, 0 when
   the solid is absent (scene left empty). */
static int gps_marker_geom_from_bundle(const unsigned char *data, long len, GpsMarkerGeom *g) {
    memset(g, 0, sizeof *g);
    GpsMarkerChunk chunk={0};
    if (!asset_chunks_walk(data,0,len,gps_marker_check_chunk,NULL) ||
        !asset_chunks_walk(data,0,len,gps_marker_find_chunk,&chunk) || chunk.matches!=1) return 0;
    N2Scene all;
    n2_load_scene(data+chunk.begin,chunk.end-chunk.begin,&all,NULL,0);
    for (int a = 0; a < 3; a++) { g->bb_min[a] = 1e30f; g->bb_max[a] = -1e30f; }
    for (int i = 0; i < all.count; i++) {
        N2Mesh *m = &all.meshes[i];
        if (strcmp(m->sname, GPS_MARKER_SOLID) || m->nidx < 3 || m->nverts < 3) continue;
        if (g->scene.count == g->scene.cap) {
            int cap = g->scene.cap ? g->scene.cap * 2 : 4;
            N2Mesh *grown = (N2Mesh *)realloc(g->scene.meshes, (size_t)cap * sizeof *grown);
            if (!grown) break;
            g->scene.meshes = grown; g->scene.cap = cap;
        }
        g->scene.meshes[g->scene.count++] = *m;   /* takes ownership of the buffers */
        memset(m, 0, sizeof *m);
    }
    n2_free_scene(&all);
    for (int i = 0; i < g->scene.count; i++) {
        const N2Mesh *m = &g->scene.meshes[i];
        if (!m->verts || !m->idx || m->nverts<3 || m->nidx<3 || m->nidx%3) goto invalid;
        for (size_t k=0;k<(size_t)m->nverts*5;k++) if (!isfinite(m->verts[k])) goto invalid;
        for (int k=0;k<m->nidx;k++) if (m->idx[k]>=m->nverts) goto invalid;
        if (!g->texkey) g->texkey = m->texkey;
        g->tris += m->nidx / 3;
        for (int k = 0; k < m->nidx; k++) {
            const float *p = m->verts + (size_t)m->idx[k] * 5;
            for (int a = 0; a < 3; a++) {
                if (p[a] < g->bb_min[a]) g->bb_min[a] = p[a];
                if (p[a] > g->bb_max[a]) g->bb_max[a] = p[a];
            }
        }
    }
    if (!g->tris) { gps_marker_geom_free(g); return 0; }
    GpsMarkerBindings bindings={g,0,0};
    if (!asset_chunks_walk(data,0,len,gps_marker_bind_chunk,&bindings)) goto invalid;
    if(bindings.matches!=1 || !bindings.valid){gps_marker_geom_free(g);return 0;}
    g->texkey=g->scene.meshes[0].texkey;
    /* Centre the model vertically for camera placement. */
    float center_y = 0.5f * (g->bb_min[1] + g->bb_max[1]);
    for (int i = 0; i < g->scene.count; i++) {
        N2Mesh *m = &g->scene.meshes[i];
        for (int k = 0; k < m->nverts; k++)
            m->verts[k * 5 + 1] -= center_y;
    }
    return g->tris;
invalid:
    gps_marker_geom_free(g); return 0;
}

/* Use the darker prelight range as core, the brighter one as rim.
   Reject absent or ambiguous source colours. */
static int gps_marker_core_range(const GpsMarkerGeom *g) {
    if(!g || g->scene.count!=2 || !g->scene.meshes)return -1;
    double light[2]={0};
    for(int i=0;i<2;i++) {
        const N2Mesh *m=g->scene.meshes+i;
        if(!m->vcol || !m->idx || m->nidx<=0 || m->nverts<=0)return -1;
        for(int j=0;j<m->nidx;j++) {
            int n=m->idx[j];if(n>=m->nverts)return -1;
            for(int a=0;a<3;a++)light[i]+=m->vcol[n*4+a];
        }
        light[i]/=m->nidx;
    }
    if(fabs(light[0]-light[1])<1e-6)return -1;
    return light[0]<light[1]?0:1;
}

/* Reads <dataroot>/GLOBAL/InGameCommon.bun. Returns the triangle count; 0 and
   a reason on stderr when the bundle or the solid is missing. *bundle (may be
   NULL) receives the bytes for texture decoding; the caller frees them. */
static int gps_marker_geom_load(const char *dataroot, GpsMarkerGeom *g,
                                unsigned char **bundle, long *bundle_len) {
    memset(g, 0, sizeof *g);
    if (bundle) *bundle = NULL;
    if (bundle_len) *bundle_len = 0;
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dataroot ? dataroot : ".", GPS_MARKER_BUNDLE);
    long len = 0;
    unsigned char *data = NULL;
    FILE *f = fopen(path, "rb");
    if (f) {
        if (!fseek(f,0,SEEK_END) && (len=ftell(f))>0 && len<=64L*1024*1024 &&
            !fseek(f,0,SEEK_SET)) {
            data=malloc((size_t)len);
            if (data && fread(data,1,(size_t)len,f)!=(size_t)len) { free(data); data=NULL; }
        }
        fclose(f);
    }
    if (!data) { fprintf(stderr, "gps_marker: cannot read %s\n", path); return 0; }
    int tris = gps_marker_geom_from_bundle(data, len, g);
    if (!tris) fprintf(stderr, "gps_marker: %s has no %s solid\n", path, GPS_MARKER_SOLID);
    if (bundle && tris) { *bundle = data; if (bundle_len) *bundle_len = len; }
    else free(data);
    return tris;
}

/* Camera-space offsets and model parameters. Positive pitch raises the authored tip;
   negative pitch lowers it. Pitch is about the marker's local right axis. */
typedef struct GpsMarkerPose { float ahead_m,height_m,pitch_deg,scale; } GpsMarkerPose;
static GpsMarkerPose gps_marker_defaults(void) {
    return (GpsMarkerPose){GPS_MARKER_AHEAD_M,GPS_MARKER_HEIGHT_M,GPS_MARKER_PITCH_DEG,GPS_MARKER_SCALE};
}

/* The additive rim must not hide the solid core. */
static int gps_marker_pass_depth_write(int halo) { return !halo; }

/* Column-major proper rotation, followed by uniform positive scale. At pitch0:
   model X=right, Y=up, Z=back, and the authored -Z tip leads [inferred]. */
static void gps_marker_model_configured(const GpsMarkerPose *cfg,const float pos[3],float yaw,float m[16]) {
    GpsMarkerPose d=gps_marker_defaults(); if (!cfg) cfg=&d;
    float c=cosf(yaw),s=sinf(yaw),k=cfg->scale;
    float p=cfg->pitch_deg*0.017453292519943295f,cp=cosf(p),sp=sinf(p);
    float out[16]={s*k,-c*k,0,0,
        -c*sp*k,-s*sp*k,cp*k,0,
        -c*cp*k,-s*cp*k,-sp*k,0,
        pos[0],pos[1],pos[2],1};
    memcpy(m,out,sizeof out);
}
/* Recover the camera frame from the symmetric perspective view-projection.
   Rows 0 and 1 are scaled right/up; row 3 is camera forward. */
static int gps_marker_camera_transform(const GpsMarkerPose *cfg,const float vp[16],
        float bearing,float model[16]) {
    GpsMarkerPose d=gps_marker_defaults(); if(!cfg)cfg=&d;
    if (!isfinite(bearing)) return 0;
    for (int i=0;i<16;i++) if (!isfinite(vp[i])) return 0;
    float axis[3][3],offset[3],pos[3];
    const int row[3]={0,1,3};
    for(int i=0;i<3;i++) {
        float len=0;for(int j=0;j<3;j++){axis[i][j]=vp[j*4+row[i]];len+=axis[i][j]*axis[i][j];}
        len=sqrtf(len);if(!isfinite(len)||len<1e-6f)return 0;
        for(int j=0;j<3;j++)axis[i][j]/=len;
        offset[i]=vp[12+row[i]]/len;
    }
    for(int j=0;j<3;j++)pos[j]=-offset[0]*axis[0][j]-offset[1]*axis[1][j]
        -offset[2]*axis[2][j]+cfg->height_m*axis[1][j]+cfg->ahead_m*axis[2][j];
    gps_marker_model_configured(cfg,pos,bearing,model);
    return 1;
}

#ifndef GPS_MARKER_NO_GPU
#include "render.h"
#include "hud.h"

/* Unlit textured vertex colours, shared by desktop and GLES. */
static const unsigned char gps_marker_vs[] =
    "attribute vec3 aPos;attribute vec2 aUV;attribute vec4 aColor;\n"
    "uniform mat4 uMVP;varying vec2 vUV;varying vec4 vColor;\n"
    "void main(){vUV=aUV;vColor=aColor;gl_Position=uMVP*vec4(aPos,1.0);gl_Position.z=0.02*gl_Position.z-0.98*gl_Position.w;}\n";
static const unsigned char gps_marker_fs[] =
    "uniform sampler2D uTex;uniform vec3 uColor;varying vec2 vUV;varying vec4 vColor;\n"
    "void main(){vec4 t=texture2D(uTex,vUV);\n"
    "gl_FragColor=vec4(clamp(t.rgb*vColor.rgb*uColor,0.0,1.0),t.a*vColor.a);}\n";

typedef struct GpsMarker {
    GpsMarkerGeom geom;
    GpuMesh *gpu;
    RhiTexture tex[2];
    int core;
    RProg material;
    RhiPipeline halo,solid;
} GpsMarker;

static void gps_marker_free(GpsMarker *m) {
    if(!m)return;
    free_scene_gpu(m->gpu,m->geom.scene.count);
    for(int i=0;i<2;i++)if(m->tex[i].id)rhi_texture_destroy(m->tex[i]);
    if(m->material.shader.id)rhi_shader_destroy(m->material.shader);
    gps_marker_geom_free(&m->geom);free(m);
}

static int gps_marker_upload(GpsMarker *m) {
    m->gpu=upload_scene(&m->geom.scene);
    static const char *const attributes[]={"aPos","aUV","aNor","aColor"};
    static const RhiParamLayout *const blocks[]={&ug2_params_layout};
    m->material.shader=render_shader_create("GPS marker",GLSL_VS_HEADER,gps_marker_vs,sizeof gps_marker_vs-1,
        GLSL_FS_HEADER,gps_marker_fs,sizeof gps_marker_fs-1,attributes,4,blocks,1);
    m->material.p=rhi_shader_params(m->material.shader,0);
    if(!m->gpu || !m->material.shader.id || !m->material.p){return 0;}
    /* Compress depth in the shader while retaining normal self-occlusion. */
    for(int halo=0;halo<2;halo++) {
        RhiPipelineDesc d;rhi_pipeline_desc_init(&d);
        d.shader=m->material.shader;
        d.vertex.attribs[0]=(RhiVertexAttrib){3,2,0,RHI_VERTEX_UNORM8X4};
        d.vertex.attribs[1]=(RhiVertexAttrib){0,0,0,RHI_VERTEX_FLOAT3};
        d.vertex.attribs[2]=(RhiVertexAttrib){1,0,12,RHI_VERTEX_FLOAT2};
        d.vertex.attribs[3]=(RhiVertexAttrib){2,1,0,RHI_VERTEX_FLOAT3};
        d.vertex.attrib_count=4;
        d.vertex.stride[0]=5*sizeof(float);d.vertex.stride[1]=3*sizeof(float);d.vertex.stride[2]=4;
        d.cull=RHI_CULL_NONE;d.depth_test=1;d.depth_write=gps_marker_pass_depth_write(halo);
        if(halo){d.blend=1;d.src_rgb=d.src_alpha=RHI_BLEND_SRC_ALPHA;d.dst_rgb=d.dst_alpha=RHI_BLEND_ONE;}
        if(halo)m->halo=rhi_pipeline_create(&d);else m->solid=rhi_pipeline_create(&d);
    }
    if(!m->solid.id || !m->halo.id){return 0;}
    return 1;
}
static GpsMarker *gps_marker_load(const char *dataroot) {
    GpsMarker *m=calloc(1,sizeof *m);if(!m)return NULL;
    unsigned char *data=NULL;long len=0;
    if(!gps_marker_geom_load(dataroot,&m->geom,&data,&len)){free(m);return NULL;}
    m->core=gps_marker_core_range(&m->geom);
    if(m->core<0){fprintf(stderr,"gps_marker: unsupported material ranges\n");free(data);gps_marker_free(m);return NULL;}
    N2Tpk tpk=n2_tpk_open(data,len);
    for(int i=0;i<2;i++) {
        N2Tex tex={0};
        if(n2_tpk_decode(data,len,tpk,m->geom.scene.meshes[i].texkey,&tex))m->tex[i]=upload_tex(&tex);
        free(tex.rgb);free(tex.alpha);free(tex.dxt);
    }
    free(tpk.blk);free(data);
    if(!m->tex[0].id || !m->tex[1].id){fprintf(stderr,"gps_marker: authored textures unavailable\n");gps_marker_free(m);return NULL;}
    if (!gps_marker_upload(m)) { gps_marker_free(m); return NULL; }
    return m;
}

/* Private parameters and an RHI snapshot preserve the world/HUD state. */
static int gps_marker_draw(GpsMarker *m,const float mvp[16],float bearing) {
    if(!m || !mvp)return 0;
    float model[16];
    if(!gps_marker_camera_transform(NULL,mvp,bearing,model))return 0;
    RhiStateSnapshot saved;rhi_cmd_save_state(&saved);
    /* The vertex shader maps the marker into the nearest 2% of depth.
       This preserves the world depth and uses the existing RHI on desktop/GLES. */
    UG2Params *p=m->material.p;
    mat_mul(mvp,model,p->uMVP);ug2_copy(p->uModel,model,16);p->uTex=0;
    /* Draw the opaque core before the additive rim. */
    ug2_vec3(p->uColor,1.0f,1.0f,1.0f);
    rhi_cmd_bind_pipeline(m->solid);rhi_cmd_bind_texture(0,m->tex[m->core]);
    render_draw_gpumesh(m->gpu+m->core);
    ug2_vec3(p->uColor,1.0f,1.0f,1.0f);
    rhi_cmd_bind_pipeline(m->halo);rhi_cmd_bind_texture(0,m->tex[1-m->core]);
    render_draw_gpumesh(m->gpu+1-m->core);
    rhi_cmd_restore_state(&saved);
    return 1;
}

/* Load only when first shown. Missing art retains the HUD's existing arrow. */
static void gps_marker_hud(GpsMarker **marker,int *tried,const char *root,
        const float mvp[16],int show,HudState *s) {
    if (!show || !s->nav_active || s->racing) return;
    if (!*tried) { *tried=1; *marker=gps_marker_load(root); }
    if (!*marker) return;
    s->nav_marker_3d=gps_marker_draw(*marker,mvp,s->nav_bearing);
}

typedef struct {
    GpsMarker **marker;
    int *tried;
    const char *root;
    const float *mvp;
    int show;
} GpsHudContext;
static void gps_hud_frame_prepare(void *user, HudState *state) {
    GpsHudContext *c = user;
    gps_marker_hud(c->marker, c->tried, c->root, c->mvp, c->show, state);
}

#endif /* GPS_MARKER_NO_GPU */

#endif /* OPENUG2_GPS_MARKER_H */
