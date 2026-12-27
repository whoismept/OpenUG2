/* Asset-backed satellite state, owned by each HUD. */
#ifndef GPS_SIGNAL_HUD_DATA_H
#define GPS_SIGNAL_HUD_DATA_H
#include "ugui/ugui_codec.h"
#include <float.h>
#include <strings.h>

static int gps_hud_package_chunk(void *user,const UgChunkRef *c) {
 GpsHud *g=user; UgPackageBlob blob={0}; char error[128];
 if(c->id!=UG_CHUNK_PKG_RAW && c->id!=UG_CHUNK_PKG_HASHED)return 0;
 if(g->package.name)return 1;
 const unsigned char *body=c->payload; size_t len=c->size;
 if(c->id==UG_CHUNK_PKG_HASHED){if(len<4)return 1;body+=4;len-=4;}
 int codec=ug_codec_detect(body,len);
 if(codec!=UG_CODEC_NONE && (len<12 || n2_u32(body+8)>4*1024*1024))return 1;
 if(codec==UG_CODEC_HUFF) {
  if(len<21)return 1;
  size_t at=18+((body[16]&1)?3:0);
  if(len<at+3 || ((unsigned)body[at]<<16 | (unsigned)body[at+1]<<8 | body[at+2])>4*1024*1024)return 1;
 }
 if(ug_package_from_chunk(c,&blob,error,sizeof error)) {
  if(!strcasecmp(blob.name,"HUD_SingleRace.fng"))
   ug_fng_parse(blob.data,blob.len,&g->package,error,sizeof error);
  ug_package_free(&blob);
 }
 return 1;
}
static int gps_hud_language_chunk(void *user,const UgChunkRef *c) {
 GpsHud *g=user; char error[128];
 if(c->id==UG_CHUNK_STRINGS && !g->language.n)
  ug_strtab_load(&g->language,c->hdr,(size_t)c->size+8,error,sizeof error);
 return c->id==UG_CHUNK_STRINGS;
}
static void gps_hud_release(GpsHud *g) {
 ug_fng_free(&g->package);ug_strtab_free(&g->language);memset(g,0,sizeof *g);
}
static void gps_hud_bind(Hud *h,GpsHudAnimation *a,int index) {
 if(index<0)return;
 HaNode *n=h->package.nodes+index;
 const UgFngObject *o=ug_fng_find_guid(&h->gps_signal.package,n->id);
 if(!o)return;
 ug_player_init(&a->player,o->scripts,o->nscripts,NULL,NULL);
 for(int j=0;j<4;j++)a->props.w[UG_P_COLOR+j]=n->color[j];
 memcpy(a->props.w+UG_P_POS,n->position,sizeof n->position);
 memcpy(a->props.w+UG_P_ROT,n->quaternion,sizeof n->quaternion);
 memcpy(a->props.w+UG_P_SIZE,n->size,sizeof n->size);
 ug_player_start(&a->player,UG_SCRIPT_INITIAL,&a->props);
}
static void gps_hud_load(Hud *h,int mode) {
 GpsHud *g=&h->gps_signal;g->clock=NAN;
 g->dish=g->heading=g->message=-1;
 for(int k=0;k<3;k++)g->circle[k]=g->back[k]=-1;
 if(mode)return;
 char error[128];
 if(h->packs[0].data)ug_chunks_walk(h->packs[0].data,h->packs[0].len,gps_hud_package_chunk,g,error,sizeof error);
 if(h->packs[1].data)ug_chunks_walk(h->packs[1].data,h->packs[1].len,gps_hud_language_chunk,g,error,sizeof error);
 g->dish=node_key(h,0xeed72bceu,HA_KIND_IMAGE);
 g->heading=node_key(h,0x0fba78c2u,HA_KIND_TEXT);
 g->message=node_key(h,0x06012887u,HA_KIND_TEXT);
 g->circle[0]=node_key(h,0x697d2bcau,HA_KIND_GROUP);
 g->back[0]=node_key(h,0xe2848973u,HA_KIND_GROUP);
 for(size_t j=0;j<h->package.count;j++){
  HaNode *n=h->package.nodes+j;
  if(!n->valid||n->kind!=HA_KIND_IMAGE)continue;
  int k=n->name==0x4f649313u?1:n->name==0x4f649314u?2:0;
  if(k&&g->circle[0]>=0&&n->parent==g->circle[0])g->circle[k]=(int)j;
  if(k&&g->back[0]>=0&&n->parent==g->back[0])g->back[k]=(int)j;
 }
 gps_hud_bind(h,&g->status,g->message);
 for(int k=0;k<3;k++) {gps_hud_bind(h,&g->selector[k],g->circle[k]);gps_hud_bind(h,&g->decoration[k],g->back[k]);}
}
static void gps_hud_update(Hud *h,const HudState *s) {
 GpsHud *g=&h->gps_signal;double elapsed=s->clock_ms-g->clock;g->clock=s->clock_ms;
 float dt=isfinite(elapsed)&&elapsed>=0&&elapsed<=FLT_MAX?(float)elapsed:0;
 ug_player_update(&g->status.player,dt,&g->status.props);
 for(int k=0;k<3;k++){ug_player_update(&g->selector[k].player,dt,&g->selector[k].props);ug_player_update(&g->decoration[k].player,dt,&g->decoration[k].props);}
}
#endif
