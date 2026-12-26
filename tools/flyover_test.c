#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "nis_flyover.h"
static void u32(unsigned char *p,uint32_t v) { for(int i=0;i<4;i++)p[i]=(unsigned char)(v>>(i*8)); }
static void f32(unsigned char *p,float v) { uint32_t n; memcpy(&n,&v,4);u32(p,n); }
int main(void) {
    unsigned char camera[8+8+8+32+2*136]={0},scene[8+8+0x40]={0};
    NisFlyoverTrack track; NisFlyoverPose pose;
    u32(camera,0x8003b201);u32(camera+4,sizeof camera-8);
    u32(camera+8,0x3b210);u32(camera+12,sizeof camera-16);
    u32(camera+16,0x346d604c);u32(camera+20,1);
    unsigned char *h=camera+24;h[16]=2;memcpy(h+18,"Track 0",8);
    for(int i=0;i<2;i++) {
        unsigned char *k=h+32+i*136; k[4]=k[5]=1;
        f32(k+12,(float)i*0.5f); f32(k+16,1); f32(k+20,1);
        for(int a=0;a<2;a++) {f32(k+24+a*12,(float)(30*i+10*a));f32(k+48+a*12,(float)(30*i+10*a));f32(k+52+a*12,1); f32(k+72+a*4,50);}
    }
    u32(scene,0x80037020);u32(scene+4,sizeof scene-8);
    u32(scene+8,0x37030);u32(scene+12,sizeof scene-16);
    u32(scene+16,0x346d604c);u32(scene+16+0x28,120);u32(scene+16+0x30,300);
    assert(nis_scene_camera_load_track(&track,"CareerNis1",camera,sizeof camera,scene,sizeof scene,0));
    assert(track.count==2 && track.ticks==600);
    nis_scene_camera_sample(&track,150,NULL,&pose);
    assert(fabsf(pose.eye[0]-5)<0.001f && fabsf(pose.look[1]-1)<0.001f);
    assert(fabsf(pose.fov-2*atanf(15.96f/50))<0.0001f);
    nis_scene_camera_sample(&track,299,NULL,&pose); assert(pose.eye[0]>9 && pose.eye[0]<11);
    nis_scene_camera_sample(&track,300,NULL,&pose); assert(fabsf(pose.eye[0]-30)<0.001f);
    nis_scene_camera_sample(&track,999,NULL,&pose); assert(fabsf(pose.eye[0]-40)<0.001f);
    h[32+2]=h[32+3]=1;
    f32(h+32+16,0);f32(h+32+20,0);
    assert(nis_scene_camera_load_track(&track,"CareerNis1",camera,sizeof camera,scene,sizeof scene,0));
    nis_scene_camera_sample(&track,75,NULL,&pose);
    assert(fabsf(pose.eye[0]-1.5625f)<0.001f);
    h[32+2]=h[32+3]=0;f32(h+32+16,1);f32(h+32+20,1);
    h[16]=127; assert(!nis_scene_camera_load_track(&track,"CareerNis1",camera,sizeof camera,scene,sizeof scene,0));
    h[16]=2;h[32+4]=3;assert(!nis_scene_camera_load_track(&track,"CareerNis1",camera,sizeof camera,scene,sizeof scene,0));
    assert(!nis_scene_camera_load_track(&track,"CareerNis1",camera,sizeof camera-1,scene,sizeof scene,0));
    nis_scene_camera_sample(&track,0,NULL,&pose);assert(isfinite(pose.eye[0]));
    /* shop scenes: named group, space 3 keys placed by the anchor (rotated by yaw, then offset) */
    h[16]=2;
    for(int i=0;i<2;i++){unsigned char *k=h+32+i*136;k[4]=k[5]=3;}
    assert(nis_scene_camera_load_track(&track,"CareerNis1",camera,sizeof camera,scene,sizeof scene,0) && track.local);
    assert(!nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,0));  /* other hash */
    u32(camera+16,0xe39ff628);u32(scene+16,0xe39ff628);                            /* "ShopEnter1" */
    assert(nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,0) && track.local);
    NisAnchor an={{100,200,5},1.5707963f};
    nis_scene_camera_sample(&track,0,&an,&pose);           /* local eye (0,0,0) -> anchor */
    assert(fabsf(pose.eye[0]-100)<0.001f && fabsf(pose.eye[1]-200)<0.001f && fabsf(pose.eye[2]-5)<0.001f);
    nis_scene_camera_sample(&track,0,&an,&pose);           /* local look (0,1,0) -> 90 deg CCW = (-1,0,0) */
    assert(fabsf(pose.look[0]-99)<0.001f && fabsf(pose.look[1]-200)<0.001f);
    h[32+4]=h[32+5]=3;
    f32(h+32+72,NAN);
    assert(!nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,0));
    f32(h+32+72,50);
    f32(h+32+136+12,0);
    assert(!nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,0));
    f32(h+32+136+12,.5f);
    memcpy(h+18,"Track 1",8);
    assert(nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,1));
    assert(!nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,0));
    assert(!nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,10));
    /* A damaged shot looking at its own eye keeps a valid view basis. */
    for(int a=0;a<2;a++) f32(h+32+52+a*12,0);
    assert(nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,1));
    nis_scene_camera_sample(&track,0,NULL,&pose);
    assert(pose.eye[0]==0 && pose.look[1]==1 && pose.fov==0.9f);
    f32(h+32+24,1e30f);
    assert(!nis_scene_camera_load_track(&track,"ShopEnter1",camera,sizeof camera,scene,sizeof scene,1));
    puts("flyover_test: PASS (cuts, interpolation, projection, bounds, world/local space and fallback)");
    return 0;
}
