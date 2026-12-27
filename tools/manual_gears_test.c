/* Invented tuning; automatic trace is also usable against the previous adapter. */
#define STAGE5_TEST_NO_MAIN
#include "drive_stage5_test.c"
#include "options_menu.h"
static void automatic_trace(void) {
    Trace t;init(&t,1.2f);
    for(int i=0;i<1800;i++) {
        step(&t,i<900?1:i<1200?-1:i<1400?0:1,0,15);
        printf("%d %a %a %a %a %a %a\n",stage1_drive_gear(&t.drive),
            (double)stage1_drive_rpm(&t.drive),(double)t.p[0],(double)t.v[0],
            (double)t.drive.body.force[0],(double)t.drive.drivetrain.wheel[0].omega,
            (double)t.drive.drivetrain.engage);
    }
}
static void manual_driver(void) {
    Trace t;init(&t,1.2f);
    Stage1Drive *s=&t.drive;
    stage1_drive_controls(s,1,0,0,1);
    assert(stage1_drive_command(s,0)==2);
    for(int i=0;i<240;i++)step(&t,1,0,15);
    assert(s->drivetrain.target_gear==2); /* no automatic gear request */
    stage1_drive_controls(s,1,1,0,1);
    assert(stage1_drive_command(s,0)==3);
    for(int i=0;i<120;i++) {
        stage1_drive_controls(s,1,1,0,1);step(&t,1,0,15);
    }
    assert(s->manual_gear==3 && s->drivetrain.target_gear==3);
    for(int i=0;i<12;i++){
        stage1_drive_controls(s,1,0,0,1);stage1_drive_controls(s,1,1,0,1);
    }
    assert(s->manual_gear==s->drivetrain.car.gear_count+1);
    for(int i=0;i<12;i++){
        stage1_drive_controls(s,1,0,0,1);stage1_drive_controls(s,1,0,1,1);
    }
    assert(s->manual_gear==2);
    stage1_drive_controls(s,1,0,0,1);stage1_drive_controls(s,1,1,1,1);
    assert(s->manual_gear==2);
    stage1_drive_controls(s,1,0,0,0);stage1_drive_controls(s,1,1,0,0);
    stage1_drive_controls(s,1,1,0,1);assert(s->manual_gear==2);
    stage1_drive_controls(s,1,0,0,1);stage1_drive_controls(s,1,1,0,1);
    assert(s->manual_gear==3);
    stage1_drive_reset(s,t.v,t.h);
    assert(s->transmission_manual && s->manual_gear==2 && s->shift_previous==1);
    stage1_drive_controls(s,1,1,0,1);assert(s->manual_gear==2);
    assert(stage1_drive_command(s,1)==DRV_GEAR_R);
    assert(stage1_drive_command(s,0)==2);
    stage1_drive_controls(s,0,0,0,1);
    assert(stage1_drive_command(s,0)==DRV_CMD_AUTO);
    s->drivetrain.gear=4;
    stage1_drive_controls(s,1,1,0,1);assert(s->manual_gear==4);
    stage1_drive_controls(s,1,1,0,1);assert(s->manual_gear==4);
    /* Car replacement initializes a fresh driver; the profile supplies its mode. */
    DrvCar replacement=car(1.4f);
    assert(!configured_init(s,&replacement,&resistance,0));
    stage1_drive_controls(s,1,0,0,1);assert(s->manual_gear==2);
}
static void automatic_unchanged(int contacts) {
    Trace a,b;
    if(contacts)contact_init(&a,8);else init(&a,1.2f);
    if(contacts==2){
        BodyCar body={.yaw_scale=a.drive.contacts.car.yaw_scale};float adjusted[3];
        ct_inertia(&a.drive.contacts.car,body.inertia,adjusted);
        assert(!stage5_drive_body(&a.drive,&body,1,0,1));
    }
    b=a;PhysRideState ride={.contact_mask=15};
    for(int i=0;i<1500;i++) {
        stage1_drive_controls(&a.drive,0,i%9<3,i%11<3,1);
        float pedal=i<700?1:i<1000?-1:0;
        if(contacts){tick5(&a,pedal,0,0,&ride);tick5(&b,pedal,0,0,&ride);}
        else{step(&a,pedal,0,15);step(&b,pedal,0,15);}
        assert(!memcmp(&a.drive.drivetrain,&b.drive.drivetrain,sizeof a.drive.drivetrain));
        assert(!memcmp(&a.drive.body,&b.drive.body,sizeof a.drive.body));
        assert(!memcmp(a.p,b.p,sizeof a.p)&&!memcmp(a.v,b.v,sizeof a.v));
    }
}
static void contact_manual(int dynamic) {
    Trace t;contact_init(&t,0);PhysRideState ride={.contact_mask=15};
    if(dynamic){
        BodyCar body={.yaw_scale=t.drive.contacts.car.yaw_scale};float adjusted[3];
        ct_inertia(&t.drive.contacts.car,body.inertia,adjusted);
        assert(!stage5_drive_body(&t.drive,&body,1,0,1));
    }
    stage1_drive_controls(&t.drive,1,0,0,1);
    tick5(&t,1,0,0,&ride);assert(t.drive.drivetrain.target_gear==2);
    stage1_drive_controls(&t.drive,1,1,0,1);
    tick5(&t,1,0,0,&ride);assert(t.drive.drivetrain.target_gear==3);
    for(int i=0;i<120;i++)tick5(&t,1,0,0,&ride);
    assert(t.drive.drivetrain.target_gear==3);
    stage1_drive_reset(&t.drive,(float[2]){0,0},0);t.v[0]=t.v[1]=0;
    tick5(&t,-1,0,0,&ride);assert(t.drive.drivetrain.target_gear==DRV_GEAR_R);
    tick5(&t,1,0,0,&ride);assert(t.drive.drivetrain.target_gear==2);
}
static void player_option(void) {
    StProfile profile={0},loaded={0};st_profile_defaults(&profile,0);
    strcpy(profile.name,"GEARTEST");
    uint8_t before[ST_PAYLOAD_SIZE],after[ST_PAYLOAD_SIZE],bytes[ST_PROFILE_FILE_SIZE];
    st_profile_pack_payload(&profile,before);
    for(int context=OM_CTX_FRONTEND;context<=OM_CTX_INGAME;context++) {
        OptionsMenu m={0};OmConfig cfg;StGraphics gfx={0};StGfxCaps caps={0};
        om_config_default(&cfg,(OmContext)context);
        cfg.profile=&profile;
        if(context==OM_CTX_INGAME)om_open_hub(&m,&cfg,&gfx,&caps,NULL);
        else om_open_frontend_hub(&m,&cfg,&gfx,&caps,NULL);
        gc_snap_to(&m.hub,3);om_input(&m,OM_IN_ACCEPT);om_update(&m,1);
        assert(om_screen(&m)==OM_SCREEN_PLAYER);
        int row=-1;
        for(int i=0;i<om_row_count(&m);i++) if(om_row(&m,i)->label_key==0xD31407E7u)row=i;
        assert(row>=0);
        for(int i=0;i<row;i++)om_input(&m,OM_IN_DOWN);
        assert(!strcmp(om_row_value_text(&m,row,NULL),"Auto"));
        om_input(&m,OM_IN_RIGHT);
        assert(profile.player[0].transmission==1);
        assert(om_poll_event(&m)==OM_EV_NONE);
        assert(!strcmp(om_row_value_text(&m,row,NULL),"Manual"));
        st_profile_pack_payload(&profile,after);
        int changes=0;for(unsigned i=0;i<sizeof before;i++)changes+=before[i]!=after[i];
        assert(changes==1); /* compatible field; every other payload byte retained */
        assert(st_profile_serialize(&profile,bytes,sizeof bytes)==sizeof bytes);
        assert(st_profile_parse(bytes,sizeof bytes,&loaded)==ST_OK && loaded.player[0].transmission==1);
        om_input(&m,OM_IN_BACK);om_update(&m,1);assert(om_screen(&m)==OM_SCREEN_HUB);
        assert(om_poll_event(&m)==OM_EV_PROFILE_CHANGED && om_poll_event(&m)==OM_EV_NONE);
        gc_snap_to(&m.hub,3);om_input(&m,OM_IN_ACCEPT);om_update(&m,1);
        for(int i=0;i<row;i++)om_input(&m,OM_IN_DOWN);
        assert(om_row_value(&m,row)==1);
        om_input(&m,OM_IN_ACCEPT);assert(profile.player[0].transmission==0);
        assert(!om_apply_pending(&m)&&!om_reinit_pending(&m));
        om_close(&m);
    }
    /* Missing profile retains upstream's unavailable Player page. */
    OptionsMenu m={0};OmConfig cfg;StGraphics gfx={0};StGfxCaps caps={0};
    om_config_default(&cfg,OM_CTX_INGAME);om_open_hub(&m,&cfg,&gfx,&caps,NULL);
    gc_snap_to(&m.hub,3);om_input(&m,OM_IN_ACCEPT);om_update(&m,1);
    assert(om_screen(&m)==OM_SCREEN_HUB);
}
int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"--auto")){automatic_trace();return 0;}
    stage123_regressions();manual_driver();automatic_unchanged(0);
    automatic_unchanged(1);automatic_unchanged(2);contact_manual(0);contact_manual(1);player_option();
    puts("Manual gears: driver, contacts, automatic equality, Player option and profile round trip passed");
    return 0;
}
