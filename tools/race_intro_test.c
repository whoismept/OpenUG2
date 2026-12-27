#include "race_intro.h"
#include "nis_test_data.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct { const char *name; const unsigned char *data; size_t size; } TestFile;
static TestFile files[5];
static int missing = -1;
/* Exercise the complete loader with the same malloc ownership as the host reader. */
static unsigned char *read_test_file(const char *path, long *length) {
    for (int i=0;i<5;i++) {
        if (i==missing || !files[i].name || strcmp(path,files[i].name)) continue;
        unsigned char *copy=malloc(files[i].size); assert(copy);
        memcpy(copy,files[i].data,files[i].size); *length=(long)files[i].size;
        return copy;
    }
    return NULL;
}
static void make_camera(unsigned char camera[184]) {
    memset(camera,0,184); put32(camera,0x3b210); put32(camera+4,176);
    put32(camera+8,hash_name("IntroNis01")); put32(camera+12,1);
    unsigned char *h=camera+16; h[16]=1; memcpy(h+18,"Track 0",8);
    unsigned char *k=h+32; k[4]=k[5]=3;
    putf(k+24,2); putf(k+36,4); putf(k+52,1); putf(k+64,1);
    putf(k+72,40); putf(k+76,40);
}
static void machine(void) {
    static RaceIntro ri;
    /* Both full playback and skipping leave precisely 180 host ticks to GO. */
    for (int skip=-1;skip<8;skip++) {
        ri=(RaceIntro){.ready=1,.c=4}; race_intro_start(&ri);
        int countdown=0,scene=0;
        while (countdown<180) {
            if (scene==skip) race_intro_skip(&ri);
            if (race_intro_step(&ri)) scene++; else countdown++;
        }
        assert(countdown==180 && scene==(skip<0?8:skip));
        int tick=ri.tick; race_intro_skip(&ri); assert(ri.tick==8 && tick==(skip<0?14:8));
    }
    ri=(RaceIntro){.ready=1,.c=4};race_intro_start(&ri);
    assert(race_intro_retain(&ri,1) && race_intro_step(&ri));
    int paused_tick=ri.tick;
    assert(race_intro_retain(&ri,1) && ri.tick==paused_tick);
    assert(!race_intro_retain(&ri,0));
    assert(!race_intro_retain(&ri,1) && !race_intro_step(&ri));
    ri.ready=0; race_intro_start(&ri); assert(!race_intro_step(&ri));
    assert(!race_intro_load(&ri,"build/no-such-intro-root","TEST",901,1,1,0,read_test_file) && !ri.ready);
}
int main(void) {
    machine();
    unsigned char common[8+0x388]={0},scene[60+8+1024],camera[184],markers[64]={0},events[304]={0};
    put32(common,0x37070); put32(common+4,sizeof common-8);
    unsigned char *p=common+8; put32(p+12,1); put32(p+20,1);
    unsigned char *row=p+0x2bc; put32(row,hash_name("IntroNis01")); row[5]=0x40;row[6]=row[7]=1;row[8]=9;
    put16(p+0x37c,901); put16(p+0x37e,1);
    static RaceIntro ri;
    assert(race_intro_select(&ri,common,sizeof common,901,9,1,1,0) && ri.scene==1 && ri.track==0);
    assert(!race_intro_select(&ri,common,sizeof common,901,8,1,1,0));
    assert(!race_intro_select(&ri,common,sizeof common,901,9,2,1,0));
    assert(!race_intro_select(&ri,common,sizeof common,901,9,1,7,0));
    row[7]=6;row[17]=3;
    assert(race_intro_select(&ri,common,sizeof common,901,9,6,6,0) && ri.track==3);
    row[7]=1;row[17]=0;
    put16(p+0x37e,0); assert(!race_intro_select(&ri,common,sizeof common,901,9,1,1,0)); put16(p+0x37e,1);
    for (size_t n=0;n<sizeof common;n++) assert(!race_intro_select(&ri,common,n,901,9,1,1,0));
    fake_scene(scene); put32(scene+60,0xe34010); put32(scene+64,1024);fake_bank(scene+68,8);
    assert(race_intro_timing(&ri,scene,sizeof scene) && ri.c==4);
    put32(scene+8+0x30,7);assert(!race_intro_timing(&ri,scene,sizeof scene));fake_scene(scene);
    make_camera(camera);
    put32(markers,0x34146);put32(markers+4,56);
    put32(markers+16+8,hash_name("ForwardStartLine"));putf(markers+16+16,100);
    putf(markers+16+20,200);putf(markers+16+24,5);put16(markers+16+32,16384);put32(markers+16+36,901);
    assert(race_intro_marker(markers,sizeof markers,0,901,&ri.anchor));
    assert(!race_intro_marker(markers,sizeof markers-1,0,901,&ri.anchor));
    assert(!race_intro_marker(markers,sizeof markers,0,902,&ri.anchor));
    put32(events,0x34201);put32(events+4,296);put32(events+8+140,901);events[8+0xf6]=9;
    files[0]=(TestFile){"test/GLOBAL/GLOBALB.BUN",events,sizeof events};
    files[1]=(TestFile){"test/GLOBAL/InGameCommon.bun",common,sizeof common};
    files[2]=(TestFile){"test/NIS/Scene_IntroNis01_BundleB.bun",scene,sizeof scene};
    files[3]=(TestFile){"test/GLOBAL/InGameRace.bun",camera,sizeof camera};
    files[4]=(TestFile){"test/TRACKS/ROUTESTEST/TrackPosMarkersAll.bin",markers,sizeof markers};
    assert(race_intro_load(&ri,"test","TEST",901,1,1,0,read_test_file) && ri.npath==1);
    race_intro_start(&ri);NisFlyoverPose pose;
    nis_scene_camera_sample(&ri.camera,0,&ri.anchor,&pose);
    assert(fabsf(pose.eye[0]-100)<.001f && fabsf(pose.eye[1]-202)<.001f && pose.eye[2]==5);
    float pos[3]={0},h=0;race_intro_present(&ri,0,2,pos,&h);
    assert(fabsf(pos[0]-98)<.001f && fabsf(pos[1]-200.5f)<.001f && pos[2]==5);
    race_intro_skip(&ri);float saved[3];memcpy(saved,pos,sizeof saved);race_intro_present(&ri,0,2,pos,&h);
    assert(!memcmp(pos,saved,sizeof pos));
    for (int i=0;i<5;i++) {
        missing=i;
        assert(!race_intro_load(&ri,"test","TEST",901,1,1,0,read_test_file) && !ri.ready && !ri.running);
        missing=-1;
        assert(race_intro_load(&ri,"test","TEST",901,1,1,0,read_test_file));
    }
    /* A valid event prefix followed by a broken chunk must not select a scene. */
    unsigned char damaged[305];memcpy(damaged,events,sizeof events);damaged[304]=0;
    files[0].data=damaged;files[0].size=sizeof damaged;
    assert(!race_intro_load(&ri,"test","TEST",901,1,1,0,read_test_file));
    files[0].data=events;files[0].size=sizeof events;
    const float grid[2][3]={{1,2,0},{9,2,0}},car[3]={8,2,0};
    assert(race_intro_grid_slot(grid,2,car)==1 && race_intro_grid_slot(grid,0,car)==-1);
    puts("race_intro_test: PASS (selection, masks, timing, complete load, anchor, presentation, skip, fallback)");
    return 0;
}
