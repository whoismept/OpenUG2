/* Synthetic road file and real host/worker lifecycle; no renderer or game run. */
#include "gps_guide.h"
#include "gps_retail.h"
#include "gps_satellite.h"
#include <SDL.h>
#include <assert.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#define make_dir(p) mkdir(p,0700)
#endif

static void u16(unsigned char *p,unsigned v) { p[0]=(unsigned char)v; p[1]=(unsigned char)(v>>8); }
static void u32(unsigned char *p,unsigned v) { u16(p,v); u16(p+2,v>>16); }
static void f32(unsigned char *p,float v) { uint32_t bits; memcpy(&bits,&v,4); u32(p,bits); }

static void fixture(const char *root) {
    char path[1024];
    snprintf(path,sizeof path,"%s/ROUTESL4RA",root); make_dir(path);
    snprintf(path,sizeof path,"%s/ROUTESL4RA/RoutesFreeRoam.bin",root);
    enum { N=100, B=20, ROADS=2*0x8c+(N+B)*0x38, SIZE=8+ROADS+12+64 };
    unsigned char data[SIZE]; memset(data,0,sizeof data);
    u32(data,0x34121); u32(data+4,ROADS);
    u16(data+8+0xa,7); u16(data+8+0x34,N);
    f32(data+8+0x68,1000); f32(data+8+0x6c,4);
    for (int i=0;i<N;i++) {
        unsigned char *p=data+8+0x8c+i*0x38;
        f32(p,i*10.f);
    }
    /* Endpoint pairs join a side road to the main road. A wrong turn onto it
       requires a different route back; duplicate links are harmless. */
    unsigned char *side=data+8+0x8c+N*0x38;
    u16(side+0xa,8); u16(side+0x34,B);
    f32(side+0x60,300); f32(side+0x68,300); f32(side+0x6c,200);
    for (int i=0;i<B;i++) {
        unsigned char *p=side+0x8c+i*0x38;
        f32(p,300); f32(p+4,i*10.f);
    }
    unsigned char *chunk=data+8+ROADS;
    u32(chunk,0x34122); u32(chunk+4,68);
    unsigned char *back=chunk+12,*out=back+32;
    u16(back+4,30); u16(back+8,7); u16(back+6,0); u16(back+10,8);
    u16(out+4,0); u16(out+8,8); u16(out+6,30); u16(out+10,7);
    FILE *f=fopen(path,"wb"); assert(f);
    assert(fwrite(data,1,sizeof data,f)==sizeof data); assert(!fclose(f));
    RoadSectors roads={0};
    assert(road_sectors_parse(&roads,data,8+ROADS));
    assert(roads.segment_count==N+B && roads.sectors[0].id==7);
    road_sectors_free(&roads);
    for (size_t size=0;size<8+ROADS;size++)
        assert(!road_sectors_parse(&roads,data,size));
    /* Non-finite file geometry must fail atomically. */
    f32(data+8+0x8c,NAN);
    assert(!road_sectors_parse(&roads,data,8+ROADS));
    assert(!roads.sectors && !roads.segments);
    f32(data+8+0x8c,0);
    u16(side+0xa,7);
    assert(!road_sectors_parse(&roads,data,8+ROADS));
    assert(!roads.sectors && !roads.segments);
    u16(side+0xa,8);
    u16(data+8+0x34,65535);
    assert(!road_sectors_parse(&roads,data,8+ROADS));
    assert(!roads.sectors && !roads.segments);
    FILE *bad=fopen(path,"ab"); assert(bad); assert(fputc(1,bad)!=EOF); assert(!fclose(bad));
    GpsRetailNetwork damaged={0};
    assert(!gps_retail_load(&damaged,path));
    assert(!damaged.roads.sectors && !damaged.connections);
    /* Empty but well-framed data must leave the upstream fallback available. */
    unsigned char empty[20]={0}; u32(empty,0x34121); u32(empty+8,0x34122); u32(empty+12,4);
    f=fopen(path,"wb"); assert(f);
    assert(fwrite(empty,1,sizeof empty,f)==sizeof empty); assert(!fclose(f));
    assert(!gps_retail_load(&damaged,path));
    assert(!damaged.roads.sectors && !damaged.connections);
    /* Restore the valid fixture for worker tests. */
    f=fopen(path,"wb"); assert(f);
    u16(data+8+0x34,N);
    assert(fwrite(data,1,sizeof data,f)==sizeof data); assert(!fclose(f));
}

static void tick(GpsGuide *g,World *w,DbgState *d,float *car) {
    gps_guide_tick(g,w,d,car,20,.02f);
}
static void await_reply(GpsGuide *g,World *w,DbgState *d,float *car) {
    Uint32 begin=SDL_GetTicks();
    while (d->gps_ms<0 && SDL_GetTicks()-begin<5000) { tick(g,w,d,car); SDL_Delay(1); }
    assert(d->gps_ms>=0);
}
static HudState hud(GpsGuide *g) { HudState s={0}; gps_guide_hud(g,&s); return s; }
static void choose(GpsGuide *g,World *w,DbgState *d,float *car,float x,float y) {
    d->gps_want_x=x; d->gps_want_y=y; d->gps_request=1; d->gps_ms=-1;
    tick(g,w,d,car); await_reply(g,w,d,car);
}

int main(void) {
    SDL_SetMainReady();
    assert(!SDL_Init(0));
    make_dir("build/scratch");
    make_dir("build/scratch/gps-guide-fixture");
    fixture("build/scratch/gps-guide-fixture");
    float xy[]={0,0,100,0,100,100};
    int start[]={0,1,3,4},list[]={1,0,2,1}; char open[]={1,1,1};
    static World w;
    w.city.nav=xy; w.city.nnav=3; w.city.adjstart=start;
    w.city.adjlist=list; w.city.nadj=4; w.city.navopen=open;
    DbgState d={0}; float car[]={20,0,0};
    GpsGuide *g=gps_guide_create("build/scratch/gps-guide-fixture",0); assert(g);
    assert(!hud(g).gps_destination_active && !gps_guide_connected_event(g,0));
    choose(g,&w,&d,car,900,0);
    assert(d.gps_n>2 && d.gps_xy && hud(g).nav_active);
    assert(hud(g).gps_destination_active && hud(g).gps_satellite_state==GPS_SAT_CONNECTED);
    assert(gps_guide_connected_event(g,0));
    assert(!gps_guide_connected_event(g,0));
    assert(fabsf(hud(g).nav_bearing)<.01f);
    /* Pause freezes simulation, not route ownership, even at 59 km/h.
       Resume keeps the same solved route and bearing without another request. */
    const int *paused_path=d.gps_path; int paused_n=d.gps_n;
    float paused_bearing=hud(g).nav_bearing;
    for (int i=0;i<100;i++) gps_guide_tick(g,&w,&d,car,59/3.6f,0);
    for (int i=0;i<60;i++) gps_guide_tick(g,&w,&d,car,59/3.6f,1/60.f);
    assert(d.gps_path==paused_path && d.gps_n==paused_n && hud(g).nav_active);
    assert(hud(g).nav_bearing==paused_bearing);
    /* Forward progress followed by reversing must schedule a new route. */
    car[0]=400; tick(g,&w,&d,car); car[0]=300; d.gps_ms=-1;
    for (int i=0;i<30;i++) tick(g,&w,&d,car);
    await_reply(g,&w,&d,car); assert(d.gps_n>2);
    /* Turn onto the connected side road: guide back down it to the junction. */
    car[1]=100; d.gps_ms=-1;
    for (int i=0;i<30;i++) tick(g,&w,&d,car);
    await_reply(g,&w,&d,car);
    assert(d.gps_n>2 && hud(g).nav_active && hud(g).nav_bearing<-.5f);
    /* Far from the route, keep the destination without stationary retries. */
    car[1]=350; d.gps_ms=-1;
    for (int i=0;i<30;i++) tick(g,&w,&d,car);
    await_reply(g,&w,&d,car); assert(!hud(g).nav_active);
    d.gps_ms=-1;
    for (int i=0;i<100;i++) tick(g,&w,&d,car);
    assert(d.gps_ms==-1);
    /* Moving back onto the retained route restores guidance. */
    car[1]=0;
    for (int i=0;i<30;i++) tick(g,&w,&d,car);
    tick(g,&w,&d,car); assert(hud(g).nav_active);
    /* The worker knows the closed roads: one between the car and the destination leaves no
       way, which still gives the old route. */
    w.city.career_roads=(CareerRoads){.lines={{{325,-5,325,5},1}},.count=1,.selection=-2};
    car[0]=324; choose(g,&w,&d,car,900,0); assert(d.gps_n>2 && d.gps_xy[0]==320);
    /* Just in front of it, with the destination on this side, the route starts on this side. */
    w.city.career_roads.lines[0].xy[0]=w.city.career_roads.lines[0].xy[2]=328;
    car[0]=327; choose(g,&w,&d,car,100,0); assert(d.gps_xy[0]==320);
    /* No way round, right in front of it: the arrow still shows, straight on. */
    choose(g,&w,&d,car,900,0); assert(d.gps_n>2 && hud(g).nav_active && fabsf(hud(g).nav_bearing)<.01f);
    choose(g,&w,&d,car,100,0); assert(hud(g).nav_active && fabsf(hud(g).nav_bearing)>3);
    /* Of two places the one with an open road to it, though the other is nearer; with both closed, the nearer. */
    const float places[][2]={{400,0},{100,0}},closed[][2]={{800,0},{400,0}};
    assert(gps_guide_nearest(g,&w,car,places,2)==1 && gps_guide_nearest(g,&w,car,closed,2)==1);
    assert(gps_guide_nearest(g,&w,car,places,0)==-1);
    /* Another stage's closures while the worker is busy, or later, ask for the route again. */
    d.gps_want_x=100; d.gps_request=1; d.gps_ms=-1; tick(g,&w,&d,car);
    career_roads_select(&w.city.career_roads,-3); tick(g,&w,&d,car);
    await_reply(g,&w,&d,car); assert(d.gps_xy[0]==330);
    career_roads_select(&w.city.career_roads,-2); d.gps_ms=-1; tick(g,&w,&d,car);
    await_reply(g,&w,&d,car); assert(d.gps_xy[0]==320);
    w.city.career_roads=(CareerRoads){0}; car[0]=300;
    choose(g,&w,&d,car,800,0);
    /* Replace an in-flight request, then cancel another in-flight request. */
    d.gps_request=1; d.gps_want_x=800; tick(g,&w,&d,car);
    choose(g,&w,&d,car,50,0); assert(hud(g).nav_target_x==50);
    assert(fabsf(fabsf(hud(g).nav_bearing)-(float)M_PI)<.01f);
    d.gps_request=1; d.gps_want_x=800; tick(g,&w,&d,car);
    gps_guide_cancel(g,&d);
    for (int i=0;i<20;i++) { tick(g,&w,&d,car); SDL_Delay(1); }
    assert(!d.gps_n && !hud(g).nav_active && !hud(g).gps_destination_active);
    assert(!gps_guide_connected_event(g,0));
    choose(g,&w,&d,car,900,0);
    car[0]=875; tick(g,&w,&d,car);
    assert(hud(g).gps_destination_active); /* exactly 25 m is not arrival */
    car[0]=875.01f; tick(g,&w,&d,car);
    assert(!hud(g).gps_destination_active); /* upstream XY-only strict boundary */
    car[0]=300; choose(g,&w,&d,car,900,0); car[0]=890; tick(g,&w,&d,car);
    assert(!d.gps_n && !hud(g).nav_active && !hud(g).gps_destination_active);
    /* Changing world/mode while pending discards the old route. */
    car[0]=20; d.gps_request=1; d.gps_want_x=900; tick(g,&w,&d,car);
    w.city.mode=MODE_RACE_EVENT; tick(g,&w,&d,car);
    assert(!d.gps_n && !hud(g).nav_active);
    w.city.mode=MODE_FREEROAM;
    d.gps_request=1; tick(g,&w,&d,car);
    float other_xy[]={0,0,100,0,100,100};
    w.city.nav=other_xy; tick(g,&w,&d,car);
    assert(!d.gps_n && !hud(g).nav_active);
    d.gps_request=1; tick(g,&w,&d,car);
    car[0]=890; tick(g,&w,&d,car);
    assert(!d.gps_n && !hud(g).nav_active);
    /* Damaged destinations and poses clear guidance without sending a job. */
    d.gps_want_x=NAN; d.gps_request=1; tick(g,&w,&d,car);
    assert(!d.gps_n && !hud(g).nav_active);
    car[0]=20; choose(g,&w,&d,car,900,0); car[0]=NAN; tick(g,&w,&d,car);
    assert(!d.gps_n && !hud(g).nav_active); car[0]=20;
    gps_guide_cancel(g,&d);
    assert(!d.gps_path && !d.gps_xy);
    gps_guide_free(g);
    /* No road file: the real upstream graph router remains available. */
    g=gps_guide_create("build/scratch/gps-guide-fixture/not-present",0); assert(g); car[0]=20;
    choose(g,&w,&d,car,100,100);
    assert(d.gps_n==3 && !d.gps_xy && hud(g).nav_active);
    assert(hud(g).gps_satellite_state==GPS_SAT_CONNECTED);
    /* Without the road file the race graph answers. */
    w.city.career_roads=(CareerRoads){.lines={{{50,-5,50,5},1}},.count=1,.selection=-2};
    assert(gps_guide_nearest(g,&w,(float[2]){20,0},(const float[][2]){{60,0},{-60,0}},2)==1);
    /* ... and its route starts on the car's side as well. */
    w.city.career_roads.lines[0].xy[0]=w.city.career_roads.lines[0].xy[2]=90; car[0]=70; car[1]=0;
    choose(g,&w,&d,car,0,0); assert(d.gps_n==1 && d.gps_path[0]==0);
    w.city.career_roads=(CareerRoads){0}; car[0]=20;
    choose(g,&w,&d,car,100,100);
    HudState racing={.racing=1}; gps_guide_hud(g,&racing);
    assert(!racing.nav_active && racing.gps_satellite_state==GPS_SAT_INACTIVE);
    assert(!gps_guide_connected_event(g,1));
    assert(gps_guide_connected_event(g,0));
    car[0]=100; car[1]=50; tick(g,&w,&d,car);
    assert(hud(g).nav_bearing>1.5f && hud(g).nav_bearing<1.6f);
    car[0]=0; car[1]=0; choose(g,&w,&d,car,0,0);
    assert(!d.gps_n && !hud(g).nav_active);
    /* Arrival uses the graph node, as upstream did, even for an off-road click. */
    car[0]=100; car[1]=80; choose(g,&w,&d,car,100,140);
    assert(!d.gps_n && !hud(g).nav_active);
    /* Existing race-corridor pruning still rejects a blocked destination. */
    w.city.mode=MODE_RACE_EVENT; open[2]=0; car[0]=20; car[1]=0;
    choose(g,&w,&d,car,100,100); assert(!d.gps_n && !hud(g).nav_active);
    assert(hud(g).gps_destination_active && hud(g).gps_satellite_state==GPS_SAT_NO_PATH);
    assert(!gps_guide_connected_event(g,0));
    open[2]=1; w.city.mode=MODE_FREEROAM;
    World empty={0}; empty.city.mode=MODE_FREEROAM;
    choose(g,&empty,&d,car,1000,1000);
    assert(!hud(g).nav_active && hud(g).gps_satellite_state==GPS_SAT_UNABLE);
    assert(!gps_guide_connected_event(g,0));
    gps_guide_free(g);
    g=gps_guide_create("build/scratch/gps-guide-fixture",1); assert(g);
    d.gps_want_x=900; d.gps_want_y=0; d.gps_request=1;
    tick(g,&w,&d,car); assert(d.gps_n>2 && hud(g).nav_active);
    gps_guide_free(g); SDL_Quit();
    puts("gps_guide_test: PASS (parser, worker, reroute, retry, replace, cancel, arrival, fallback)");
    return 0;
}
