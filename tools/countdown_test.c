/* Exercise the gameplay drivetrain and dynamic body across countdown and GO. */
#define STAGE5_TEST_NO_MAIN
#include "drive_stage5_test.c"
#include "player_motion.h"

static float incoming_rpm;
static void observe_incoming(void *user,const Stage1Drive *s,float h,int preparation) {
    (void)user;(void)h;
    if(!preparation && incoming_rpm<0)incoming_rpm=stage1_drive_rpm(s);
}
static void countdown_tick(Trace *t,PlayerMotion *motion,int countdown,float pedal) {
    int moving=player_motion_tick(motion,!countdown,0,pedal!=0);
    float x=t->p[0],y=t->p[1],h=t->h;
    t->drive.start_hold=countdown;
    t->drive.session=drive_session_local(!countdown,countdown);
    tick5(t,pedal,0,!moving,NULL);
    if(countdown) {
        assert(t->p[0]==x && t->p[1]==y && t->h==h);
        assert(t->drive.drivetrain.brake==1 && t->drive.drivetrain.handbrake==0);
    }
}
static void countdown(void) {
    assert(player_countdown_rev(0,0,1,1,1,1,0));
    assert(player_countdown_rev(0,0,1,1,0,1,0));
    assert(!player_countdown_rev(1,0,1,1,1,1,0));
    assert(!player_countdown_rev(0,1,1,1,1,1,0));
    assert(!player_countdown_rev(0,0,0,1,1,1,0));
    assert(!player_countdown_rev(0,0,1,0,1,1,0));
    assert(!player_countdown_rev(0,0,1,1,0,0,0));
    assert(!player_countdown_rev(0,0,1,1,1,1,1));
    Trace t;contact_init(&t,0);
    BodyCar body={.inertia={1,1,1},.yaw_scale=1};
    assert(!stage5_drive_body(&t.drive,&body,1,0,1));
    PlayerMotion motion={.awaiting_drive=1};
    float x=t.p[0],y=t.p[1],h=t.h;
    float initial=stage1_drive_rpm(&t.drive);
    for(int k=0;k<60;k++)countdown_tick(&t,&motion,1,1);
    float raised=stage1_drive_rpm(&t.drive),body_z=t.drive.motion.position[2];
    assert(raised>initial && t.drive.drivetrain.gear==DRV_GEAR_N);
    assert(t.p[0]==x && t.p[1]==y && t.h==h);
    for(int k=0;k<60;k++)countdown_tick(&t,&motion,1,0);
    float fallen=stage1_drive_rpm(&t.drive);
    assert(fallen<raised && t.p[0]==x && t.p[1]==y && t.h==h);
    for(int k=0;k<60;k++)countdown_tick(&t,&motion,1,1);
    float launch=stage1_drive_rpm(&t.drive);
    assert(launch>fallen && t.p[0]==x && t.p[1]==y && t.h==h);
    assert(t.drive.dynamic_initialized && t.drive.motion.position[2]!=body_z);
    Trace held=t;PlayerMotion held_motion=motion;
    incoming_rpm=-1;held.drive.body_observe=observe_incoming;
    countdown_tick(&held,&held_motion,0,1);
    assert(incoming_rpm==launch && held.drive.drivetrain.target_gear!=DRV_GEAR_N);
    for(int k=0;k<180;k++)countdown_tick(&held,&held_motion,0,1);
    assert(held.p[0]>x && held.s>0);
    incoming_rpm=-1;t.drive.body_observe=observe_incoming;
    countdown_tick(&t,&motion,0,0);
    assert(incoming_rpm==launch && stage1_drive_rpm(&t.drive)>initial && t.drive.dynamic_initialized);
    countdown_tick(&t,&motion,0,1);
    assert(stage1_drive_rpm(&t.drive)>initial && t.drive.drivetrain.target_gear!=DRV_GEAR_N);
    for(int k=0;k<180;k++)countdown_tick(&t,&motion,0,1);
    assert(t.p[0]>x && t.s>0);
    printf("countdown: pedal rise/fall, grid hold, body and GO passed (%.0f/%.0f/%.0f rpm)\n",raised,fallen,launch);
}
static void lower_stage(void) {
    Trace t;init(&t,1.2f);t.drive.start_hold=1;
    t.drive.drivetrain.gear=DRV_GEAR_N;t.drive.drivetrain.target_gear=2;
    for(int k=0;k<60;k++)step(&t,1,1,15);
    assert(t.drive.drivetrain.gear==DRV_GEAR_N && t.drive.drivetrain.target_gear==DRV_GEAR_N);
    assert(stage1_drive_rpm(&t.drive)>t.drive.drivetrain.car.idle_rpm);
}
int main(void){countdown();lower_stage();return 0;}
