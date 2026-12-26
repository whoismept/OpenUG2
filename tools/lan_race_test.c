/* Race adapter checks with synthetic cars and a synthetic transport. */
#define LAN_TEST
#include <SDL.h>
#include "ai.h"
#include "physics.h"
#include "world.h"
#include "../src/lan.c"
#include "lan_race.h"
#include <assert.h>
/* The adapter only asks whether the received grid is supported. Exercise both answers. */
static int support=1, checks;
static float ground_offset;
int world_race_grid_ground(const N2Scene *s,const WEvent *e,const float grid[3],float *z) {
    (void)s;(void)e;checks++;*z=grid[2]+ground_offset;return support;
}
void world_race_begin(WRace *r,float x,float y) { (void)x;(void)y;r->lap=1; }
int world_race_progress_update(WRace *r,int circuit,float x,float y) {
    (void)r;(void)circuit;(void)x;(void)y;return 0;
}
int main(void) {
    lan_test_no_sockets=1;
    NetRace host={.on=1},guest={.on=2};host.lan=lan_create();guest.lan=lan_create();
    assert(lan_host(host.lan,"Host","CAR",0));
    LanRace race={.event=1234,.laps=2};lan_set_race(host.lan,&race);
    host.lan->state=LAN_LOADING;
    guest.lan->state=LAN_LOADING;guest.lan->slot=1;
    assert(!ng_field_ready(&guest));
    AiCar player={.pos={10,20,3},.head=1},cars[N_RACE_AI]={{.pos={15,20,3},.head=1}};
    assert(ng_bind(&host,&player,cars,NULL,NULL)==1 && host.bound);
    assert(host.lan->race.grid_ready && host.lan->race.grid[1][0]==15);
    guest.lan->race=host.lan->race;assert(ng_field_ready(&guest));
    AiCar guest_player={0},guest_cars[N_RACE_AI];memset(guest_cars,0,sizeof guest_cars);
    assert(ng_bind(&guest,&guest_player,guest_cars,NULL,NULL)==1);
    assert(guest_player.pos[0]==15 && guest_cars[0].pos[0]==10 && guest_player.head==1);
    assert(checks==2);
    AiCar saved=guest_player;
    ground_offset=2;
    assert(!ng_bind(&guest,&guest_player,guest_cars,NULL,NULL) && guest.invalid);
    assert(!memcmp(&saved,&guest_player,sizeof saved));
    ground_offset=0;guest.invalid=0;support=0;
    assert(!ng_bind(&guest,&guest_player,guest_cars,NULL,NULL) && guest.invalid);
    support=1;
    host.lan->state=LAN_LOADING;int tick=99;host.now=100;
    assert(!ng_go(&host,&tick,180) && tick==0 && host.lan->player[0].loaded);
    host.lan->state=LAN_COUNTDOWN;host.lan->go_at=102;
    assert(!ng_go(&host,&tick,180) && tick==60);
    host.lan->state=LAN_RACE;host.lan->go_at=100;host.now=101;
    PhysClock clock={0};assert(ng_steps(&host,0,180,&clock,0)==1);
    assert(ng_steps(&host,1,10,&clock,1)==20);
    assert(ng_steps(&host,1,60,&clock,1)==0);
    host.now=101.01;assert(ng_steps(&host,1,60,&clock,1)==0 && clock.remainder>0);
    const float pos[3]={10,20,3},vel[2]={1,0};PhysRideState ride={.z=3};int place=0;
    ng_send(&host,60,pos,vel,1,&ride,0,1,&place);
    assert(place==1 && host.finish==60 && lan_player(host.lan,0)->finish_tick==60);
    host.remote.finished=1;host.remote.finish_tick=59;
    ng_send(&host,61,pos,vel,200,&ride,0,1,&place);assert(place==2 && host.finish==60);
    /* Local physics accumulates turns; its wire pose must stay within the reader's bounds. */
    unsigned char wire[PACKET];Out out={wire,0,sizeof wire};
    put_pose(&out,&lan_player(host.lan,0)->pose);
    In input={wire,out.n,0,0};LanPose decoded;get_pose(&input,&decoded);
    assert(!input.bad && input.at==input.n && fabsf(cosf(decoded.heading)-cosf(200))<.0001f);
    host.remote.finish_tick=60;ng_send(&host,62,pos,vel,1,&ride,0,1,&place);assert(place==1);
    guest.lan->state=LAN_RACE;guest.bound=1;guest.finish=60;
    guest.remote.finished=1;guest.remote.finish_tick=60;
    ng_send(&guest,62,pos,vel,1,&ride,0,1,&place);assert(place==2);
    char *args[]={"game","--lan-join","10.0.0.1","--lan-name","Driver"};NetRace cli={0};int i=1;
    assert(ng_cli(&cli,5,args,&i)==1 && i==2 && cli.on==2);i=3;
    assert(ng_cli(&cli,5,args,&i)==1 && !strcmp(cli.name,"Driver"));
    char *bad[]={"game","--lan-host","3"};i=1;NetRace off={0};assert(ng_cli(&off,3,bad,&i)==-1 && !off.on);
    AiCar remote_car={0};AiRace remote_driver={.progress={.active=1}};
    host.remote=(LanPlayer){.has_pose=1,.pose={.tick=60,.pos={10,20,3},
        .vel={60,0,0},.heading=0,.lift=1,.flags=LAN_BRAKE}};
    host.remote.before=host.remote.pose;
    ng_drive(&host,60,&remote_car,&remote_driver,1);
    assert(remote_car.pos[0]==10 && remote_car.vel[0]==1 && remote_car.ride.z==4);
    assert(remote_car.braking && remote_driver.progress.lap==1);
    host.remote.quit=1;ng_drive(&host,61,&remote_car,&remote_driver,1);
    assert(remote_car.pos[2]==-10000 && remote_car.ride.z==-10000 && remote_car.spd==0);
    assert(!remote_driver.progress.finished && !remote_driver.progress.active);
    /* Quitting erases all cached race state; ordinary play needs no network. */
    ng_leave(&host);ng_leave(&guest);
    assert(!host.on && !host.bound && !host.lan && !host.finish);
    assert(ng_update(&host,"CAR","TRACK",NULL,0));
    WEvent event={.id=1234};event.info.kind=N2_RACE_CIRCUIT;
    NetRace session={0};
    for (int changed=0;changed<4;changed++) {
        session=(NetRace){.on=1,.event=1234,.laps=2};
        strcpy(session.car,"CAR");strcpy(session.track,"TRACK");
        session.lan=lan_create();assert(lan_host(session.lan,"Host","CAR",0));
        lan_set_race(session.lan,&race);
        assert(ng_update(&session,"CAR","TRACK",&event,2));
        assert(!ng_update(&session,changed==0?"OTHER":"CAR",changed==1?"OTHER":"TRACK",
            changed==2?NULL:&event,changed==3?3:2) && !session.on && !session.lan);
    }
    session=(NetRace){.on=1};
    event.info.kind=N2_RACE_DRAG;
    assert(!ng_update(&session,"CAR","TRACK",&event,2) && !session.on);
    /* LAN keeps simulating under the pause overlay; an ordinary pause stays stopped. */
    NetRace offline={0};assert(ng_steps(&offline,1,0,&clock,0)==0);
    puts("LAN race adapter checks passed");return 0;
}
