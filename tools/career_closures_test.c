/* Made-up groups exercise selection and physical walls; optional local files
 * supply aggregate counts only. No game files are required by the test. */
#include <assert.h>
#include "world_collision.h"
#include "career_closures.h"

static void u16(unsigned char *p,unsigned n) {p[0]=(unsigned char)n;p[1]=(unsigned char)(n>>8);}
static void u32(unsigned char *p,unsigned n) {u16(p,n);u16(p+2,n>>16);}
static void group(unsigned char *p,const char *name,unsigned row) {
    strcpy((char *)p+8,name);unsigned h=0xffffffffu;
    for(const char *c=name;*c;c++)h=h*33u+(unsigned char)*c;
    u32(p+40,h);u32(p+48,1);u16(p+52,row);
}
static void clear_scene(N2Scene *s) {
    for(int i=0;i<s->count;i++){free(s->meshes[i].verts);free(s->meshes[i].idx);}
    free(s->meshes);*s=(N2Scene){0};
}
static void synthetic(void) {
    for(int stage=0;stage<=5;stage++) {
        assert(career_closure_event(1,-1,stage)==(stage<5?-2-stage:-1));
        assert(career_closure_event(0,-1,stage)==-1);
        assert(career_closure_event(1,42,stage)==-1);
    }
    assert(career_closure_event(1,-1,-1)==-1 && career_closure_event(1,-1,6)==-1);
    const char *names[]={"BARRIERS_CAREER0","BARRIERS_CAREER1","BARRIERS_CAREER2",
        "BARRIERS_CAREER3","BARRIERS_CAREER4","BARRIERS_42","COMMON","BARRIERS_DEMO"};
    unsigned char ov[8*8]={0},groups[56*8]={0};
    UG2TrackCollision data={0};UG2TrackPolygon polygons[8]={0};
    data.polygons=polygons;data.count=8;data.activation.count=8;
    for(unsigned i=0;i<8;i++) {
        u16(ov+8*i,7);u16(ov+8*i+2,i);u16(ov+8*i+6,1);
        group(groups+56*i,names[i],i);
        strcpy((char *)data.activation.records[i]+9,names[i]);
        polygons[i].metadata[0]=(unsigned char)i;
        float corners[4][3]={{10*i,-5,0},{10*i,5,0},{10*i,5,3},{10*i,-5,3}};
        memcpy(polygons[i].corners,corners,sizeof corners);
    }
    WGTable table;assert(wg_open(ov,sizeof ov,groups,sizeof groups,&table));
    const int events[]={-2,-3,-4,-5,-6,-1,42,42|WG_RUN_BACKWARD,99,0};
    for(unsigned k=0;k<sizeof events/sizeof *events;k++) {
        int event=events[k];WGSelection sel;N2Scene s={0};
        assert(wg_selection_open(&table,event,&sel));
        assert(wce_bun(&s,&data,1,event));
        int visible=0;
        for(unsigned row=0;row<8;row++) {
            int expected=event==0 || row==6 || (event<=-2 && (int)row==-2-event) || (wg_scenery_event(event)==42 && row==5);
            assert(wg_selection_visible(&sel,7,row)==expected);
            float pos[]={10*row+.1f,0,0},vel[]={-1,0};
            const float bb[]={-.5f,-.5f,0,.5f,.5f,1.5f};
            int hit=0;
            for(int m=0;m<s.count;m++)hit|=collide_body_mesh_wall(pos,vel,0,bb,.05f,1.5f,&s,m,.3f,INFINITY,NULL)!=0;
            assert(hit==expected);visible+=expected;
        }
        assert(s.count==visible);free(sel.items);clear_scene(&s);
    }
    WGSelection bad;
    assert(!wg_selection_open(&table,-7,&bad));
    N2Scene s={0};assert(!wce_bun(&s,&data,1,-7));
    puts("career_closures_test: PASS (stages, open city, races, common walls, contacts)");
}

static void local_counts(const char *root) {
    if(!root || !*root){puts("local counts: SKIP (no data directory)");return;}
    const char *regions[]={"L4RA","L4RB","L4RC","L4RD","L4RF","L4RG","L4RH","L4RR"};
    for(unsigned r=0;r<sizeof regions/sizeof *regions;r++) {
        char path[1024];long len=0,slen=0;
        snprintf(path,sizeof path,"%s/TRACKS/%s.BUN",root,regions[r]);
        unsigned char *companion=n2_read_file(path,&len);
        snprintf(path,sizeof path,"%s/TRACKS/STREAM%s.BUN",root,regions[r]);
        unsigned char *stream=n2_read_file(path,&slen);
        if(!companion || !stream) {
            free(companion);free(stream);puts("local counts: SKIP (bundle unavailable)");continue;
        }
        WGTable table;UG2TrackGroups activation;UG2TrackCollision data={0};
        assert(wg_open_file(companion,(size_t)len,&table));
        assert(ug2_track_groups_read(companion,(size_t)len,&activation));
        assert(ug2_track_collision_read(stream,(size_t)slen,&activation,NULL,&data));
        unsigned char *stages=calloc(table.override_count?table.override_count:1,1);assert(stages);
        for(size_t p=0;p<table.group_bytes;) {
            const unsigned char *g=table.groups+p;unsigned refs=wg_u32(g+48);
            int stage=wg_career_stage((const char *)g+8);
            if(stage>=0 && stage<5)
                for(unsigned j=0;j<refs;j++)stages[wg_u16(g+52+2*j)]|=(unsigned char)(1u<<stage);
            p+=(52+2*(size_t)refs+3)&~(size_t)3;
        }
        N2Scene open={0};assert(wce_bun(&open,&data,1,-1));int baseline=open.count;clear_scene(&open);
        for(int stage=0;stage<5;stage++) {
            int placements=0,quads=0;WGSelection sel;
            assert(wg_selection_open(&table,-2-stage,&sel));
            for(size_t i=0;i<table.override_count;i++)if(stages[i]>>stage&1) {
                const unsigned char *o=table.overrides+8*i;
                placements++;assert(wg_selection_visible(&sel,wg_u16(o),wg_u16(o+2)));
            }
            for(size_t i=0;i<data.count;i++) {
                const char *name=(const char *)activation.records[data.polygons[i].metadata[0]]+9;
                if(wg_career_stage(name)==stage)quads++;
            }
            N2Scene scene={0};assert(wce_bun(&scene,&data,1,-2-stage));
            assert(scene.count-baseline==quads);
            printf("local counts: %s stage %d: %d placements, %d collision quads\n",regions[r],stage,placements,quads);
            clear_scene(&scene);free(sel.items);
        }
        free(stages);ug2_track_collision_free(&data);free(companion);free(stream);
    }
}
int main(int argc,char **argv) {synthetic();local_counts(argc>1?argv[1]:NULL);return 0;}
