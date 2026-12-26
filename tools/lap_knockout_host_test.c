#include "lap_knockout_host.h"
#include <assert.h>
#include <stdio.h>

static void field(WRace *p, AiRace *d) {
    *p=(WRace){.active=1,.kind=N2_RACE_CIRCUIT,.ngate=2,.lap=1,.maxlaps=9,.next=1};
    p->gate[1].x=100;
    for(int k=0;k<3;k++)d[k]=(AiRace){.progress=*p};
}
int main(void) {
    LapKnockout ko={0}; WRace player; AiRace drivers[3]; AiCar cars[3]={0};
    AiTraffic routes[N_OPENWORLD_AI]={0};float pos[3]={80,0,0};
    field(&player,drivers);
    lap_knockout_prepare(&ko,0,&player,drivers,3);
    assert(!ko.count && player.maxlaps==9 && drivers[0].progress.maxlaps==9);
    for(int racing=0;racing<2;racing++)for(int k=0;k<N_WORLD_AI;k++) {
        routes[0].present=routes[N_OPENWORLD_AI-1].present=1;
        assert(lap_knockout_actor_present(&ko,k,racing,3,routes)==ai_actor_present(k,racing,3,routes));
    }
    player.kind=N2_RACE_SPRINT;lap_knockout_prepare(&ko,1,&player,drivers,3);
    assert(!ko.count && player.maxlaps==9);
    field(&player,drivers);lap_knockout_prepare(&ko,1,&player,drivers,3);
    assert(ko.count==4 && player.maxlaps==3 && drivers[2].progress.maxlaps==3);
    cars[0].pos[0]=60;cars[1].pos[0]=40;cars[2].pos[0]=20;
    assert(!lap_knockout_step(&ko,&player,pos,cars,drivers) && ko.remaining==4);
    player.lap=2;
    assert(!lap_knockout_step(&ko,&player,pos,cars,drivers) && ko.remaining==3);
    assert(drivers[2].eliminated && cars[2].braking && !cars[2].spd);
    assert(!lap_knockout_actor_present(&ko,2,1,3,routes));
    assert(lap_knockout_actor_present(&ko,0,1,3,routes));
    assert(lap_knockout_actor_present(&ko,N_RACE_AI,1,3,routes));
    assert(!lap_knockout_step(&ko,&player,pos,cars,drivers) && ko.remaining==3);
    player.lap=3;assert(!lap_knockout_step(&ko,&player,pos,cars,drivers));
    player.finished=1;
    assert(lap_knockout_step(&ko,&player,pos,cars,drivers)==1 && !player.failed);
    /* A rival leading a lap can knock out the player before the player finishes. */
    field(&player,drivers);lap_knockout_prepare(&ko,1,&player,drivers,3);
    pos[0]=0;drivers[0].progress.lap=2;
    assert(lap_knockout_step(&ko,&player,pos,cars,drivers)==4);
    assert(player.finished && player.failed==LAP_KNOCKOUT_FAILED);
    field(&player,drivers);lap_knockout_prepare(&ko,0,&player,drivers,3);
    assert(!ko.count && !drivers[2].eliminated && player.maxlaps==9);
    puts("lap knockout host: PASS");return 0;
}
