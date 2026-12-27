#include "../src/postrace.c"
#include "synth_pkgs.h"
#include <assert.h>

static PostRaceInfo sample_race(void) {
    PostRaceInfo info = {0};
    PostRaceSample s = { .phase=0, .timed=1, .count=3, .car="Example" };
    pr_sample(&info, &s);
    assert(info.serial == 1);
    s.phase=1; s.seconds=61.25; s.finished[1]=1;
    pr_sample(&info, &s);
    s.seconds=63.75; s.finished[0]=1; s.out[2]=1;
    pr_sample(&info, &s);
    s.phase=2; s.seconds=65.125; s.place=3;
    pr_sample(&info, &s);
    assert(info.complete && info.count == 4);
    assert(info.standing[2].place == 1 && info.standing[1].place == 2);
    assert(info.standing[0].place == 3 && info.standing[0].seconds == 65.125);
    assert(info.standing[2].seconds == 61.25 && info.standing[1].seconds == 63.75);
    assert(info.standing[3].status == PR_STAND_OUT && info.standing[3].seconds == 0);
    s.seconds=100; pr_sample(&info, &s);
    assert(info.standing[0].seconds == 65.125);
    PostRaceInfo previous = info;
    s.phase=0; pr_sample(&info, &s); pr_sample(&info, &s);
    assert(info.serial == 2 && !info.complete && !info.count);
    s.phase=2; s.failed=1; s.out[2]=0; s.finished[0]=s.finished[1]=0;
    s.name[0]="PLAYER X"; s.name[1]="Mike"; s.name[2]="";
    pr_sample(&info, &s);
    assert(!strcmp(info.standing[0].name,"PLAYER X") && !strcmp(info.standing[1].name,"Mike"));
    assert(!strcmp(info.standing[2].name,"Opponent 2") && !strcmp(info.standing[3].name,"Opponent 3"));
    assert(info.standing[0].status == PR_STAND_OUT && !info.standing[0].place);
    assert(info.standing[1].status == PR_STAND_RUNNING && !info.standing[1].seconds);
    return previous;
}
static void sample_drift(void) {
    PostRaceInfo info={0}; PostRaceSample s={.phase=0,.count=3};
    pr_sample(&info,&s);
    s.phase=1; s.finished[1]=1; pr_sample(&info,&s);
    s.phase=2; s.place=2; s.out[1]=1;
    s.points[0]=20; s.points[1]=30; s.points[2]=10; s.points[3]=20;
    pr_sample(&info,&s);
    assert(info.standing[0].place==2 && info.standing[1].place==1);
    assert(info.standing[2].place==4 && info.standing[3].place==2);
    for(int k=0;k<4;k++) assert(info.standing[k].status==PR_STAND_FINISHED);
    PostRaceInfo saved=info; s.points[1]=0; pr_sample(&info,&s);
    assert(!memcmp(&saved,&info,sizeof info));
    PostRaceInfo out={0}; s=(PostRaceSample){.phase=0,.count=3}; pr_sample(&out,&s);
    s.phase=1; s.out[0]=1; pr_sample(&out,&s);
    s.phase=2; s.place=2; s.points[0]=20; s.points[1]=30;
    s.points[2]=10; s.points[3]=20; pr_sample(&out,&s);
    assert(out.standing[1].status==PR_STAND_OUT && !out.standing[1].place);
}
static void fixture(PostRace *p, Pkg *pkg) {
    const char *headings[] = { "HEADER_TEXT", "Header_Text_1", "Header_Text_2", "Header_Text_3", "next", "restart", "OL_COUNTDOWN_TIMER" };
    for (unsigned i=0; i<sizeof headings/sizeof headings[0]; i++) {
        UgFngObject *o = add(pkg, UG_OBJ_TEXT, headings[i], 20, 20, 1, 1);
        o->is_text=1; o->text="Sample";
        if(!strcmp(headings[i],"next"))o->flags=UG_OF_CONSOLE;
    }
    const char *prefix[]={"player_data_", "ranking_data_", "car_data_", "time_data_"};
    for(int row=1;row<=PR_MAX_CARS;row++)for(int col=0;col<4;col++) {
        char name[40];snprintf(name,sizeof name,"%s%d",prefix[col],row);
        UgFngObject *o=add(pkg,UG_OBJ_TEXT,name,10,row*20,1,1);
        o->is_text=1;o->text="Sample";
    }
    finish(pkg);
    assert(gv_screen_attach(&p->result,&pkg->pk,NULL,"UI_PostRaceResults.fng"));
}
static const char *bound(PostRace *p,const char *name) {
    int at=node(p,name);assert(at>=0);
    return p->result.scene.nodes[at].text_override;
}
static void inputs(PostRace *p) {
    SDL_Event e={0};
    p->open=1;e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_RETURN;e.key.repeat=1;
    pr_event(p,&e,NULL);assert(pr_is_open(p));
    e.key.repeat=0;pr_event(p,&e,NULL);assert(!pr_is_open(p));
    p->open=1;e.key.keysym.sym=SDLK_ESCAPE;pr_event(p,&e,NULL);assert(!pr_is_open(p));
    p->open=1;e.type=SDL_CONTROLLERBUTTONDOWN;e.cbutton.button=SDL_CONTROLLER_BUTTON_A;
    pr_event(p,&e,NULL);assert(!pr_is_open(p));
    p->open=1;e.type=SDL_FINGERUP;e.tfinger.x=.2f;e.tfinger.y=.85f;
    pr_event(p,&e,NULL);assert(pr_is_open(p));
    e.tfinger.x=.85f;pr_event(p,&e,NULL);assert(!pr_is_open(p));
}
static void synthetic(void) {
    sample_drift();
    PostRaceInfo info=sample_race();
    PostRace p={0};Pkg *pkg=calloc(1,sizeof *pkg);assert(pkg);
    fixture(&p,pkg);assert(bind_results(&p,&info));
    assert(pkg->obj[node(&p,"next")].flags==UG_OF_CONSOLE);
    assert(!strcmp(bound(&p,"player_data_1"),"Opponent 2"));
    assert(!strcmp(bound(&p,"time_data_1"),"1:01.25"));
    assert(!strcmp(bound(&p,"player_data_3"),"Player"));
    assert(!strcmp(bound(&p,"ranking_data_3"),"3"));
    assert(!strcmp(bound(&p,"time_data_3"),"1:05.12"));
    assert(!strcmp(bound(&p,"time_data_4"),"DNF"));
    assert(p.result.scene.nodes[node(&p,"player_data_5")].app_hidden);
    assert(p.result.scene.nodes[node(&p,"restart")].app_hidden);
    assert(p.result.scene.nodes[node(&p,"OL_COUNTDOWN_TIMER")].app_hidden);
    assert(!strcmp(bound(&p,"next"),"Continue"));
    info.standing[1].status=PR_STAND_RUNNING;info.standing[1].seconds=999;info.standing[1].place=0;
    assert(bind_results(&p,&info));assert(!*bound(&p,"time_data_3"));
    info.timed=0;assert(bind_results(&p,&info));assert(!*bound(&p,"time_data_1"));
    char time[32];format_time(time,NAN);assert(!*time);format_time(time,INFINITY);assert(!*time);
    format_time(time,360000);assert(!*time);
    info.count=7;assert(!bind_results(&p,&info));
    p.serial=1;p.ready=1;info.serial=1;p.open=0;
    PostRace *slot=&p;assert(!pr_hold(&slot,NULL,1,&info)); /* accepted page cannot reopen */
    slot=NULL;assert(!pr_hold(&slot,NULL,0,&info)&&!slot); /* captures do no loading */
    inputs(&p);
    gv_screen_free(&p.result);free(pkg);
    slot=NULL;info.count=4;
    assert(!pr_hold(&slot,"build/missing-postrace-data",1,&info));
    pr_destroy(slot);
    puts("postrace synthetic: PASS (capture, binding, input, missing data, repeated races)");
}
static void installed(const char *root) {
    PostRace p={0};char status[256];
    UgAssets existing;
    assert(ug_assets_open_ingame(&existing,root,NULL,status,sizeof status));
    assert(ug_assets_open_postrace(&p.assets,root,NULL,status,sizeof status));
    for(int i=0;i<existing.npk;i++) {
        const UgAssetPackage *old=&existing.pk[i], *current=ug_assets_package(&p.assets,old->name);
        assert(current && old->len==current->len && !memcmp(old->data,current->data,old->len));
    }
    printf("existing in-game packages: PASS (%d unchanged)\n",existing.npk);
    ug_assets_close(&existing);
    assert(gv_screen_load(&p.result,&p.assets,"UI_PostRaceResults.fng"));
    int columns[4]={0};
    const char *prefix[]={"player_data_","ranking_data_","car_data_","time_data_"};
    for(int col=0;col<4;col++)for(int row=1;row<=PR_MAX_CARS;row++) {
        char name[40];snprintf(name,sizeof name,"%s%d",prefix[col],row);
        columns[col]+=node(&p,name)>=0;
    }
    for(int col=0;col<4;col++)assert(columns[col]==6);
    PostRaceInfo info=sample_race();assert(bind_results(&p,&info));
    gv_screen_update(&p.result,1000);
    assert(gv_screen_ready(&p.result));
    assert(p.result.scene.nodes[node(&p,"HEADER_TEXT")].visible);
    assert(p.result.scene.nodes[node(&p,"next")].visible);
    assert(!strcmp(bound(&p,"time_data_3"),"1:05.12"));
    ug_cv_init(&p.canvas);ug_ctx_init(&p.ui);
    ug_skin_resolve(&p.skin,&p.assets);
    ug_text_set_face(ug_assets_main_face(&p.assets));ug_kit_set_skin(&p.skin);
    assert(gv_screen_draw(&p.result,&p.ui,&p.canvas));
    assert(p.canvas.n>0);
    ug_text_set_face(NULL);ug_kit_set_skin(NULL);ug_cv_free(&p.canvas);
    printf("installed results: PASS (%d objects; six name/rank/car/time rows; resources ready)\n",p.result.scene.n);
    gv_screen_free(&p.result);ug_assets_close(&p.assets);
}
int main(int argc,char **argv) {
    if(argc>1) {
        char path[1024];snprintf(path,sizeof path,"%s/GLOBAL/InGameRace.bun",argv[1]);
        FILE *f=fopen(path,"rb");
        if(!f){puts("SKIP: installed race bundle unavailable");return 0;}fclose(f);
        installed(argv[1]);
    } else synthetic();
    return 0;
}
