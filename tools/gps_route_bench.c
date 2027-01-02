/* Optional timing over the player's road network. No fixed game coordinates. */
#include "gps_retail.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int compare(const void *a,const void *b) {
    double x=*(const double *)a,y=*(const double *)b;
    return (x>y)-(x<y);
}
int main(void) {
    const char *root=getenv("OPENUG2_DATA");
    if (!root || !*root) { puts("SKIP GPS timing: OPENUG2_DATA unset"); return 77; }
    char path[1100]; snprintf(path,sizeof path,"%s/TRACKS/ROUTESL4RA/RoutesFreeRoam.bin",root);
    FILE *asset=fopen(path,"rb");
    if (!asset) { puts("SKIP GPS timing: road file unavailable"); return 77; }
    fclose(asset);
    GpsRetailNetwork n={0};
    if (!gps_retail_load(&n,path)) { fputs("GPS timing: road file could not be decoded\n",stderr); return 1; }
    if (!n.roads.segment_count) { gps_retail_free(&n); return 1; }
    enum { SAMPLES=100 };
    double ms[SAMPLES]; int solved=0; size_t most_closed=0;
    for (int k=0;k<SAMPLES;k++) {
        const RoadSegment *a=n.roads.segments+(size_t)k*n.roads.segment_count/SAMPLES;
        const RoadSegment *b=n.roads.segments+((size_t)k*7919+n.roads.segment_count/2)%n.roads.segment_count;
        GpsRetailPoint start={a->x,a->y,0},goal={b->x,b->y,0};
        GpsRetailRoute route={0}; size_t closed=0;
        Uint64 begin=SDL_GetPerformanceCounter();
        solved+=gps_retail_branch_search(&n,start,goal,0,NULL,&route,&closed);
        ms[k]=1000.0*(SDL_GetPerformanceCounter()-begin)/SDL_GetPerformanceFrequency();
        if (closed>most_closed) most_closed=closed;
        gps_retail_route_free(&route);
    }
    qsort(ms,SAMPLES,sizeof ms[0],compare);
    printf("GPS timing: %zu sectors, %zu segments; %d/%d solved; median %.3f ms, p95 %.3f ms, max %.3f ms; max expanded %zu\n",
        n.roads.sector_count,n.roads.segment_count,solved,SAMPLES,ms[50],ms[94],ms[99],most_closed);
    gps_retail_free(&n);
    return solved?0:1;
}
