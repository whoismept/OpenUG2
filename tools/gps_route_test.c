/* Focused route projection, forward progress, and bearing snap checks. */
#define GPS_MARKER_NO_GPU
#include "../src/gps_marker.h"
#include <assert.h>
int main(void) {
    const float xy[]={0,0, 100,0, 100,0, 100,100, 0,100};
    const int path[]={0,1,2,3,4};
    GpsRouteState s={0}; GpsRouteSample p;
    assert(gps_route_sample(&s,xy,5,path,5,30,4,&p));
    assert(fabsf(p.x-70)<.01f && fabsf(p.y-0)<.01f && fabsf(p.distance-4)<.01f);
    assert(gps_route_sample(&s,xy,5,path,5,100,30,&p));
    assert(p.segment==2 && fabsf(p.x-100)<.01f && fabsf(p.y-70)<.01f);
    assert(gps_route_sample(&s,xy,5,path,5,20,0,&p));
    assert(p.segment>=2 && p.distance>70);
    assert(gps_route_sample(&s,xy,5,path,5,100,95,&p));
    assert(fabsf(p.x-65)<.01f && fabsf(p.y-100)<.01f);
    const int bad[]={0,5}; assert(!gps_route_sample(&s,xy,5,bad,2,0,0,&p));
    assert(!gps_route_sample(&s,xy,5,path,5,NAN,0,&p));
    float damaged[]={0,0,INFINITY,0}; int pair[]={0,1};
    assert(!gps_route_sample(&s,damaged,2,pair,2,0,0,&p));
    s=(GpsRouteState){.segment=999};
    assert(gps_route_sample(&s,xy,5,path,5,30,4,&p) && p.distance<5);
    /* Before a closed road at x=8 the way round leads back first; its far end is nearer but behind it. */
    const float round[]={0,0, 0,60, 10,60, 10,0, 100,0};
    CareerRoads closed={.lines={{{8,-5,8,5},1}},.count=1,.selection=-2};
    s=(GpsRouteState){.closures=&closed};
    assert(gps_route_sample(&s,round,5,path,5,7,0,&p) && p.segment==0 && p.x==0 && fabsf(p.y-40)<.01f);
    /* A way round shorter than the look-ahead: aim at the corner that can be seen, not across the closure. */
    const float tight[]={0,0, 0,10, 10,10, 10,0, 100,0};
    s=(GpsRouteState){.closures=&closed};
    assert(gps_route_sample(&s,tight,5,path,5,7,0,&p) && p.x==0 && p.y==10);
    s=(GpsRouteState){0};
    assert(gps_route_sample(&s,round,5,path,5,7,0,&p) && p.segment>=2);
    puts("gps route tests: PASS"); return 0;
}
