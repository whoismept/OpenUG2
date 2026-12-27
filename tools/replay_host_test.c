/* Synthetic host lifecycle; the control package is checked separately. */
#include "../src/replay_host.c"
#include <assert.h>
#include <limits.h>
#include "pause_screen.h"
int main(void) {
    ReplayHost h={.event=-1};
    AiCar player={.pos={12,24,1},.head=.3f,.spd=.5f,.ride_ready=1};
    AiCar other=player;
    DrivePresentation body={.valid=1,.axes={.forward={1,0,0},.lateral={0,1,0},.up={0,0,1}},.origin={12,24,1}};
    ReplayPose input={.player=&player,.body=&body,.cars=&other,.count=1,.braking=1,.lights=1};
    char present[]={1};
    DrivePresentation inverted=body, restored=body;
    inverted.axes.lateral[1]=-1; inverted.axes.up[2]=-1;
    float handed;
    ReplayCar upside=from_body(&inverted,&handed); to_body(&upside,handed,&restored);
    assert(handed==1 && fabsf(restored.axes.lateral[1]+1)<.001f && fabsf(restored.axes.up[2]+1)<.001f);
    inverted.axes.up[2]=1;
    upside=from_body(&inverted,&handed); to_body(&upside,handed,&restored);
    assert(handed==-1 && fabsf(restored.axes.lateral[1]+1)<.001f && fabsf(restored.axes.up[2]-1)<.001f);
    assert(!rh_available(&h));
    /* A failed allocation is retried at the next recording, not on every tick. */
    ReplayHost failed={.event=12,.tick=1,.attempted=1};
    rh_record(&failed,12,2,1,&input,present);
    assert(!failed.rec.data && failed.tick==2);
    assert(tenths(NAN)==0 && tenths(INFINITY)==32767 && tenths(-INFINITY)==-32767);
    player.ride.body_roll=INFINITY;
    assert(from_car(&player,1).body_roll==32767);
    player.ride.body_roll=0;
    for(int tick=0;tick<720;tick++) {
        player.pos[0]=12+tick*.1f; body.origin[0]=player.pos[0]; other.pos[1]=24+tick*.1f;
        present[0]=tick<360;
        rh_record(&h,7,tick,tick<420?1:2,&input,present);
    }
    assert(rh_available(&h) && replay_count(&h.rec)==720 && replay_bytes(&h.rec)<32u*1024u*1024u);
    rh_record(&h,7,719,2,&input,present); assert(replay_count(&h.rec)==720);
    AiCar saved_player=player, saved_other=other, shown=player, shown_other=other;
    DrivePresentation saved_body=body, shown_body=body;
    begin_playback(&h,2,1);
    ReplayPose output={.player=&shown,.body=&shown_body,.cars=&shown_other,.count=1};
    int cut; assert(rh_update(&h,1./60,&cut)==1 && cut);
    assert(rh_pose(&h,0,&output) && shown.pos[0]<13 && shown_other.pos[2]==1);
    assert(rh_actor_count(&h,0)==1 && rh_present(&h,0,0) && !rh_present(&h,1,1));
    assert(output.braking && output.lights);
    assert(fabsf(shown_body.origin[0]-shown.pos[0])<.001f);
    assert(!rh_present(&h,INT_MAX,1));
    assert(!rh_pose(&h,0,NULL));
    assert(h.nmarkers==4 && h.markers[0]==0 && h.markers[1]==5 && h.markers[2]==7 && h.markers[3]==10);
    assert(rh_update(&h,NAN,&cut)==0 && rh_update(&h,INFINITY,&cut)==0);
    size_t cursor=h.rec.cursor; rh_record(&h,7,900,2,&input,present); assert(replay_count(&h.rec)==720);
    rh_forget(&h); assert(replay_count(&h.rec)==720);
    act(&h,RS_PLAY_PAUSE); assert(!rh_playing(&h));
    assert(rh_update(&h,.13,&cut)==0 && rh_alpha(&h)==0 && h.rec.cursor==cursor);
    act(&h,RS_SLOW); assert(!h.rec.slow);
    act(&h,RS_PLAY_PAUSE); act(&h,RS_SLOW);
    for(int i=0;i<3;i++)assert(rh_update(&h,1./60,&cut)==0);
    assert(rh_update(&h,1./60,&cut)==1);
    act(&h,RS_FORWARD); assert(rh_update(&h,0,&cut)==0 && cut);
    assert(h.frame.time==5);
    act(&h,RS_FORWARD); rh_update(&h,0,&cut); assert(h.frame.time==7);
    assert(rh_pose(&h,0,&output) && shown_other.pos[2]<-900);
    act(&h,RS_BACK); rh_update(&h,0,&cut); assert(h.frame.time==5);
    act(&h,RS_CAMERA); assert(rh_take_action(&h)==RS_CAMERA && rh_take_action(&h)==RS_NONE);
    replay_seek(&h.rec,719./60); replay_play(&h.rec,1);
    rh_update(&h,.13,&cut); assert(!rh_playing(&h));
    act(&h,RS_EXIT); assert(rh_take_action(&h)==RS_EXIT); rh_close(&h);
    assert(!rh_is_open(&h) && !rh_pose(&h,0,&output));
    assert(!memcmp(&player,&saved_player,sizeof player) && !memcmp(&other,&saved_other,sizeof other));
    assert(!memcmp(&body,&saved_body,sizeof body));
    rh_record(&h,8,1,1,&input,present); assert(replay_count(&h.rec)==1 && !rh_available(&h));
    rh_record(&h,8,2,1,&input,present); assert(rh_available(&h));
    begin_playback(&h,1,0); assert(h.rec.cursor==0 && rh_playing(&h)); rh_close(&h);
    rh_record(&h,8,0,1,&input,present); assert(replay_count(&h.rec)==1);
    rh_forget(&h); assert(!rh_available(&h) && !h.rec.data);
    /* Stable slots survive traffic count changes, up to the caller's full array. */
    static AiCar all[N_WORLD_AI], rendered[N_WORLD_AI+1]; char active[N_WORLD_AI];
    memset(active,1,sizeof active); all[N_WORLD_AI-1].pos[0]=75;
    ReplayPose full=input; full.cars=all; full.count=1;
    rh_record(&h,9,1,1,&full,active); size_t allocated=replay_bytes(&h.rec);
    full.count=N_WORLD_AI; rh_record(&h,9,2,1,&full,active);
    assert(replay_count(&h.rec)==2 && replay_bytes(&h.rec)==allocated);
    begin_playback(&h,1,1); assert(rh_actor_count(&h,0)==N_WORLD_AI);
    assert(rh_pose(&h,0,&output)); /* visibility belongs to the sampled display frame */
    assert(!rh_present(&h,N_WORLD_AI-1,1)); rh_update(&h,1./60,&cut);
    rendered[N_WORLD_AI].pos[0]=1234;
    output.cars=rendered; output.count=rh_actor_count(&h,0); assert(rh_pose(&h,0,&output));
    assert(rh_present(&h,N_WORLD_AI-1,0) && rendered[N_WORLD_AI-1].pos[0]==75);
    assert(rendered[N_WORLD_AI].pos[0]==1234); rh_close(&h); rh_forget(&h);
    /* A cleared, unnumbered event can restart at the previous tick. */
    rh_record(&h,9,2,1,&full,active); rh_forget(&h);
    rh_record(&h,-1,2,1,&full,active);
    assert(replay_count(&h.rec)==1 && h.actors==N_WORLD_AI); rh_forget(&h);
    ReplayHost *missing=rh_create("build/replay-no-such-install");
    assert(missing); rh_record(missing,1,1,1,&input,present); rh_record(missing,1,2,1,&input,present);
    assert(!rh_open(missing,1,0) && !missing->ready);
    assert(!rh_open(missing,1,0) && !missing->ready); rh_destroy(missing);
    /* Missing historical body data must not borrow the live dynamic body. */
    body.valid=0; rh_record(&h,10,1,1,&input,present);
    body.valid=1; rh_record(&h,10,2,1,&input,present);
    begin_playback(&h,1,1); shown_body=body; output.body=&shown_body;
    assert(rh_pose(&h,0,&output) && !shown_body.valid);
    rh_close(&h); rh_forget(&h);
    PauseContext context; pe_context_default(&context); context.race=1;
    context.race_actions_disabled=1; context.replay_available=1;
    PauseScreen pause={0}; ps_open(&pause,&context);
    assert(pause.n==4 && pause.entries[0].id==PE_RESUME_RACE && pause.entries[2].id==PE_REPLAY);
    ps_update(&pause,800); ps_input(&pause,PS_IN_RIGHT); ps_input(&pause,PS_IN_RIGHT);
    assert(pause.car.cur==2); ps_input(&pause,PS_IN_ACCEPT);
    ps_update(&pause,320); assert(ps_poll(&pause)==PS_EV_REPLAY);
    ps_open(&pause,&context); assert(ps_poll(&pause)==PS_EV_NONE);
    ps_update(&pause,800); ps_input(&pause,PS_IN_ACCEPT); assert(ps_poll(&pause)==PS_EV_RESUME);
    context.replay_available=0; ps_open(&pause,&context); assert(pause.entries[2].disabled);
    puts("replay-host-test: recording, reset, pause, slow, skip, end, live-state isolation: ok");
    return 0;
}
