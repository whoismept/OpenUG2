#include "replay_screen.h"
#include "synth_fng.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void synthetic(void) {
    static const char *names[]={"SKIP_BACK","REPLAY_PLAY","REPLAY_SLOW","SKIP_FORWARD","REPLAY_MOVE_CAMERA","REPLAY_EXIT","REPLAY_HIDE","REPLAY_PAUSE",
        "CurrentLapTime","LapNumber","NumberLaps","REPLAY_CURRENT","ScrollBar_Backing","ScrollBar_fill"};
    UgFngObject obj[14]={0}; UgFngPackage package={.obj=obj,.nobj=14};
    for(int i=0;i<14;i++) {
        obj[i].type=i>=8 && i<=10?UG_OBJ_TEXT:UG_OBJ_IMAGE;
        obj[i].guid=100+i; obj[i].name_hash=ug_hash_upper(names[i]);
        obj[i].pos[0]=(float)(i*50-175); obj[i].size[0]=20; obj[i].size[1]=20;
        obj[i].color=(UgColor){255,255,255,255};
    }
    obj[7].pos[0]=obj[1].pos[0]; obj[12].pos[0]=0; obj[12].size[0]=280;
    size_t bytes; uint8_t *data=synth_fng(&package,"UI_ReplayControl.fng",&bytes);
    UgAssetPackage cached={.key=ug_hash_upper("UI_ReplayControl.fng"),.data=data,.len=bytes};
    UgAssets assets={.pk=&cached,.npk=1}; ReplayScreen screen;
    assert(replay_screen_open(&screen,&assets));
    const int keys[]={'[','\r',',',']','c',27,'p'};
    for(int i=0;i<7;i++) {
        assert(replay_screen_key(&screen,keys[i])==(ReplayAction)(i+1));
        replay_screen_reveal(&screen); replay_screen_sync(&screen,0,1,3,0,20,5,NULL,0,0);
        assert(fabsf(screen.view.scene.nodes[screen.cursor].we+70)<.001f);
        assert(fabsf(screen.view.scene.nodes[screen.fill].we+105)<.001f);
        assert(screen.view.scene.nodes[screen.fill].props.w[UG_P_SIZE]==70);
        assert(screen.view.pk->obj[screen.fill].size[0]==20); /* asset remains reusable */
        UgNode *node=&screen.view.scene.nodes[screen.button[i]];
        replay_screen_pointer_press(&screen,node->we,node->wf);
        assert(replay_screen_pointer_release(&screen,node->we,node->wf)==(ReplayAction)(i+1));
        replay_screen_reveal(&screen);
    }
    replay_screen_sync(&screen,1,2,3,0,90,84.5,NULL,0,0);
    assert(!strcmp(screen.time_text,"01:24.50") && !strcmp(screen.lap_text,"2"));
    assert(screen.view.scene.nodes[screen.button[1]].app_hidden && !screen.view.scene.nodes[screen.button[7]].app_hidden);
    replay_screen_pointer_press(&screen,-175,0);
    assert(replay_screen_pointer_release(&screen,2000,2000)==RS_NONE);
    replay_screen_input(&screen,RS_KEY_HIDE); assert(screen.hidden);
    replay_screen_pointer_press(&screen,-175,0);
    assert(!screen.hidden && replay_screen_pointer_release(&screen,-175,0)==RS_NONE);
    replay_screen_close(&screen);
    obj[0].name_hash=0; free(data); data=synth_fng(&package,"UI_ReplayControl.fng",&bytes);
    cached.data=data; cached.len=bytes; assert(!replay_screen_open(&screen,&assets));
    replay_screen_close(&screen);
    cached.len=1; assert(!replay_screen_open(&screen,&assets));
    replay_screen_close(&screen); free(data);
    puts("replay-screen-check: synthetic controls, timeline, hide/reveal, missing node: ok");
}
int main(void) {
    synthetic();
    UgAssets assets; ReplayScreen s; char error[256]; const char *path = getenv("OPENUG2_DATA");
    const int keys[] = {'[', '\r', ',', ']', 'c', 27, 'p'};
    if (!path || !*path) { puts("replay-screen-check: SKIP (OPENUG2_DATA not set)"); return 77; }
    if (!ug_assets_open_ingame(&assets,path,NULL,error,sizeof error)) { fprintf(stderr,"%s\n",error); return 1; }
    assert(replay_screen_open(&s,&assets));
    unsigned scripts[4]={0}, captions=0, broadcasts=0, visibility=0, corners=0, examples=0;
    const char *script_names[]={"SHOW","HIDE","HIGHLIGHT","BLINK_TO_SHOW"};
    const UgFngPackage *pk=s.view.pk;
    for(int i=0;i<pk->nobj;i++) {
        const UgFngObject *o=&pk->obj[i];
        for(int j=0;j<o->nscripts;j++) for(int k=0;k<4;k++)
            if(o->scripts[j].id==ug_hash_upper(script_names[k])) scripts[k]++;
        if(o->text && (!strcmp(o->text,"START") || !strcmp(o->text,"Select"))) captions++;
        if(o->text && !strcmp(o->text,"01:24.50")) examples++;
        if(o->type==UG_OBJ_IMAGE && fabsf(o->pos[0])-fabsf(o->size[0])/2>=320) corners++;
        for(int j=0;j<o->nresp;j++) for(int k=0;k<o->resp[j].ncmds;k++) {
            const UgFngCmd *c=&o->resp[j].cmds[k];
            if(c->id==UG_CMD_POST_GUI && (c->target==0 || c->target==0xfffffffcu)) {
                broadcasts++;
                if(c->arg==0x89bd6a34u || c->arg==0x79639a7bu) visibility++;
            }
        }
    }
    printf("replay-screen-check: installed layout: %d objects, 8 controls, 3 texts, 3 timeline anchors; "
           "SHOW/HIDE/HIGHLIGHT/BLINK scripts %u/%u/%u/%u; %u captions, %u broadcasts (%u visibility), %u off-canvas images, %u time examples\n",
           pk->nobj,scripts[0],scripts[1],scripts[2],scripts[3],captions,broadcasts,visibility,corners,examples);
    for (int i=0;i<7;i++) {
        assert(replay_screen_key(&s,keys[i]) == (ReplayAction)(i+1));
        replay_screen_reveal(&s); replay_screen_sync(&s,0,1,3,0,30,10,NULL,0,0);
        UgNode *n=&s.view.scene.nodes[s.button[i]]; float x=n->we,y=n->wf;
        replay_screen_pointer_press(&s,x,y); assert(replay_screen_pointer_release(&s,x,y) == (ReplayAction)(i+1));
        replay_screen_reveal(&s); assert(replay_screen_input(&s,(ReplayInput)i) == (ReplayAction)(i+1)); replay_screen_reveal(&s);
    }
    assert(replay_screen_key(&s, 0x40000058) == RS_PLAY_PAUSE);
    replay_screen_sync(&s,1,2,3,0,90,84.5,NULL,0,0); assert(s.view.scene.nodes[s.button[1]].app_hidden); assert(!s.view.scene.nodes[s.button[7]].app_hidden); assert(!strcmp(s.time_text,"01:24.50"));
    replay_screen_close(&s); ug_assets_close(&assets); puts("replay-screen-check: ok"); return 0;
}
