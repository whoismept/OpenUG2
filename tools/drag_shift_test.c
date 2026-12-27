/* Synthetic cars and local feedback policy; no original timing claim. */
#include "physics.h"
#include "drag_shift_rules.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#ifdef NDEBUG
#error "drag_shift_test requires assertions"
#endif
static N2PhysicsAttr car(void) {
    N2PhysicsAttr a={0};
    a.idle_rpm=800;a.redline_rpm=6000;a.limiter_rpm=7000;
    a.gearbox[0].gear_count=3;a.gearbox[0].final_drive=3;
    a.gearbox[0].forward[0]=3;a.gearbox[0].forward[1]=2;a.gearbox[0].forward[2]=1;
    for(int k=0;k<9;k++)a.torque[k]=1;
    return a;
}
static float speed_for(float rpm,float ratio) {
    return rpm*6.283185307f*.3f/(PHYS_TICKRATE*60*ratio*3);
}
static void grades(void) {
    const float rpm[]={5000,5250,5749,5750,6000,6250,6251};
    const int expected[]={RR_SHIFT_EARLY,RR_SHIFT_GOOD,RR_SHIFT_GOOD,
        RR_SHIFT_PERFECT,RR_SHIFT_PERFECT,RR_SHIFT_PERFECT,RR_SHIFT_LATE};
    for(unsigned k=0;k<sizeof rpm/sizeof rpm[0];k++)
        assert(rr_drag_grade_value(rpm[k],6000,750,1,2)==expected[k]);
    assert(rr_drag_grade_value(NAN,6000,750,1,2)==RR_SHIFT_NONE);
    assert(rr_drag_grade_value(6000,0,750,1,2)==RR_SHIFT_NONE);
    assert(rr_drag_grade_value(6000,6000,0,1,2)==RR_SHIFT_NONE);
    assert(rr_drag_grade_value(6000,6000,750,2,1)==RR_SHIFT_NONE);
    assert(rr_drag_grade_value(6000,6000,750,6,7)==RR_SHIFT_NONE);
    assert(rr_drag_grade_value(6000,6000,750,1,3)==RR_SHIFT_NONE);
    assert(rr_drag_grade_value(6000,6000,750,INT_MAX,INT_MIN)==RR_SHIFT_NONE);
    assert(!rr_drag_grade_text(RR_SHIFT_NONE));
    assert(!rr_drag_grade_text(99));
}
static void accepted_and_expiry(void) {
    N2PhysicsAttr a=car();PhysManual s={.gear=1,.rpm=900};
    float speed=speed_for(6000,3);
    float gain=phys_manual_step(&s,&a,0,0,.3f,speed,1,1,1.f/60);
    assert(s.gear==2 && gain==0);
    /* The old RPM is deliberately stale. Use outgoing, not new-gear RPM. */
    assert(s.shift_quality==RR_SHIFT_PERFECT);
    assert(s.rpm<5000 && s.feedback_seconds==RR_SHIFT_FEEDBACK_SECONDS);
    phys_manual_step(&s,&a,0,0,.3f,speed,1,1,1.f/60);
    assert(s.gear==2 && s.feedback_seconds<RR_SHIFT_FEEDBACK_SECONDS);
    for(int k=0;k<61;k++)phys_manual_step(&s,&a,0,0,.3f,speed,0,0,1.f/60);
    assert(s.feedback_seconds==0 && s.shift_quality==RR_SHIFT_NONE);
    s=(PhysManual){.gear=1};
    phys_manual_step(&s,&a,0,0,.3f,speed_for(4800,3),1,1,.02f);
    assert(s.shift_quality==RR_SHIFT_EARLY);
    s.shift=0;
    phys_manual_step(&s,&a,0,0,.3f,speed,1,-1,.02f);
    assert(s.gear==1 && s.shift_quality==RR_SHIFT_NONE && s.feedback_seconds==0);
    s=(PhysManual){.gear=3};
    phys_manual_step(&s,&a,0,0,.3f,speed,1,1,.02f);
    assert(s.gear==3 && !s.feedback_seconds);
    s=(PhysManual){.gear=1,.failed=1};
    phys_manual_step(&s,&a,0,0,.3f,speed,1,1,.02f);
    assert(s.gear==1 && !s.feedback_seconds);
    s=(PhysManual){.gear=1};
    phys_manual_step(&s,&a,0,0,.3f,speed_for(6500,3),1,1,.02f);
    assert(s.shift_quality==RR_SHIFT_LATE);
    s=(PhysManual){0}; /* same reset used on race preparation/restart */
    assert(!s.shift_quality && !s.feedback_seconds);
}
static void drive_trace(void) {
    N2PhysicsAttr a=car();PhysManual s={0};
    for(int k=0;k<600;k++) {
        int shift=k%37==0?1:k%53==0?-1:0;
        float speed=speed_for((float)(k%150)*60,3);
        float gain=phys_manual_step(&s,&a,0,0,.3f,speed,k<400?1:0,shift,1.f/60);
        printf("%d %d %a %a %a %a\n",s.gear,s.failed,
            (double)s.rpm,(double)s.heat,(double)s.shift,(double)gain);
    }
}
int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"--drive-trace")){drive_trace();return 0;}
    grades();accepted_and_expiry();
    puts("drag_shift_test: PASS");return 0;
}
