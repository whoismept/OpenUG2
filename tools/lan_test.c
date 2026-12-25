/* Synthetic datagrams by default; --sockets opts into the real loopback transport. */
#define LAN_TEST
#include "../src/lan.c"
#include <assert.h>
#include <time.h>
#include <float.h>
#include <limits.h>
static const unsigned char here[4]={127,0,0,1};
static double clock_now=10;
static void deliver(Lan *from, Lan *to) {
    if (from->sent_len && from->sent_port==to->port) {
        unsigned char b[LAN_PACKET];size_t n=from->sent_len;memcpy(b,from->sent,n);from->sent_len=0;
        lan_receive(to,b,n,here,from->port,clock_now);
    }
}
static void run(Lan *host, Lan *guest, double seconds) {
    double end=clock_now+seconds;
    for (;clock_now<end;clock_now+=.01) {
        lan_update(guest,clock_now);
        if (lan_test_no_sockets) {deliver(guest,host);deliver(host,guest);}
        lan_update(host,clock_now);
        if (lan_test_no_sockets) deliver(host,guest);
        else {
#ifdef _WIN32
            Sleep(1);
#else
            struct timespec nap={0,200000};nanosleep(&nap,NULL);
#endif
        }
    }
}
static void snapshot(Lan *h, Lan *c, double now) {
    send_state(h,now);lan_receive(c,h->sent,h->sent_len,here,h->port,now);
}
static void discovery_checks(void) {
    Lan *l=lan_create();l->state=LAN_SEARCHING;
    unsigned char b[PACKET];Out o;LanRace race={.event=1234,.laps=2};
    for (unsigned count=0;count<=LAN_PLAYERS+1;count++) {
        begin(&o,b,MSG_GAME,99);puts_(&o,"Synthetic",LAN_NAME);put(&o,count,1);put(&o,1,1);
        put_race(&o,&race);put(&o,0,4);l->games=0;
        lan_receive(l,b,o.n,here,23017,clock_now+=1);
        assert(l->games==(count>=1 && count<=LAN_PLAYERS));
    }
    l->games=0;b[10+LAN_NAME]=1;b[4]=VERSION-1;lan_receive(l,b,o.n,here,23017,clock_now+=1);assert(!l->games);
    lan_destroy(l);
}
static void protocol_checks(void) {
    Lan *h=lan_create(),*c=lan_create();
    const LanRace race={.event=1234,.seed=77,.laps=2};
    assert(lan_state(h)==LAN_OFF && h->sock==LAN_BAD_SOCKET);
    assert(lan_host(h,"Host","CAR_A",0));lan_set_race(h,&race);
    assert(lan_search(c,h->port));lan_ask(c,here);run(h,c,.3);
    LanGame game;assert(lan_games(c,&game,1)==1 && game.open && game.players==1);
    assert(lan_join(c,&game,"Guest","CAR_B"));run(h,c,.3);
    assert(lan_slot(c)==1 && lan_player(h,1));
    unsigned char b[PACKET];Out o;
    /* Valid datagrams must be consumed completely, before any mutation. */
    begin(&o,b,MSG_ME,h->id);put(&o,c->key[0],4);put(&o,c->sequence+1,4);
    LanPlayer in=*lan_player(c,1);in.ready=1;put_player(&o,&in);
    for (size_t n=0;n<o.n;n++) lan_receive(h,b,n,here,c->port,clock_now+=.02);
    assert(!lan_player(h,1)->ready);
    b[o.n]=0;lan_receive(h,b,o.n+1,here,c->port,clock_now+=1);
    assert(!lan_player(h,1)->ready);
    lan_receive(h,b,o.n,here,c->port+1,clock_now+=1);assert(!lan_player(h,1)->ready);
    lan_receive(h,b,o.n,here,c->port,clock_now+=1);assert(lan_player(h,1)->ready);
    b[18]=1; /* same sequence cannot clear readiness */
    lan_receive(h,b,o.n,here,c->port,clock_now+=1);assert(lan_player(h,1)->ready);
    /* A leave from another endpoint cannot remove a peer. */
    begin(&o,b,MSG_BYE,h->id);put(&o,c->key[0],4);
    double heard=h->heard[1];lan_receive(h,b,o.n,here,c->port+1,clock_now+=1);
    assert(h->heard[1]==heard);
    /* Invalid floats, flags and names are rejected atomically. */
    for (int kind=0;kind<3;kind++) {
        in.has_pose=1;in.pose=(LanPose){.tick=1};in.pose.pos[0]=kind==0?NAN:1;
        in.pose.flags=kind==1?128:0;if (kind==2) in.name[0]='\n';
        begin(&o,b,MSG_ME,h->id);put(&o,c->key[0],4);put(&o,c->sequence+100,4);put_player(&o,&in);
        uint32_t seq=h->seen[1];lan_receive(h,b,o.n,here,c->port,clock_now+=1);assert(h->seen[1]==seq);
    }
    /* An older full snapshot cannot undo a new loading state. */
    snapshot(h,c,clock_now+=1);size_t n=h->sent_len;memcpy(b,h->sent,n);
    h->state=LAN_LOADING;snapshot(h,c,clock_now+=1);assert(lan_state(c)==LAN_LOADING);
    lan_receive(c,b,n,here,h->port,clock_now+=1);assert(lan_state(c)==LAN_LOADING);
    h->state=LAN_RACE;c->state=LAN_RACE;
    in=*lan_player(c,1);in.has_pose=1;in.pose=(LanPose){.tick=10,.pos={2,3,4},.vel={4,0,0}};
    begin(&o,b,MSG_ME,h->id);put(&o,c->key[0],4);put(&o,c->sequence+100,4);put_player(&o,&in);
    lan_receive(h,b,o.n,here,c->port,clock_now+=1);assert(h->player[1].pose.tick==10);
    LanPose sample;assert(lan_sample(&h->player[1],10000,60,&sample) && sample.pos[0]==3);
    /* A same-tick duplicate cannot alter a pose, even with a newer datagram. */
    in.pose.pos[0]=99;begin(&o,b,MSG_ME,h->id);put(&o,c->key[0],4);put(&o,c->sequence+101,4);put_player(&o,&in);
    lan_receive(h,b,o.n,here,c->port,clock_now+=1);assert(h->player[1].pose.pos[0]==2);
    /* Largest snapshot, every truncation, and a missed countdown. */
    h->player[0].has_pose=1;h->player[0].pose=(LanPose){.tick=10,.pos={2,3,4}};
    h->go_at=clock_now-2;c->go_at=0;c->state=LAN_LOADING;
    send_state(h,clock_now);assert(h->sent_len==245);
    uint32_t previous=c->seen[0];
    for (size_t cut=0;cut<h->sent_len;cut++) {
        lan_receive(c,h->sent,cut,here,h->port,clock_now+=.02);
        assert(c->seen[0]==previous && c->state==LAN_LOADING);
    }
    /* Reset the sender time so transit delay does not affect this assertion. */
    h->go_at=clock_now-2;snapshot(h,c,clock_now);
    assert(c->state==LAN_RACE && fabs(lan_race_time(c,clock_now)-2)<.002);
    assert(lan_player(c,0)->pose.tick==10);
    /* A fresh sequence must not change an in-flight course or rewind its state. */
    previous=c->seen[0];h->race.event++;snapshot(h,c,clock_now+=1);
    assert(c->seen[0]==previous && c->race.event==race.event);h->race.event--;
    h->state=LAN_LOADING;snapshot(h,c,clock_now+=1);
    assert(c->seen[0]==previous && c->state==LAN_RACE);h->state=LAN_RACE;
    h->race.grid_ready=1;snapshot(h,c,clock_now+=1);
    previous=c->seen[0];h->race.grid[0][0]=1;snapshot(h,c,clock_now+=1);
    assert(c->seen[0]==previous && c->race.grid[0][0]==0);h->race.grid[0][0]=0;
    float old_grid=h->race.grid[0][0];h->race.grid[0][0]=NAN;
    previous=c->seen[0];snapshot(h,c,clock_now+=1);assert(c->seen[0]==previous);
    h->race.grid[0][0]=old_grid;
    /* Oversized packets and public addresses never enter the reader. */
    unsigned char oversized[PACKET+1]={0},public_ip[4]={203,0,113,1};
    uint32_t seq=h->seen[1];lan_receive(h,oversized,sizeof oversized,here,c->port,clock_now+=1);
    lan_receive(h,b,o.n,public_ip,c->port,clock_now);assert(h->seen[1]==seq);
    /* Discovery replies have a strict response budget. */
    begin(&o,b,MSG_ASK,0);put(&o,0,4);h->answers=0;h->answer_at=clock_now;
    for (int k=0;k<8;k++) {h->sent_len=0;lan_receive(h,b,o.n,here,c->port,clock_now);assert((h->sent_len!=0)==(k<4));}
    h->budget=128;h->budget_at=clock_now;h->sent_len=0;
    lan_receive(h,b,o.n,here,c->port,clock_now);assert(!h->sent_len);
    h->budget=UINT_MAX;
    lan_receive(h,b,o.n,here,c->port,clock_now);assert(h->budget==UINT_MAX);
    h->budget=0;h->state=LAN_LOBBY;h->now=clock_now;h->heard[1]=clock_now-61;
    uint32_t retired=c->key[0];lan_update(h,clock_now);assert(!lan_player(h,1));
    in=(LanPlayer){.present=1};copy(in.name,"Replay",LAN_NAME);copy(in.car,"CAR_B",LAN_CAR);
    begin(&o,b,MSG_ME,h->id);put(&o,retired,4);put(&o,1,4);put_player(&o,&in);
    lan_receive(h,b,o.n,here,c->port,clock_now+=1);assert(!lan_player(h,1));
    lan_destroy(c);lan_destroy(h);
}
static void course(void) {
    Lan *h=lan_create(),*c=lan_create();LanGame game;
    LanRace race={.event=1234,.laps=2};
    assert(lan_host(h,"Host","CAR_A",0));lan_set_race(h,&race);
    assert(!lan_start(h,&race));assert(lan_search(c,h->port));lan_ask(c,here);run(h,c,.3);
    assert(lan_games(c,&game,1)==1 && lan_join(c,&game,"Guest","CAR_B"));run(h,c,.3);
    assert(lan_slot(c)==1 && lan_state(c)==LAN_LOBBY);
    assert(!lan_start(h,&race));lan_set_ready(h,1);lan_set_ready(c,1);run(h,c,.3);
    assert(lan_start(h,&race));run(h,c,.3);assert(lan_state(c)==LAN_LOADING);
    lan_loaded(h);run(h,c,.3);assert(lan_state(h)==LAN_LOADING);
    lan_loaded(c);run(h,c,.3);assert(lan_state(c)==LAN_COUNTDOWN);
    assert(fabs(lan_go_in(h,clock_now)-lan_go_in(c,clock_now))<.05);
    run(h,c,5);assert(lan_state(h)==LAN_RACE && lan_state(c)==LAN_RACE);
    for (unsigned tick=1;tick<=120;tick++) {
        LanPose p={.tick=tick,.pos={tick,2,3},.vel={60,0,0}};
        lan_pose(h,&p);p.pos[1]=5;lan_pose(c,&p);run(h,c,.02);
    }
    assert(lan_player(c,0)->has_pose && lan_player(h,1)->has_pose);
    lan_finished(h,120);run(h,c,.2);assert(lan_state(h)==LAN_RACE);
    lan_finished(c,121);run(h,c,.3);assert(lan_state(h)==LAN_RESULTS && lan_state(c)==LAN_RESULTS);
    assert(lan_player(c,0)->finish_tick==120 && lan_player(h,1)->finish_tick==121);
    lan_lobby(h);run(h,c,.3);assert(lan_state(c)==LAN_LOBBY && !lan_player(c,0)->finished);
    if (lan_test_no_sockets) {h->heard[1]=clock_now-61;lan_update(h,clock_now);assert(!lan_player(h,1));}
    else {lan_leave(h);run(h,c,.2);assert(lan_state(c)==LAN_LOST);}
    lan_destroy(c);lan_destroy(h);
}
/* A host may stop polling while preparing the course, even before announcing it. */
static void slow_loading(int departure) {
    Lan *h=lan_create(),*c=lan_create();LanGame game;
    LanRace race={.event=1234,.laps=2};
    assert(lan_host(h,"Host","CAR_A",0));lan_set_race(h,&race);
    assert(lan_search(c,h->port));lan_ask(c,here);run(h,c,.3);
    assert(lan_games(c,&game,1)==1 && lan_join(c,&game,"Guest","CAR_B"));
    /* No first acknowledgement while the host is blocked just after joining. */
    for (int frame=0;frame<60;frame++) {
        clock_now+=.2;lan_update(c,clock_now);
        assert(lan_state(c)==LAN_JOINING);
    }
    lan_update(h,clock_now);deliver(c,h);run(h,c,.3);assert(lan_state(c)==LAN_LOBBY);
    lan_set_ready(h,1);lan_set_ready(c,1);run(h,c,.3);
    for (int stage=0;stage<2;stage++) {
        /* Poll only the guest for twelve seconds at five frames per second. */
        for (int frame=0;frame<60;frame++) {
            clock_now+=.2;lan_update(c,clock_now);
            assert(lan_state(c)==(stage?LAN_LOADING:LAN_LOBBY));
        }
        lan_update(h,clock_now);deliver(c,h);deliver(h,c);run(h,c,.3);
        if (!stage) {assert(lan_start(h,&race));run(h,c,.3);}
    }
    lan_loaded(h);
    if (departure) {
        /* An unannounced departure during loading eventually starts a solo race. */
        c->sent_len=0;
        for (int frame=0;frame<335;frame++) {clock_now+=.2;lan_update(h,clock_now);}
        assert(!lan_player(h,1) && lan_state(h)==LAN_RACE);
    } else {
        lan_loaded(c);
        int started=0;
        for (int frame=0;frame<35;frame++) {
            clock_now+=.2;
            lan_update(c,clock_now);deliver(c,h);
            lan_update(h,clock_now);deliver(h,c);
            assert(lan_state(h)==lan_state(c));
            if (lan_state(h)==LAN_COUNTDOWN)
                assert(fabs(lan_go_in(h,clock_now)-lan_go_in(c,clock_now))<.002);
            if (lan_state(h)==LAN_RACE) {
                started=1;
                assert(fabs(lan_race_time(h,clock_now)-lan_race_time(c,clock_now))<.002);
            }
        }
        assert(started);
    }
    lan_destroy(c);lan_destroy(h);
}
int main(int argc, char **argv) {
    assert(argc==2 && (!strcmp(argv[1],"--no-sockets") || !strcmp(argv[1],"--sockets")));
    lan_test_no_sockets=!strcmp(argv[1],"--no-sockets");
    unsigned char addr[4];assert(lan_address("10.0.0.1",addr));assert(lan_address("127.0.0.1",addr));
    assert(!lan_address("10.0.0.256",addr) && !lan_address("10.0.0.1x",addr) && !lan_address("8.8.8.8",addr));
    if (lan_test_no_sockets) {discovery_checks();protocol_checks();slow_loading(0);slow_loading(1);}
    /* Finite but enormous clocks must not overflow float-to-integer conversions. */
    assert(stamp(DBL_MAX)<UINT32_MAX);
    course();puts(lan_test_no_sockets?"LAN socket-free checks passed":"LAN loopback checks passed");return 0;
}
