/* Invented roads exercise production searches, without a window or game data. */
#include <assert.h>
#include "ai.h"
#include "world.h"

static void u32(unsigned char *p,unsigned n) {
    for(int k=0;k<4;k++)p[k]=(unsigned char)(n>>(8*k));
}
static void record(unsigned char *p,int stage,float x) {
    float xy[]={x,-5,x,5};memcpy(p,xy,sizeof xy);
    p[17]=1;char name[32];snprintf(name,sizeof name,"BARRIERS_CAREER%d",stage);
    u32(p+20,career_road_hash(name));
}
static CareerRoads synthetic_lines(void) {
    unsigned char data[8+8+4+5*36]={0};
    u32(data,0x80034147u);u32(data+4,sizeof data-8);
    u32(data+8,0x3414du);u32(data+12,sizeof data-16);
    for(int s=0;s<5;s++)record(data+20+s*36,s,10+30*s);
    CareerRoads r={0};assert(career_roads_read(&r,data,sizeof data));assert(r.count==5);
    CareerRoads before=r;
    assert(!career_roads_read(&r,data,sizeof data-1));assert(!memcmp(&r,&before,sizeof r));
    for(int s=0;s<5;s++) {
        assert(career_roads_select(&r,-2-s));
        assert(!career_roads_select(&r,-2-s));
        for(int t=0;t<5;t++) {
            float a[]={30*t,0},b[]={20+30*t,0};
            assert(career_roads_cross(&r,a,b)==(s==t));
            assert(career_roads_cross(&r,b,a)==(s==t));
        }
    }
    career_roads_select(&r,-2);
    assert(career_roads_cross(&r,(float[2]){10,-8},(float[2]){10,8}));
    assert(career_roads_cross(&r,(float[2]){0,5},(float[2]){10,5}));
    assert(!career_roads_cross(&r,(float[2]){0,6},(float[2]){20,6}));
    assert(!career_roads_cross(&r,(float[2]){0,0},(float[2]){0,0}));
    for(int selection=-1;selection<=1;selection++) {
        career_roads_select(&r,selection);
        assert(!career_roads_cross(&r,(float[2]){0,0},(float[2]){20,0}));
    }
    career_roads_select(&r,-7);
    assert(!career_roads_cross(&r,(float[2]){0,0},(float[2]){20,0}));
    career_roads_select(&r,-2);return r;
}
static void guidance(CareerRoads roads) {
    float xy[]={0,0,20,0,0,20,20,20};
    int start[]={0,2,4,6,8},adj[]={1,2,0,3,0,3,2,1},out[16];
    char open[]={1,1,1,1};float distance=0;
    World w={0};w.city.nav=xy;w.city.nnav=4;w.city.adjstart=start;
    w.city.adjlist=adj;w.city.nadj=8;w.city.navopen=open;
    w.city.career_roads=roads;w.city.mode=MODE_FREEROAM;
    int n=world_route(&w,0,1,out,16,&distance);
    assert(n==4 && out[0]==0 && out[1]==2 && out[2]==3 && out[3]==1);
    assert(fabsf(distance-60)<.001f);
    /* The opening picks a car lot with this: open by the detour, and how far that is. */
    distance=0;assert(world_route_open(&w,xy,xy+2,&distance) && fabsf(distance-60)<.001f);
    /* With the node behind the closed road at x=10 moved to x=12 it is the nearer one before it. */
    xy[2]=12;float before[]={9,0};
    assert(world_nav_nearest(&w,9,0)==1 && world_nav_nearest_open(&w,before)==0);
    assert(world_route_open(&w,before,xy,&distance) && distance==0);
    xy[2]=20;
    /* A target isolated by the only barrier retains its old direct route. */
    int direct_start[]={0,1,2,2,2},direct_adj[]={1,0};
    w.city.adjstart=direct_start;w.city.adjlist=direct_adj;w.city.nadj=2;
    assert(world_route(&w,0,1,out,16,&distance)==2 && distance==20);
    assert(!world_route_open(&w,xy,xy+2,NULL));
    w.city.adjstart=start;w.city.adjlist=adj;w.city.nadj=8;
    career_roads_select(&w.city.career_roads,-1);
    assert(world_route(&w,0,1,out,16,&distance)==2 && distance==20);
    career_roads_select(&w.city.career_roads,-2);
    w.city.mode=MODE_RACE_EVENT;
    assert(world_route(&w,0,1,out,16,&distance)==2 && distance==20);
    open[1]=0;assert(world_route(&w,0,1,out,16,&distance)==0);
    w.city.mode=MODE_FREEROAM;
    assert(world_route(&w,-1,1,out,16,NULL)==0);
    puts("guidance: PASS (detour, unreachable fallback, open city, race corridor)");
}
static void traffic(CareerRoads roads) {
    float xy[]={0,0,20,0,0,0,20,20};int next[]={1,-1,3,-1};
    AiRoadNet r={.xy=xy,.next=next,.n=4};
    AiTrafficWorld world={.career_roads=&roads};
    AiCar car={.half_length=2,.half_width=1,.height=1.5f};
    /* No resident scene: the city filter must still reject the direct edge. */
    assert(ai_road_next(&r,&world,&car,0,-1,0)==3);
    assert(ai_road_next(&r,&world,NULL,0,-1,0)==3);
    assert(ai_roads_index(&r));
    assert(ai_road_next(&r,&world,&car,0,-1,0)==3);
    world.ambient_only=1;assert(ai_road_next(&r,&world,&car,0,-1,0)==1);
    world.ambient_only=0;career_roads_select(&roads,-1);
    assert(ai_road_next(&r,&world,&car,0,-1,0)==1);
    career_roads_select(&roads,-2);
    /* An existing rival plan cannot retain a newly closed edge. */
    AiTraffic route={.from=0,.to=1,.after=-1,.present=0,.racer=1,
        .nplan=2,.plan={0,1},.preview_valid=255,.clearance_valid=1};
    ai_traffic_step(&car,&route,&r,&world);
    assert(route.to==-1 && route.stop_reason==9 && route.nplan==0);
    assert(!route.preview_valid && !route.clearance_valid);
    career_roads_select(&roads,-1);ai_traffic_step(&car,&route,&r,&world);
    assert(route.to==1 && route.stop_reason==0); /* reopening releases the stop */
    free(r.pred_start);free(r.pred_list);free(r.cell_start);free(r.cell_list);
    free(r.join_start);
    puts("traffic: PASS (both bodies, indexed choice, race exclusion, stale plan)");
}
static void local_counts(const char *root) {
    if(!root || !*root){puts("local lines: SKIP (no data directory)");return;}
    const char *regions[]={"L4RA","L4RB","L4RC","L4RD","L4RF","L4RG","L4RH","L4RR"};
    for(unsigned k=0;k<sizeof regions/sizeof *regions;k++) {
        char path[1024];long len=0;
        snprintf(path,sizeof path,"%s/TRACKS/ROUTES%s/PathsFreeRoam.bin",root,regions[k]);
        unsigned char *data=n2_read_file(path,&len);
        if(!data){puts("local lines: SKIP (file unavailable)");continue;}
        CareerRoads r={0};assert(career_roads_read(&r,data,len));free(data);
        int counts[5]={0};
        for(int i=0;i<r.count;i++)for(int s=0;s<5;s++)counts[s]+=(r.lines[i].stages>>s)&1;
        if(k==0) {
            World loaded={0};loaded.neighborhood.nreg=1;
            strcpy(loaded.neighborhood.rgn[0].name,"STREAML4RA");
            assert(world_load_nav(&loaded,path)==0); /* missing optional files */
            assert(loaded.city.career_roads.count==0);world_city_free(&loaded.city);
            char tracks[1024];snprintf(tracks,sizeof tracks,"%s/TRACKS",root);
            world_load_nav(&loaded,tracks);
            assert(loaded.city.career_roads.count==r.count);world_city_free(&loaded.city);
            char companion_path[1024],stream_path[1024];long clen=0,slen=0;
            snprintf(companion_path,sizeof companion_path,"%s/TRACKS/L4RA.BUN",root);
            snprintf(stream_path,sizeof stream_path,"%s/TRACKS/STREAML4RA.BUN",root);
            unsigned char *companion=n2_read_file(companion_path,&clen);
            unsigned char *stream=n2_read_file(stream_path,&slen);
            UG2TrackGroups groups;UG2TrackCollision collision={0};
            if(companion && stream && ug2_track_groups_read(companion,(size_t)clen,&groups) &&
               ug2_track_collision_read(stream,(size_t)slen,&groups,NULL,&collision)) {
                int matched[5]={0};
                for(int s=0;s<5;s++)for(int i=0;i<r.count;i++)if(r.lines[i].stages>>s&1) {
                    CareerRoads one={.count=1,.selection=-2-s};one.lines[0]=r.lines[i];
                    char name[32];snprintf(name,sizeof name,"BARRIERS_CAREER%d",s);
                    int hit=0;
                    for(size_t q=0;q<collision.count && !hit;q++) {
                        UG2TrackPolygon *p=collision.polygons+q;
                        const char *group=(const char *)groups.records[p->metadata[0]]+9;
                        if(strcmp(name,group))continue;
                        for(int e=0;e<4;e++)hit|=career_roads_cross(&one,p->corners[e],p->corners[(e+1)%4]);
                    }
                    matched[s]+=hit;
                }
                for(int s=0;s<5;s++)assert(matched[s]==counts[s]);
                printf("local line/wall intersections: %d/%d/%d/%d/%d\n",
                    matched[0],matched[1],matched[2],matched[3],matched[4]);
                ug2_track_collision_free(&collision);
            } else puts("local line/wall intersections: SKIP (collision unavailable)");
            free(companion);free(stream);
        }
        const int expected[]={11,11,5,4,5};
        for(int s=0;s<5;s++)assert(counts[s]==(k==0?expected[s]:0));
        printf("local lines: %s %d/%d/%d/%d/%d\n",regions[k],counts[0],counts[1],counts[2],counts[3],counts[4]);
    }
}
int main(int argc,char **argv) {
    CareerRoads roads=synthetic_lines();
    if(argc>1 && !strcmp(argv[1],"--traffic-only")){traffic(roads);return 0;}
    guidance(roads);traffic(roads);
    local_counts(argc>1?argv[1]:NULL);return 0;
}
