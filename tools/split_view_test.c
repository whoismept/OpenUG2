#include "split_view.h"
#include <assert.h>
#include <math.h>
#include <float.h>
#include <stdio.h>
int main(void) {
    SvRect r[2];
    assert(sv_layout(1,1280,721,r)==1 && r[0].h==721);
    assert(sv_layout(2,1280,721,r)==2 && r[0].h==360 && r[1].y==361 && r[1].h==360);
    assert(sv_layout(2,1,1,r)==1 && r[0].h==1);
    assert(sv_layout(2,0,20,r)==0 && sv_layout(2,20,20,NULL)==0);
    for(int h=2;h<200;h++) {
        assert(sv_layout(2,100,h,r)==2);
        assert(r[0].y+r[0].h<=r[1].y && r[1].y+r[1].h==h);
    }
    float center[2]={100,-100}, route[]={101,-100,100,-101,110,-100};
    assert(sv_course_covered(route,3,center,10));
    assert(!sv_course_covered(route,3,center,9));
    assert(!sv_course_covered(route,1,center,10));
    route[0]=NAN;assert(!sv_course_covered(route,3,center,10));
    assert(sv_inside_next((float[3]){109,-100,0},(float[2]){1,0},center,10));
    assert(!sv_inside_next((float[3]){109,-100,0},(float[2]){2,0},center,10));
    assert(!sv_inside_next((float[3]){0,0,0},(float[2]){0,0},center,INFINITY));
    assert(!sv_inside_next((float[3]){FLT_MAX,FLT_MAX,0},(float[2]){0,0},(float[2]){0,0},FLT_MAX));
    assert(!sv_inside_next((float[3]){FLT_MAX,0,0},(float[2]){FLT_MAX,0},(float[2]){FLT_MAX,0},FLT_MAX));
    assert(!sv_inside_next((float[3]){0,0,0},(float[2]){0,0},(float[2]){NAN,0},10));
    assert(!sv_course_covered(NULL,2,center,10));
    for(int first=0;first<2;first++) {
        SvResults s;sv_results_init(&s);int f[2]={0,0};
        assert(!sv_results_done(&s) && !sv_results_expired(&s,10000,300));
        f[first]=1;sv_results_step(&s,100,f,1);
        assert(s.tick[first]==100 && s.place[first]==2 && !sv_results_done(&s));
        sv_results_step(&s,300,f,2);assert(s.tick[first]==100 && s.place[first]==2);
        f[1-first]=1;sv_results_step(&s,500,f,2);
        assert(sv_results_done(&s) && s.tick[1-first]==500 && s.place[1-first]==4);
        assert(!sv_results_expired(&s,799,300) && sv_results_expired(&s,800,300));
    }
    SvResults tie;sv_results_init(&tie);sv_results_step(&tie,0,(int[2]){1,1},0);
    assert(tie.tick[0]==0 && tie.tick[1]==0 && tie.place[0]==1 && tie.place[1]==2);
    puts("split_view_test: PASS (layout, coverage, travel guard, both finish orders, ties, result delay)");
    return 0;
}
