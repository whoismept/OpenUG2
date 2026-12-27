#include "../src/fe_worldmap_city.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#include <io.h>
#define test_mkdir(p) _mkdir(p)
#define test_pid() _getpid()
#define test_unlink(p) _unlink(p)
#define test_rmdir(p) _rmdir(p)
#else
#include <unistd.h>
#define test_mkdir(p) mkdir(p,0700)
#define test_pid() getpid()
#define test_unlink(p) unlink(p)
#define test_rmdir(p) rmdir(p)
#endif
static void put32(unsigned char *p,uint32_t v) {
 for(int i=0;i<4;i++)p[i]=(unsigned char)(v>>(i*8));
}
static void putfloat(unsigned char *p,float f) {
 uint32_t v;memcpy(&v,&f,4);put32(p,v);
}
int main(void){
 FeWorldMap m={0};FeMapProjection p={10,20,100,4,5,100,20,-10,80};float x,y;double wx,wy;
 const double world[5][2]={{10,20},{110,20},{110,-80},{10,-80},{60,-30}};
 const float expected[5][2]={{-41,-45},{59,-25},{49,55},{-51,35},{4,5}};
 for(int i=0;i<5;i++) {
  assert(fwm_project(&p,world[i][0],world[i][1],&x,&y));
  assert(fabsf(x-expected[i][0])<.0001f && fabsf(y-expected[i][1])<.0001f);
  assert(fwm_unproject(&p,x,y,&wx,&wy));
  assert(fabs(wx-world[i][0])<.0001 && fabs(wy-world[i][1])<.0001);
 }
 assert(fwm_project(&p,37,-15,&x,&y));assert(fwm_unproject(&p,x,y,&wx,&wy));assert(fabs(wx-37)<.0001&&fabs(wy+15)<.0001);
 FeMapProjection bad=p;bad.d=bad.b*bad.c/bad.a;x=123;y=456;assert(!fwm_project(&bad,0,0,&x,&y)&&x==123&&y==456);wx=7;wy=8;assert(!fwm_unproject(&bad,0,0,&wx,&wy)&&wx==7&&wy==8);assert(!fwm_project(&p,NAN,0,&x,&y));
 FeMapIcon q[]={{60,-30,1,0,11,0},{70,-30,2,1,22,0},{50,-30,1,0,33,0},{60,-20,1,1,44,0},{60,-40,2,0,55,0},{NAN,0,1,0,66,0},{0,0,9,0,0,0}};
 fwm_open(&m,q,7,60,-30,0);m.projection=p;assert(m.n==5&&m.selected==0);assert(fwm_project(&p,60,-30,&x,&y));assert(fwm_hit(&m,x,y,1)==0);assert(fwm_hit(&m,10000,10000,10)==-1);
 assert(fwm_input(&m,2,NULL)==0&&m.selected==1);assert(fwm_input(&m,2,NULL)==0&&m.selected==1);assert(fwm_select(&m,0));assert(fwm_input(&m,1,NULL)==0&&m.selected==2);
 assert(fwm_select(&m,0));assert(fwm_input(&m,5,NULL)==0&&m.selected==3);assert(fwm_select(&m,0));assert(fwm_input(&m,6,NULL)==0&&m.selected==4);
 FeMapDestination dest={0};assert(fwm_input(&m,3,&dest)==FWM_EV_CONFIRM&&dest.id==55&&dest.kind==2&&dest.x==60&&dest.y==-40);assert(fwm_input(&m,4,NULL)==2);
 FeMapIcon many[300];for(int i=0;i<300;i++)many[i]=(FeMapIcon){1,2,1,0,(unsigned)i,0};fwm_open(&m,many,300,1,2,0);assert(m.n==288&&m.selected==0);fwm_open(&m,NULL,0,0,0,0);assert(m.n==0&&m.selected==-1&&fwm_input(&m,3,&dest)==0&&fwm_input(&m,4,NULL)==2);
 FeMapIcon directional[]={{60,-30,1,0,1,0},{70,-29,1,0,2,0},{95,-30,1,0,3,0}};
 fwm_open(&m,directional,3,60,-30,0);m.projection=(FeMapProjection){10,20,100,0,0,100,0,0,100};
 assert(fwm_input(&m,2,NULL)==0 && m.selected==1);
 FeMapIcon outside={1000,1000,1,0,9,0};fwm_open(&m,&outside,1,0,0,0);
 assert(fwm_input(&m,3,&dest)==FWM_EV_NONE);
 FeMapIcon overlap[]={{60,-30,1,0,101,0},{60,-30,2,0,202,0}};
 fwm_open(&m,overlap,2,60,-30,0);assert(fwm_project(&m.projection,60,-30,&x,&y));
 assert(fwm_touch_select(&m,x,y,12)==1);
 assert(fwm_input(&m,3,&dest)==FWM_EV_CONFIRM && dest.id==202 && dest.kind==2);
 assert(fwm_touch_select(&m,x,y,12)==0);
 assert(fwm_input(&m,FWM_IN_NEXT,NULL)==0 && m.selected==1);
 assert(fwm_input(&m,FWM_IN_PREVIOUS,NULL)==0 && m.selected==0);
 /* Camera bounds and invalid input keep the viewport within the full texture. */
 fwm_open(&m,NULL,0,0,0,0);fwm_camera(&m,0,0,2);
 assert(m.zoom==2 && m.pan_u==.25f && m.pan_v==.25f);
 fwm_camera(&m,100,-100,1);assert(m.pan_u==.5f && m.pan_v==0);
 fwm_camera(&m,0,0,100);assert(m.zoom==8 && m.pan_u<=.875f);
 fwm_camera(&m,0,0,NAN);assert(m.zoom==8);
 fwm_camera(&m,0,0,.001f);assert(m.zoom==1 && m.pan_u==0 && m.pan_v==0);
 /* The city adapter consumes existing offers and type-level discovery only. */
 ShopProgress g={0};for(int i=0;i<8;i++)g.found[i]=-1;
 ShopCareer career={0};career.nev=3;
 career.ev[0]=(ShopCareerEvent){.hash=123,.mode=1};
 career.ev[1]=(ShopCareerEvent){.hash=456,.mode=4,.hidden=1};
 career.ev[2]=(ShopCareerEvent){.hash=789,.mode=0,.kind=SHOP_RACE_URL};
 ShopSite shops[2]={{.kind=SHOP_BODY,.pos={10,20,0},.icon=1},
                    {.kind=SHOP_CARLOT,.pos={30,40,0},.icon=1}};
 int offered[]={0,1,-1,2,100};float pos[5][3]={{1,2,3},{4,5,6},{7,8,9},{10,11,12},{0}};
 FeMapIcon snapshot[8];
 assert(fwm_city_icons(snapshot,8,shops,2,&g,&career,offered,pos,5)==2);
 assert(snapshot[0].id==123 && snapshot[1].id==789);
 /* A shop entered by name counts for its type only. */
 career.nshop=2;career.shop[0].type=3;career.shop[1].type=2;g.shops=1u;
 assert(fwm_city_icons(snapshot,8,shops,2,&g,&career,offered,pos,5)==2);
 g.shops=2u;
 assert(fwm_city_icons(snapshot,8,shops,2,&g,&career,offered,pos,5)==3 && snapshot[0].kind==FWM_ICON_SHOP);
 g.shops=0;
 g.found[2]=1;
 assert(fwm_city_icons(snapshot,8,shops,2,&g,&career,offered,pos,5)==3);
 assert(snapshot[0].kind==FWM_ICON_SHOP && snapshot[0].x==10);
 assert(snapshot[0].label_key==shop_hash("MINIMAP_BODY"));
 assert(snapshot[1].id==123 && snapshot[1].x==1 && snapshot[1].y==2);
 assert(snapshot[1].label_key==shop_hash("QR_SPRINT") && snapshot[2].label_key==shop_hash("QR_URL"));
 assert(snapshot[1].texture_key==shop_hash("MODE_ICON_SPRINT"));
 assert(fwm_city_icons(snapshot,1,shops,2,&g,&career,offered,pos,5)==1);
 assert(fwm_city_icons(snapshot,8,shops,2,NULL,&career,offered,pos,5)==0);
 pos[0][0]=NAN;
 assert(fwm_city_icons(snapshot,8,shops,2,&g,&career,offered,pos,5)==2);
 career.nev=SHOP_CAREER_EVENTS+10;int invalid_offer=SHOP_CAREER_EVENTS;
 assert(fwm_city_icons(snapshot,8,NULL,0,&g,&career,&invalid_offer,pos,1)==0);
 career.nev=3;
 assert(shop_retail_type(SHOP_BODY)==2 && shop_retail_type(SHOP_SPECIALTIES)==5);
 assert(shop_retail_type(SHOP_GRAPHICS)==1 && shop_retail_type(SHOP_PERFORMANCE)==3);
 assert(shop_retail_type(SHOP_CARLOT)==4 && shop_retail_type(SHOP_GARAGE)==0);
 assert(shop_retail_type(-1)==-1 && shop_retail_type(SHOP_KINDS)==-1);
 /* The same classifier still serves the driving markers and HUD. */
 ShopCareerEvent category={.mode=0};
 assert(!strcmp(career_mode_icon(&category),"MODE_ICON_CIRCUIT"));
 category.suv=1;assert(!strcmp(career_mode_icon(&category),"MODE_ICON_SUV"));
 category.kind=SHOP_RACE_URL;assert(!strcmp(career_mode_icon(&category),"MODE_ICON_U_RACING_LEAGUE"));
 category.mode=5;assert(!strcmp(career_mode_icon(&category),"MODE_ICON_DRIFT"));
 category.mode=3;assert(!career_mode_icon(&category));
 category.mode=-1;assert(!career_mode_icon(&category));
 category.mode=6;assert(!career_mode_icon(&category));
 /* Regional enumeration reuses the shop parser; fixtures contain made-up positions. */
 char root[128];snprintf(root,sizeof root,"build/worldmap-fixture-%ld",(long)test_pid());assert(!test_mkdir(root));
 char tracks[256],file_a[256],file_b[256];
 snprintf(tracks,sizeof tracks,"%s/TRACKS",root);assert(!test_mkdir(tracks));
 snprintf(file_a,sizeof file_a,"%s/TRACKS/STREAMZZA.BUN",root);
 snprintf(file_b,sizeof file_b,"%s/TRACKS/STREAMZZB.BUN",root);
 unsigned char bytes[216]={0};
 put32(bytes,0x35020);put32(bytes+4,208);
 memcpy(bytes+88,"XEE_Event_BODYSHOP_RingA_01",27);
 putfloat(bytes+68,1);
 for(int region=0;region<2;region++) {
  float px=100+200*region,py=200+200*region;
  putfloat(bytes+56,px);putfloat(bytes+60,py);
  FILE *f=fopen(region?file_b:file_a,"wb");assert(f);
  assert(fwrite(bytes,1,sizeof bytes,f)==sizeof bytes);assert(!fclose(f));
 }
 const char *regions[]={"ZZA","ZZB","ABSENT"};
 assert(fwm_city_snapshot(root,regions,3,snapshot,8,shops,1,&g,&career,NULL,NULL,0)==3);
 assert(snapshot[0].x==10 && snapshot[1].x==100 && snapshot[2].x==300);
 FILE *broken=fopen(file_b,"wb");assert(broken);assert(fwrite(bytes,1,4,broken)==4);assert(!fclose(broken));
 assert(fwm_city_snapshot(root,regions,3,snapshot,8,shops,1,&g,&career,NULL,NULL,0)==2);
 /* Deep nesting must not pass unbounded recursion to the shop parser. */
 unsigned char nested[216+20*8];
 for(int i=0;i<20;i++) {
  put32(nested+i*8,0x80000001u);
  put32(nested+i*8+4,(uint32_t)(sizeof nested-(i+1)*8));
 }
 memcpy(nested+20*8,bytes,sizeof bytes);
 FILE *deep=fopen(file_a,"wb");assert(deep);
 assert(fwrite(nested,1,sizeof nested,deep)==sizeof nested);assert(!fclose(deep));
 assert(fwm_city_snapshot(root,regions,3,snapshot,8,shops,1,&g,&career,NULL,NULL,0)==1);
 assert(!test_unlink(file_a) && !test_unlink(file_b) && !test_rmdir(tracks) && !test_rmdir(root));
 puts("fe_worldmap_test PASS");return 0;
}
