/* Invented graphs: shortest distance, links, disconnected roads and bounds. */
#include "gps_retail.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    RoadSegment segments[5]={{.x=0},{.x=10},{.x=20},{.x=10,.y=10},{.x=20,.y=10}};
    RoadSector sectors[2]={{.id=7,.segment_count=3},{.id=8,.first_segment=3,.segment_count=2}};
    GpsRetailConnection links[2]={{{1,0},{7,8}},{{1,2},{8,7}}};
    GpsRetailNetwork n={.roads={sectors,segments,2,5},.connections=links,.connection_count=2};
    GpsRetailRoute r={0}; size_t expanded=0;
    assert(gps_retail_branch_search(&n,(GpsRetailPoint){0,0,0},(GpsRetailPoint){20,0,0},0,&r,&expanded));
    assert(r.count==3 && r.cost==20 && r.points[1].x==10 && r.points[1].y==0 && expanded>0);
    gps_retail_route_free(&r);
    /* Heights have no routing meaning in this XY graph. */
    assert(gps_retail_branch_search(&n,(GpsRetailPoint){20,10,100},(GpsRetailPoint){0,0,-100},0,&r,NULL));
    assert(r.count==4 && fabsf(r.cost-30)<.001f && r.points[0].y==10 && r.points[3].x==0);
    gps_retail_route_free(&r);
    n.connection_count=0;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0,0,0},(GpsRetailPoint){20,10,0},0,&r,NULL));
    n.connection_count=2;
    links[0].sector[0]=-1; links[1].index[0]=100;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0,0,0},(GpsRetailPoint){20,10,0},0,&r,NULL));
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){NAN,0,0},(GpsRetailPoint){0},0,&r,NULL));
    sectors[0].segment_count=2;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0},(GpsRetailPoint){0},0,&r,NULL));
    sectors[0].segment_count=3; sectors[1].first_segment=2;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0},(GpsRetailPoint){0},0,&r,NULL));
    enum { LONG_ROAD=9000 };
    RoadSegment *line=calloc(LONG_ROAD,sizeof *line); assert(line);
    for (int i=0;i<LONG_ROAD;i++) line[i].x=(float)i;
    RoadSector long_sector={.id=2,.segment_count=LONG_ROAD};
    GpsRetailNetwork long_net={.roads={&long_sector,line,1,LONG_ROAD}};
    assert(!gps_retail_branch_search(&long_net,(GpsRetailPoint){0},(GpsRetailPoint){LONG_ROAD-1,0,0},0,&r,NULL));
    assert(!r.count && !r.points); free(line);
    puts("gps_retail_goal_test: PASS"); return 0;
}
