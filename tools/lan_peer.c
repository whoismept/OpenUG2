/* Stand-in guest: mirror the host four metres to the side; no assets or simulation.
 * Usage: lan_peer [car [seconds [finish_tick [private_host_address]]]] */
#include "lan.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
static double seconds(void) { return (double)SDL_GetPerformanceCounter()/SDL_GetPerformanceFrequency(); }
int main(int argc, char **argv) {
    const char *car=argc>1?argv[1]:"CAR_A";
    char *end_duration=NULL,*end_finish=NULL;errno=0;
    double duration=argc>2?strtod(argv[2],&end_duration):120;
    long finish=argc>3?strtol(argv[3],&end_finish,10):0;
    unsigned char address[4]={127,0,0,1};
    int bad_car=!car[0] || strlen(car)>=LAN_CAR;
    for (const unsigned char *p=(const unsigned char *)car;*p;p++)
        if (*p<32 || *p>126) bad_car=1;
    if (argc>5 || errno || bad_car || (end_duration && (end_duration==argv[2] || *end_duration)) ||
        (end_finish && (end_finish==argv[3] || *end_finish)) ||
        !isfinite(duration) || duration<=0 || duration>86400 || finish<0 || finish>60*60*60*24 ||
        (argc>4 && !lan_address(argv[4],address))) {
        fprintf(stderr,"usage: lan_peer [car [seconds [finish_tick [private_host_address]]]]\n");return 2;
    }
    Lan *l=lan_create();
    if (!l || !lan_search(l,LAN_PORT)) {lan_destroy(l);return 1;}
    lan_ask(l,address);
    int state=-1;double now,end=seconds()+duration;
    while ((now=seconds())<end) {
        lan_update(l,now);
        if (lan_state(l)!=state) {state=lan_state(l);printf("peer: state %d slot %d reason %d\n",state,lan_slot(l),lan_why(l));fflush(stdout);}
        if (state==LAN_LOST) break;
        if (state==LAN_SEARCHING) {
            LanGame games[LAN_FOUND];int count=lan_games(l,games,LAN_FOUND);
            for (int k=0;k<count;k++) if (games[k].open && !memcmp(games[k].addr,address,4)) {lan_join(l,&games[k],"Peer",car);break;}
        }
        if (state==LAN_LOBBY) lan_set_ready(l,1);
        if (state==LAN_LOADING) lan_loaded(l);
        const LanPlayer *host=lan_player(l,0);
        if (state==LAN_RACE && host && host->has_pose) {
            LanPose p=host->pose;p.pos[0]-=sinf(p.heading)*4;p.pos[1]+=cosf(p.heading)*4;
            lan_pose(l,&p);
            if (finish?p.tick>=(unsigned)finish:host->finished) lan_finished(l,p.tick);
        }
        SDL_Delay(8);
    }
    lan_destroy(l);return 0;
}
