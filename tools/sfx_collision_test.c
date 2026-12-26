/* Focused collision scheduling checks with synthetic samples. */
#include <assert.h>
#include <string.h>
#include "../src/sfx_game.c"

int main(void) {
    SfxGame g={0};
    int16_t pcm[100], out[100];
    for (int i=0;i<100;i++) pcm[i]=12000;
    for (int i=0;i<SFG_MAX_IMPACTS;i++) g.sample_map[i]=-1;
    g.effects=sfx_player_create(1000); g.tires=sfx_player_create(1000);
    assert(g.effects && g.tires);
    g.rate=1000; g.have_events=1; g.sample_map[3]=0; g.sample_gain[3]=1;
    g.impact[0]=(SfxClip){pcm,100,1000}; g.count=1;
    for (int i=0;i<SFG_EVENTS;i++) {
        g.event[i].valid=1; g.event[i].count=2; g.event[i].volume=32767;
        g.event[i].layer[0]=(SfgLayer){.sample=3,.gain=32767,.pitch=4096};
        g.event[i].layer[1]=(SfgLayer){.sample=3,.gain=32767,.pitch=4096,.delay=20};
    }
    assert(sfg_wall_class(1)==4 && sfg_wall_class(0)==5);
    assert(sfg_contact(&g,42,4,10)==1);
    assert(sfg_contact(&g,42,4,10)==0);
    SfgInput in={.master=1,.sfx_volume=1,.tire_volume=1};
    memset(out,0,sizeof out); sfg_render(&g,&in,out,100);
    for (int i=0;i<30;i++) assert(out[i]==0);
    assert(out[35]>0 && out[60]>out[35]);
    sfg_contacts_begin(&g,.26f);
    assert(sfg_contact(&g,42,4,10)==1);
    in.master=0; sfg_render(&g,&in,out,1);
    for (int i=0;i<SFG_PENDING;i++) assert(!g.pending[i].used);
    g.sample_map[3]=-1;
    assert(!sfg_collision(&g,5,10));
    sfx_player_destroy(g.effects); sfx_player_destroy(g.tires);
    return 0;
}
