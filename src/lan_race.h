/* LAN race adapter: the event loader, supported grid and opponent slot stay owned by the game. */
#ifndef OPENUG2_LAN_RACE_H
#define OPENUG2_LAN_RACE_H
#include "lan.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
typedef struct {
    int on, state, sent, bound, finish, invalid;
    unsigned char address[4]; char name[LAN_NAME];
    Lan *lan; double now;
    int event, laps;
    char car[LAN_CAR], track[128];
    LanPlayer remote;
} NetRace;
static void ng_leave(NetRace *g) {
    lan_destroy(g->lan);
    memset(g,0,sizeof *g);
}
/* Returns 0 for another option, -1 for an invalid LAN option. */
static int ng_cli(NetRace *g, int argc, char **argv, int *i) {
    const char *opt=argv[*i];
    if (strcmp(opt,"--lan-host") && strcmp(opt,"--lan-join") && strcmp(opt,"--lan-name")) return 0;
    if (*i+1>=argc) return -1;
    const char *v=argv[++*i];
    if (!strcmp(opt,"--lan-host")) {if (g->on || strcmp(v,"2")) return -1; g->on=1;}
    else if (!strcmp(opt,"--lan-join")) {if (g->on || !lan_address(v,g->address)) return -1; g->on=2;}
    else {
        size_t n=strlen(v); if (!n || n>=LAN_NAME) return -1;
        for (size_t k=0;k<n;k++) if ((unsigned char)v[k]<32 || (unsigned char)v[k]>126) return -1;
        memcpy(g->name,v,n+1);
    }
    return 1;
}
static int ng_supported(const WEvent *event) {
    return event && (event->info.kind==N2_RACE_CIRCUIT || event->info.kind==N2_RACE_SPRINT);
}
/* No socket is created until the requested event has loaded. */
static int ng_update(NetRace *g, const char *car, const char *track, const WEvent *event, int laps) {
    if (!g->on) return 1;
    if (g->invalid) {fprintf(stderr,"lan: host grid is unavailable in this copy of the course\n");ng_leave(g);return 0;}
    if (g->lan && (!event || event->id!=g->event || laps!=g->laps ||
        strcmp(car,g->car) || strcmp(track,g->track))) {
        fprintf(stderr,"lan: car or course changed; restart the session\n");ng_leave(g);return 0;
    }
    if (!ng_supported(event)) {fprintf(stderr,"lan: select a loaded Circuit or Sprint event\n");ng_leave(g);return 0;}
    g->now=(double)SDL_GetPerformanceCounter()/SDL_GetPerformanceFrequency();
    LanRace race={.event=(uint32_t)event->id,.laps=(uint8_t)laps};
    if (!g->lan) {
        g->state=-1; g->sent=-1;
        if (strlen(car)>=sizeof g->car || strlen(track)>=sizeof g->track) {
            fprintf(stderr,"lan: car or track name is too long\n");ng_leave(g);return 0;
        }
        strcpy(g->car,car);strcpy(g->track,track);g->event=event->id;g->laps=laps;
        g->lan=lan_create();
        if (!g->lan || !(g->on==1 ? lan_host(g->lan,g->name[0]?g->name:"Host",car,LAN_PORT) : lan_search(g->lan,LAN_PORT))) {
            fprintf(stderr,"lan: could not open the local network\n");ng_leave(g);return 0;
        }
        if (g->on==1) lan_set_race(g->lan,&race); else lan_ask(g->lan,g->address);
    }
    lan_update(g->lan,g->now);
    int state=lan_state(g->lan);
    if (state>=LAN_LOBBY && state<=LAN_RESULTS &&
        (lan_race(g->lan)->event!=race.event || lan_race(g->lan)->laps!=race.laps)) {
        fprintf(stderr,"lan: host changed the course; restart the session\n");ng_leave(g);return 0;
    }
    if (state==LAN_SEARCHING) {
        LanGame games[LAN_FOUND]; int n=lan_games(g->lan,games,LAN_FOUND);
        for (int k=0;k<n;k++) if (!memcmp(games[k].addr,g->address,4) && games[k].open) {
            if (games[k].race.event!=race.event || games[k].race.laps!=race.laps) {
                fprintf(stderr,"lan: host uses event %u, %u laps; use the same --event and --laps\n",games[k].race.event,games[k].race.laps);
                ng_leave(g); return 0;
            }
            lan_join(g->lan,&games[k],g->name[0]?g->name:"Guest",car);break;
        }
    }
    if (state==LAN_LOBBY) {lan_set_ready(g->lan,1);if (g->on==1) lan_start(g->lan,&race);}
    const LanPlayer *p=lan_player(g->lan,1-lan_slot(g->lan));
    if (p) g->remote=*p; else if (g->bound) g->remote.quit=1;
    if (state!=g->state) {printf("lan: state %d slot %d reason %d\n",state,lan_slot(g->lan),lan_why(g->lan));fflush(stdout);g->state=state;}
    if (state==LAN_LOST) {fprintf(stderr,"lan: connection ended\n");ng_leave(g);return 0;}
    return 1;
}
static int ng_field_ready(const NetRace *g) {
    return !g->on || (lan_state(g->lan)>=LAN_LOADING &&
        (lan_is_host(g->lan) || lan_race(g->lan)->grid_ready));
}
/* Host publishes its supported grid; the guest uses those positions on its local course.
 * Generic opponent models remain those already loaded by upstream. */
static int ng_bind(NetRace *g, AiCar *player, AiCar *cars, const N2Scene *scene, const WEvent *event) {
    if (!g->on) return 0;
    if (lan_is_host(g->lan)) {
        float grid[2][4]={{player->pos[0],player->pos[1],player->pos[2],player->head},
                         {cars[0].pos[0],cars[0].pos[1],cars[0].pos[2],cars[0].head}};
        if (!lan_set_grid(g->lan,grid)) {g->invalid=1;return 0;}
    } else {
        const LanRace *r=lan_race(g->lan);float z;
        if (!r || !r->grid_ready) {g->invalid=1;return 0;}
        for (int k=0;k<2;k++) {
            if (!world_race_grid_ground(scene,event,r->grid[k],&z) || fabsf(z-r->grid[k][2])>1) {
                g->invalid=1;return 0;
            }
        }
        memcpy(player->pos,r->grid[1],sizeof player->pos);player->head=r->grid[1][3];
        memcpy(cars[0].pos,r->grid[0],sizeof cars[0].pos);cars[0].head=r->grid[0][3];
    }
    g->bound=1;
    return 1;
}
static int ng_go(NetRace *g, int *tick, int countdown) {
    if (!g->on) return *tick>=countdown;
    int state=lan_state(g->lan);
    if (state==LAN_RACE || state==LAN_RESULTS) return 1;
    lan_loaded(g->lan);
    double left=state==LAN_COUNTDOWN?lan_go_in(g->lan,g->now)*PHYS_TICKRATE:countdown;
    *tick=left>=countdown?0:countdown-(int)left;
    return 0;
}
static int ng_steps(const NetRace *g, int phase, int tick, PhysClock *clock, int steps) {
    if (!g->on) return steps;
    /* Countdown polling must continue even with the pause overlay open. */
    if (phase==0) return 1;
    if (lan_state(g->lan)!=LAN_RACE && lan_state(g->lan)!=LAN_RESULTS) return steps;
    double due=lan_race_time(g->lan,g->now)*PHYS_TICKRATE;
    /* The wire bounds a race to 24 hours; keep float-to-int conversion bounded too. */
    if (due>60*60*60*24) due=60*60*60*24;
    int whole=(int)due;clock->remainder=(due-whole)/PHYS_TICKRATE;
    return whole<=tick?0:whole-tick>20?20:whole-tick;
}
static void ng_drive(NetRace *g, int tick, AiCar *car, AiRace *driver, int circuit) {
    const LanPlayer *p=&g->remote; LanPose s;
    if (p->quit) {
        driver->progress.finished=p->finished;
        if (!p->finished) driver->progress.active=0;
        car->pos[2]=car->ride.z=-10000;
        car->vel[0]=car->vel[1]=car->spd=0;
        return;
    }
    if (lan_sample(p,tick,PHYS_TICKRATE,&s)) {
        memcpy(car->pos,s.pos,sizeof car->pos);car->head=s.heading;
        for (int k=0;k<2;k++) car->vel[k]=s.vel[k]/PHYS_TICKRATE;
        car->spd=car->vel[0]*cosf(s.heading)+car->vel[1]*sinf(s.heading);
        car->steer=car->wheel_steer[0]=car->wheel_steer[1]=s.steer;car->braking=!!(s.flags&LAN_BRAKE);
        car->ride.z=s.pos[2]+s.lift;car->ride.pitch=s.pitch;car->ride.roll=s.roll;car->ride.body_roll=0;
        memset(car->ride.compression,0,sizeof car->ride.compression);car->ride.contact_mask=15;car->ride_ready=1;
    }
    if (driver->progress.lap<1) world_race_begin(&driver->progress,car->pos[0],car->pos[1]);
    world_race_progress_update(&driver->progress,circuit,car->pos[0],car->pos[1]);
    driver->progress.finished=p->finished;
}
static void ng_send(NetRace *g, int tick, const float pos[3], const float vel[2], float heading,
                    const PhysRideState *ride, float steer, int finished, int *place) {
    if (!g->on || !g->bound) return;
    if (finished && !g->finish) g->finish=tick;
    if (tick!=g->sent) {
        g->sent=tick;
        LanPose p={.tick=(uint32_t)tick,.heading=remainderf(heading,6.2831853f),.pitch=ride->pitch,.roll=ride->roll,
            .vel={vel[0]*PHYS_TICKRATE,vel[1]*PHYS_TICKRATE,0},.steer=steer,.lift=ride->z-pos[2]};
        memcpy(p.pos,pos,sizeof p.pos);lan_pose(g->lan,&p);
        if (finished) lan_finished(g->lan,(uint32_t)g->finish);
    }
    if (finished) *place=1+(g->remote.finished &&
        (g->remote.finish_tick<(uint32_t)g->finish ||
         (g->remote.finish_tick==(uint32_t)g->finish && lan_slot(g->lan)==1)));
}
#endif
