/* M135 RED/GREEN regression: authored car material routing and complete
 * detail-tier LOD selection. Builds synthetic 0x80134010 objects byte-for-
 * byte in memory (no real game assets) and drives them through the actual
 * production parser (n2_load_car / n2_walk_car / n2_car_dedupe_lod), exactly
 * as the real GEOMETRY.BIN loader does. GL-free: links only nfsu2.h.
 *
 *   make car-material-test
 */
#include <stdio.h>
#include <string.h>
#include "../src/car_mod.h"

static int PASS = 0, FAIL = 0;
static void chk(const char *what, int ok) {
    printf("    %-64s %s\n", what, ok ? "PASS" : "FAIL");
    ok ? PASS++ : FAIL++;
}

/* ---- tiny byte-buffer builder --------------------------------------- */
#define MAXBUF (1 << 16)
typedef struct { unsigned char b[MAXBUF]; long n; } Buf;
static void bu32(Buf *o, uint32_t v) { memcpy(o->b + o->n, &v, 4); o->n += 4; }
static void bf32(Buf *o, float v)    { memcpy(o->b + o->n, &v, 4); o->n += 4; }
static void bbytes(Buf *o, const void *p, long n) { memcpy(o->b + o->n, p, n); o->n += n; }
static void bstr(Buf *o, const char *s) { bbytes(o, s, (long)strlen(s)); }
static void bfill11(Buf *o, int n) { for (int i = 0; i < n; i++) o->b[o->n++] = 0x11; }

static void chunk(Buf *o, uint32_t magic, const Buf *payload);
static void physics_attr_test(void) {
    unsigned char d[N2_GLOBAL_CAR_STRIDE]={0};
    const char *path="CARS\\TESTCAR\\GEOMETRY.BIN";
    memcpy(d,"TESTCAR",8);memcpy(d+0x40,path,strlen(path));
    float f;int gears=5;
#define PAF(off,val) do{f=(val);memcpy(d+(off),&f,4);}while(0)
    PAF(0x220,1.25f);PAF(0x300,800);PAF(0x304,6500);PAF(0x308,7000);
    PAF(0x224,4);PAF(0x228,2);PAF(0x22c,1.5f);
    PAF(0x230,1.25f*(4+2.25f)/12);PAF(0x244,1.25f*(16+2.25f)/12);
    PAF(0x258,1.25f*20/12);
    for(uint32_t k=0;k<4;k++) {
        int w=0x120+0x30*k;
        PAF(w,k<2?1.2f:-1.3f);PAF(w+4,k%2?-.8f:.8f);
        PAF(w+0x10,k<2?.3f:.32f);PAF(w+0x14,k<2?.2f:.24f);
        memcpy(d+w+0x18,&k,4);
    }
    for(int i=0;i<9;i++)PAF(0x310+i*4,.12f+i*.01f);
    PAF(0x380,1.15f);PAF(0x2d0,1.0f);
    const int gb[4]={0x2c0,0x460,0x4a0,0x4e0};
    const int gain[4]={0x530,0x570,0x5b0,0x5f0};
    for(int level=0;level<4;level++) {
        PAF(gb[level]+8,4.1f-level*.1f);PAF(gb[level]+0x20,-3.1f);
        memcpy(d+gb[level]+0x18,&gears,4);
        for(int i=0;i<5;i++)PAF(gb[level]+0x28+i*4,3.2f/(i+1));
        for(int i=0;i<9;i++)PAF(gain[level]+i*4,level*.01f*(i+1));
    }
#undef PAF
    Buf table={0},nested={0},root={0};
    bfill11(&table,8);bbytes(&table,d,sizeof d);
    chunk(&nested,0x00034600u,&table);chunk(&root,0x80000001u,&nested);
    N2PhysicsAttr a;N2CarShapeAttr shape;N2WheelAttr wheel;
    chk("nested GLOBALB car table decodes stock powertrain",
        n2_global_physics_attr(root.b,root.n,"TESTCAR",&a));
    chk("mass, rpm, drivetrain and steering preserve source values",
        fabsf(a.mass_tonnes-1.25f)<1e-6f&&fabsf(a.idle_rpm-800)<1e-6f&&
        fabsf(a.limiter_rpm-7000)<1e-6f&&fabsf(a.rear_drive-1)<1e-6f&&
        fabsf(a.steer_ratio-1.15f)<1e-6f);
    chk("all source torque and transmission upgrade levels decode",
        fabsf(a.torque[8]-.20f)<1e-6f&&a.gearbox[3].gear_count==5&&
        fabsf(a.gearbox[0].forward[0]-3.2f)<1e-6f&&
        fabsf(a.gearbox[3].final_drive-3.8f)<1e-6f&&
        fabsf(a.torque_gain[3][8]-.27f)<1e-6f);
    /* Synthetic secondary samples: a zero upgrade state must still include
       every stock knot. Unrelated upgrade curves must remain untouched. */
    Buf stock=root;
    for(int i=0;i<9;i++) {
        float secondary=(i+1)*.125f;
        memcpy(root.b+24+0x334+4*i,&secondary,4);
    }
    chk("stock secondary engine curve decodes without upgrades",
        n2_global_physics_attr(root.b,root.n,"TESTCAR",&a));
    int complete=1;
    for(int i=0;i<9;i++) {
        float expected=(.12f+i*.01f)+(i+1)*.125f;
        if(a.torque[i]!=expected)complete=0;
    }
    chk("all nine engine knots include the secondary contribution",complete);
    chk("stock composition leaves power-upgrade samples intact",
        fabsf(a.torque_gain[3][8]-.27f)<1e-6f);
    const float invalid_secondary[]={NAN,INFINITY,-INFINITY,-.125f,6};
    int rejects=1;
    for(unsigned i=0;i<sizeof invalid_secondary/sizeof invalid_secondary[0];i++) {
        memcpy(root.b+24+0x334,&invalid_secondary[i],4);
        if(n2_global_physics_attr(root.b,root.n,"TESTCAR",&a))rejects=0;
    }
    chk("invalid secondary engine samples are rejected",rejects);
    root=stock;
    chk("all wheel dimensions and inertia retain source values and offset",
        n2_global_car_shape(root.b,root.n,"TESTCAR",&shape)&&shape.record_offset==24&&
        shape.body[0]==4&&shape.body[1]==2&&shape.body[2]==1.5f&&
        fabsf(shape.inertia[2]-1.25f*20/12)<1e-6f&&
        shape.wheel[0].radius==.3f&&shape.wheel[3].radius==.32f&&
        shape.wheel[0].width==.2f&&shape.wheel[3].width==.24f&&
        shape.wheel[1].y==-.8f&&shape.wheel[2].x==-1.3f);
    chk("legacy axle reader retains its accepted profile",
        n2_global_wheel_attr(root.b,root.n,"TESTCAR",&wheel)&&
        wheel.front_axle==1.2f&&wheel.rear_axle==-1.3f&&wheel.front_track==1.6f);
    Buf valid=root,decoy={0};bstr(&decoy,path);bu32(&decoy,0);
    chunk(&root,42,&decoy);
    chk("matching path in an unrelated leaf cannot override the table",
        n2_global_car_record(root.b,root.n,"TESTCAR")==24);
    chk("a raw path blob is not a GLOBALB car table",
        n2_global_car_record(d,sizeof d,"TESTCAR")==-1);
    root=valid;chunk(&root,0x00034600u,&table);
    chk("duplicate car tables are rejected",n2_global_car_record(root.b,root.n,"TESTCAR")==-1);
    bbytes(&table,d,sizeof d);root.n=0;chunk(&root,0x00034600u,&table);
    chk("duplicate records in one table are rejected",
        n2_global_car_record(root.b,root.n,"TESTCAR")==-1);
    root=valid;root.b[16]=0;
    chk("invalid table filler is rejected",n2_global_car_record(root.b,root.n,"TESTCAR")==-1);
    table.n=8+sizeof d;bu32(&table,0);root.n=0;chunk(&root,0x00034600u,&table);
    chk("partial trailing record is rejected",n2_global_car_record(root.b,root.n,"TESTCAR")==-1);
    int truncated=1;
    for(long len=0;len<valid.n;len++)
        if(n2_global_car_record(valid.b,len,"TESTCAR")>=0)truncated=0;
    chk("every truncated prefix is rejected",truncated);
    root=valid;memset(root.b+24,'A',32);
    chk("unterminated record name is rejected",n2_global_car_record(root.b,root.n,"TESTCAR")==-1);
    root=valid;root.b[24+0x40]='X';
    chk("record name/path mismatch is rejected",n2_global_car_record(root.b,root.n,"TESTCAR")==-1);
    root=valid;f=NAN;memcpy(root.b+24+0x130,&f,4);
    N2CarShapeAttr previous=shape;
    chk("nonfinite wheel data fails without publishing partial output",
        !n2_global_car_shape(root.b,root.n,"TESTCAR",&shape)&&!memcmp(&shape,&previous,sizeof shape));
    root=valid;root.b[24+0x138]=3;
    chk("wrong wheel index is rejected",!n2_global_car_shape(root.b,root.n,"TESTCAR",&shape));
    root=valid;f=4.2f;memcpy(root.b+24+0x120,&f,4);
    chk("axle outside body proportions is rejected",
        n2_global_car_shape(root.b,root.n,"TESTCAR",&shape)&&
        shape.wheel[0].x==4.2f&&!n2_global_wheel_attr(root.b,root.n,"TESTCAR",&wheel));
    memcpy(root.b+24+0x150,&f,4); /* mirrored front wheel */
    f=9.4f;memcpy(root.b+24+0x224,&f,4);
    chk("long traffic vehicle accepts its authored axle",
        n2_global_wheel_attr(root.b,root.n,"TESTCAR",&wheel)&&wheel.front_axle==4.2f);
    f=4.1f;memcpy(root.b+24+0x150,&f,4);
    chk("mismatched axle pair is rejected",!n2_global_wheel_attr(root.b,root.n,"TESTCAR",&wheel));
}

/* Optional local-data check: ./build/car_material_test ../GLOBAL/GLOBALB.BUN.
 * Assets remain external; every discovered record is checked, including traffic
 * and records without installed geometry. Failure contributes to the exit code. */
static void real_car_table_test(const char *file) {
    long len=0;unsigned char *d=n2_read_file(file,&len);N2GlobalCarTable table;
    int valid=d&&n2_global_car_table(d,len,&table);
    chk("local GLOBALB contains one structurally valid car table",valid);
    if(!valid){free(d);return;}
    int count=0;
    for(long at=table.beg;at<table.end;at+=N2_GLOBAL_CAR_STRIDE) {
        char name[33];memcpy(name,d+at,32);name[32]=0;
        N2CarShapeAttr a;N2PhysicsAttr p;N2WheelAttr w;
        int ok=n2_global_car_shape(d,len,name,&a)&&a.record_offset==at&&
               n2_global_physics_attr(d,len,name,&p)&&p.mass_tonnes==a.mass_tonnes&&
               n2_global_wheel_attr(d,len,name,&w)&&w.front_axle==a.wheel[0].x&&
               w.rear_axle==a.wheel[2].x;
        if(ok) {
            for(int k=0;k<3;k++) {
                float b=a.body[(k+1)%3],c=a.body[(k+2)%3];
                float expected=a.mass_tonnes*(b*b+c*c)/12;
                if(fabsf(a.inertia[k]-expected)>expected*1e-5f)ok=0;
            }
            for(int k=0;k<4;k+=2)
                if(a.wheel[k].x!=a.wheel[k+1].x || a.wheel[k].y!=-a.wheel[k+1].y)ok=0;
        }
        char what[100];snprintf(what,sizeof what,"source %s: offset, mass, inertia and wheel mirrors",name);
        chk(what,ok);count++;
    }
    printf("  local GLOBALB records checked: %d\n",count);free(d);
}

/* Wrap `payload` (already-built bytes) as one chunk: magic, size, payload. */
static void chunk(Buf *o, uint32_t magic, const Buf *payload) {
    bu32(o, magic); bu32(o, (uint32_t)payload->n); bbytes(o, payload->b, payload->n);
}

/* 0x134011: name leaf. n2_car_category/n2_car_name_key/n2_car_is_variant all
 * scan the raw leaf bytes for an uppercase A-Z run of length >= 5; no filler
 * skip is applied to the name scan itself, so a plain ASCII name is enough. */
static void leaf_name(Buf *o, const char *name) {
    Buf p; p.n = 0; bstr(&p, name); bu32(&p, 0);   /* pad so length checks are lenient */
    chunk(o, 0x00134011u, &p);
}

/* 0x134012 / 0x134013: flat 8-byte positional entries (first u32 kept). */
static void leaf_slots(Buf *o, uint32_t magic, const uint32_t *vals, int n) {
    Buf p; p.n = 0;
    for (int i = 0; i < n; i++) { bu32(&p, vals[i]); bu32(&p, 0); }
    chunk(o, magic, &p);
}

/* 0x134B01: car vertex buffer, stride 36 (pos f32[3]@0, normal f32[3]@12,
 * colour u32@24, uv f32[2]@28), single-0x11-byte filler prefix. */
static void leaf_verts(Buf *o, const float (*pos)[3], int n) {
    Buf p; p.n = 0;
    bfill11(&p, 3);   /* odd count: proves the skip is single-byte, not paired */
    for (int i = 0; i < n; i++) {
        bf32(&p, pos[i][0]); bf32(&p, pos[i][1]); bf32(&p, pos[i][2]);
        bf32(&p, 0); bf32(&p, 0); bf32(&p, 1);      /* normal */
        bu32(&p, 0xffffffffu);                       /* colour */
        bf32(&p, 0); bf32(&p, 0);                     /* uv */
    }
    chunk(o, 0x00134B01u, &p);
}

/* Track/world vertex buffer, stride 24: pos f32[3]@0, prelight RGBA@12,
 * uv f32[2]@16. This is the production layout n2_walk_meshes passes to
 * n2_add_pair; car fixtures above deliberately use their separate 36B layout. */
static void leaf_world_verts(Buf *o, const float (*pos)[3], int n) {
    Buf p; p.n = 0;
    bfill11(&p, 4);
    for (int i = 0; i < n; i++) {
        bf32(&p, pos[i][0]); bf32(&p, pos[i][1]); bf32(&p, pos[i][2]);
        bu32(&p, 0xffffffffu);
        bf32(&p, 0); bf32(&p, 0);
    }
    chunk(o, 0x00134B01u, &p);
}

/* 0x134B03: u16 triangle index buffer, PAIRED 0x1111 filler prefix. */
static void leaf_idx(Buf *o, const uint16_t *idx, int n) {
    Buf p; p.n = 0;
    bu32(&p, 0x11111111u);   /* two paired 0x1111 words: proves paired-skip */
    for (int i = 0; i < n; i++) { p.b[p.n++] = (unsigned char)(idx[i] & 0xff);
                                  p.b[p.n++] = (unsigned char)(idx[i] >> 8); }
    chunk(o, 0x00134B03u, &p);
}

typedef struct { uint32_t count, mat, matid, start; } SubSpec;

/* 0x134B02: 60-byte submesh records, PAIRED 0x1111 filler prefix. Only the
 * fields the parser actually reads (+12 count, +28 mat, +32 matid, +52
 * start) carry meaningful values; the rest is zero, matching real records'
 * unused bbox/reserved bytes for these synthetic fixtures. */
static void leaf_submeshes(Buf *o, const SubSpec *sub, int n) {
    Buf p; p.n = 0;
    bu32(&p, 0x11111111u);
    for (int i = 0; i < n; i++) {
        long base = p.n;
        for (int z = 0; z < 15; z++) bu32(&p, 0);   /* 60 zero bytes, patched below */
        memcpy(p.b + base + 12, &sub[i].count, 4);
        memcpy(p.b + base + 28, &sub[i].mat,   4);
        memcpy(p.b + base + 32, &sub[i].matid, 4);
        memcpy(p.b + base + 52, &sub[i].start, 4);
    }
    chunk(o, 0x00134B02u, &p);
}

/* One complete 0x80134010 object: name + optional texslots/matslots/submesh
 * table + one vertex/index pair. `tris` triangles, 3 indices each, all
 * referencing vertices 0..nverts-1. */
static void object(Buf *o, const char *name,
                   const uint32_t *texslots, int ntex,
                   const uint32_t *matslots, int nmat,
                   const SubSpec *sub, int nsub,
                   const float (*pos)[3], int nverts,
                   const uint16_t *idx, int nidx) {
    Buf p; p.n = 0;
    leaf_name(&p, name);
    if (texslots) leaf_slots(&p, 0x00134012u, texslots, ntex);
    if (matslots) leaf_slots(&p, 0x00134013u, matslots, nmat);
    if (sub) leaf_submeshes(&p, sub, nsub);
    leaf_verts(&p, pos, nverts);
    leaf_idx(&p, idx, nidx);
    chunk(o, 0x80134010u, &p);
}

static const char *catname(int c) {
    switch (c) {
    case N2_CAR_BODY: return "BODY"; case N2_CAR_GLASS: return "GLASS";
    case N2_CAR_LIGHT: return "LIGHT"; case N2_CAR_TIRE: return "TIRE";
    case N2_CAR_MISC: return "MISC"; case N2_CAR_BRAKELIGHT: return "BRAKELIGHT";
    case N2_CAR_MECH: return "MECH"; default: return "?";
    }
}
static long total_nidx(const N2Scene *s) {
    long t = 0; for (int i = 0; i < s->count; i++) t += s->meshes[i].nidx; return t;
}
static int find_by_cat(const N2Scene *s, int cat) {
    for (int i = 0; i < s->count; i++) if (s->meshes[i].cat == cat) return i;
    return -1;
}
static int count_by_cat(const N2Scene *s, int cat) {
    int n = 0; for (int i = 0; i < s->count; i++) if (s->meshes[i].cat == cat) n++;
    return n;
}

static int category_for_name(const char *name) {
    Buf p; p.n = 0;
    leaf_name(&p, name);
    return n2_mesh_category(p.b, 0, p.n);
}
static int car_category_for_name(const char *name) {
    Buf p; p.n = 0;
    leaf_name(&p, name);
    return n2_car_category(p.b, 0, p.n);
}

static void car_mount_test(void) {
    printf("\n  Source-part mounts survive material splitting\n");
    const char *names[] = {"TESTCAR_KIT00_FRONT_WHEEL_A", "TESTCAR_KIT00_FRONT_BRAKE_A",
                          "TESTCAR_KIT00_REAR_BRAKE_A", "TESTCAR_KIT00_BRAKELIGHT_A",
                          "IMPREZAWRX_KIT00_FRONT_WHEE", "TESTCAR_BASE_A",
                          "IMPREZAWRX_KIT00_FRONT_BRAK", "TESTCAR_KIT00_FRONT_BRAKELIGHT_A"};
    int mounts[] = {N2_MOUNT_WHEEL, N2_MOUNT_FRONT_BRAKE, N2_MOUNT_REAR_BRAKE,
                    N2_MOUNT_BODY, N2_MOUNT_WHEEL, N2_MOUNT_BODY,
                    N2_MOUNT_FRONT_BRAKE, N2_MOUNT_BODY};
    for (unsigned k=0;k<sizeof mounts/sizeof mounts[0];k++) {
        Buf f; f.n=0;
        float pos[6][3]={{-.3f,0,-.3f},{.3f,0,-.3f},{0,.2f,.3f},
                         {-.2f,0,-.2f},{.2f,0,-.2f},{0,.2f,.2f}};
        uint16_t idx[]={0,1,2,3,4,5};
        uint32_t tex[]={0xabcdef01u,0xabcdef02u};
        uint32_t mat[]={0x11223344u,N2_MAT_INTERIOR};
        SubSpec sub[]={{3,0,0,0},{3,1,1,3}};
        object(&f,names[k],tex,2,mat,2,sub,2,pos,6,idx,6);
        N2Scene sc; n2_load_car(f.b,f.n,&sc,tex,2,NULL);
        chk("both material slices and their triangles survive",sc.count==2 && total_nidx(&sc)==6);
        chk(names[k],sc.count==2 && sc.meshes[0].car_mount==mounts[k] &&
                     sc.meshes[1].car_mount==mounts[k]);
        chk("interior material does not change attachment",count_by_cat(&sc,N2_CAR_INTERIOR)==1);
        int wheel = n2_car_prepare_wheels(&sc);
        chk("preparation preserves all source triangles",total_nidx(&sc)==6);
        if (mounts[k]==N2_MOUNT_WHEEL && sc.count==2) {
            chk("stock tier includes both materials",wheel>=0 &&
                sc.meshes[0].tierid==sc.meshes[wheel].tierid &&
                sc.meshes[1].tierid==sc.meshes[wheel].tierid);
            chk("all slices receive the same wheel transform",
                !memcmp(sc.meshes[0].verts,sc.meshes[1].verts,6*5*sizeof(float)) &&
                fabsf(sc.meshes[0].verts[0]-.3f)<1e-6f &&
                fabsf(sc.meshes[0].verts[1]-.1f)<1e-6f);
            chk("rotation preserves winding indices and distinct texture slots",
                !memcmp(sc.meshes[0].idx,idx,3*sizeof(uint16_t)) &&
                !memcmp(sc.meshes[1].idx,idx+3,3*sizeof(uint16_t)) &&
                sc.meshes[0].texkey==tex[0] && sc.meshes[1].texkey==tex[1]);
        } else chk("body and brake geometry is not wheel-oriented",wheel==-1 &&
            sc.meshes[0].verts[0]==pos[0][0] && sc.meshes[0].verts[1]==pos[0][1]);
        n2_free_scene(&sc);
        n2_load_car(f.b,f.n,&sc,tex+1,1,NULL);
        int brake=mounts[k]==N2_MOUNT_FRONT_BRAKE || mounts[k]==N2_MOUNT_REAR_BRAKE;
        chk("only brake mounts retain a shared texture absent from the car pack",
            sc.count==2 && sc.meshes[0].texkey==(brake?tex[0]:0) &&
            sc.meshes[1].texkey==tex[1]);
        n2_free_scene(&sc);
    }
    for(int invalid=0;invalid<2;invalid++) {
        Buf f;f.n=0;float pos[3][3]={{0,0,0},{1,0,0},{0,0,1}};
        uint16_t idx[]={0,1,2};uint32_t tex[]={0xabcdef01u},mat[]={0x11223344u};
        SubSpec sub[]={{3,invalid?9:0,0,0}};
        object(&f,"TESTCAR_KIT00_FRONT_BRAKE_A",tex,1,mat,1,sub,1,pos,3,idx,3);
        N2Scene sc;n2_load_car(f.b,f.n,&sc,NULL,0,NULL);
        chk(invalid?"invalid brake slot remains unresolved":"single brake range retains its shared texture key",
            sc.count==1 && sc.meshes[0].texkey==(invalid?0:tex[0]));
        n2_free_scene(&sc);
    }
}

static void textureless_car_color_test(void) {
    Buf f={0};
    float pos[3][3]={{0,0,0},{1,0,0},{0,1,0}};
    uint16_t idx[]={0,1,2};
    object(&f,"TRAFFIC_BODY_A",NULL,0,NULL,0,NULL,0,pos,3,idx,3);
    N2Leaf leaf[2];int count=0;
    n2_find_leaves(f.b,0,f.n,0x00134B01u,leaf,&count,2);
    chk("traffic fixture has one vertex stream",count==1);
    if(count!=1)return;
    int pad=n2_skip_filler(f.b+leaf[0].off,(int)leaf[0].size);
    for(int i=0;i<3;i++) {
        uint32_t color=0xff112233u;
        memcpy(f.b+leaf[0].off+pad+i*36+24,&color,4);
    }
    N2Scene plain={0},colored={0};
    n2_load_car(f.b,f.n,&plain,NULL,0,NULL);
    n2_load_car_colored(f.b,f.n,&colored,NULL,0,NULL,1);
    chk("detailed-car path leaves vertex prelight unused",
        plain.count==1 && plain.meshes[0].vcol==NULL);
    chk("textureless-car path keeps authored RGB",
        colored.count==1 && colored.meshes[0].vcol &&
        colored.meshes[0].vcol[0]==0x11 && colored.meshes[0].vcol[1]==0x22 &&
        colored.meshes[0].vcol[2]==0x33 && colored.meshes[0].vcol[3]==0xff);
    n2_free_scene(&plain);n2_free_scene(&colored);
}
static void roof_alternative_test(void) {
    Buf f={0};
    float pos[3][3]={{0,0,0},{1,0,0},{0,1,0}};
    uint16_t idx[]={0,1,2};
    object(&f,"TEST_KIT00_FULLROOF_A",NULL,0,NULL,0,NULL,0,pos,3,idx,3);
    N2Scene s={0};
    n2_load_car(f.b,f.n,&s,NULL,0,NULL);
    chk("lone full roof remains available",s.count==1);
    n2_free_scene(&s);
    object(&f,"TEST_KIT00_ROOF_A",NULL,0,NULL,0,NULL,0,pos,3,idx,3);
    n2_load_car(f.b,f.n,&s,NULL,0,NULL);
    chk("sunroof assembly replaces overlapping full roof",s.count==1);
    n2_free_scene(&s);
}
static void fleet_name_and_traffic_glass_test(void) {
    Buf f={0},p={0},name={0};
    float pos[3][3]={{0,0,0},{1,0,0},{0,1,0}};
    uint16_t idx[]={0,1,2};
    bstr(&name,"AP7XC");bu32(&name,0);
    bstr(&name,"G35_KITW03_BODY_A");bu32(&name,0);
    chunk(&p,0x00134011u,&name);
    leaf_verts(&p,pos,3);leaf_idx(&p,idx,3);
    chunk(&f,0x80134010u,&p);
    char parsed[64];n2_car_mesh_name(f.b,8,f.n,parsed);
    chk("prefixed metadata token does not hide a wide-body part name",
        strcmp(parsed,"G35_KITW03_BODY_A")==0);
    N2Scene s={0};n2_load_car(f.b,f.n,&s,NULL,0,NULL);
    chk("unselected wide-body geometry is filtered from the stock car",s.count==0);
    n2_free_scene(&s);

    f.n=0;
    uint32_t mat[]={N2_MAT_TRAFFICWINDOWS};
    SubSpec sub[]={{3,0,0,0}};
    object(&f,"BUS_BODY_A",NULL,0,mat,1,sub,1,pos,3,idx,3);
    n2_load_car_colored(f.b,f.n,&s,NULL,0,NULL,1);
    chk("authored TRAFFICWINDOWS material routes to the glass pass",
        s.count==1 && s.meshes[0].cat==N2_CAR_GLASS);
    chk("opaque window mask uses dark trim instead of body paint",
        n2_car_dark_trim(N2_MAT_WINDOWMASK) &&
        !n2_car_dark_trim(N2_MAT_TRAFFICWINDOWS));
    chk("literal INTERIOR material does not take exterior paint",
        n2_mat_class(N2_MAT_INTERIOR_NAMED,N2_CAR_BODY)==N2_CAR_INTERIOR);
    n2_free_scene(&s);
}

/* M136 RED/GREEN regression: SKY is a narrow authored family and the shipped
 * dome is a two-material object (dome + alpha cap), not one last-slot mesh. */
static void sky_material_routing_test(void) {
    printf("\n  SKY authored family and two-range material routing\n");
    chk("exact SKYDOME is sky", category_for_name("SKYDOME") == N2_SKY);
    chk("SKY_ family is sky", category_for_name("SKY_NIGHT_TEST") == N2_SKY);
    chk("building containing SKYDOME is ordinary",
        category_for_name("XB_SKYDOMEB_1A_LL_00") == N2_OTHER);
    chk("factory skylight is ordinary",
        category_for_name("XB_FACTORYSKYLIGHTA_1A_00") == N2_OTHER);

    Buf object_payload; object_payload.n = 0;
    leaf_name(&object_payload, "SKYDOME");
    const uint32_t slots[2] = {0x5fb8bcd1u, 0x2414a01eu}; /* cap, dome */
    leaf_slots(&object_payload, 0x00134012u, slots, 2);
    const SubSpec sub[2] = {
        {288, 1, 0,   0}, /* 96 dome triangles */
        {144, 0, 0, 288}, /* 48 cap triangles */
    };
    leaf_submeshes(&object_payload, sub, 2);
    const float pos[3][3] = {{0,0,0},{1,0,0},{0,1,0}};
    uint16_t idx[432];
    for (int i = 0; i < 432; i++) idx[i] = (uint16_t)(i % 3);
    leaf_world_verts(&object_payload, pos, 3);
    leaf_idx(&object_payload, idx, 432);

    Buf file; file.n = 0;
    chunk(&file, 0x80134010u, &object_payload);
    N2Scene scene; memset(&scene, 0, sizeof scene);
    /* The real SKY keys live in shared LOC4, not the region-local TPK key
       inventory passed to the mesh walker. Preserve the authored slots now;
       world_bind_textures resolves them later. */
    n2_walk_meshes(file.b, 0, file.n, &scene, NULL, 0);
    chk("SKYDOME emits dome and cap ranges", scene.count == 2);
    chk("SKYDOME preserves all 432 indices", total_nidx(&scene) == 432);
    chk("dome range selects shipped dome slot",
        scene.count == 2 && scene.meshes[0].texkey == 0x2414a01eu &&
        scene.meshes[0].nidx == 288);
    chk("cap range selects shipped cap slot",
        scene.count == 2 && scene.meshes[1].texkey == 0x5fb8bcd1u &&
        scene.meshes[1].nidx == 144);
    for (int i = 0; i < scene.count; i++) {
        free(scene.meshes[i].verts); free(scene.meshes[i].idx); free(scene.meshes[i].vcol);
    }
    free(scene.meshes);

    chk("night profile parses", n2_sky_profile_parse("night") == N2_SKY_NIGHT);
    chk("invalid sky profile is rejected", n2_sky_profile_parse("noon") < 0);
    chk("night remap selects shipped dome key",
        n2_sky_remap_key(N2_SKY_NIGHT, 0x2414a01eu) == 0x8a9a05cfu);
    chk("night remap selects shipped cap key",
        n2_sky_remap_key(N2_SKY_NIGHT, 0x5fb8bcd1u) == 0xb0eb9302u);
    chk("unknown sky key is unchanged",
        n2_sky_remap_key(N2_SKY_NIGHT, 0x12345678u) == 0x12345678u);
}

/* Hand-built N2Mesh for n2_car_dedupe_lod fixtures (Fixture G): the function
 * only reads tierid/namekey/nverts/verts/nidx, so this drives it directly
 * without going through the chunk parser at all. X varies per call (drives
 * n2_bbox_overlap), Y/Z fixed 0..1 so only X controls overlap ratio. */
static N2Mesh mk_lod_mesh(uint32_t tierid, uint32_t namekey, float x0, float x1, int nidx) {
    N2Mesh m; memset(&m, 0, sizeof m);
    m.tierid = tierid; m.namekey = namekey; m.nidx = nidx; m.nverts = 2;
    m.verts = (float *)malloc(2 * 5 * sizeof(float));
    float v0[5] = {x0, 0, 0, 0, 0}, v1[5] = {x1, 1, 1, 0, 0};
    memcpy(m.verts, v0, sizeof v0); memcpy(m.verts + 5, v1, sizeof v1);
    return m;
}
static void free_lod_scene(N2Scene *s) {
    for (int i = 0; i < s->count; i++) { free(s->meshes[i].verts); free(s->meshes[i].idx); free(s->meshes[i].vcol); }
    free(s->meshes);
}
static int has_tierid(const N2Scene *s, uint32_t tierid) {
    for (int i = 0; i < s->count; i++) if (s->meshes[i].tierid == tierid) return 1;
    return 0;
}

/* Regression for the world-side bug M135 accidentally exposed. A multi-slot
 * building object has an exact 0x134B02 partition, but the old production
 * walker only honoured that linkage for ROAD/TERRAIN. OTHER therefore became
 * one mesh wearing the last slot (often glass/railing), spreading its draw
 * mode over the opaque walls. These fixtures drive n2_walk_meshes itself. */
static void world_material_routing_test(void) {
    printf("\n  W world multi-material routing stays on its exact submesh\n");
    Buf object_payload; object_payload.n = 0;
    leaf_name(&object_payload, "XB_TEST_MULTIMATERIAL_1A_00");
    uint32_t slots[2] = {0x11111101u, 0x22222202u};
    leaf_slots(&object_payload, 0x00134012u, slots, 2);
    SubSpec sub[2] = {{3, 0, 0, 0}, {3, 1, 0, 3}};
    leaf_submeshes(&object_payload, sub, 2);
    float pos[6][3] = {{0,0,0},{1,0,0},{0,1,0},
                       {0,0,1},{1,0,1},{0,1,1}};
    uint16_t idx[6] = {0,1,2, 3,4,5};
    leaf_world_verts(&object_payload, pos, 6);
    leaf_idx(&object_payload, idx, 6);

    Buf file; file.n = 0;
    chunk(&file, 0x80134010u, &object_payload);
    N2Scene scene; memset(&scene, 0, sizeof scene);
    n2_walk_meshes(file.b, 0, file.n, &scene, slots, 2);

    chk("OTHER object emits one mesh per verified material range", scene.count == 2);
    chk("world material partition preserves all six indices", total_nidx(&scene) == 6);
    chk("first range keeps opaque-wall slot 0",
        scene.count == 2 && scene.meshes[0].texkey == slots[0] && scene.meshes[0].nidx == 3);
    chk("second range keeps railing/glass slot 1",
        scene.count == 2 && scene.meshes[1].texkey == slots[1] && scene.meshes[1].nidx == 3);
    chk("both verified ranges may consume their authored draw modes",
        scene.count == 2 && scene.meshes[0].mat_exact && scene.meshes[1].mat_exact &&
        n2_world_draw_mode(&scene.meshes[0], N2_DRAW_OPAQUE) == N2_DRAW_OPAQUE &&
        n2_world_draw_mode(&scene.meshes[1], N2_DRAW_CUTOUT) == N2_DRAW_CUTOUT);
    for (int i = 0; i < scene.count; i++) {
        free(scene.meshes[i].verts); free(scene.meshes[i].idx); free(scene.meshes[i].vcol);
    }
    free(scene.meshes);

    /* A malformed multi-slot partition must keep all geometry but may not
       spread whichever slot n2_mesh_texkey_cat happened to choose over it. */
    object_payload.n = 0;
    leaf_name(&object_payload, "XB_TEST_MALFORMED_1A_00");
    leaf_slots(&object_payload, 0x00134012u, slots, 2);
    SubSpec badsub[2] = {{3, 0, 0, 0}, {3, 1, 0, 4}}; /* gap: not contiguous */
    leaf_submeshes(&object_payload, badsub, 2);
    leaf_world_verts(&object_payload, pos, 6);
    leaf_idx(&object_payload, idx, 6);
    file.n = 0; chunk(&file, 0x80134010u, &object_payload);
    memset(&scene, 0, sizeof scene);
    n2_walk_meshes(file.b, 0, file.n, &scene, slots, 2);
    chk("malformed multi-slot object falls back with full geometry",
        scene.count == 1 && total_nidx(&scene) == 6);
    chk("malformed multi-slot fallback is forced opaque",
        scene.count == 1 && !scene.meshes[0].mat_exact &&
        n2_world_draw_mode(&scene.meshes[0], N2_DRAW_BLEND) == N2_DRAW_OPAQUE);
    for (int i = 0; i < scene.count; i++) {
        free(scene.meshes[i].verts); free(scene.meshes[i].idx); free(scene.meshes[i].vcol);
    }
    free(scene.meshes);

    /* Two positional slots are still a multi-slot object when one is empty.
       The empty entry makes the partition invalid; counting only non-zero
       values used to mislabel this fallback as exact and leak transparency. */
    object_payload.n = 0;
    leaf_name(&object_payload, "XB_TEST_EMPTY_SLOT_1A_00");
    uint32_t one_and_empty[2] = {slots[1], 0};
    leaf_slots(&object_payload, 0x00134012u, one_and_empty, 2);
    SubSpec emptysub[2] = {{3, 0, 0, 0}, {3, 1, 0, 3}};
    leaf_submeshes(&object_payload, emptysub, 2);
    leaf_world_verts(&object_payload, pos, 6);
    leaf_idx(&object_payload, idx, 6);
    file.n = 0; chunk(&file, 0x80134010u, &object_payload);
    memset(&scene, 0, sizeof scene);
    n2_walk_meshes(file.b, 0, file.n, &scene, slots, 2);
    chk("two positional slots with one empty fall back with full geometry",
        scene.count == 1 && total_nidx(&scene) == 6);
    chk("empty-slot multi-material fallback is forced opaque",
        scene.count == 1 && !scene.meshes[0].mat_exact &&
        n2_world_draw_mode(&scene.meshes[0], N2_DRAW_CUTOUT) == N2_DRAW_OPAQUE);
    for (int i = 0; i < scene.count; i++) {
        free(scene.meshes[i].verts); free(scene.meshes[i].idx); free(scene.meshes[i].vcol);
    }
    free(scene.meshes);

    /* A genuinely single-slot object is exact without needing a partition;
       this preserves authored fence/foliage cutouts rather than disabling
       world transparency globally. */
    object_payload.n = 0;
    leaf_name(&object_payload, "XO_TEST_RAILING_1A_00");
    leaf_slots(&object_payload, 0x00134012u, slots + 1, 1);
    leaf_world_verts(&object_payload, pos, 3);
    leaf_idx(&object_payload, idx, 3);
    file.n = 0; chunk(&file, 0x80134010u, &object_payload);
    memset(&scene, 0, sizeof scene);
    n2_walk_meshes(file.b, 0, file.n, &scene, slots, 2);
    chk("single-slot world object keeps its exact authored cutout",
        scene.count == 1 && scene.meshes[0].mat_exact &&
        n2_world_draw_mode(&scene.meshes[0], N2_DRAW_CUTOUT) == N2_DRAW_CUTOUT);
    for (int i = 0; i < scene.count; i++) {
        free(scene.meshes[i].verts); free(scene.meshes[i].idx); free(scene.meshes[i].vcol);
    }
    free(scene.meshes);
}

/* world_dedup used to call meshes identical from only texture+bbox+counts.
 * Split submeshes share the full source vertex pool, so two different index
 * ranges can satisfy all of those coarse fields. The production identity
 * predicate must inspect content, not just dimensions. */
static void world_mesh_identity_test(void) {
    printf("\n  H world dedup identity includes mesh content\n");
    float verts[6 * 5] = {0};
    uint16_t ia[3] = {0,1,2}, ib[3] = {3,4,5}, ic[3] = {0,1,2};
    N2Mesh a, b, c; memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); memset(&c, 0, sizeof c);
    a.verts = b.verts = c.verts = verts;
    a.idx = ia; b.idx = ib; c.idx = ic;
    a.nverts = b.nverts = c.nverts = 6;
    a.nidx = b.nidx = c.nidx = 3;
    a.texkey = b.texkey = c.texkey = 0xABCD1234u;
    a.mat_exact = b.mat_exact = c.mat_exact = 1;
    chk("different index ranges are not duplicate mesh content",
        !n2_mesh_same_content(&a, &b));
    chk("byte-identical geometry and material ownership are duplicates",
        n2_mesh_same_content(&a, &c));
    c.mat_exact = 0;
    chk("exact and conservative-fallback material ownership stay separate",
        !n2_mesh_same_content(&a, &c));
    chk("exact and fallback opaque material ownership use separate batch groups",
        n2_world_batch_material_group(&a, N2_DRAW_OPAQUE) !=
        n2_world_batch_material_group(&c, N2_DRAW_OPAQUE));
    chk("one exact material's opaque and cutout modes use separate batch groups",
        n2_world_batch_material_group(&a, N2_DRAW_OPAQUE) !=
        n2_world_batch_material_group(&a, N2_DRAW_CUTOUT));
}

/* ---------------------------------------------------------------------
 * Texture-record fixtures (Phase 1.4): explicit format/draw-mode bytes,
 * block-count bounds validation, and authored-alpha preservation, built as
 * a real synthetic TPK buffer and driven through n2_tpk_open/n2_tpk_decode.
 * ------------------------------------------------------------------- */

/* One 0x7c-byte texture header record. `body` supplies the compressed/
 * palette pixel bytes appended to the shared pixel block; the record's
 * Offset field is filled in by the caller once every record's placement in
 * that shared block is known. */
typedef struct {
    const char *name; uint32_t hash;
    uint32_t paloff, size, palsize; int w, h;
    unsigned char order, usage, blend, wz;
    unsigned char fmt;                           /* +0x3e format tag (M135-R):
                                                     0x08 P8, 0x22 DXT1, 0x24 DXT3 */
    const unsigned char *pixels; long pixlen;   /* appended to the pixel block */
    uint32_t off;                                /* filled by build_tpk() */
} TexRec;

/* Assemble one synthetic TPK: a header block (0xb3310000, N x 0x7c records)
 * immediately followed by one pixel block (0x33320002) holding every
 * record's pixel bytes back to back, in order. Mirrors n2_tpk_open's own
 * marker bytes and offset conventions exactly. */
static N2Tpk build_tpk(Buf *o, TexRec *recs, int n) {
    Buf hdr; hdr.n = 0;
    long pixoff = 0;
    for (int i = 0; i < n; i++) {
        long base = hdr.n;
        for (int z = 0; z < 0x1f; z++) bu32(&hdr, 0);   /* 0x7c zero bytes, patched below */
        recs[i].off = (uint32_t)pixoff;
        memcpy(hdr.b + base, recs[i].name, strlen(recs[i].name) < 24 ? strlen(recs[i].name) : 23);
        memcpy(hdr.b + base + 0x18, &recs[i].hash, 4);
        memcpy(hdr.b + base + 0x24, &recs[i].off, 4);
        memcpy(hdr.b + base + 0x28, &recs[i].paloff, 4);
        memcpy(hdr.b + base + 0x2c, &recs[i].size, 4);
        memcpy(hdr.b + base + 0x30, &recs[i].palsize, 4);
        uint16_t w16 = (uint16_t)recs[i].w, h16 = (uint16_t)recs[i].h;
        memcpy(hdr.b + base + 0x38, &w16, 2);
        memcpy(hdr.b + base + 0x3a, &h16, 2);
        hdr.b[base + 0x45] = recs[i].order; hdr.b[base + 0x49] = recs[i].usage;
        hdr.b[base + 0x4a] = recs[i].blend; hdr.b[base + 0x4b] = recs[i].wz;
        hdr.b[base + 0x3e] = recs[i].fmt;
        pixoff += recs[i].pixlen;
    }

    Buf pix; pix.n = 0;
    for (int i = 0; i < n; i++) bbytes(&pix, recs[i].pixels, recs[i].pixlen);

    o->n = 0;
    bu32(o, 0xb3310000u); bu32(o, (uint32_t)hdr.n); bbytes(o, hdr.b, hdr.n);
    bu32(o, 0x33320002u); bu32(o, (uint32_t)pix.n); bbytes(o, pix.b, pix.n);
    return n2_tpk_open(o->b, o->n);
}

/* Locate the already-built record for `hash` and overwrite one field at
 * `field_off` (the header offset constant, e.g. 0x24 for Offset, 0x28 for
 * PaletteOffset) with `val`. Needed whenever one record's pixel blob packs
 * more than one logical region (e.g. P8's palette followed by its index
 * bytes) at a sub-offset build_tpk's own single-blob placement can't know
 * about on its own. */
static void patch_field(Buf *tpk, N2Tpk t, uint32_t hash, int field_off, uint32_t val) {
    for (int b = 0; b < t.nblk; b++) {
        long hbeg = t.blk[b].hbeg, hend = hbeg + t.blk[b].hsize;
        for (long i = hbeg; i + 0x7c <= hend; i++) {
            if (!(tpk->b[i] >= 'A' && tpk->b[i] <= 'Z')) continue;
            if (n2_u32(tpk->b + i + 0x18) != hash) continue;
            memcpy(tpk->b + i + field_off, &val, 4);
            return;
        }
    }
}

/* One 8-byte DXT1/DXT3-style colour endpoint pair + 4-byte index word. */
static void dxt1_block(Buf *o, uint16_t c0, uint16_t c1, uint32_t idxbits) {
    bu32(o, (uint32_t)c0 | ((uint32_t)c1 << 16)); bu32(o, idxbits);
}
static void dxt3_block(Buf *o, uint64_t alpha4, uint16_t c0, uint16_t c1, uint32_t idxbits) {
    bu32(o, (uint32_t)(alpha4 & 0xffffffffu)); bu32(o, (uint32_t)(alpha4 >> 32));
    bu32(o, (uint32_t)c0 | ((uint32_t)c1 << 16)); bu32(o, idxbits);
}

static void texture_record_rejection_tests(void) {
    for (int large = 0; large < 2; large++) {
        unsigned char data[0x70] = {0};
        const uint32_t header = 0xb3310000u, pixels = 0x33320002u;
        uint32_t declared = large ? UINT32_MAX : 0x10000u, pixel_size = 8;
        memcpy(data, &header, 4); memcpy(data + 4, &declared, 4);
        memcpy(data + 0x60, &pixels, 4); memcpy(data + 0x64, &pixel_size, 4);
        N2Tpk t = n2_tpk_open(data, sizeof data);
        chk("declared TPK header beyond the file is rejected", t.nblk == 0);
        free(t.blk);
    }

    Buf px, tpk; px.n = 0; dxt1_block(&px, 0xFFFFu, 0, 0);
    const uint32_t hash = 0x13572468u;
    TexRec bad = { "REJECTED_RECORD", hash, 0, 8, 0, 4, 4,
                   7,9,3,5, 0x22, px.b, px.n, 0 };
    N2Tpk t = build_tpk(&tpk, &bad, 1);
    patch_field(&tpk, t, hash, 0x24, UINT32_MAX);
    free(t.blk);

    /* The next matching record has pixels but no draw-metadata tail. */
    bu32(&tpk, 0xb3310000u); bu32(&tpk, 0x44);
    unsigned char *record = tpk.b + tpk.n;
    memset(record, 0, 0x44); memcpy(record, "SHORT_RECORD", 12);
    memcpy(record + 0x18, &hash, 4);
    uint16_t side = 4;
    memcpy(record + 0x38, &side, 2); memcpy(record + 0x3a, &side, 2);
    record[0x3e] = 0x22; tpk.n += 0x44;
    bu32(&tpk, 0x33320002u); bu32(&tpk, (uint32_t)px.n); bbytes(&tpk, px.b, px.n);
    t = n2_tpk_open(tpk.b, tpk.n);
    N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, hash, &tex);
    chk("rejected candidate cannot contaminate a short matching record",
        ok && tex.rgb && tex.w == 4 && tex.h == 4 &&
        !tex.order && !tex.usage && !tex.blend && !tex.wz);
    if (ok) { free(tex.rgb); free(tex.alpha); free(tex.dxt); }
    free(t.blk);
}

int texture_record_tests(void) {
    /* The unresolved skin slot takes the atlas, but body paint never does. */
    g_car_skin_slot = 0x5ae81449u; g_car_skin_atlas = 0x4405f2a6u;
    chk("skin slot on trim takes the atlas", n2_car_skin_key(0x5ae81449u, N2_MAT_DULLPLASTIC) == 0x4405f2a6u);
    chk("skin slot on body paint keeps the paint", n2_car_skin_key(0x5ae81449u, N2_MAT_CARSKIN) == 0);
    chk("another slot is left alone", n2_car_skin_key(0x12345678u, N2_MAT_DULLPLASTIC) == 0);
    g_car_skin_slot = g_car_skin_atlas = 0;
    chk("no atlas means no substitution", n2_car_skin_key(0x5ae81449u, N2_MAT_DULLPLASTIC) == 0);
    g_car_lamp_off = 0x22d28901u; g_car_lamp_on = 0x257bb69au;
    chk("off lamp slot takes the dim sheet", n2_car_skin_key(N2_SLOT_LAMP_OFF, 0x05bc3a3cu) == 0x22d28901u);
    chk("lit lamp slot takes the bright sheet", n2_car_skin_key(N2_SLOT_LAMP_ON, 0x05bc3a3cu) == 0x257bb69au);
    g_car_lamp_off = g_car_lamp_on = 0;

    printf("\n  T texture-record decode: authored format/draw-mode bytes\n");
    texture_record_rejection_tests();

    /* The hash table in front of the records can look like a name; the record leaf says where they are. */
    {
        unsigned char b[8 + 32 + 8 + 2 * 0x7c] = {0}; uint32_t w;
        w = 0x33310002u; memcpy(b, &w, 4); w = 32; memcpy(b + 4, &w, 4);
        b[8 + 31] = 'A';                                  /* 24 bytes on: a zero, as after a name */
        w = 0x33310004u; memcpy(b + 40, &w, 4); w = 2 * 0x7c; memcpy(b + 44, &w, 4);
        for (int k = 0; k < 2; k++) {
            unsigned char *r = b + 48 + k * 0x7c; memcpy(r + 0x0c, k ? "SECOND" : "FIRST", 6);
            w = 0x7000u + (uint32_t)k; memcpy(r + 0x24, &w, 4);
        }
        N2TpkBlk blk = {.hbeg = 0, .hsize = sizeof b}; N2Tpk pack = {.blk = &blk, .nblk = 1};
        uint32_t keys[4] = {0};
        chk("every record of the leaf is listed, the first included",
            n2_tpk_keys(b, pack, keys, 4) == 2 && keys[0] == 0x7000u && keys[1] == 0x7001u);
        chk("and no more than asked for", n2_tpk_keys(b, pack, keys, 1) == 1);
    }

    /* Digit-leading names are valid HUD texture records, not padding. Cover
       enumeration and decoding with synthetic BGRA palettes and pixel indices. */
    for (int digit = 0; digit < 10; ++digit) {
        unsigned char pixels[1024 + 16] = {0};
        pixels[0] = 10; pixels[1] = 20; pixels[2] = 30; pixels[3] = 0;
        pixels[4] = 100; pixels[5] = 130; pixels[6] = 160; pixels[7] = 255;
        for (int i = 0; i < 16; ++i) pixels[1024 + i] = (unsigned char)(i & 1);
        char name[24]; snprintf(name, sizeof name, "%dHUD_TEST", digit);
        uint32_t hash = 0x6000u + (uint32_t)digit;
        TexRec rec = {name, hash, 0, sizeof pixels, 1024, 4, 4,
                      5,2,1,0, 0x08, pixels, sizeof pixels, 0};
        Buf tpk; N2Tpk pack = build_tpk(&tpk, &rec, 1);
        uint32_t pixel_offset = 1024;
        memcpy(tpk.b + pack.blk[0].hbeg + 0x24, &pixel_offset, 4);
        uint32_t keys[2] = {0};
        chk("digit-leading HUD record is enumerated by its key",
            n2_tpk_keys(tpk.b, pack, keys, 2) == 1 && keys[0] == hash);
        N2Tex tex;
        int decoded = n2_tpk_decode(tpk.b, tpk.n, pack, hash, &tex);
        chk("digit-leading P8 sprite preserves colour and transparency",
            decoded && tex.alpha && tex.alpha[0] == 0 && tex.alpha[1] == 255 &&
            tex.rgb[0] == 30 && tex.rgb[1] == 20 && tex.rgb[2] == 10 &&
            tex.rgb[3] == 160 && tex.rgb[4] == 130 && tex.rgb[5] == 100 && tex.w == 4 && tex.h == 4);
        if (decoded) { free(tex.rgb); free(tex.alpha); free(tex.dxt); }
        chk("digit-leading record cannot bypass truncated pixel bounds",
            !n2_tpk_decode(tpk.b, tpk.n - 1, pack, hash, &tex));
        free(pack.blk);
    }

    /* T1: complete opaque DXT1 record (order,usage,blend,wz)=(0,0,0,1),
       c0>c1 (opaque interpolation mode -- no index-3 transparency). */
    {
        Buf px; px.n = 0; dxt1_block(&px, 0xFFFFu, 0x0000u, 0x00000000u);   /* 4x4, one block */
        Buf tpk;
        TexRec r = { "OPAQUE_TEST", 0x1001u, 0, (uint32_t)px.n, 0, 4, 4, 0,0,0,1, 0x22, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1001u, &tex);
        chk("T1 complete opaque record decodes", ok == 1);
        if (ok) {
            chk("T1 dimensions correct (4x4)", tex.w == 4 && tex.h == 4);
            chk("T1 n2_tex_mode reports N2_DRAW_OPAQUE", n2_tex_mode(&tex) == N2_DRAW_OPAQUE);
            chk("T1 alpha not retained (fully opaque source)", tex.alpha == NULL);
            free(tex.rgb); free(tex.alpha); free(tex.dxt);
        }
            }

    /* T2: complete cutout DXT1 record, usage=1, c0<=c1 (1-bit alpha mode),
       with at least one pixel forced to index 3 (transparent). */
    {
        Buf px; px.n = 0;
        dxt1_block(&px, 0x0000u, 0xFFFFu, 0x00000003u);   /* pixel 0 = index 3 (transparent) */
        Buf tpk;
        TexRec r = { "CUTOUT_TEST", 0x1002u, 0, (uint32_t)px.n, 0, 4, 4, 0,1,0,1, 0x22, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1002u, &tex);
        chk("T2 complete cutout record decodes", ok == 1);
        if (ok) {
            chk("T2 n2_tex_mode reports N2_DRAW_CUTOUT", n2_tex_mode(&tex) == N2_DRAW_CUTOUT);
            chk("T2 authored alpha preserved (transparent texel present)",
                tex.alpha != NULL && tex.alpha[0] == 0);
            chk("T2 authored alpha preserved byte-for-byte (opaque texel = 255, "
                "not renormalised)", tex.alpha != NULL && tex.alpha[1] == 255);
            free(tex.rgb); free(tex.alpha); free(tex.dxt);
        }
            }

    /* T3: complete blended record, usage=2 blend=1 -> N2_DRAW_BLEND. */
    {
        Buf px; px.n = 0; dxt1_block(&px, 0x0000u, 0xFFFFu, 0u);
        Buf tpk;
        TexRec r = { "BLEND_TEST", 0x1003u, 0, (uint32_t)px.n, 0, 4, 4, 5,2,1,0, 0x22, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1003u, &tex);
        chk("T3 complete blended record decodes", ok == 1);
        if (ok) { chk("T3 n2_tex_mode reports N2_DRAW_BLEND", n2_tex_mode(&tex) == N2_DRAW_BLEND);
                 free(tex.rgb); free(tex.alpha); free(tex.dxt); }
            }

    /* T4: complete additive record, blend=2 -> N2_DRAW_ADD. */
    {
        Buf px; px.n = 0; dxt1_block(&px, 0x0000u, 0xFFFFu, 0u);
        Buf tpk;
        TexRec r = { "ADD_TEST", 0x1004u, 0, (uint32_t)px.n, 0, 4, 4, 5,2,2,0, 0x22, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1004u, &tex);
        chk("T4 complete additive record decodes", ok == 1);
        if (ok) { chk("T4 n2_tex_mode reports N2_DRAW_ADD", n2_tex_mode(&tex) == N2_DRAW_ADD);
                 free(tex.rgb); free(tex.alpha); free(tex.dxt); }
            }

    /* T5: truncated record header -- the record ends before +0x4c (the last
       field, wz, is at +0x4b). order/usage/blend/wz must stay at their
       memset-0 default (-> N2_DRAW_OPAQUE) rather than reading past the
       block, and W/H (decoded before the +0x4c gate) must still resolve. */
    {
        Buf px; px.n = 0; dxt1_block(&px, 0xFFFFu, 0x0000u, 0u);
        Buf hdr; hdr.n = 0;
        bbytes(&hdr, "TRUNC_TEST", 10);
        for (int z = 10; z < 0x44; z++) hdr.b[hdr.n++] = 0;   /* record ends at +0x44, short of +0x4c */
        uint32_t hash = 0x1005u, off = 0, paloff = 0, size = (uint32_t)px.n, palsize = 0;
        memcpy(hdr.b + 0x18, &hash, 4); memcpy(hdr.b + 0x24, &off, 4);
        memcpy(hdr.b + 0x28, &paloff, 4); memcpy(hdr.b + 0x2c, &size, 4);
        memcpy(hdr.b + 0x30, &palsize, 4);
        uint16_t w16 = 4, h16 = 4; memcpy(hdr.b + 0x38, &w16, 2); memcpy(hdr.b + 0x3a, &h16, 2);
        hdr.b[0x3e] = 0x22;   /* DXT1 format tag: +0x3e is well before the +0x4c
                                 truncation point this fixture tests, so it must
                                 be present the same way real truncated records
                                 that still resolve W/H would carry it */
        Buf tpk; tpk.n = 0;
        bu32(&tpk, 0xb3310000u); bu32(&tpk, (uint32_t)hdr.n); bbytes(&tpk, hdr.b, hdr.n);
        bu32(&tpk, 0x33320002u); bu32(&tpk, (uint32_t)px.n); bbytes(&tpk, px.b, px.n);
        N2Tpk t = n2_tpk_open(tpk.b, tpk.n);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, hash, &tex);
        chk("T5 truncated header (< 0x4c bytes): still decodes, no OOB read "
            "(verified clean under -fsanitize=address,undefined)", ok == 1);
        if (ok) { chk("T5 falls back to N2_DRAW_OPAQUE (order/usage/blend/wz unset)",
                      n2_tex_mode(&tex) == N2_DRAW_OPAQUE);
                 free(tex.rgb); free(tex.alpha); free(tex.dxt); }
            }

    /* T6: invalid/oversized data offset -- must fail the decode, not read
       past the buffer. */
    {
        Buf px; px.n = 0; dxt1_block(&px, 0xFFFFu, 0x0000u, 0u);
        Buf tpk;
        TexRec r = { "BADOFF_TEST", 0x1006u, 0, (uint32_t)px.n, 0, 4, 4, 0,0,0,1, 0x22, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        /* patch a huge/invalid offset directly into the already-built record */
        for (long i = 0; i + 0x7c <= t.blk[0].hsize; i++)
            if (tpk.b[t.blk[0].hbeg + i] >= 'A' && tpk.b[t.blk[0].hbeg + i] <= 'Z' &&
                n2_u32(tpk.b + t.blk[0].hbeg + i + 0x18) == 0x1006u) {
                uint32_t badoff = 0xFFFFFFF0u;
                memcpy(tpk.b + t.blk[0].hbeg + i + 0x24, &badoff, 4);
                break;
            }
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1006u, &tex);
        chk("T6 huge/invalid data offset rejected, no crash", ok == 0);
        const N2Tex empty = {0};
        chk("T6 failed decode transfers no pointers or metadata",
            memcmp(&tex, &empty, sizeof tex) == 0);
            }

    /* T7: DXT1 dimensions not divisible by 4 (13x13) -- ceil-to-4 block
       count is 4x4 blocks = 128 bytes; must succeed with exactly that much
       data and fail with less. (Originally built at 5x5 and moved to 13x13
       when the OLD size-heuristic format dispatch -- sz > w*h*9/10 -- picked
       DXT3 instead of DXT1 for a correctly-sized 32-byte 5x5 DXT1 buffer,
       since 32 > 5*5*0.9=22.5; that heuristic is GONE now (M135-R: format
       comes from the record's own +0x3e tag, set explicitly to 0x22 below),
       so the size-vs-heuristic concern that picked 13x13 no longer applies
       -- kept at 13x13 anyway since it already exercises the non-multiple-
       of-4 block-count math this fixture is actually testing.) */
    {
        Buf px; px.n = 0;
        for (int b = 0; b < 16; b++) dxt1_block(&px, 0xFFFFu, 0x0000u, 0u);   /* 4x4 blocks */
        Buf tpk;
        TexRec r = { "DXT1_13X13", 0x1007u, 0, (uint32_t)px.n, 0, 13, 13, 0,0,0,1, 0x22, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1007u, &tex);
        chk("T7 DXT1 13x13 (non-multiple-of-4): decodes with the ceil-to-4 "
            "block count (4x4 blocks, 128 bytes)", ok == 1 && tex.w == 13 && tex.h == 13);
        if (ok) { free(tex.rgb); free(tex.alpha); free(tex.dxt); }

        /* one byte short of the required 128 -> must be rejected, not read
           OOB. Built from px BEFORE the outer block ends. */
        Buf px2; px2.n = 0; bbytes(&px2, px.b, px.n - 1);
        Buf tpk2;
        TexRec r2 = { "DXT1_13X13_SHORT", 0x1008u, 0, (uint32_t)px2.n, 0, 13, 13, 0,0,0,1, 0x22, px2.b, px2.n, 0 };
        N2Tpk t2 = build_tpk(&tpk2, &r2, 1);
        N2Tex tex2; int ok2 = n2_tpk_decode(tpk2.b, tpk2.n, t2, 0x1008u, &tex2);
        chk("T7b one byte short of the required DXT1 block length is rejected",
            ok2 == 0);
    }

    /* T8: DXT3 dimensions not divisible by 4 (6x6) -- ceil-to-4 is 2x2
       blocks = 64 bytes (16/block, double DXT1's rate at this size). The
       OLD bounds check used a flat w*h/2 estimate (18 bytes for 6x6) --
       far short of the real 64 needed, which is exactly the latent
       out-of-bounds read this fixture guards against. */
    {
        Buf px; px.n = 0;
        for (int b = 0; b < 4; b++) dxt3_block(&px, 0xffffffffffffffffull, 0xFFFFu, 0x0000u, 0u);
        Buf tpk;
        /* fmt tag (0x24) selects the DXT3 branch directly (M135-R); Size is
           only used for the byte-length bound below, not format selection. */
        TexRec r = { "DXT3_6X6", 0x1009u, 0, (uint32_t)px.n, 0, 6, 6, 0,0,0,1, 0x24, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1009u, &tex);
        chk("T8 DXT3 6x6 (non-multiple-of-4): decodes with the ceil-to-4 "
            "block count (2x2 blocks, 64 bytes -- not w*h/2=18)",
            ok == 1 && tex.w == 6 && tex.h == 6);
        if (ok) { free(tex.rgb); free(tex.alpha); free(tex.dxt); }

        /* Declared Size (40) is irrelevant to format selection now (the fmt
           tag below picks DXT3 directly), but only 18 bytes physically
           follow in the buffer -- far short of the real 64 needed (2x2
           blocks x 16). The OLD bounds check used a flat w*h/2=18-byte
           estimate here, which this exact input would have satisfied,
           letting n2_dxt3 read 46 bytes past the buffer's end. The
           corrected block-count check must reject it instead. */
        Buf px3; px3.n = 0; for (int i = 0; i < 18; i++) px3.b[px3.n++] = 0xAB;
        Buf tpk3;
        TexRec r3 = { "DXT3_6X6_OLD18", 0x100Au, 0, 40, 0, 6, 6, 0,0,0,1, 0x24, px3.b, 18, 0 };
        N2Tpk t3 = build_tpk(&tpk3, &r3, 1);
        N2Tex tex3; int ok3 = n2_tpk_decode(tpk3.b, tpk3.n, t3, 0x100Au, &tex3);
        chk("T8b the old w*h/2 estimate (18 B) is correctly rejected for DXT3 "
            "(needs 64 B) -- this was a latent OOB read before M135", ok3 == 0);
            }

    /* T9: P8 palette with meaningful, non-uniform authored alpha. */
    {
        unsigned char pal[1024]; memset(pal, 0, sizeof pal);
        pal[0]=255; pal[1]=0;   pal[2]=0;   pal[3]=64;    /* index 0: red,   alpha 64  */
        pal[4]=0;   pal[5]=255; pal[6]=0;   pal[7]=200;   /* index 1: green, alpha 200 */
        Buf px; px.n = 0;
        bbytes(&px, pal, 1024);                           /* palette first */
        unsigned char ix[16] = {0,1,0,1, 1,0,1,0, 0,1,0,1, 1,0,1,0};
        bbytes(&px, ix, 16);                               /* then 4x4 index bytes */
        Buf tpk;
        TexRec r = { "P8_TEST", 0x100Bu, 0, 16, 1024, 4, 4, 0,0,0,1, 0x08, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        /* build_tpk only knows one placement offset per record (the blob's
           own start); P8 needs Offset (index bytes) to land 1024 bytes past
           PaletteOffset (the palette), inside this same blob -- patch it. */
        patch_field(&tpk, t, 0x100Bu, 0x24, 1024);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x100Bu, &tex);
        chk("T9 P8 record decodes", ok == 1);
        if (ok) {
            chk("T9 afmt reports P8 (8)", tex.afmt == 8);
            chk("T9 authored alpha preserved exactly (64, not renormalised "
                "toward 255)", tex.alpha != NULL && tex.alpha[0] == 64);
            chk("T9 second palette entry's alpha also exact (200)",
                tex.alpha != NULL && tex.alpha[1] == 200);
            free(tex.rgb); free(tex.alpha); free(tex.dxt);
        }
        patch_field(&tpk, t, 0x100Bu, 0x24, UINT32_MAX);
        chk("T9 P8 out-of-range index offset is rejected",
            !n2_tpk_decode(tpk.b, tpk.n, t, 0x100Bu, &tex));
        free(tex.rgb); free(tex.alpha); free(tex.dxt);
        patch_field(&tpk, t, 0x100Bu, 0x24, 1024);
        patch_field(&tpk, t, 0x100Bu, 0x28, UINT32_MAX);
        chk("T9 P8 out-of-range palette offset is rejected",
            !n2_tpk_decode(tpk.b, tpk.n, t, 0x100Bu, &tex));
        free(tex.rgb); free(tex.alpha); free(tex.dxt);
        free(t.blk);
    }

    /* T9b: filler stops at the 128-byte boundary even when the pixels themselves
       open with filler-valued bytes (InGameCommon block 0: RGBA 11 11 11 7f). */
    {
        unsigned char f[320]; memset(f, 0, sizeof f);
        static const unsigned char hdr[4] = {0x00,0x00,0x31,0xb3}, px[4] = {0x02,0x00,0x32,0x33};
        memcpy(f, hdr, 4);
        memcpy(f + 120, px, 4);                 /* payload at 128: no filler needed */
        f[128] = 0x11; f[129] = 0x11; f[130] = 0x11; f[131] = 0x7f;
        N2Tpk t = n2_tpk_open(f, sizeof f);
        chk("T9b a boundary payload keeps its leading 0x11 bytes", t.nblk == 1 && t.blk[0].dbase == 128);
        free(t.blk);
        memset(f + 120, 0, 12);
        memcpy(f + 112, px, 4);                 /* payload at 120: 8 filler bytes */
        memset(f + 120, 0x11, 11);              /* filler, then 3 pixel bytes */
        f[131] = 0x7f;
        t = n2_tpk_open(f, sizeof f);
        chk("T9b leading 0x11 pixel bytes are not filler", t.nblk == 1 && t.blk[0].dbase == 128);
        free(t.blk);
        memset(f + 112, 0, 20);
        memcpy(f + 96, px, 4);                  /* payload at 104, unaligned chance magic */
        t = n2_tpk_open(f, sizeof f);
        chk("T9b block without filler stays put", t.nblk == 1 && t.blk[0].dbase == 104);
        free(t.blk);
    }

    /* T10: fully-opaque source alpha -- the plane must be freed (NULL), the
       pre-existing M132-R2 behaviour, unaffected by the new order/usage/
       blend/wz fields. */
    {
        unsigned char pal[1024]; memset(pal, 0, sizeof pal);
        for (int i = 0; i < 256; i++) pal[i*4+3] = 255;   /* every entry fully opaque */
        Buf px; px.n = 0; bbytes(&px, pal, 1024);
        unsigned char ix[16]; memset(ix, 0, 16); bbytes(&px, ix, 16);
        Buf tpk;
        TexRec r = { "P8_OPAQUE", 0x100Cu, 0, 16, 1024, 4, 4, 0,0,0,1, 0x08, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        patch_field(&tpk, t, 0x100Cu, 0x24, 1024);   /* see T9: Offset past the palette */
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x100Cu, &tex);
        chk("T10 fully-opaque P8 source decodes", ok == 1);
        if (ok) { chk("T10 alpha plane freed (fully opaque, unchanged M132-R2 rule)",
                      tex.alpha == NULL);
                 free(tex.rgb); free(tex.alpha); free(tex.dxt); }
            }

    /* T11: unknown format tag (M135-R) -- not one of the decoded values
       (0x08 P8, 0x20 BGRA8, 0x22 DXT1, 0x24 DXT3), and not the named-but-
       unsupported one (0x26 DXT5) either. Must be rejected, not
       guessed at via the old size heuristic. */
    {
        Buf px; px.n = 0; dxt1_block(&px, 0xFFFFu, 0x0000u, 0u);
        Buf tpk;
        TexRec r = { "UNKNOWN_FMT", 0x100Du, 0, (uint32_t)px.n, 0, 4, 4, 0,0,0,1, 0x99, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x100Du, &tex);
        chk("T11 unknown format tag (0x99) rejected, not guessed at", ok == 0);
    }

    /* Uncompressed BGRA8: four bytes a pixel, no palette. */
    {
        unsigned char px[2 * 2 * 4] = { 10,20,30,40, 50,60,70,80, 90,100,110,120, 130,140,150,160 };
        Buf tpk;
        TexRec r = { "RAW_BGRA", 0x1012u, 0, sizeof px, 0, 2, 2, 0,0,0,1, 0x20, px, sizeof px, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x1012u, &tex);
        chk("BGRA8 decodes to RGB with its alpha", ok && tex.rgb && tex.alpha &&
            tex.rgb[0] == 30 && tex.rgb[1] == 20 && tex.rgb[2] == 10 && tex.alpha[0] == 40 &&
            tex.rgb[9] == 150 && tex.rgb[10] == 140 && tex.rgb[11] == 130 && tex.alpha[3] == 160);
        if (ok) { free(tex.rgb); free(tex.alpha); free(tex.dxt); }
        patch_field(&tpk, t, 0x1012u, 0x24, 4);     /* one pixel past the end */
        chk("BGRA8 pixels beyond the file are rejected", !n2_tpk_decode(tpk.b, tpk.n, t, 0x1012u, &tex));
        free(t.blk);
    }

    /* T12: contradictory tag -- claims DXT1 (0x22) but carries a real 1024-
       byte palette (PaletteSize >= 1024, the P8 signal). A genuine DXT1
       record never has a palette; trust neither guess and reject rather
       than decode either interpretation. */
    {
        unsigned char pal[1024]; memset(pal, 0, sizeof pal);
        Buf px; px.n = 0; bbytes(&px, pal, 1024);
        unsigned char ix[16]; memset(ix, 0, 16); bbytes(&px, ix, 16);
        Buf tpk;
        TexRec r = { "CONTRADICT_FMT", 0x100Eu, 0, 16, 1024, 4, 4, 0,0,0,1, 0x22, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        patch_field(&tpk, t, 0x100Eu, 0x24, 1024);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x100Eu, &tex);
        chk("T12 DXT1 tag contradicted by a real P8-sized palette: rejected",
            ok == 0);
    }

    /* T13: the reverse contradiction -- tagged P8 (0x08) but PaletteSize is
       0 (no palette at all, the DXT signal). A genuine P8 record always
       carries a real palette; reject rather than fall through to a DXT
       interpretation of palette-indexed bytes. */
    {
        Buf px; px.n = 0; dxt1_block(&px, 0xFFFFu, 0x0000u, 0u);
        Buf tpk;
        TexRec r = { "CONTRADICT_FMT2", 0x100Fu, 0, (uint32_t)px.n, 0, 4, 4, 0,0,0,1, 0x08, px.b, px.n, 0 };
        N2Tpk t = build_tpk(&tpk, &r, 1);
        N2Tex tex; int ok = n2_tpk_decode(tpk.b, tpk.n, t, 0x100Fu, &tex);
        chk("T13 P8 tag contradicted by PaletteSize=0: rejected", ok == 0);
    }

    return FAIL;
}

/* ---------------------------------------------------------------------
 * n2_sort_back_to_front (M135-R item 2): GL-free, drives the exact function
 * main.c's deferred blend pass calls, on plain index/distance arrays --
 * no N2Batch, no GL, no render.h. At least three batches, including an
 * equal-distance tie, per the review's explicit requirement.
 * ------------------------------------------------------------------- */
static int sort_tests(void) {
    printf("\n  S n2_sort_back_to_front: deterministic back-to-front order\n");

    /* four batches: id 2 farthest (20), id 0 mid (10), ids 1 and 3 TIE at 5.
       Expected order (farthest first, smaller index wins a tie): 2,0,1,3. */
    int idx[4] = {0,1,2,3};
    float dist[4] = {10.0f, 5.0f, 20.0f, 5.0f};   /* indexed by batch id, not position */
    n2_sort_back_to_front(idx, 4, dist);
    chk("farthest batch (id 2, dist 20) drawn first", idx[0] == 2);
    chk("mid batch (id 0, dist 10) drawn second", idx[1] == 0);
    chk("tied pair (ids 1 and 3, both dist 5): smaller index (1) first",
        idx[2] == 1 && idx[3] == 3);

    /* re-run with the SAME input to prove determinism -- no dependence on
       memory layout, uninitialized state, or qsort-style unstable pivoting. */
    int idx2[4] = {0,1,2,3};
    n2_sort_back_to_front(idx2, 4, dist);
    chk("re-run on identical input reproduces the identical order",
        idx2[0]==idx[0] && idx2[1]==idx[1] && idx2[2]==idx[2] && idx2[3]==idx[3]);

    /* already-sorted and reverse-sorted inputs: edge cases for an insertion
       sort (best/worst case shift counts), same expected descending result. */
    int idx3[3] = {0,1,2}; float dist3[3] = {30.0f, 20.0f, 10.0f};   /* already descending */
    n2_sort_back_to_front(idx3, 3, dist3);
    chk("already-descending input stays in order", idx3[0]==0 && idx3[1]==1 && idx3[2]==2);

    int idx4[3] = {0,1,2}; float dist4[3] = {10.0f, 20.0f, 30.0f};   /* ascending: fully reversed */
    n2_sort_back_to_front(idx4, 3, dist4);
    chk("fully-ascending input is reversed to descending", idx4[0]==2 && idx4[1]==1 && idx4[2]==0);

    return FAIL;
}

static void rim_orientation_test(void) {
    printf("\n  Aftermarket wheel source-to-hub orientation\n");
    Buf f={.n=0};
    const float p[7][3]={{-.2f,.03f,-.2f},{.2f,.03f,-.2f},{0,.03f,.2f},
        {-.3f,.18f,-.3f},{.3f,.18f,-.3f},{.3f,.18f,.3f},{-.3f,.18f,.3f}};
    const uint16_t idx[]={0,1,2,3,4,5,3,5,6};
    const uint32_t tex[]={0x12345678},mat[]={0x22719fa9,N2_MAT_INTERIOR};
    const SubSpec sub[]={{3,0,0,0},{6,0,1,3}};
    object(&f,"TEST_STYLE02_15_23_A",tex,1,mat,2,sub,2,p,7,idx,9);
    N2CarConfig cfg={.hood_style=2,.wheel_style_id=2};N2Scene s;
    n2_load_car(f.b,f.n,&s,tex,1,&cfg);
    chk("library fixture retains spoke and backing slices",n2_rim_select_tier(&s)==2);
    if(s.count!=2){n2_free_scene(&s);return;}
    float before[2][35];
    for(int i=0;i<2;i++) {
        for(int v=0;v<7;v++) { /* Distinct nonzero UVs catch incidental edits. */
            s.meshes[i].verts[v*5+3]=(float)v/8;
            s.meshes[i].verts[v*5+4]=1.0f-(float)v/8;
        }
        memcpy(before[i],s.meshes[i].verts,sizeof before[i]);
        n2_prepare_wheel_mesh(&s.meshes[i]);
    }
    for(int side=-1;side<=1;side+=2) {
        float hub=side*.7f;
        float spoke=hub+side*s.meshes[0].verts[1];
        float backing=hub+side*s.meshes[1].verts[3*5+1];
        chk(side<0?"right hub backing is inboard of spokes":"left hub backing is inboard of spokes",
            side*(backing-spoke)<0);
    }
    int uv=1,radius=1;
    for(int i=0;i<2;i++)for(int v=0;v<7;v++) {
        const float *a=before[i]+v*5,*b=s.meshes[i].verts+v*5;
        uv &= !memcmp(a+3,b+3,2*sizeof(float));
        radius &= a[0]*a[0]+a[2]*a[2]==b[0]*b[0]+b[2]*b[2];
    }
    chk("wheel preparation preserves every UV",uv);
    chk("wheel preparation preserves every radial distance",radius);
    chk("wheel preparation preserves exact index ranges",total_nidx(&s)==9 &&
        !memcmp(s.meshes[0].idx,idx,3*sizeof(uint16_t)) &&
        !memcmp(s.meshes[1].idx,idx+3,6*sizeof(uint16_t)));
    chk("all library slices receive the same transform",
        !memcmp(s.meshes[0].verts,s.meshes[1].verts,sizeof before[0]));
    n2_free_scene(&s);
}

static void wide_body_test(void) {
    printf("\n  Wide body\n");
    const float p[6][3]={{-1,0,-1},{1,0,-1},{1,0,1},{-1,0,1},{0,.2f,0},{0,-.2f,0}};
    const uint16_t idx[]={0,1,2,0,2,3};const uint32_t tex[]={0x12345678};const SubSpec sub[]={{6,0,0,0}};
    static const char *const name[]={"TEST_KIT00_BODY_A","TEST_KIT00_FRONT_BUMPER_A","TEST_KIT00_REAR_BUMPER_A","TEST_KIT00_SKIRT_A",
        "TEST_KIT00_DOOR_PANEL_RIGHT","TEST_KIT00_HOOD_A","TEST_KIT05_FRONT_BUMPER_A","TEST_KITW02_BODY_A","TEST_KITW02_DOOR_PANEL_RIGH","TEST_KITW03_BODY_A"};
    Buf f;f.n=0;
    for(int i=0;i<10;i++)object(&f,name[i],tex,1,NULL,0,sub,1,p,6,idx,6);
    for(int wide=0;wide<2;wide++) {
        N2CarConfig cfg={0};N2Scene s;int seen[10]={0};
        if(wide){cfg.parts[N2_PART_WIDE]=3;cfg.parts[N2_PART_FRONT]=6;}
        n2_load_car(f.b,f.n,&s,tex,1,&cfg);
        for(int i=0;i<s.count;i++) {
            char at[64];n2_car_mesh_name(f.b,s.meshes[i].car_source,s.meshes[i].car_source+n2_u32(f.b+s.meshes[i].car_source-4),at);
            for(int k=0;k<10;k++)if(!strcmp(at,name[k]))seen[k]++;
        }
        static const int want[2][10]={{1,1,1,1,1,1,0,0,0,0},{0,0,0,0,0,1,0,1,1,0}};
        chk(wide?"the wide body stands for body, bumpers, skirts and doors, and leaves the hood":"without one none is loaded",
            !memcmp(seen,want[wide],sizeof seen));
        if(wide)chk("a bumper bought before stays under it",n2_mod_assemble(NULL,f.b,f.n,&cfg,&s)==1);
        n2_free_scene(&s);
    }
}

static void rim_tier_test(void) {
    printf("\n  Aftermarket rim complete model selection\n");
    Buf f; f.n=0;
    const float p[6][3]={{-1,0,-1},{1,0,-1},{1,0,1},{-1,0,1},{0,.2f,0},{0,-.2f,0}};
    const uint16_t idx[]={0,1,2,0,2,3,1,4,2,1,5,2};
    const uint32_t tex[]={0x12345678,0x87654321};
    const SubSpec sub[]={{6,0,0,0},{6,1,0,6}};
    object(&f,"BBS_STYLE01_15_23_A",tex,2,NULL,0,sub,2,p,6,idx,12);
    object(&f,"BBS_STYLE01_15_23_B",tex,2,NULL,0,NULL,0,p,6,idx,3);
    object(&f,"BBS_STYLE01_16_24_A",tex,2,NULL,0,sub,2,p,6,idx,12);
    N2CarConfig cfg={.hood_style=1,.wheel_style_id=1}; N2Scene s;
    n2_load_car(f.b,f.n,&s,tex,2,&cfg);
    chk("fixture has two complete models after LOD selection",s.count==4);
    uint32_t tier=s.meshes[0].tierid;
    chk("selected rim keeps both material slices",n2_rim_select_tier(&s)==2);
    chk("selected rim retains all source triangles, including large faces",total_nidx(&s)==12);
    if (s.count==2) {
        chk("no second size or lower LOD is stacked",s.meshes[0].tierid==tier && s.meshes[1].tierid==tier);
        chk("per-slice texture keys remain intact",s.meshes[0].texkey==tex[0] && s.meshes[1].texkey==tex[1]);
        chk("selection leaves vertex and UV buffers untouched",!memcmp(s.meshes[0].verts,s.meshes[1].verts,6*5*sizeof(float)));
        chk("selection leaves index ranges untouched",!memcmp(s.meshes[0].idx,idx,6*sizeof(uint16_t)) && !memcmp(s.meshes[1].idx,idx+6,6*sizeof(uint16_t)));
        chk("selecting an already selected rim is idempotent",n2_rim_select_tier(&s)==2);
    }
    n2_free_scene(&s);
    chk("missing library remains an empty fallback",n2_rim_select_tier(&s)==0 && n2_rim_select_tier(NULL)==0);

    static const char *const size[]={"BBS_STYLE01_15_23_A","BBS_STYLE01_17_25_A","BBS_STYLE01_19_25_A","BBS_STYLE01_20_26_A"};
    static const struct {float tyre;const char *want;} pick[]={{.292f,"15_23"},{.317f,"19_25"},{.338f,"20_26"},{.429f,"20_26"}};
    int right=1;
    for(int k=0;k<4;k++) {
        Buf lib;lib.n=0;char name[64]="";
        for(int i=0;i<4;i++)object(&lib,size[i],tex,2,NULL,0,sub,2,p,6,idx,12);
        n2_load_car(lib.b,lib.n,&s,tex,2,&cfg);
        int n=n2_rim_select_size(lib.b,&s,pick[k].tyre);
        if(n)n2_car_mesh_name(lib.b,s.meshes[0].car_source,s.meshes[0].car_source+n2_u32(lib.b+s.meshes[0].car_source-4),name);
        right &= n==2 && strstr(name,pick[k].want)!=NULL;
        n2_free_scene(&s);
    }
    chk("the tyre nearest the car's own decides the size, with its largest rim",right);
}

/* Car offset-slot TPK, literal-only JDLZ payload: exercise the same loader
 * used by stock tyres and aftermarket rims, not the world TPK decoder. */
/* Driver head billboards: INTERIOR + authored DRIVER (blend) or TRAFFIC_DRIVER*
 * (cutout) texture. Fleet census: 42 such slices; none on painted/glass parts. */
static void driver_head_cutout_test(void) {
    printf("\n  In-car driver head is alpha-tested\n");
    chk("a body decal is blended over the paint", n2_car_blended_decal(N2_CAR_BODY,N2_MAT_DECAL) && n2_car_blended_decal(N2_CAR_MISC,N2_MAT_DECAL));
    chk("paint and interior are not blended decals", !n2_car_blended_decal(N2_CAR_BODY,N2_MAT_CARSKIN) && !n2_car_blended_decal(N2_CAR_INTERIOR,N2_MAT_DECAL));
    chk("INTERIOR + blend texture (DRIVER) is cut out", n2_car_cutout(N2_CAR_INTERIOR, N2_DRAW_BLEND,N2_MAT_INTERIOR));
    chk("INTERIOR + cutout texture (TRAFFIC_DRIVER*) is cut out", n2_car_cutout(N2_CAR_INTERIOR, N2_DRAW_CUTOUT,N2_MAT_INTERIOR));
    chk("INTERIOR + opaque texture stays opaque", !n2_car_cutout(N2_CAR_INTERIOR, N2_DRAW_OPAQUE,N2_MAT_INTERIOR));
    chk("BODY decal texture keeps its paint path", !n2_car_cutout(N2_CAR_BODY, N2_DRAW_BLEND,N2_MAT_CARSKIN));
    chk("DECAL tow-hook card discards its transparent background",
        n2_car_cutout(N2_CAR_BODY,N2_DRAW_BLEND,N2_MAT_DECAL));
    chk("DECAL trim cutout discards its transparent background",
        n2_car_cutout(N2_CAR_MISC,N2_DRAW_CUTOUT,N2_MAT_DECAL));
    chk("DECAL retains its geometry category for bounds and physical fitting",
        n2_mat_class(N2_MAT_DECAL,N2_CAR_BODY)==N2_CAR_BODY);
    chk("DECAL uses its pixel mask even when the TPK mode says opaque",
        n2_car_cutout(N2_CAR_BODY,N2_DRAW_OPAQUE,N2_MAT_DECAL));
    chk("unknown material alpha cannot cut holes in the painted body",
        !n2_car_cutout(N2_CAR_BODY,N2_DRAW_BLEND,0));
}
static void car_texture_alpha_test(void) {
    printf("\n  Car texture cutout metadata and portable alpha\n");
    for (int mode=0;mode<6;mode++) {
        int bgra=mode==2||mode==4, truncated=mode==3, short_blocks=mode==5;
        unsigned char raw[256]={0};
        const uint32_t key=0x12345678; const int p=0xc0;
        int nraw=p+(truncated?0x28:0x34);
        if (bgra) {
            for (int i=0;i<16;i++) {raw[i*4]=32;raw[i*4+1]=64;raw[i*4+2]=128;raw[i*4+3]=i?255:0;}
            if(mode==4)raw[7]=128;
        } else { /* c0 <= c1, index 3 on the first pixel only when cutout */
            raw[2]=255;raw[3]=255;raw[4]=mode==1?3:0;
        }
        memcpy(raw+p,&key,4);raw[p+0x20]=4;raw[p+0x22]=4;
        if(short_blocks)raw[p+0x20]=raw[p+0x22]=32;
        raw[p+0x26]=bgra?0x20:0x22;
        if (!truncated) {raw[p+0x31]=mode?1:0;raw[p+0x33]=1;}
        if(mode==4){raw[p+0x2d]=5;raw[p+0x31]=2;raw[p+0x32]=1;raw[p+0x33]=0;}
        Buf z={.n=0};bstr(&z,"JDLZ");bu32(&z,0x1002);bu32(&z,nraw);bu32(&z,0);
        for(int i=0;i<nraw;i++) {
            if(i%8==0)z.b[z.n++]=0; /* eight literals */
            if(i==0)z.b[z.n++]=0;   /* unused back-reference flags */
            z.b[z.n++]=raw[i];
        }
        uint32_t enc=(uint32_t)z.n;memcpy(z.b+12,&enc,4);
        Buf slots={.n=0},hdr={.n=0},file={.n=0};
        bu32(&slots,key);bu32(&slots,40);bu32(&slots,enc);bu32(&slots,nraw);
        bu32(&slots,nraw-p+0x88);bu32(&slots,0);
        chunk(&hdr,0x33310003,&slots);chunk(&file,0xb3310000,&hdr);bbytes(&file,z.b,z.n);
        N2Tex t;int ok=n2_load_car_tex_by_key(file.b,file.n,key,&t);
        if(short_blocks) {
            chk("undersized DXT1 base level is rejected",!ok);
            chk("rejected base level leaves no allocated outputs",!t.rgb && !t.alpha && !t.dxt);
            continue;
        }
        chk("car offset-slot texture decodes",ok);
        if(!ok)continue;
        chk("car record draw mode is preserved or safely defaults",
            n2_tex_mode(&t)==(mode==4?N2_DRAW_BLEND:(mode==1||bgra)?N2_DRAW_CUTOUT:N2_DRAW_OPAQUE));
        if(mode==1||bgra) {
            chk("transparent and opaque source texels remain distinct",
                t.alpha && t.alpha[0]==0 && t.alpha[1]==(mode==4?128:255));
        } else chk("fully opaque DXT1 keeps the RGB fallback",!t.alpha);
        if(!bgra)chk("GPU DXT1 blocks remain byte-identical",
            t.dxtfmt==1 && t.dxt && !memcmp(t.dxt,raw,8));
        free(t.rgb);free(t.alpha);free(t.dxt);
    }
}

static void wheel_material_identity_test(void) {
    const char *names[]={"TEST_KIT00_FRONT_WHEEL_A","TEST_STYLE01_15_23_A"};
    uint32_t tex[]={0xabcdef01u},mat[]={N2_MAT_RUBBER,N2_MAT_MAGSILVER};
    float pos[3][3]={{0,0,0},{1,0,0},{0,1,0}};
    uint16_t idx[]={0,1,2,2,1,0};
    printf("\n  Wheel material identity through same-category ranges\n");
    for(int name=0;name<2;name++)for(int bad=0;bad<3;bad++) {
        Buf f={.n=0};SubSpec sub[]={{3,0,0,0},{3,0,1,3}};
        if(bad==1)sub[1].start=4; /* invalid partition: no trusted material */
        if(bad==2)sub[1].matid=99; /* preserve valid range, unknown identity */
        object(&f,names[name],tex,1,mat,2,sub,2,pos,3,idx,6);
        N2CarConfig cfg={.hood_style=1,.wheel_style_id=1};N2Scene sc;
        n2_load_car(f.b,f.n,&sc,tex,1,&cfg);
        chk("source coverage is unchanged",total_nidx(&sc)==6);
        if(bad==1)chk("malformed partition has no trusted material",
            sc.count==1 && sc.meshes[0].car_material==0);
        else {
            chk("rubber and metal keep separate ranges with one texture/category",
                sc.count==2 && sc.meshes[0].cat==sc.meshes[1].cat &&
                sc.meshes[0].texkey==tex[0] && sc.meshes[1].texkey==tex[0]);
            chk("material slots survive parsing; invalid slot remains unknown",
                sc.count==2 && sc.meshes[0].car_material==mat[0] &&
                sc.meshes[1].car_material==(bad==2?0:mat[1]));
            chk("exact indices survive material splitting",sc.count==2 &&
                !memcmp(sc.meshes[0].idx,idx,6) && !memcmp(sc.meshes[1].idx,idx+3,6));
        }
        n2_free_scene(&sc);
    }
}

static void exhaust_attachment_test(void) {
    printf("\n  Exhaust socket assembly after kit/LOD selection\n");
    float pos[3][3]={{0,0,0},{.2f,0,0},{0,.1f,.1f}};
    uint16_t idx[]={0,1,2,2,1,0};
    uint32_t tex[]={0xabcdef01u},mat[]={N2_MAT_MAGCHROME,N2_MAT_INTERIOR};
    SubSpec sub[]={{3,0,0,0},{3,0,1,3}};
    for(int kit=0;kit<2;kit++)for(int mode=0;mode<7;mode++) {
        Buf f={.n=0};
        object(&f,"TEST_KIT00_EXHAUST_A",tex,1,mat,2,sub,2,pos,3,idx,6);
        long source=8;
        for(int k=0;k<2;k++) {
            char name[64];snprintf(name,sizeof name,"TEST_KIT%02d_REAR_BUMPER_A",k);
            long start=f.n;
            object(&f,name,tex,1,NULL,0,NULL,0,pos,3,idx,3);
            Buf marks={.n=0};
            int count=mode==1 || mode==4?2:mode==3?0:1;
            for(int side=0;side<count;side++) {
                bu32(&marks,side && mode!=4?0xbd7cf15eu:0xbcf8a18bu);
                bu32(&marks,0);bu32(&marks,0);bu32(&marks,0);
                /* Socket +Z points rearward; reflected right socket mirrors Y. */
                float m[]={0,0,1,0, 0,side?-1.f:1.f,0,0, -1,0,0,0,
                           -2.f-k,side?-.5f:.5f,.1f,1};
                if(mode==2)m[0]=NAN;
                if(mode==4 && side)m[12]-=.2f; /* conflicting duplicate key */
                if(mode==5)m[0]=.5f; /* shear */
                for(int a=0;a<16;a++)bf32(&marks,m[a]);
            }
            if(mode==6)marks.n--; /* truncated marker record */
            chunk(&f,0x0013401au,&marks);
            uint32_t size=(uint32_t)(f.n-start-8);memcpy(f.b+start+4,&size,4);
        }
        N2CarConfig cfg={.body_kit=kit};N2Scene s;
        n2_load_car(f.b,f.n,&s,tex,1,&cfg);
        int n=0,ok=1;
        for(int i=0;i<s.count;i++)if(s.meshes[i].car_source==source) {
            N2Mesh *m=s.meshes+i;
            int reflected=n>=2;
            if(mode<2) {
                ok &= fabsf(m->verts[0]-(-2.f-kit))<1e-6f;
                ok &= fabsf(m->verts[1]-(reflected?-.5f:.5f))<1e-6f;
                ok &= fabsf(m->verts[2]-.1f)<1e-6f;
                ok &= fabsf(m->verts[5]-(-1.8f-kit))<1e-6f;
                ok &= fabsf(m->verts[11]-(reflected?-.6f:.6f))<1e-6f;
                ok &= m->idx[1]==idx[(n%2)*3+(reflected?2:1)];
            } else ok &= !memcmp(m->verts,pos[0],3*sizeof(float)) &&
                        !memcmp(m->idx,idx+(n%2)*3,3*sizeof(uint16_t));
            ok &= m->texkey==tex[0] && m->car_material==mat[n%2];
            ok &= m->authored_normals && m->verts[m->nverts*5+2]==1;
            for(int v=0;v<m->nverts;v++)ok &= m->verts[v*5+3]==0 && m->verts[v*5+4]==0;
            n++;
        }
        chk(mode<2?"selected kit socket places all slices, preserves materials/UVs/winding":
                   "invalid/missing/conflicting socket leaves source slices intact",ok);
        chk("single/dual socket geometry count is exact",n==(mode==1?4:2));
        n2_free_scene(&s);
    }
}

static void independent_parts_test(void) {
    Buf f={.n=0};
    float pos[3][3]={{0,0,0},{1,0,0},{0,1,1}};
    uint16_t idx[]={0,1,2};
    const char *families[]={"FRONT_BUMPER","REAR_BUMPER","SKIRT","HOOD",
                           "HEADLIGHT_LEFT","HEADLIGHT_RIGHT","BRAKELIGHT","ENGINE"};
    for(int part=0;part<8;part++)for(int style=0;style<3;style++) {
        char name[64];snprintf(name,sizeof name,"TEST_%s%02d_%s_A",part<3||!style?"KIT":"STYLE",style,families[part]);
        if(part==3 && style==2) {
            object(&f,"TEST_STYLE02_HOOD_LEFT_A",NULL,0,NULL,0,NULL,0,pos,3,idx,3);
            object(&f,"TEST_STYLE02_HOOD_RIGHT_A",NULL,0,NULL,0,NULL,0,pos,3,idx,3);
            continue;
        }
        object(&f,name,NULL,0,NULL,0,NULL,0,pos,3,idx,3);
    }
    N2CarConfig cfg={.body_kit=2};
    cfg.parts[N2_PART_FRONT]=2; /* KIT01, leaving rear/skirt on KIT02 */
    cfg.parts[N2_PART_HOOD]=103;cfg.parts[N2_PART_HEADLIGHT]=102;
    N2Scene s={0};n2_load_car(f.b,f.n,&s,NULL,0,&cfg);
    int count[N2_PART_COUNT]={0},ok=1;
    for(int i=0;i<s.count;i++) {
        N2Mesh *m=s.meshes+i;int p=m->car_part-1;
        if(p<0)continue;
        count[p]++;
        int expected=p==N2_PART_FRONT||p==N2_PART_HEADLIGHT?1:
                     p==N2_PART_REAR||p==N2_PART_SKIRT||p==N2_PART_HOOD?2:0;
        ok &= m->vnum==expected;
    }
    chk("independent front/rear/skirt/hood/lights keep their selected variants",ok);
    chk("changing headlights keeps both sides without duplicate stock lenses",count[N2_PART_HEADLIGHT]==2);
    chk("hood style does not select matching engine or taillight styles",count[N2_PART_ENGINE]==1 && count[N2_PART_TAILLIGHT]==1);
    chk("split hood replaces the whole stock skin without stacking",count[N2_PART_HOOD]==2 && s.count==9);
    n2_free_scene(&s);
    cfg.parts[N2_PART_FRONT]=1;
    n2_load_car(f.b,f.n,&s,NULL,0,&cfg);ok=1;
    for(int i=0;i<s.count;i++)if(s.meshes[i].car_part==N2_PART_FRONT+1)ok &= s.meshes[i].vnum==0;
    chk("stock front bumper overrides a non-stock kit preset",ok);
    n2_free_scene(&s);
    Buf names={.n=0},payload={.n=0};
    bstr(&payload,"NdTAd");bstr(&payload,"TEST_KIT16_REAR_BUMPER_A");bu32(&payload,0);
    chunk(&names,0x00134011u,&payload);
    char name[64];n2_car_mesh_name(names.b,0,names.n,name);
    chk("car names ignore mixed-case binary header runs",!strcmp(name,"TEST_KIT16_REAR_BUMPER_A"));
    chk("truncated long-car light names keep their modification slots",
        n2_car_part("LANCEREVO8_STYLE01_HEADLIGH")==N2_PART_HEADLIGHT &&
        n2_car_part("LANCEREVO8_STYLE01_BRAKELIG")==N2_PART_TAILLIGHT);
    Buf empty={.n=0},entry={.n=0};leaf_name(&entry,"TEST_KIT12_REAR_BUMPER_A");chunk(&empty,0x80134010u,&entry);
    static N2PartMenu menus[N2_PART_COUNT];
    n2_mod_catalog_walk(empty.b,0,empty.n,0,menus);
    chk("named placeholders without geometry are not offered",menus[N2_PART_REAR].count==0);
}

static void wheel_tyre_rounding_test(void) {
    printf("\n  GPU tyre arcs keep source physics geometry unchanged\n");
    const float angle=3.14159265f/10;
    float verts[32]={1,-.2f,0,0,0, cosf(angle),-.2f,sinf(angle),1,0,
                   cosf(angle),.2f,sinf(angle),1,1, 1,.2f,0,0,1};
    uint16_t idx[]={0,1,2,0,2,3};
    N2Mesh source={0}, rounded={0};
    source.verts=verts; source.idx=idx; source.nverts=4; source.nidx=6;
    source.authored_normals=1;
    source.car_mount=N2_MOUNT_WHEEL; source.car_material=N2_MAT_RUBBER;
    float saved[20],bb[6],after[6];memcpy(saved,verts,sizeof saved);n2_mesh_bbox(&source,bb);
    chk("tyre arc refinement succeeds",n2_round_wheel_tyre(&source,&rounded));
    if(!rounded.verts)return;
    chk("two subdivisions share edge midpoints",rounded.nidx==96 && rounded.nverts==25);
    chk("generated tyre pool cannot reuse source normals",!rounded.authored_normals);
    source.authored_normals=0;
    int arc=1,uv=1,winding=1;
    for(int j=0;j<rounded.nverts;j++){
        const float *v=rounded.verts+5*j;
        arc &= fabsf(hypotf(v[0],v[2])-1)<1e-6f;
        uv &= fabsf(atan2f(v[2],v[0])/angle-v[3])<1e-5f &&
              fabsf((v[1]+.2f)/.4f-v[4])<1e-5f;
    }
    for(int j=0;j<rounded.nidx;j+=3){
        const float *a=rounded.verts+5*rounded.idx[j],*b=rounded.verts+5*rounded.idx[j+1],
                    *c=rounded.verts+5*rounded.idx[j+2];
        float nx=(b[1]-a[1])*(c[2]-a[2])-(b[2]-a[2])*(c[1]-a[1]);
        float nz=(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);
        winding &= nx*a[0]+nz*a[2]<0;
        for(int k=0;k<3;k++){
            const float *p=rounded.verts+5*rounded.idx[j+k],*q=rounded.verts+5*rounded.idx[j+(k+1)%3];
            arc &= fabsf(atan2f(p[0]*q[2]-p[2]*q[0],p[0]*q[0]+p[2]*q[2]))<=angle*.25f+1e-6f;
        }
    }
    chk("rounded edges follow the radius with quarter-size angular steps",arc);
    chk("tyre width, UV seams and winding are retained",uv && winding);
    n2_mesh_bbox(&source,after);
    chk("source vertices, indices and physics bounds are unchanged",
        !memcmp(saved,verts,sizeof saved) && !memcmp(bb,after,sizeof bb) &&
        source.nidx==6 && source.nverts==4 && source.idx==idx && source.verts==verts);
    free(rounded.verts);free(rounded.idx);memset(&rounded,0,sizeof rounded);
    source.car_material=N2_MAT_MAGSILVER;
    chk("rim spokes are not rounded into a barrel",!n2_round_wheel_tyre(&source,&rounded));
    source.car_material=N2_MAT_RUBBER;source.car_mount=N2_MOUNT_BODY;
    chk("non-wheel rubber is unchanged",!n2_round_wheel_tyre(&source,&rounded));
    source.car_mount=N2_MOUNT_WHEEL;idx[0]=99;
    chk("invalid indices fall back without output allocation",!n2_round_wheel_tyre(&source,&rounded) && !rounded.verts);
    idx[0]=0;verts[0]=0;
    chk("axis-crossing geometry is preserved",!n2_round_wheel_tyre(&source,&rounded));

    /* One side of a seven-sided barrel, plus a separate flat backing slice. */
    float a=2*3.14159265f/7;
    float inside[]={1,-.2f,0,0,0, cosf(a),-.2f,sinf(a),1,0,
                    cosf(a),.2f,sinf(a),1,1, 1,.2f,0,0,1,
                    1,-.2f,0,0,0, 1.2f,-.2f,0,1,0,
                    1.2f*cosf(angle),-.2f,1.2f*sinf(angle),1,1,
                    cosf(angle),-.2f,sinf(angle),0,1};
    uint16_t faces[]={0,1,2,0,2,3,4,5,6,4,6,7};
    float saved_inside[40];memcpy(saved_inside,inside,sizeof inside);
    source.verts=inside;source.idx=faces;source.nverts=8;source.nidx=12;
    source.car_material=N2_MAT_INTERIOR;
    chk("seven-sided inner barrel is refined",n2_round_wheel_tyre(&source,&rounded));
    if(!rounded.verts)return;
    int wall=1;
    for(int j=0;j<rounded.nidx-6;j+=3)for(int k=0;k<3;k++){
        const float*p=rounded.verts+5*rounded.idx[j+k],*q=rounded.verts+5*rounded.idx[j+(k+1)%3];
        wall &= fabsf(hypotf(p[0],p[2])-1)<1e-6f && p[1]>=-.200001f && p[1]<=.200001f;
        wall &= fabsf(atan2f(p[0]*q[2]-p[2]*q[0],p[0]*q[0]+p[2]*q[2]))<=a/8+1e-6f;
        wall &= fabsf(atan2f(p[2],p[0])/a-p[3])<1e-5f;
    }
    chk("inner barrel reaches 56 sides without shrinking the brake opening",wall && rounded.nidx==390);
    chk("flat backing faces and their UVs remain byte-identical",
        !memcmp(rounded.idx+rounded.nidx-6,faces+6,6*sizeof(uint16_t)) &&
        !memcmp(rounded.verts+20,inside+20,20*sizeof(float)));
    chk("barrel refinement leaves CPU source geometry unchanged",
        !memcmp(inside,saved_inside,sizeof inside) && source.nverts==8 && source.nidx==12);
    free(rounded.verts);free(rounded.idx);memset(&rounded,0,sizeof rounded);
    source.car_mount=N2_MOUNT_BODY;
    chk("cabin interior is excluded from barrel refinement",!n2_round_wheel_tyre(&source,&rounded));
    source.car_mount=N2_MOUNT_FRONT_BRAKE;
    chk("brake geometry is excluded from barrel refinement",!n2_round_wheel_tyre(&source,&rounded));
    source.car_mount=N2_MOUNT_WHEEL;source.idx=faces+6;source.nidx=6;
    chk("flat-only backings need no refinement",!n2_round_wheel_tyre(&source,&rounded));
}

static void wheel_backing_opening_test(void) {
    printf("\n  Wheel backing opening preserves the authored barrel\n");
    Buf f={.n=0};
    const float p[][3]={{1,-.2f,0},{.6f,.2f,0},{0,.2f,.6f},{0,-.2f,1},
        {-1,.2f,-1},{1,.2f,-1},{1,.2f,1},{-1,.2f,1},
        {.6f,.1f,0},{.6f,.2f,0},{0,.1f,.6f}};
    const uint16_t indices[]={0,1,2,0,2,3,4,5,6,4,6,7,8,9,10};
    const uint32_t tex[]={0x12345678}, mat[]={N2_MAT_RUBBER,N2_MAT_INTERIOR};
    const SubSpec sub[]={{6,0,0,0},{9,0,1,6}};
    object(&f,"TEST_TIRE_FRONT_A",tex,1,mat,2,sub,2,p,11,indices,15);
    N2Scene s;
    n2_load_car(f.b,f.n,&s,tex,1,NULL);
    chk("backing fixture retains tyre and interior slices",s.count==2);
    if(s.count!=2){n2_free_scene(&s);return;}
    for(int i=0;i<s.count;i++) n2_prepare_wheel_mesh(s.meshes+i);
    N2Mesh *m=s.meshes+1;
    float original[55], tyre[55], before[6], after[6];
    memcpy(original,m->verts,sizeof original);memcpy(tyre,s.meshes[0].verts,sizeof tyre);
    n2_mesh_bbox(m,before);
    float *oldverts=m->verts; uint16_t *oldidx=m->idx;
    s.meshes[0].car_material=0;
    chk("unknown tyre material leaves backing untouched",!n2_open_wheel_backing(&s,1) &&
        m->verts==oldverts && m->idx==oldidx);
    s.meshes[0].car_material=N2_MAT_RUBBER;
    s.meshes[0].tierid++;
    chk("another wheel tier cannot supply the opening",!n2_open_wheel_backing(&s,1));
    s.meshes[0].tierid--;
    m->verts[4*5+1]+=.1f;
    chk("nonplanar backing is preserved",!n2_open_wheel_backing(&s,1));
    memcpy(m->verts,original,sizeof original);
    uint16_t saved_corner=m->idx[4];m->idx[4]=m->idx[1];
    chk("overlapping triangles are not treated as a backing quad",!n2_open_wheel_backing(&s,1));
    m->idx[4]=saved_corner;
    int oldcount=m->nverts;m->nverts=65535;
    chk("u16 vertex limit leaves backing untouched",!n2_open_wheel_backing(&s,1));
    m->nverts=oldcount;
    chk("recognised rear quad becomes an open ring",n2_open_wheel_backing(&s,1)==1);
    if(m->nverts==oldcount){n2_free_scene(&s);return;}
    n2_mesh_bbox(m,after);
    chk("wheel bounds and original vertex/UV pool are unchanged",
        !memcmp(before,after,sizeof before) && !memcmp(original,m->verts,sizeof original));
    chk("tyre geometry and texture/material attribution are unchanged",
        !memcmp(tyre,s.meshes[0].verts,sizeof tyre) && m->texkey==tex[0] &&
        m->car_material==N2_MAT_INTERIOR);
    chk("existing barrel triangle survives exactly",m->nidx>3 &&
        !memcmp(m->idx,indices+12,3*sizeof(uint16_t)));
    int clear=1,plane=1,winding=1;
    for(int j=3;j<m->nidx;j+=3){
        const float *a=m->verts+5*m->idx[j], *b=m->verts+5*m->idx[j+1],
                    *c=m->verts+5*m->idx[j+2];
        winding &= (b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0])<0;
        for(int k=0;k<3;k++){
            const float *v=m->verts+5*m->idx[j+k],*w=m->verts+5*m->idx[j+(k+1)%3];
            float dx=w[0]-v[0], dz=w[2]-v[2];
            float t=fmaxf(0,fminf(1,-(v[0]*dx+v[2]*dz)/(dx*dx+dz*dz)));
            clear &= hypotf(v[0]+t*dx,v[2]+t*dz)>=.6f-1e-5f;
            plane &= fabsf(v[1]+.2f)<1e-6f;
        }
    }
    chk("every ring edge clears the measured tyre opening",clear);
    chk("ring stays on the recessed backing plane with original winding",plane && winding);
    oldverts=m->verts;oldidx=m->idx;
    chk("generated backing derives normals from its new topology",!m->authored_normals);
    chk("opening is idempotent",!n2_open_wheel_backing(&s,1) && m->verts==oldverts && m->idx==oldidx);
    n2_free_scene(&s);
    n2_load_car(f.b,f.n,&s,tex,1,NULL);
    int stock=n2_car_prepare_wheels(&s);
    chk("stock load/reload preparation opens the backing",stock>=0 && s.meshes[1].nverts>11);
    n2_free_scene(&s);
}

static void headlight_material_test(void) {
    Buf f={.n=0};
    const float p[][3]={{2,.4f,.5f},{2,.7f,.5f},{2,.5f,.7f},
        {1.8f,.45f,.55f},{1.8f,.6f,.55f},{1.8f,.5f,.65f},{99,99,99}};
    const uint16_t idx[]={0,1,2,3,4,5};
    const uint32_t tex[]={7},mat[]={N2_MAT_HEADLIGHTGLASS,N2_MAT_CHROME};
    const SubSpec sub[]={{3,0,0,0},{3,0,1,3}};
    object(&f,"TESTCAR_KIT00_HEADLIGHT_LEFT_A",tex,1,mat,2,sub,2,p,7,idx,6);
    N2CarConfig cfg={0};N2Scene s;
    n2_load_car(f.b,f.n,&s,tex,1,&cfg);
    chk("lamp cover and chrome retain separate material ranges",s.count==2 &&
        s.meshes[0].car_material==N2_MAT_HEADLIGHTGLASS && s.meshes[1].car_material==N2_MAT_CHROME);
    if(s.count==2) {
        float anchors[4][4];n2_car_light_anchors(&s,anchors);
        chk("small indexed lens anchors exclude housing/shared unused vertices",anchors[0][3]==1 &&
            fabsf(anchors[0][0]-2.015f)<1e-5f && fabsf(anchors[0][1]-.55f)<1e-5f && fabsf(anchors[0][2]-.6f)<1e-5f);
        chk("absent lamps never create guessed light sources",!anchors[1][3] && !anchors[2][3] && !anchors[3][3]);
        chk("headlight glass and chrome do not glow as bulbs",!n2_headlight_emitter(&s,0) && !n2_headlight_emitter(&s,1));
    }
    n2_free_scene(&s);
}

/* A tail light is an ASSEMBLY. Its material hashes were cracked with the same
   h=h*33+c convention the repo already proves for CARSKIN/WINDSHIELD, so pin
   each constant to the name it came from -- a drifted constant would silently
   turn a lens into trim (dark lamp) or trim into a lens (glowing chrome). */
static uint32_t mat_hash(const char *s) {
    uint32_t h = 0xFFFFFFFFu;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) h = h*33u + *p;
    return h;
}
static void brakelight_material_test(void) {
    printf("  tail-light assembly materials\n");
    chk("hash convention still reproduces the two proven constants",
        mat_hash("CARSKIN") == N2_MAT_CARSKIN &&
        mat_hash("WINDSHIELD") == N2_MAT_WINDSHIELD);
    chk("shared traffic and window-mask names match source hashes",
        mat_hash("TRAFFICWINDOWS")==N2_MAT_TRAFFICWINDOWS &&
        mat_hash("WINDOWMASK")==N2_MAT_WINDOWMASK);
    chk("DECAL source name matches the tow-hook/badge material hash",
        mat_hash("DECAL")==N2_MAT_DECAL);
    chk("GRILL source name matches the unpainted grille material hash",
        mat_hash("GRILL")==N2_MAT_GRILL);
    chk("literal INTERIOR name matches the additional cabin hash",
        mat_hash("INTERIOR")==N2_MAT_INTERIOR_NAMED);
    chk("BRAKELIGHT constant is the hash of \"BRAKELIGHT\"",
        mat_hash("BRAKELIGHT") == N2_MAT_BRAKELIGHT);
    chk("BRAKELIGHTGLASS constant is the hash of \"BRAKELIGHTGLASS\"",
        mat_hash("BRAKELIGHTGLASS") == N2_MAT_BRAKELIGHTGLASS);
    chk("CLEARPLASTIC constant is the hash of \"CLEARPLASTIC\"",
        mat_hash("CLEARPLASTIC") == N2_MAT_CLEARPLASTIC);
    chk("ALUMINUM constant is the hash of \"ALUMINUM\"",
        mat_hash("ALUMINUM") == N2_MAT_ALUMINUM);
    chk("CARBONFIBRE constant is the hash of \"CARBONFIBRE\"",
        mat_hash("CARBONFIBRE") == N2_MAT_CARBONFIBRE);

    chk("the lens emits", n2_brakelight_lens(N2_MAT_BRAKELIGHT));
    chk("the second, measurement-named lens emits",
        n2_brakelight_lens(N2_MAT_BRAKELIGHT_B));
    chk("an untrusted/mixed material keeps emitting (no dark lamp)",
        n2_brakelight_lens(0));
    chk("black trim does not emit", !n2_brakelight_lens(N2_MAT_MOLDINGS) &&
                                    !n2_brakelight_lens(N2_MAT_DULLPLASTIC));
    chk("chrome, aluminium and carbon do not emit",
        !n2_brakelight_lens(N2_MAT_CHROME) &&
        !n2_brakelight_lens(N2_MAT_ALUMINUM) &&
        !n2_brakelight_lens(N2_MAT_CARBONFIBRE));
    chk("the clear cover is not itself the emitter",
        !n2_brakelight_lens(N2_MAT_BRAKELIGHTGLASS) &&
        !n2_brakelight_lens(N2_MAT_CLEARPLASTIC));

    chk("rear clear covers go to the cover pass, not the opaque pass",
        n2_lamp_clear_cover(N2_CAR_BRAKELIGHT, N2_MAT_BRAKELIGHTGLASS) &&
        n2_lamp_clear_cover(N2_CAR_BRAKELIGHT, N2_MAT_CLEARPLASTIC));
    chk("head-lamp glass and clear plastic use the transparent cover pass",
        n2_lamp_clear_cover(N2_CAR_LIGHT,N2_MAT_HEADLIGHTGLASS) &&
        n2_lamp_clear_cover(N2_CAR_LIGHT,N2_MAT_CLEARPLASTIC));
    chk("a lens is never treated as a cover",
        !n2_lamp_clear_cover(N2_CAR_BRAKELIGHT, N2_MAT_BRAKELIGHT) &&
        !n2_lamp_clear_cover(N2_CAR_BRAKELIGHT, N2_MAT_BRAKELIGHT_B));
    chk("body and other classes never reach either lamp rule",
        !n2_lamp_clear_cover(N2_CAR_BODY, N2_MAT_BRAKELIGHTGLASS) &&
        !n2_lamp_clear_cover(N2_CAR_GLASS, N2_MAT_CLEARPLASTIC));
    printf("\n");
}

static void rear_plate_test(void) {
    const uint32_t tex[]={0x029a22f7u},mat[]={0x4c95c6f8u};
    const float pos[][3]={{-.01f,-.15f,0},{-.01f,.15f,0},{-.01f,-.15f,-.14f}};
    const uint16_t idx[]={0,1,2};const SubSpec sub[]={{3,0,0,0}};
    Buf plate={.n=0};object(&plate,"LICENSE_PLATE_STYLE01_A",tex,1,mat,1,sub,1,pos,3,idx,3);
    N2Leaf vb[1];int nv=0;n2_find_leaves(plate.b,0,plate.n,0x134b01u,vb,&nv,1);
    for(int i=0;i<3;i++) {
        float normal=-1,zero=0,u=.2f+i*.1f,v=.3f+i*.1f;
        unsigned char *p=plate.b+vb[0].off+3+i*36;
        memcpy(p+12,&normal,4);memcpy(p+20,&zero,4);memcpy(p+28,&u,4);memcpy(p+32,&v,4);
    }
    for(int kit=0;kit<2;kit++)for(int mode=0;mode<8;mode++) {
        Buf car={.n=0};
        for(int k=0;k<2;k++) {
            char name[64];snprintf(name,sizeof name,"TEST_KIT%02d_REAR_BUMPER_A",k);
            long start=car.n;object(&car,name,NULL,0,NULL,0,NULL,0,pos,3,idx,3);
            Buf marks={.n=0};int count=mode==2?0:mode==4?2:1;
            for(int copy=0;copy<count;copy++) {
                bu32(&marks,0xc805f7e0u);bu32(&marks,0);bu32(&marks,0);bu32(&marks,0);
                float m[]={0,0,1,0,0,mode==1?-1.f:1.f,0,0,-1,0,0,0,-2.f-k,.1f,.8f,1};
                if(mode==3)m[0]=NAN;
                if(mode==7)m[5]=.975f; /* Authored CIVIC KIT09 plate width scale. */
                if(copy)m[12]-=.1f;
                for(int a=0;a<16;a++)bf32(&marks,m[a]);
            }
            if(mode==5)marks.n--;
            chunk(&car,0x13401au,&marks);uint32_t bytes=(uint32_t)(car.n-start-8);
            memcpy(car.b+start+4,&bytes,4);
        }
        N2Scene s={0};N2CarConfig cfg={.body_kit=kit};n2_load_car(car.b,car.n,&s,tex,1,&cfg);
        int before=s.count;N2Mesh *saved=s.meshes;float *vertices=s.meshes[0].verts;
        N2CarProfile old_profile,new_profile;
        n2_car_profile(&s,"TEST",.7f,.7f,.8f,.1f,&old_profile);
        int got=n2_mod_plate_data(car.b,car.n,&s,plate.b,plate.n,mode==6?NULL:tex,mode==6?0:1);
        if(mode<2 || mode==7) {
            chk("rear plate adds one complete source model at the selected bumper",got==1 && s.count==before+1);
            if(got==1) {
                n2_car_profile(&s,"TEST",.7f,.7f,.8f,.1f,&new_profile);
                chk("visual plate cannot change body bounds, wheel fit or physics profile",
                    !memcmp(&old_profile,&new_profile,sizeof old_profile));
                N2Mesh *m=s.meshes+before;
                chk("rear plate source UV/material/texture and unpainted mount survive",
                    m->texkey==tex[0] && m->car_material==mat[0] && m->cat==N2_CAR_MECH &&
                    m->car_mount==N2_MOUNT_BODY && !m->car_source && !m->famkey &&
                    m->nidx==3 && m->authored_normals &&
                    fabsf(m->verts[3]-.2f)<1e-6f && fabsf(m->verts[14]-.5f)<1e-6f &&
                    fabsf(m->verts[m->nverts*5]+1)<1e-6f);
                chk("rear plate axes face rearward with its top at the source socket",
                    fabsf(m->verts[0]-(-2.f-kit-.01f))<1e-5f &&
                    fabsf(m->verts[1]-(.1f+(mode==1?.15f:mode==7?-.14625f:-.15f)))<1e-5f &&
                    fabsf(m->verts[2]-.8f)<1e-5f && fabsf(m->verts[12]-.66f)<1e-5f &&
                    m->idx[1]==(mode==1?2:1));
                chk("plate assembly is idempotent without moving the existing plate",
                    n2_mod_plate_data(car.b,car.n,&s,plate.b,plate.n,tex,1)==0 && s.count==before+1);
            }
        } else chk("absent/invalid plate socket or missing texture leaves car unchanged",
            got==(mode==2?0:-1) && s.count==before && s.meshes==saved && s.meshes[0].verts==vertices);
        n2_free_scene(&s);
    }
    float skin[]={-2.056f,-.5f,.3f,0,0, -1.936f,-.5f,.9f,0,0,
                  -1.936f,.5f,.9f,0,0, -2.056f,.5f,.3f,0,0};
    uint16_t faces[]={0,1,2,0,2,3};
    N2Mesh body={.verts=skin,.idx=faces,.nverts=4,.nidx=6,
                 .car_material=0x19e0ecbeu,.car_mount=N2_MOUNT_BODY};
    N2Scene traffic={.meshes=&body,.count=1};float frame[16];
    chk("socketless traffic plate follows its actual sloped rear skin",
        n2_mod_plate_frame(NULL,0,&traffic,frame)==1 && frame[8]<-.98f && frame[10]>.19f &&
        fabsf(frame[12]-(-2+.071f*frame[0]-.003f))<1e-5f &&
        fabsf(frame[14]-(.58f+.071f*frame[2]))<1e-5f);
    body.car_material=N2_MAT_CARSKIN;
    chk("socketless player body is never assigned a traffic mount",n2_mod_plate_frame(NULL,0,&traffic,frame)==0);
    body.car_material=0x19e0ecbeu;body.car_mount=N2_MOUNT_WHEEL;
    chk("traffic wheel surface cannot supply a rear plate mount",n2_mod_plate_frame(NULL,0,&traffic,frame)==0);
    body.car_mount=N2_MOUNT_BODY;faces[0]=4;
    chk("invalid traffic indices reject the mount",n2_mod_plate_frame(NULL,0,&traffic,frame)==-1);
    faces[0]=0;skin[0]=NAN;
    chk("nonfinite traffic skin rejects the mount",n2_mod_plate_frame(NULL,0,&traffic,frame)==-1);
    skin[0]=-2.056f;skin[1]=.3f;skin[6]=.3f;
    chk("traffic mount requires skin across the plate footprint",n2_mod_plate_frame(NULL,0,&traffic,frame)==0);
}

static void stock_attachment_and_trim_test(void) {
    chk("authored GRILL surfaces do not receive body paint or vinyl",
        n2_car_dark_trim(N2_MAT_GRILL));
    chk("grille shading cannot change the source geometry category",
        n2_mat_class(N2_MAT_GRILL,N2_CAR_BODY)==N2_CAR_BODY);
    chk("grille shading cannot recolor paint, badges or chrome",
        !n2_car_dark_trim(N2_MAT_CARSKIN) && !n2_car_dark_trim(N2_MAT_DECAL) &&
        !n2_car_dark_trim(N2_MAT_CHROME) && !n2_car_metal_trim(N2_MAT_GRILL));
    chk("chrome/aluminium stay unpainted; glass, plastic and body paint stay distinct",
        n2_car_metal_trim(N2_MAT_CHROME) && n2_car_metal_trim(N2_MAT_ALUMINUM) &&
        n2_car_metal_trim(N2_MAT_MAGCHROME) && n2_car_metal_trim(N2_MAT_MAGSILVER) &&
        !n2_car_metal_trim(N2_MAT_CARSKIN) && !n2_car_metal_trim(N2_MAT_WINDSHIELD) &&
        !n2_car_metal_trim(N2_MAT_DULLPLASTIC) && !n2_car_metal_trim(0));

    Buf f={.n=0};
    const float pos[][3]={{0,0,0},{.2f,0,0},{0,.1f,.1f}};
    const uint16_t idx[]={0,1,2,2,1,0};
    const uint32_t tex[]={7},mat[]={N2_MAT_CARSKIN,N2_MAT_DULLPLASTIC};
    const SubSpec sub[]={{3,0,0,0},{3,0,1,3}};
    object(&f,"TEST_KIT00_SPOILER_A",tex,1,mat,2,sub,2,pos,3,idx,6);
    long start=f.n;
    object(&f,"TEST_KIT00_TRUNK_A",tex,1,NULL,0,NULL,0,pos,3,idx,3);
    Buf marks={.n=0};
    bu32(&marks,0xc93b73fdu);bu32(&marks,0);bu32(&marks,0);bu32(&marks,0);
    float t[]={1,0,0,0, 0,-1,0,0, 0,0,1,0, -2,0,.8f,1};
    for(int a=0;a<16;a++)bf32(&marks,t[a]);
    chunk(&f,0x0013401au,&marks);
    uint32_t size=(uint32_t)(f.n-start-8);memcpy(f.b+start+4,&size,4);
    for(int pass=0;pass<2;pass++) {
        N2Scene s={0};n2_load_car(f.b,f.n,&s,tex,1,NULL);
        chk("paint and dark plastic retain separate slices with a shared texture",
            s.count==3 && s.meshes[0].car_material==N2_MAT_CARSKIN &&
            n2_car_dark_trim(s.meshes[1].car_material) && !n2_car_dark_trim(s.meshes[0].car_material));
        chk("stock spoiler mounts once per fresh load, preserving reflected winding and UVs",
            s.count==3 && fabsf(s.meshes[0].verts[0]+2)<1e-6f &&
            fabsf(s.meshes[1].verts[2]-.8f)<1e-6f &&
            fabsf(s.meshes[1].verts[11]+.1f)<1e-6f &&
            s.meshes[0].idx[1]==2 && s.meshes[0].verts[3]==0);
        n2_free_scene(&s);
    }
    N2Mesh meshes[3]={{.cat=N2_CAR_BRAKELIGHT,.tierid=1,.car_material=N2_MAT_BRAKELIGHT_B},
        {.cat=N2_CAR_BRAKELIGHT,.tierid=1,.car_material=N2_MAT_BRAKELIGHT},
        {.cat=N2_CAR_BRAKELIGHT,.tierid=2,.car_material=N2_MAT_BRAKELIGHT_B}};
    N2Scene car={.meshes=meshes,.count=3};
    chk("explicit red lens excludes auxiliary surfaces in the same assembly only",
        !n2_car_tail_lens(&car,0) && n2_car_tail_lens(&car,1) && n2_car_tail_lens(&car,2));
    meshes[0].cat=meshes[1].cat=N2_CAR_LIGHT;
    meshes[1].car_material=N2_MAT_HEADLIGHT;
    chk("unknown headlamp surround does not glow beside an explicit bulb",
        !n2_headlight_emitter(&car,0) && n2_headlight_emitter(&car,1));
    meshes[1].tierid=3;
    chk("headlamps without the explicit hash retain their fallback emitter",
        n2_headlight_emitter(&car,0));
}

static void authored_normals_test(void) {
    Buf f={.n=0};
    const float pos[][3]={{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    const uint16_t idx[]={0,1,2,0,3,1};
    const uint32_t mat[]={N2_MAT_CARSKIN,N2_MAT_DULLPLASTIC};
    const SubSpec sub[]={{3,0,0,0},{3,0,1,3}};
    object(&f,"TEST_KIT00_BODY_A",NULL,0,mat,2,sub,2,pos,4,idx,6);
    N2Leaf leaf[1];int nl=0;n2_find_leaves(f.b,0,f.n,0x00134B01u,leaf,&nl,1);
    const float normal[]={.6f,0,.8f};
    if(nl==1) {
        long start=leaf[0].off+n2_skip_filler(f.b+leaf[0].off,(int)leaf[0].size);
        for(int v=0;v<4;v++)memcpy(f.b+start+v*36+12,normal,sizeof normal);
    }
    N2Scene scene={0};n2_load_car(f.b,f.n,&scene,NULL,0,NULL);
    int ok=nl==1 && scene.count==2;
    for(int i=0;i<scene.count;i++) {
        N2Mesh *m=scene.meshes+i;
        ok &= m->authored_normals;
        if(m->authored_normals)for(int v=0;v<m->nverts;v++)
            ok &= !memcmp(m->verts+m->nverts*5+v*3,normal,sizeof normal);
    }
    chk("material slices preserve the same authored normals at shared vertices",ok);
    if(scene.count==2 && scene.meshes[0].authored_normals) {
        N2Mesh *m=scene.meshes;
        const float socket[]={0,0,1,0, 0,1,0,0, 1,0,0,0, 7,8,9,1};
        n2_car_transform(m,socket,0);
        float *n=m->verts+m->nverts*5;
        chk("reflected sockets rotate normals without translating or negating them",
            fabsf(n[0]-.8f)<1e-6f && n[1]==0 && fabsf(n[2]-.6f)<1e-6f &&
            m->verts[0]==7 && m->verts[1]==8 && m->verts[2]==9 && m->idx[1]==2);
        n2_prepare_wheel_mesh(m);
        chk("wheel hub conversion also rotates authored normals",
            fabsf(n[0]+.8f)<1e-6f && fabsf(n[2]-.6f)<1e-6f);
        m=scene.meshes+1;n2_car_transform(m,socket,1);n=m->verts+m->nverts*5;
        chk("exhaust axis conversion applies to normals as well as positions",
            fabsf(n[0]+.6f)<1e-6f && n[1]==0 && fabsf(n[2]-.8f)<1e-6f);
    }
    n2_free_scene(&scene);
}

static int count_chunk(const unsigned char *d,uint32_t tag,long beg,long end,void *ctx) {
    (void)d;(void)beg;(void)end;
    (*(int *)ctx)++;
    return tag==42; /* reader-defined container, not a U2 magic convention */
}
static void recursive_chunks_test(void) {
    Buf flat={.n=0},nested={.n=0},outer={.n=0};
    const float pos[][3]={{0,0,0},{1,0,0},{0,1,0}};
    const uint16_t idx[]={0,1,2};
    const uint32_t mat[]={N2_MAT_CARSKIN};
    const SubSpec sub[]={{3,0,0,0}};
    object(&flat,"UNLISTED_KIT00_FRONT_BUMPER_A",NULL,0,mat,1,sub,1,pos,3,idx,3);
    /* Different wrapper names/depths must not require a car-name entry. */
    chunk(&nested,0x81234567u,&flat);
    chunk(&outer,0x8fedcba9u,&nested);
    N2Scene direct={0},wrapped={0};
    n2_load_car(flat.b,flat.n,&direct,NULL,0,NULL);
    n2_load_car(outer.b,outer.n,&wrapped,NULL,0,NULL);
    chk("unlisted car parses identically through nested containers",
        direct.count==1 && wrapped.count==1 &&
        direct.meshes[0].car_material==wrapped.meshes[0].car_material &&
        wrapped.meshes[0].authored_normals &&
        !memcmp(direct.meshes[0].verts,wrapped.meshes[0].verts,3*8*sizeof(float)) &&
        !memcmp(direct.meshes[0].idx,wrapped.meshes[0].idx,3*sizeof(uint16_t)));
    N2Leaf leaf[2];int n=0;n2_find_leaves(outer.b,0,outer.n,0x00134B01u,leaf,&n,2);
    chk("recursive leaf lookup preserves absolute source offsets",n==1 && leaf[0].off>16);
    static N2PartMenu menus[N2_PART_COUNT];memset(menus,0,sizeof menus);
    n2_mod_catalog_walk(outer.b,0,outer.n,0,menus);
    chk("modification catalog discovers the same nested part",menus[N2_PART_FRONT].count==1);
    n2_free_scene(&direct);n2_free_scene(&wrapped);

    Buf leafbuf={.n=0},empty={.n=0},custom={.n=0};
    chunk(&leafbuf,7,&empty);chunk(&custom,42,&leafbuf);
    int seen=0;
    chk("format reader chooses recursion independently of tag bits",
        asset_chunks_walk(custom.b,0,custom.n,count_chunk,&seen) && seen==2);
    seen=0;
    chk("partial chunk headers fail within the supplied range",
        !asset_chunks_walk(custom.b,0,7,count_chunk,&seen) && seen==0);
    uint32_t huge=UINT32_MAX;memcpy(custom.b+4,&huge,4);seen=0;
    chk("oversized payload rejected before invoking a decoder",
        !asset_chunks_walk(custom.b,0,custom.n,count_chunk,&seen) && seen==0);
    custom.n=0;chunk(&custom,42,&leafbuf);memcpy(custom.b+12,&huge,4);seen=0;
    chk("nested child cannot escape its parent",
        !asset_chunks_walk(custom.b,0,custom.n,count_chunk,&seen) && seen==1);
    n=0;n2_find_leaves(custom.b,0,custom.n,42,leaf,&n,1);
    chk("a matching container is returned as an opaque leaf",n==1 && leaf[0].off==8);

    custom.n=0;
    for(int depth=0;depth<70;depth++) { nested.n=0;chunk(&nested,42,&custom);custom=nested; }
    seen=0;
    chk("deep untrusted trees stop at the recursion limit",
        !asset_chunks_walk(custom.b,0,custom.n,count_chunk,&seen) && seen==64);
    n2_load_car(custom.b,7,&wrapped,NULL,0,NULL);
    chk("truncated car container emits no partial mesh",wrapped.count==0);
    n2_free_scene(&wrapped);
}

int main(int argc,char **argv) {
    physics_attr_test();
    if(argc>1)real_car_table_test(argv[1]);
    recursive_chunks_test();
    authored_normals_test();
    rear_plate_test();
    stock_attachment_and_trim_test();
    headlight_material_test();
    wheel_tyre_rounding_test();
    wheel_backing_opening_test();
    exhaust_attachment_test();
    independent_parts_test();
    wheel_material_identity_test();
    car_texture_alpha_test();
    driver_head_cutout_test();
    rim_tier_test();
    wide_body_test();
    rim_orientation_test();
    car_mount_test();
    textureless_car_color_test();
    roof_alternative_test();
    fleet_name_and_traffic_glass_test();
    brakelight_material_test();
    printf("MILESTONE 135  car material routing / complete-tier LOD regression\n\n");

    /* -------------------------------------------------------------------
     * Fixture A: one object, one shared/unresolved texture, two contiguous
     * 0x134B02 ranges whose matid selects CARSKIN then WINDSHIELD.
     * Expected: two emitted slices, N2_CAR_BODY then N2_CAR_GLASS, index
     * counts sum to the raw partition (12), no dropped/duplicated face.
     * ------------------------------------------------------------------- */
    printf("  A same texture, different material class (body + windshield)\n");
    {
        Buf f; f.n = 0;
        float pos[6][3] = {{0,0,0},{1,0,0},{0,1,0},{0,0,1},{1,0,1},{0,1,1}};
        uint16_t idx[6] = {0,1,2, 3,4,5};             /* two triangles */
        uint32_t tex[1] = {0xAAAAAAAAu};              /* one shared/unresolved slot */
        uint32_t mat[2] = {N2_MAT_CARSKIN, N2_MAT_WINDSHIELD};
        SubSpec sub[2] = {
            { 3, 0, 0, 0 },   /* tri 0: texslot 0, matslot 0 (CARSKIN) */
            { 3, 0, 1, 3 },   /* tri 1: same texslot 0, matslot 1 (WINDSHIELD) */
        };
        object(&f, "TESTCAR_KIT00_BODY_A", tex, 1, mat, 2, sub, 2, pos, 6, idx, 6);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
        printf("    emitted meshes: %d, total nidx: %ld (raw partition: 6)\n", n, total_nidx(&sc));
        chk("two slices emitted", n == 2);
        int ib = find_by_cat(&sc, N2_CAR_BODY), ig = find_by_cat(&sc, N2_CAR_GLASS);
        chk("a BODY slice exists",  ib >= 0);
        chk("a GLASS slice exists", ig >= 0);
        chk("index-count sum equals the raw partition (no drop/dup)", total_nidx(&sc) == 6);
        if (ib >= 0) chk("BODY slice has 3 indices (one triangle)", sc.meshes[ib].nidx == 3);
        if (ig >= 0) chk("GLASS slice has 3 indices (one triangle)", sc.meshes[ig].nidx == 3);
        for (int i = 0; i < sc.count; i++) { free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol); }
        free(sc.meshes);
    }

    printf("  F4 authored KIT/STYLE enumeration is sorted and unique\n");
    {
        const unsigned char names[] = "MIATA_KIT29_BODY_A MIATA_KIT01_BUMPER_A "
                                      "MIATA_KIT29_SKIRT_A MIATA_STYLE28_HOOD_A";
        int kits[8], styles[8];
        int nk = n2_car_variant_numbers(names, (long)sizeof names - 1, 1, kits, 8);
        int ns = n2_car_variant_numbers(names, (long)sizeof names - 1, 2, styles, 8);
        chk("KIT list contains unique sorted options",
            nk == 2 && kits[0] == 1 && kits[1] == 29);
        chk("STYLE list contains the authored style", ns == 1 && styles[0] == 28);
    }

    /* -------------------------------------------------------------------
     * Fixture H (M143): a structurally complete two-triangle material
     * partition followed by one orphan u16 index. The renderer cannot form a
     * triangle from that tail; the production GOLF_KIT00_TRUNK_A has this
     * exact shape (585 partitioned indices + one orphan). The useful ranges
     * must still split into BODY and GLASS instead of smearing the one
     * resolved badge texture over the whole trunk object.
     * ------------------------------------------------------------------- */
    printf("  H complete material partition with one trailing orphan index\n");
    {
        Buf f; f.n = 0;
        float pos[6][3] = {{0,0,0},{1,0,0},{0,1,0},{0,0,1},{1,0,1},{0,1,1}};
        uint16_t idx[7] = {0,1,2, 3,4,5, 0};
        uint32_t tex[2] = {0xAAAAAAAAu, 0xBBBBBBBBu};
        uint32_t keys[1] = {0xBBBBBBBBu};
        uint32_t mat[2] = {N2_MAT_CARSKIN, N2_MAT_WINDSHIELD};
        SubSpec sub[2] = {
            {3, 0, 0, 0},
            {3, 1, 1, 3},
        };
        object(&f, "TESTCAR_KIT00_TRUNK_A", tex, 2, mat, 2,
               sub, 2, pos, 6, idx, 7);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, keys, 1, NULL);
        chk("orphan tail does not force whole-object fallback", n == 2);
        chk("usable triangles retain BODY and GLASS material classes",
            count_by_cat(&sc, N2_CAR_BODY) == 1 &&
            count_by_cat(&sc, N2_CAR_GLASS) == 1);
        chk("orphan index is discarded; six partitioned indices remain",
            total_nidx(&sc) == 6);
        for (int i=0;i<sc.count;i++) {
            free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol);
        }
        free(sc.meshes);
    }

    /* -------------------------------------------------------------------
     * Fixture B: two spatially-overlapping detail tiers of one part family.
     * Lower tier ("_A"): one BODY slice only, 12 indices.
     * Higher tier ("_B"): BODY (30 idx) + an unmatched GLASS slice (6 idx),
     * 36 total -- more triangles, so it must win entire.
     * Expected: exactly the higher tier's slices survive (BODY + GLASS),
     * the lower tier's whole slice is gone, unmatched glass is NOT dropped.
     * ------------------------------------------------------------------- */
    printf("  B unmatched glass slice across two detail tiers\n");
    {
        Buf f; f.n = 0;
        /* lower tier: one whole-object BODY mesh, no split. Real (non-flat)
           bbox volume in all 3 axes -- n2_bbox_overlap treats a degenerate
           (zero-volume) box as never overlapping, by design (the safe
           direction for a genuinely flat quad), so a synthetic fixture needs
           real volume or the tier-competition this fixture exists to test
           never triggers at all. */
        float posA[6][3] = {{0,0,0},{2,0,0},{0,2,0},{2,0,0.5f},{2,2,0.5f},{0,2,0.5f}};
        uint16_t idxA[6] = {0,1,2, 3,4,5};
        object(&f, "TESTPART_KIT00_ROOF_A", NULL, 0, NULL, 0, NULL, 0, posA, 6, idxA, 6);

        /* higher tier: identical bbox footprint (guarantees full overlap),
           split BODY(10 tri)+GLASS(2 tri) */
        float posB[36][3];
        for (int i = 0; i < 36; i++) { posB[i][0] = (float)(i % 2) * 2.0f;
                                       posB[i][1] = (float)((i/2) % 2) * 2.0f;
                                       posB[i][2] = (float)((i/4) % 2) * 0.5f; }
        uint16_t idxB[36]; for (int i = 0; i < 36; i++) idxB[i] = (uint16_t)i;
        uint32_t texB[1] = {0xBBBBBBBBu};
        uint32_t matB[2] = {N2_MAT_CARSKIN, N2_MAT_WINDSHIELD};
        SubSpec subB[2] = { {30, 0, 0, 0}, {6, 0, 1, 30} };
        object(&f, "TESTPART_KIT00_ROOF_B", texB, 1, matB, 2, subB, 2, posB, 36, idxB, 36);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
        printf("    emitted meshes after LOD dedup: %d, total nidx: %ld\n", n, total_nidx(&sc));
        chk("winning tier's two slices survive, losing tier's one slice does not",
            n == 2);
        chk("a GLASS slice survives (the winning tier's unmatched slice)",
            count_by_cat(&sc, N2_CAR_GLASS) == 1);
        chk("a BODY slice survives", count_by_cat(&sc, N2_CAR_BODY) == 1);
        chk("retained index total equals the winning tier's raw total (36)",
            total_nidx(&sc) == 36);
        for (int i = 0; i < sc.count; i++) { free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol); }
        free(sc.meshes);
    }

    /* -------------------------------------------------------------------
     * Fixture C: two distinct, spatially SEPARATE source objects whose
     * fixed-width truncated part names collide (same first N chars).
     * Expected: tierid keeps them apart; neither deletes the other's slices,
     * even though both hash to the same namekey.
     * ------------------------------------------------------------------- */
    printf("  C truncated identical names on distinct, separate objects\n");
    {
        Buf f; f.n = 0;
        /* Names identical after the parser's own uppercase-run scan (both
           read as "TESTLONGPARTNAME_HEADLIGHT_" -- no _A.._D tier suffix, so
           n2_car_name_key hashes them identically) but placed FAR apart. */
        float posL[3][3] = {{0,0,0},{1,0,0},{0,1,0}};
        uint16_t idxL[3] = {0,1,2};
        object(&f, "TESTLONGPARTNAME_HEADLIGHT_", NULL, 0, NULL, 0, NULL, 0, posL, 3, idxL, 3);
        float posR[3][3] = {{100,100,100},{101,100,100},{100,101,100}};
        uint16_t idxR[3] = {0,1,2};
        object(&f, "TESTLONGPARTNAME_HEADLIGHT_", NULL, 0, NULL, 0, NULL, 0, posR, 3, idxR, 3);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
        printf("    emitted meshes: %d (two unrelated, non-overlapping objects)\n", n);
        chk("both distinct objects survive (no cross-object tier collision)", n == 2);
        chk("both carry distinct tierids",
            n == 2 && sc.meshes[0].tierid != sc.meshes[1].tierid);
        for (int i = 0; i < sc.count; i++) { free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol); }
        free(sc.meshes);
    }

    /* -------------------------------------------------------------------
     * Fixture D: malformed submesh partitions. Each must fall back to the
     * whole-object path: one mesh, full raw geometry retained, no crash.
     * ------------------------------------------------------------------- */
    printf("  D malformed submesh partitions fall back to the whole object\n");
    {
        float pos[6][3] = {{0,0,0},{1,0,0},{0,1,0},{0,0,1},{1,0,1},{0,1,1}};
        uint16_t idx[6] = {0,1,2, 3,4,5};
        uint32_t tex[1] = {0xCCCCCCCCu};
        uint32_t mat[1] = {N2_MAT_WINDSHIELD};

        /* D1: non-zero first start */
        { Buf f; f.n = 0;
          SubSpec sub[2] = { {3, 0, 0, 3}, {3, 0, 0, 0} };   /* starts at 3, not 0 */
          object(&f, "TESTD1_KIT00_BODY_A", tex, 1, mat, 1, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
          chk("D1 non-zero first start: whole object retained, no crash",
              n == 1 && total_nidx(&sc) == 6);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }

        /* D2: non-contiguous ranges (gap) */
        { Buf f; f.n = 0;
          SubSpec sub[2] = { {3, 0, 0, 0}, {3, 0, 0, 5} };   /* gap: 3..5 unclaimed */
          object(&f, "TESTD2_KIT00_BODY_A", tex, 1, mat, 1, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
          chk("D2 non-contiguous ranges: whole object retained, no crash",
              n == 1 && total_nidx(&sc) == 6);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }

        /* D3: zero/short count */
        { Buf f; f.n = 0;
          SubSpec sub[2] = { {0, 0, 0, 0}, {6, 0, 0, 0} };   /* zero-count range */
          object(&f, "TESTD3_KIT00_BODY_A", tex, 1, mat, 1, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
          chk("D3 zero-count range: whole object retained, no crash",
              n == 1 && total_nidx(&sc) == 6);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }

        /* D4: index overrun (chain exceeds the decoded index buffer) */
        { Buf f; f.n = 0;
          SubSpec sub[2] = { {3, 0, 0, 0}, {6, 0, 0, 3} };   /* claims 3..9, buffer is only 6 */
          object(&f, "TESTD4_KIT00_BODY_A", tex, 1, mat, 1, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
          chk("D4 index overrun: whole object retained, no crash",
              n == 1 && total_nidx(&sc) == 6);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }

        /* D5: incomplete final chain (does not end at the buffer's own end) */
        { Buf f; f.n = 0;
          SubSpec sub[2] = { {3, 0, 0, 0}, {2, 0, 0, 3} };   /* ends at 5, buffer is 6 */
          object(&f, "TESTD5_KIT00_BODY_A", tex, 1, mat, 1, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
          chk("D5 incomplete final chain: whole object retained, no crash",
              n == 1 && total_nidx(&sc) == 6);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }

        /* D6: out-of-range texture slot -- must not crash; falls back safely
           per-slice (subtex[k]=0) rather than indexing out of bounds. Still a
           STRUCTURALLY valid partition, so this legitimately may split; the
           requirement is safety, not necessarily whole-object fallback. */
        { Buf f; f.n = 0;
          SubSpec sub[2] = { {3, 99, 0, 0}, {3, 0, 0, 3} };   /* mat=99, only 1 texslot */
          object(&f, "TESTD6_KIT00_BODY_A", tex, 1, mat, 1, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
          chk("D6 out-of-range texture slot: no crash, full geometry retained",
              n >= 1 && total_nidx(&sc) == 6);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }

        /* D7: out-of-range material slot -- must fall back to the object
           category for that slice, not crash or misclassify from garbage. */
        { Buf f; f.n = 0;
          uint32_t tex2[2] = {0xCCCCCCCCu, 0xDDDDDDDDu};
          SubSpec sub[2] = { {3, 0, 77, 0}, {3, 1, 0, 3} };   /* matid=77, only 1 matslot */
          object(&f, "TESTD7_KIT00_BODY_A", tex2, 2, mat, 1, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
          chk("D7 out-of-range material slot: no crash, full geometry retained",
              n >= 1 && total_nidx(&sc) == 6);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }

        /* D8: missing 0x134013 entirely -- matid must fall back to the
           object-level category (0 slots -> every matid out of bounds).
           Needs a REAL resolved-texture difference to force the split at
           all (a car's own TPK keys[]/nkeys, not the empty table the other
           fixtures use, since clsdiffer is false here by construction). */
        { Buf f; f.n = 0;
          uint32_t tex2[2] = {0xCCCCCCCCu, 0xDDDDDDDDu};
          uint32_t keys[1] = {0xCCCCCCCCu};   /* only slot 0 resolves */
          SubSpec sub[2] = { {3, 0, 0, 0}, {3, 1, 0, 3} };   /* differing tex -> still splits */
          object(&f, "TESTD8_KIT00_BODY_A", tex2, 2, NULL, 0, sub, 2, pos, 6, idx, 6);
          N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, keys, 1, NULL);
          chk("D8 missing 0x134013: no crash, full geometry retained, "
              "both slices fall back to the whole-object category",
              n == 2 && total_nidx(&sc) == 6 &&
              sc.meshes[0].cat == N2_CAR_BODY && sc.meshes[1].cat == N2_CAR_BODY);
          for (int i=0;i<sc.count;i++){free(sc.meshes[i].verts);free(sc.meshes[i].idx);free(sc.meshes[i].vcol);}
          free(sc.meshes); }
    }

    /* -------------------------------------------------------------------
     * Fixture E: a tire/rim object with several material hashes attached
     * (none of them CARSKIN/WINDSHIELD). Expected: neither hash is
     * misclassified into BODY or GLASS; the whole tire's coverage survives,
     * undamaged, whatever the split outcome.
     * ------------------------------------------------------------------- */
    printf("  E tire/rim object with several unrelated material hashes\n");
    chk("truncated FRONT_WHEE wheel token stays TIRE",
        car_category_for_name("IMPREZAWRX_KIT00_FRONT_WHEE") == N2_CAR_TIRE);
    {
        Buf f; f.n = 0;
        float pos[9][3] = {{0,0,0},{1,0,0},{0,1,0}, {1,0,0},{1,1,0},{0,1,0},
                           {0,1,0},{1,1,0},{0,0,1}};
        uint16_t idx[9] = {0,1,2, 3,4,5, 6,7,8};
        uint32_t tex[1] = {0xEEEEEEEEu};
        uint32_t mat[3] = {0x54949afdu /* CHROME */, 0x2e65e067u /* ALUMINUM */, 0xdeadbeefu};
        SubSpec sub[3] = { {3, 0, 0, 0}, {3, 0, 1, 3}, {3, 0, 2, 6} };
        object(&f, "TESTWHEEL_KIT00_TIRE_A", tex, 1, mat, 3, sub, 3, pos, 9, idx, 9);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
        printf("    emitted meshes: %d, total nidx: %ld (raw: 9)\n", n, total_nidx(&sc));
        chk("no coverage loss: every index still represented exactly once",
            total_nidx(&sc) == 9);
        chk("no accidental BODY/GLASS conversion of tire geometry",
            count_by_cat(&sc, N2_CAR_BODY) == 0 && count_by_cat(&sc, N2_CAR_GLASS) == 0);
        for (int i = 0; i < sc.count; i++) { free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol); }
        free(sc.meshes);
    }

    /* -------------------------------------------------------------------
     * Fixture F (M135-R item 4): a single-submesh object (nsub==1) whose
     * sole submesh's material hash is WINDSHIELD, but whose OWN NAME matches
     * the BODY name-heuristic (contains "KIT") rather than GLASS/WINDOW --
     * exactly the real, fleet-wide shape of every car's door-window pane
     * (e.g. HUMMER_KIT00_DOOR_LEFT_B; census: 557 real hits across 28 cars,
     * scratchpad/m135/windshield_census.c -- every one of them previously
     * resolved to N2_CAR_BODY via the "KIT" substring, since a single-
     * submesh object never reached material classification at all before
     * this fix). Splitting never enters into it: nsub==1, nothing to
     * compare against. The only question is whether the whole object's
     * category comes from the proven material hash or the name heuristic.
     * ------------------------------------------------------------------- */
    printf("  F single-submesh WINDSHIELD-material object with a BODY-heuristic name\n");
    {
        Buf f; f.n = 0;
        float pos[3][3] = {{0,0,0},{1,0,0},{0,1,0}};
        uint16_t idx[3] = {0,1,2};
        uint32_t tex[1] = {0xAAAAAAAAu};
        uint32_t mat[1] = { 0x471a1dcau };   /* N2_MAT_WINDSHIELD */
        SubSpec sub[1] = { {3, 0, 0, 0} };   /* count=3, mat=0, matid=0, start=0 */
        object(&f, "TESTCAR_KIT00_DOOR_LEFT_B", tex, 1, mat, 1, sub, 1, pos, 3, idx, 3);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
        printf("    emitted meshes: %d\n", n);
        chk("not split (single submesh, nothing to split from)", n == 1);
        chk("classified GLASS from the proven material hash, not BODY from the name",
            n == 1 && sc.meshes[0].cat == N2_CAR_GLASS);
        for (int i = 0; i < sc.count; i++) { free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol); }
        free(sc.meshes);
    }

    /* -------------------------------------------------------------------
     * Fixture F2: N2_MAT_INTERIOR. The real shape is every car's
     * <CAR>_BASE_A: one object whose name matches the BODY name-heuristic
     * ("BASE"), carrying an outer CARSKIN slice AND an interior slice. Before
     * this material was classified, the interior slice inherited BODY and was
     * drawn in metallic body paint with gloss, clear coat and environment
     * reflection, filling the whole cabin behind the glass.
     * ------------------------------------------------------------------- */
    printf("  F2 CARSKIN + INTERIOR object splits into BODY and INTERIOR\n");
    {
        Buf f; f.n = 0;
        float pos[6][3] = {{0,0,0},{1,0,0},{0,1,0}, {1,0,0},{1,1,0},{0,1,0}};
        uint16_t idx[6] = {0,1,2, 3,4,5};
        uint32_t tex[1] = {0xAAAAAAAAu};
        uint32_t mat[2] = {N2_MAT_CARSKIN, N2_MAT_INTERIOR};
        SubSpec sub[2] = { {3, 0, 0, 0}, {3, 0, 1, 3} };
        object(&f, "TESTCAR_BASE_A", tex, 1, mat, 2, sub, 2, pos, 6, idx, 6);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
        printf("    emitted meshes: %d, total nidx: %ld (raw: 6)\n", n, total_nidx(&sc));
        chk("split into two slices", n == 2);
        chk("no coverage lost", total_nidx(&sc) == 6);
        chk("one BODY slice and one INTERIOR slice",
            count_by_cat(&sc, N2_CAR_BODY) == 1 &&
            count_by_cat(&sc, N2_CAR_INTERIOR) == 1);
        for (int i = 0; i < sc.count; i++) { free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol); }
        free(sc.meshes);
    }
    /* Single-submesh case: nothing to split, so the whole object's category
       must still come from the material hash, not from its "KIT" name. */
    printf("  F3 single-submesh INTERIOR object with a BODY-heuristic name\n");
    {
        Buf f; f.n = 0;
        float pos[3][3] = {{0,0,0},{1,0,0},{0,1,0}};
        uint16_t idx[3] = {0,1,2};
        uint32_t tex[1] = {0xAAAAAAAAu};
        uint32_t mat[1] = { N2_MAT_INTERIOR };
        SubSpec sub[1] = { {3, 0, 0, 0} };
        object(&f, "TESTCAR_KIT00_TRUNK_A", tex, 1, mat, 1, sub, 1, pos, 3, idx, 3);

        N2Scene sc; int n = n2_load_car(f.b, f.n, &sc, NULL, 0, NULL);
        chk("classified INTERIOR from the material hash, not BODY from the name",
            n == 1 && sc.meshes[0].cat == N2_CAR_INTERIOR);
        for (int i = 0; i < sc.count; i++) { free(sc.meshes[i].verts); free(sc.meshes[i].idx); free(sc.meshes[i].vcol); }
        free(sc.meshes);
    }

    /* -------------------------------------------------------------------
     * Fixture G (M135-R item 4): n2_car_dedupe_lod spatial-anchor hardening.
     * Drives n2_car_dedupe_lod directly (hand-built N2Mesh array, no chunk
     * parsing -- it only reads tierid/namekey/nverts/verts/nidx).
     *
     * G1 is the reviewer's literal scenario: three tiers A/B/C, A overlaps
     * B, B overlaps C, A does NOT overlap C, B has the highest score.
     * VERIFIED (scratchpad/m135/anchor_probe.c, run against both this
     * fixed header and the pre-fix 08a5edb header side by side): both
     * produce the IDENTICAL survivor set {B} for this exact input. That is
     * expected, not a test bug -- B, having beaten A, always reaches its
     * OWN outer-loop turn (nothing drops it before then), where it
     * independently and correctly rediscovers the true B-vs-C overlap
     * either way; `tiers[best].bb` is never a synthesized/wrong box, only
     * ever one tier's own real box, so an "early" comparison via a shifted
     * anchor can never produce a DIFFERENT true/false overlap verdict than
     * the same tier's own later turn would -- only a different TIMING. The
     * fixed anchor (tiers[a].bb) is still the right, defensible design
     * (matches "one stable spatial anchor per candidate family" and removes
     * a real risk for FUTURE edits, e.g. a non-monotonic drop rule), so it
     * is kept; this fixture freezes its actual, verified-safe behaviour on
     * the exact scenario named in review.
     *
     * G2 goes further: a 4-tier chain (A, B, D) plus an entirely
     * unconnected bystander (C, positioned far away) sharing the same
     * namekey. A overlaps B; B overlaps D; A does NOT overlap D; D has the
     * highest score, so within A's own scan `best` is reassigned TWICE
     * (A->B->D) before the scan ends. This is the shape most likely to
     * expose a real divergence if a future change ever makes the anchor
     * choice matter (e.g. a non-monotonic drop rule) -- and confirms today
     * that the always-unrelated bystander C survives untouched regardless,
     * and the true group champion D is the one kept from {A,B,D}.
     * ------------------------------------------------------------------- */
    printf("  G n2_car_dedupe_lod: spatial-anchor hardening (chained tiers)\n");
    {
        N2Scene sc; memset(&sc, 0, sizeof sc);
        sc.count = 3;
        sc.meshes = (N2Mesh *)malloc(3 * sizeof(N2Mesh));
        sc.meshes[0] = mk_lod_mesh(101, 0xB0D1u, 0, 10, 30);   /* A: X[0,10]  score 30 */
        sc.meshes[1] = mk_lod_mesh(102, 0xB0D1u, 5, 15, 60);   /* B: X[5,15]  score 60 (highest) */
        sc.meshes[2] = mk_lod_mesh(103, 0xB0D1u, 10, 20, 45);  /* C: X[10,20] score 45; touches A at x=10 (no overlap) */
        n2_car_dedupe_lod(&sc);
        printf("    G1 (literal reviewer scenario) survivors: %d\n", sc.count);
        chk("G1 only the highest-scoring, mutually-overlapping tier (B) survives",
            sc.count == 1 && has_tierid(&sc, 102));
        free_lod_scene(&sc);
    }
    {
        N2Scene sc; memset(&sc, 0, sizeof sc);
        sc.count = 4;
        sc.meshes = (N2Mesh *)malloc(4 * sizeof(N2Mesh));
        sc.meshes[0] = mk_lod_mesh(201, 0xC4A1u, 0,   10,  20);   /* A: X[0,10]    score 20 */
        sc.meshes[1] = mk_lod_mesh(202, 0xC4A1u, 5,   15,  50);   /* B: X[5,15]    score 50; overlaps A */
        sc.meshes[2] = mk_lod_mesh(203, 0xC4A1u, 100, 110, 15);   /* C: X[100,110] score 15; overlaps NOTHING */
        sc.meshes[3] = mk_lod_mesh(204, 0xC4A1u, 10,  20,  80);   /* D: X[10,20]   score 80 (highest); overlaps B, touches A (no overlap) */
        n2_car_dedupe_lod(&sc);
        printf("    G2 (4-tier chain + unrelated bystander) survivors: %d\n", sc.count);
        chk("G2 exactly two survivors", sc.count == 2);
        chk("G2 the unrelated bystander (C, tierid 203) is untouched",
            has_tierid(&sc, 203));
        chk("G2 the true chain champion (D, tierid 204) wins over A and B",
            has_tierid(&sc, 204) && !has_tierid(&sc, 201) && !has_tierid(&sc, 202));
        free_lod_scene(&sc);
    }

    texture_record_tests();
    sort_tests();
    sky_material_routing_test();
    world_material_routing_test();
    world_mesh_identity_test();

    printf("\n  %d passed, %d failed\n", PASS, FAIL);
    return FAIL ? 1 : 0;
}
