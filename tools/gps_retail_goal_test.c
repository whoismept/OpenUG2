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
    assert(gps_retail_branch_search(&n,(GpsRetailPoint){0,0,0},(GpsRetailPoint){20,0,0},0,NULL,&r,&expanded));
    assert(r.count==3 && r.cost==20 && r.points[1].x==10 && r.points[1].y==0 && expanded>0);
    gps_retail_route_free(&r);
    /* A closed road between x=0 and x=10 (y -5..5) and a second way round it by y=10. */
    {
        RoadSegment s[6]={{.x=0},{.x=10},{.x=20},{.x=0,.y=10},{.x=10,.y=10},{.x=20,.y=10}};
        RoadSector c[2]={{.id=1,.segment_count=3},{.id=2,.first_segment=3,.segment_count=3}};
        GpsRetailConnection l[2]={{{0,0},{1,2}},{{2,2},{1,2}}};
        GpsRetailNetwork m={.roads={c,s,2,6},.connections=l,.connection_count=2};
        CareerRoads closed={.lines={{{5,-5,5,5},1}},.count=1,.selection=-2};
        GpsRetailPoint a={0,0,0},b={20,0,0},front={4.9f,0,0},nearer_behind={5.1f,0,0};
        assert(gps_retail_branch_search(&m,a,b,0,&closed,&r,NULL));
        assert(r.count==5 && r.cost==40 && r.points[1].y==10 && r.points[3].y==10);
        gps_retail_route_free(&r);
        /* Right in front of it the route starts on this side, and on the other side likewise. */
        s[1].x=6;
        assert(gps_retail_branch_search(&m,front,b,0,&closed,&r,NULL));
        assert(r.points[0].x==0 && r.points[1].y==10); gps_retail_route_free(&r);
        assert(gps_retail_branch_search(&m,nearer_behind,b,0,&closed,&r,NULL));
        assert(r.points[0].x==6 && r.count==2); gps_retail_route_free(&r);
        /* Open in another stage; and with no way round, the old route rather than none. */
        closed.selection=-3;
        assert(gps_retail_branch_search(&m,a,b,0,&closed,&r,NULL));
        assert(r.count==3 && r.cost==20); gps_retail_route_free(&r);
        closed.selection=-2; m.connection_count=0;
        assert(gps_retail_branch_search(&m,a,b,0,&closed,&r,NULL));
        assert(r.count==3 && r.cost==20); gps_retail_route_free(&r);
    }
    /* Heights have no routing meaning in this XY graph. */
    assert(gps_retail_branch_search(&n,(GpsRetailPoint){20,10,100},(GpsRetailPoint){0,0,-100},0,NULL,&r,NULL));
    assert(r.count==4 && fabsf(r.cost-30)<.001f && r.points[0].y==10 && r.points[3].x==0);
    gps_retail_route_free(&r);
    n.connection_count=0;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0,0,0},(GpsRetailPoint){20,10,0},0,NULL,&r,NULL));
    n.connection_count=2;
    links[0].sector[0]=-1; links[1].index[0]=100;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0,0,0},(GpsRetailPoint){20,10,0},0,NULL,&r,NULL));
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){NAN,0,0},(GpsRetailPoint){0},0,NULL,&r,NULL));
    sectors[0].segment_count=2;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0},(GpsRetailPoint){0},0,NULL,&r,NULL));
    sectors[0].segment_count=3; sectors[1].first_segment=2;
    assert(!gps_retail_branch_search(&n,(GpsRetailPoint){0},(GpsRetailPoint){0},0,NULL,&r,NULL));
    enum { LONG_ROAD=9000 };
    RoadSegment *line=calloc(LONG_ROAD,sizeof *line); assert(line);
    for (int i=0;i<LONG_ROAD;i++) line[i].x=(float)i;
    RoadSector long_sector={.id=2,.segment_count=LONG_ROAD};
    GpsRetailNetwork long_net={.roads={&long_sector,line,1,LONG_ROAD}};
    assert(!gps_retail_branch_search(&long_net,(GpsRetailPoint){0},(GpsRetailPoint){LONG_ROAD-1,0,0},0,NULL,&r,NULL));
    assert(!r.count && !r.points); free(line);
    puts("gps_retail_goal_test: PASS"); return 0;
}
