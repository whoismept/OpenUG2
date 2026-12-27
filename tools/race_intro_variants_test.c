#include "race_intro.h"
#include "nis_test_data.h"
#include "nis_char.h"
/* Shared parser diagnostics are unchanged; keep this test strict elsewhere. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include "nfsu2.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char common[8 + 0x928];
static RaceIntro ri;
static void row(int i, int scene, int track, int flags, int min, int max, int type) {
    char name[16]; snprintf(name, sizeof name, "IntroNis%02d", scene);
    unsigned char *r=common+8+0x1c+12*i;
    put32(r,hash_name(name)); r[4]=track; r[5]=flags; r[6]=min; r[7]=max; r[8]=type;
}
static void selector(void) {
    put32(common,0x37070); put32(common+4,sizeof common-8);
    unsigned char *p=common+8; put32(p,3); put32(p+0x14,1); put32(p+0x18,1);
    row(0,27,0,0x48,4,4,1); row(1,12,2,0x4b,4,4,2); row(2,15,0,0x42,4,4,2);
    put16(p+0x37c,901); put32(p+0x380,1);
    put16(p+0x91c,901); put32(p+0x920,2);
    RaceIntroContext c={8,4,1,0,0,0};
    assert(race_intro_select_players(&ri,common,sizeof common,901,1,4,&c,0) && ri.scene==27);
    c.slots=1; assert(!race_intro_select_players(&ri,common,sizeof common,901,1,4,&c,0));
    c.slots=8; c.suv_event=1; assert(!race_intro_select_players(&ri,common,sizeof common,901,1,4,&c,0));
    c.suv_event=0; c.alternate_masks=1; c.slots=3; c.primary_slot=1; c.views=2;
    assert(race_intro_select_players(&ri,common,sizeof common,901,1,4,&c,0) && ri.scene==12 && ri.track==2);
    c.views=1; c.slots=2; c.primary_slot=2; c.alternate_masks=0; put32(p+0x380,4);
    assert(!race_intro_select_players(&ri,common,sizeof common,901,2,4,&c,0));
    c.hydraulics_level=2;
    assert(race_intro_select_players(&ri,common,sizeof common,901,2,4,&c,0) && ri.scene==15);
    c.views=2; assert(!race_intro_select_players(&ri,common,sizeof common,901,2,4,&c,0));
    for (size_t n=0;n<sizeof common;n++)
        assert(!race_intro_select_players(&ri,common,n,901,2,4,&c,0));
}
static int flashes_match(const RaceIntro *r, const int *cuts, int count, int shift) {
    int matched=0;
    for (int j=0;j<r->nflash;j++) {
        int ok=0;
        for (int k=0;k<count;k++) if (abs(cuts[k]-r->flash_tick[j]-shift)<=4) ok=1;
        matched+=ok;
    }
    return matched==r->nflash;
}
static void tail(void) {
    memset(&ri,0,sizeof ri); ri.ready=1; ri.c=1;
    assert(race_intro_flash_parse(&ri,"EVENT: 1 SCREEN_FLASH 1 1",25));
    race_intro_start(&ri); assert(race_intro_step(&ri)); assert(race_intro_step(&ri));
    assert(ri.tick==2 && ri.flash_tail==6 && race_intro_flash(&ri,ri.tick)>0);
    for (int i=0;i<6;i++) { assert(!race_intro_step(&ri)); assert(ri.tick==3+i); }
    assert(!ri.flash_tail && race_intro_flash(&ri,ri.tick)==0);
    race_intro_start(&ri); race_intro_skip(&ri); assert(!ri.flash_tail && !race_intro_step(&ri) && ri.tick==2);
    race_intro_start(&ri); race_intro_step(&ri); race_intro_step(&ri);
    assert(!race_intro_retain(&ri,0) && !ri.flash_tail);
}
static void flash(void) {
    const char *events="EVENT: 36 SCREEN_FLASH 1 1\nEVENT: 71 SCREEN_FLASH 1 1\nEVENT: 105 SCREEN_FLASH 1 1\nEVENT: 141 SCREEN_FLASH 1 1";
    int cuts[]={69,141,211,280};
    memset(&ri,0,sizeof ri);
    assert(race_intro_flash_parse(&ri,events,strlen(events)) && ri.nflash==4);
    assert(flashes_match(&ri,cuts,4,0)); assert(!flashes_match(&ri,cuts,4,20));
    const float g=255.0f/128.0f-1;
    assert(race_intro_flash(&ri,71)==0 && fabsf(race_intro_flash(&ri,72)-g)<.00001f);
    assert(fabsf(race_intro_flash(&ri,75)-.7f*g)<.00001f);
    assert(fabsf(race_intro_flash(&ri,77)-.1f*g)<.00001f && race_intro_flash(&ri,78)==0);
    const char *bad="EVENT: broken SCREEN_FLASH 1 1";
    assert(!race_intro_flash_parse(&ri,bad,strlen(bad)));
    bad="damaged cue file";
    assert(!race_intro_flash_parse(&ri,bad,strlen(bad)));
    bad="EVENT: 1 SCREEN_FLASH";
    assert(!race_intro_flash_parse(&ri,bad,strlen(bad)));
    const char *off="EVENT: 4 SCREEN_FLASH 1 1\nEVENT: 5 SCREEN_FLASH 1 0";
    assert(race_intro_flash_parse(&ri,off,strlen(off)));
    assert(race_intro_flash(&ri,9)>0 && race_intro_flash(&ri,10)==0);
}
typedef struct { const char *path; const unsigned char *data; size_t len; } TestFile;
static TestFile file[6];
static int missing_cue, reject_actor, validated;
static unsigned char *read_test(const char *path,long *length) {
    for (int i=0;i<6;i++) if (file[i].path && !strcmp(path,file[i].path)) {
        if (i==5 && missing_cue) return NULL;
        unsigned char *data=malloc(file[i].len); assert(data);
        memcpy(data,file[i].data,file[i].len); *length=(long)file[i].len; return data;
    }
    return NULL;
}
static int validate(const unsigned char *scene,size_t size) {
    (void)scene; (void)size; validated++; return !reject_actor;
}
static void fallback(void) {
    unsigned char table[8+0x928]={0}, scene[60+8+1024+12]={0}, camera[184]={0};
    unsigned char markers[64]={0}, events[304]={0};
    static const char cue[]="EVENT: 1 SCREEN_FLASH 1 1\n";
    put32(table,0x37070); put32(table+4,sizeof table-8);
    unsigned char *p=table+8; put32(p,1); put32(p+12,1); put32(p+20,1);
    unsigned char *r=p+0x1c; put32(r,hash_name("IntroNis01")); r[5]=0x41; r[6]=r[7]=1; r[8]=9;
    r=p+0x2bc; put32(r,hash_name("IntroNis01")); r[5]=0x40; r[6]=r[7]=1; r[8]=9;
    put16(p+0x37c,901); put16(p+0x37e,1); put32(p+0x380,1);
    fake_scene(scene); put32(scene+60,0xe34010); put32(scene+64,1024); fake_bank(scene+68,8);
    put32(scene+1092,0x37040); put32(scene+1096,4);
    put32(camera,0x3b210); put32(camera+4,176); put32(camera+8,hash_name("IntroNis01")); put32(camera+12,1);
    unsigned char *h=camera+16; h[16]=1; memcpy(h+18,"Track 0",8);
    unsigned char *k=h+32; k[4]=k[5]=3; putf(k+24,2); putf(k+36,4); putf(k+52,1); putf(k+64,1); putf(k+72,40); putf(k+76,40);
    put32(markers,0x34146); put32(markers+4,56); put32(markers+24,hash_name("ForwardStartLine"));
    put32(markers+52,901);
    put32(events,0x34201); put32(events+4,296); put32(events+148,901); events[8+0xf6]=9;
    file[0]=(TestFile){"test/GLOBAL/GLOBALB.BUN",events,sizeof events};
    file[1]=(TestFile){"test/GLOBAL/InGameCommon.bun",table,sizeof table};
    file[2]=(TestFile){"test/NIS/Scene_IntroNis01_BundleB.bun",scene,sizeof scene};
    file[3]=(TestFile){"test/GLOBAL/InGameRace.bun",camera,sizeof camera};
    file[4]=(TestFile){"test/TRACKS/ROUTESTEST/TrackPosMarkersAll.bin",markers,sizeof markers};
    file[5]=(TestFile){"test/NIS/Scene_IntroNis01_EvtTrk.txt",(const unsigned char *)cue,sizeof cue-1};
    RaceIntroContext ctx={1,1,1,0,0,0};
    assert(race_intro_load_context(&ri,"test","TEST",901,1,1,0,read_test,&ctx,validate));
    assert(validated==1 && ri.nflash==1);
    put32(p+0x18,1); put16(p+0x91c,901); put32(p+0x920,1);
    put32(markers+24,hash_name("BackwardStartLine")); ctx.alternate_masks=1;
    validated=0;
    assert(race_intro_load_context(&ri,"test","TEST",901,1,1,0,read_test,&ctx,validate) && validated==1);
    missing_cue=1; validated=0;
    assert(race_intro_load_context(&ri,"test","TEST",901,1,1,0,read_test,&ctx,validate));
    assert(validated==1 && ri.nflash==0 && ri.hydraulics.count==0);
    put32(markers+24,hash_name("ForwardStartLine")); ctx.alternate_masks=0;
    missing_cue=0; reject_actor=1; validated=0;
    assert(race_intro_load_context(&ri,"test","TEST",901,1,1,0,read_test,&ctx,validate));
    assert(validated==1 && ri.ready);
    r=p+0x2bc; r[5]=0;
    assert(!race_intro_load_context(&ri,"test","TEST",901,1,1,0,read_test,&ctx,validate) && !ri.ready);
}
static unsigned char *read_disk(const char *path, size_t *length) {
    FILE *f=fopen(path,"rb"); if (!f) return NULL;
    if (fseek(f,0,SEEK_END) || ftell(f)<0) { fclose(f); return NULL; }
    long n=ftell(f); rewind(f);
    unsigned char *data=malloc((size_t)n+1); assert(data);
    if (fread(data,1,(size_t)n,f)!=(size_t)n) { free(data); fclose(f); return NULL; }
    fclose(f); *length=(size_t)n; return data;
}
static int installed_flashing, installed_unflashed, damaged_checked;
static void installed(const char *root, int scene_number, int track) {
    char path[1024], name[16]; size_t nc=0, ns=0, ne=0;
    snprintf(name,sizeof name,"IntroNis%02d",scene_number);
    snprintf(path,sizeof path,"%s/GLOBAL/InGameRace.bun",root); unsigned char *camera=read_disk(path,&nc);
    snprintf(path,sizeof path,"%s/NIS/Scene_%s_BundleB.bun",root,name); unsigned char *scene=read_disk(path,&ns);
    snprintf(path,sizeof path,"%s/NIS/Scene_%s_EvtTrk.txt",root,name); unsigned char *events=read_disk(path,&ne);
    assert(camera && scene && events);
    if (!ne) { free(camera); free(scene); free(events); return; }
    static NisFlyoverTrack track_data;
    assert(nis_scene_camera_load_track(&track_data,name,camera,nc,scene,ns,track));
    memset(&ri,0,sizeof ri); ri.scene=scene_number;
    assert(race_intro_timing(&ri,scene,ns));
    for (int car=1;car<=ri.cars;car++) { NisCarPath path_data; assert(nis_car_path_load(&path_data,scene,ns,car)); }
    assert(race_intro_flash_parse(&ri,(const char *)events,ne));
    if (!damaged_checked) {
        N2Leaf actor; int count=0;
        n2_find_leaves(scene,0,(long)ns,0x37040u,&actor,&count,1);
        if (count && actor.size>=28) {
            NisSceneChars *chars=nis_scene_chars_load(scene,ns); assert(chars); nis_scene_chars_free(chars);
            memset(scene+actor.off+24,0xff,4);
            chars=nis_scene_chars_load(scene,ns); assert(!chars); damaged_checked=1;
        }
    }
    int cuts=0, matched=0, interior=0, shifted=0;
    for (int j=0;j<ri.nflash;j++) if (ri.flash_tick[j]<track_data.ticks-4) interior++;
    for (int i=1;i<track_data.count;i++) {
        const NisFlyoverKey *a=&track_data.keys[i-1], *b=&track_data.keys[i]; float delta=0;
        for (int k=0;k<3;k++) delta+=fabsf(a->eye[1][k]-b->eye[0][k])+fabsf(a->look[1][k]-b->look[0][k]);
        if (delta<.01f) continue;
        cuts++; float tick=b->time*track_data.ticks;
        for (int j=0;j<ri.nflash;j++) if (ri.flash_tick[j]<track_data.ticks-4 && fabsf(tick-ri.flash_tick[j])<=4) { matched++; break; }
        for (int j=0;j<ri.nflash;j++) if (ri.flash_tick[j]<track_data.ticks-4 && fabsf(tick-ri.flash_tick[j]-20)<=4) { shifted++; break; }
    }
    if (interior) {
        assert(cuts>0 && matched==interior && shifted!=interior);
        assert(cuts-matched==(scene_number==10 && track==1));
        installed_flashing++; installed_unflashed+=cuts-matched;
    }
    free(camera); free(scene); free(events);
}
static void installed_all(const char *root) {
    char path[1024]; size_t size=0;
    snprintf(path,sizeof path,"%s/GLOBAL/InGameCommon.bun",root);
    unsigned char *data=read_disk(path,&size); assert(data);
    N2Leaf leaf; int count=0; n2_find_leaves(data,0,(long)size,0x37070u,&leaf,&count,1);
    assert(count==1 && leaf.size>=0x2bc);
    unsigned char *p=data+leaf.off; unsigned n=(unsigned)p[0] | (unsigned)p[1]<<8 | (unsigned)p[2]<<16 | (unsigned)p[3]<<24;
    assert(n<=48 && 0x1c+12*n<=leaf.size);
    unsigned char seen[60][10]={{0}}; int checked=0;
    for (unsigned i=0;i<n;i++) {
        unsigned char *r=p+0x1c+12*i; if (!(r[5]&0x40) || r[4]>=10) continue;
        unsigned hash=(unsigned)r[0] | (unsigned)r[1]<<8 | (unsigned)r[2]<<16 | (unsigned)r[3]<<24;
        for (int scene=1;scene<60;scene++) {
            char name[16]; snprintf(name,sizeof name,"IntroNis%02d",scene);
            if (hash!=hash_name(name) || seen[scene][r[4]]) continue;
            seen[scene][r[4]]=1; installed(root,scene,r[4]); checked++;
        }
    }
    assert(checked && installed_flashing==8 && installed_unflashed==1 && damaged_checked);
    snprintf(path,sizeof path,"%s/GLOBAL/GLOBALB.BUN",root);
    size_t event_size=0; unsigned char *events=read_disk(path,&event_size); assert(events);
    N2Leaf event_leaf; count=0;
    n2_find_leaves(events,0,(long)event_size,0x34201u,&event_leaf,&count,1);
    assert(count==1 && event_leaf.size%296==0);
    int selections=0;
    for (long at=event_leaf.off;at<event_leaf.off+event_leaf.size;at+=296) {
        unsigned char *event=events+at;
        int id=(int)((unsigned)event[140] | (unsigned)event[141]<<8 |
                     (unsigned)event[142]<<16 | (unsigned)event[143]<<24);
        for (int cars=2;cars<=6;cars++) for (int slot=1;slot<=cars;slot++)
            for (int reverse=0;reverse<2;reverse++) for (unsigned seed=0;seed<48;seed++) {
                RaceIntroContext ctx={1u<<(slot-1),slot,1,0,2,reverse};
                selections+=race_intro_select_players(&ri,data,size,id,event[0xf6],cars,&ctx,seed);
            }
    }
    assert(selections>0); free(events);
    printf("installed event/slot/car/direction selector checks: %d selections\n",selections);
    printf("installed variants: %d checked; %d flashing, %d unflashed cut; damaged actor rejected\n",checked,installed_flashing,installed_unflashed);
    free(data);
}
int main(int argc,char **argv) {
    selector(); flash(); tail(); fallback();
    if (argc>1 && argv[1][0]) installed_all(argv[1]);
    puts("race intro variant controls: PASS"); return 0;
}
