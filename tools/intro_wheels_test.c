#include "race_intro.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void wheel_motion(void) {
    static RaceIntro ri;
    ri=(RaceIntro){.ready=1,.c=8,.npath=4};
    for(int k=0;k<4;k++) {
        ri.path[k].nkeys=2;ri.path[k].frames=8;
        ri.path[k].q[0][3]=ri.path[k].q[1][3]=1;
    }
    ri.path[0].t[1][0]=4;ri.path[1].t[1][0]=-4;
    ri.path[2].t[1][1]=4;ri.path[3].t[1][0]=.004f;
    assert(race_intro_wheel_angle(&ri,0,1,2)==0); /* before start */
    race_intro_start(&ri);
    assert(race_intro_wheel_angle(&ri,0,1,2)==0);
    assert(race_intro_step(&ri));
    assert(fabsf(race_intro_wheel_angle(&ri,0,0,2))<1e-6f);
    assert(fabsf(race_intro_wheel_angle(&ri,0,.5f,2)-.25f)<1e-6f);
    assert(fabsf(race_intro_wheel_angle(&ri,0,1,2)-.5f)<1e-6f);
    assert(fabsf(race_intro_wheel_angle(&ri,1,1,2)+.5f)<1e-6f);
    assert(fabsf(race_intro_wheel_angle(&ri,0,1,.1f)-fmodf(10.f,6.28318530718f))<1e-5f);
    assert(race_intro_wheel_angle(&ri,2,1,2)==0); /* lateral motion */
    assert(race_intro_wheel_angle(&ri,3,1,2)==0); /* below .1 m/s */
    float saved=race_intro_wheel_angle(&ri,0,1,2);
    float pose[3]={9,8,7},heading=0;
    ri.anchor.yaw=1.2f;ri.anchor.pos[0]=100;
    race_intro_present(&ri,0,1,pose,&heading);
    race_intro_present(&ri,1,1,pose,&heading);
    assert(race_intro_wheel_angle(&ri,0,1,2)==saved); /* render/camera sampling does not advance */
    assert(!race_intro_wheel_angle(&ri,-1,1,2) && !race_intro_wheel_angle(&ri,4,1,2));
    assert(!race_intro_wheel_angle(&ri,0,1,0) && !race_intro_wheel_angle(&ri,0,1,NAN));
    assert(!race_intro_wheel_angle(&ri,0,1,INFINITY));
    assert(!race_intro_wheel_angle(&ri,0,-.1f,2) && !race_intro_wheel_angle(&ri,0,1.1f,2));
    assert(!race_intro_wheel_angle(&ri,0,NAN,2));
    ri.path[1].nkeys=0;assert(!race_intro_wheel_angle(&ri,1,1,2));
    ri.path[1].nkeys=2;
    for(int tick=1;tick<4;tick++)assert(race_intro_step(&ri));
    assert(fabsf(race_intro_wheel_angle(&ri,0,1,2)-2)<1e-6f);
    assert(race_intro_step(&ri));
    assert(fabsf(race_intro_wheel_angle(&ri,0,.5f,2)-2)<1e-6f); /* stopped at final key */
    race_intro_skip(&ri);assert(!race_intro_wheel_angle(&ri,0,1,2));
    race_intro_start(&ri);assert(!race_intro_wheel_angle(&ri,0,1,2));
    assert(race_intro_step(&ri) && fabsf(race_intro_wheel_angle(&ri,0,1,2)-.5f)<1e-6f);
    while(race_intro_cinematic(&ri))race_intro_step(&ri);
    assert(!race_intro_wheel_angle(&ri,0,1,2));
}

int main(void) {
    wheel_motion();
    puts("intro wheels: PASS");
    return 0;
}
