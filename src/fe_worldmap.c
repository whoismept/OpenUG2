#include "fe_worldmap.h"
#include "gui_view.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <float.h>

static int valid_projection(const FeMapProjection *p) {
 return p && isfinite(p->origin_x) && isfinite(p->origin_y) && isfinite(p->extent) && p->extent>0 &&
  isfinite(p->cx)&&isfinite(p->cy)&&isfinite(p->a)&&isfinite(p->b)&&isfinite(p->c)&&isfinite(p->d)&&
  isfinite((double)p->a*p->d-(double)p->b*p->c) && fabs((double)p->a*p->d-(double)p->b*p->c)>1e-12;
}
int fwm_project(const FeMapProjection *p,double x,double y,float *ox,float *oy) {
 if(!valid_projection(p)||!ox||!oy||!isfinite(x)||!isfinite(y))return 0;
 double u=(x-p->origin_x)/p->extent-.5,v=(p->origin_y-y)/p->extent-.5;
 double xx=p->cx+p->a*u+p->c*v,yy=p->cy+p->b*u+p->d*v;
 if(!isfinite(xx)||!isfinite(yy)||fabs(xx)>FLT_MAX||fabs(yy)>FLT_MAX)return 0;
 *ox=(float)xx;*oy=(float)yy;return 1;
}
int fwm_unproject(const FeMapProjection *p,float x,float y,double *ox,double *oy) {
 if(!valid_projection(p)||!ox||!oy||!isfinite(x)||!isfinite(y))return 0;
 double det=(double)p->a*p->d-(double)p->b*p->c,dx=(double)x-p->cx,dy=(double)y-p->cy;
 double u=(p->d*dx-p->c*dy)/det+.5,v=(-p->b*dx+p->a*dy)/det+.5;
 double xx=p->origin_x+u*p->extent,yy=p->origin_y-v*p->extent;
 if(!isfinite(xx)||!isfinite(yy))return 0;
 *ox=xx;*oy=yy;return 1;
}
static int visible(const FeMapProjection *p,double x,double y) {
 double u=(x-p->origin_x)/p->extent,v=(p->origin_y-y)/p->extent;
 return valid_projection(p)&&isfinite(u)&&isfinite(v)&&u>=0&&u<=1&&v>=0&&v<=1;
}
void fwm_open(FeWorldMap *m,const FeMapIcon *in,int n,float x,float y,float heading) {
 if(!m)return;
 struct FeWorldMapView *view=m->view;FeMapProjection p=m->projection;
 double ox=m->origin_x,oy=m->origin_y,extent=m->extent; int legend=m->legend;
 memset(m,0,sizeof *m);m->legend=legend;m->view=view;m->projection=p;m->origin_x=ox;m->origin_y=oy;m->extent=extent;m->selected=-1;
 m->player_x=x;m->player_y=y;m->heading=heading;m->zoom=1;
 if(!in||n<0)n=0;
 if(n>FWM_MAX_ICONS)n=FWM_MAX_ICONS;
 double best=HUGE_VAL;
 for(int i=0;i<n && m->n<FWM_MAX_ICONS;i++) {
  FeMapIcon q=in[i];if(!isfinite(q.x)||!isfinite(q.y)||(q.kind!=FWM_ICON_EVENT&&q.kind!=FWM_ICON_SHOP))continue;
  int j=m->n++;m->icon[j]=q;double dx=(double)q.x-x,dy=(double)q.y-y,dist=dx*dx+dy*dy;
  if(m->selected<0||dist<best){m->selected=j;best=dist;}
 }
}
int fwm_hit(const FeWorldMap *m,float x,float y,float radius) {
 if(!m||!isfinite(x)||!isfinite(y)||!isfinite(radius)||radius<0)return -1;
 double wx,wy;if(!fwm_unproject(&m->projection,x,y,&wx,&wy)||!visible(&m->projection,wx,wy))return -1;
 int best=-1;double bd=(double)radius*radius;
 for(int i=0;i<m->n;i++){float xx,yy;if(!visible(&m->projection,m->icon[i].x,m->icon[i].y)||!fwm_project(&m->projection,m->icon[i].x,m->icon[i].y,&xx,&yy))continue;
  double dx=(double)xx-x,dy=(double)yy-y,d=dx*dx+dy*dy;if(d<=bd&&(best<0||d<bd)){best=i;bd=d;}}
 return best;
}
int fwm_select(FeWorldMap *m,int i){if(!m||i<0||i>=m->n)return 0;m->selected=i;return 1;}
int fwm_touch_select(FeWorldMap *m,float x,float y,float radius) {
 int hit=fwm_hit(m,x,y,radius);
 if(hit<0)return -1;
 int start=hit;
 if(m->selected>=0 && m->selected<m->n &&
    m->icon[m->selected].x==m->icon[hit].x && m->icon[m->selected].y==m->icon[hit].y)
  start=(m->selected+1)%m->n;
 for(int j=0;j<m->n;j++) {
  int i=(start+j)%m->n;
  if(m->icon[i].x==m->icon[hit].x && m->icon[i].y==m->icon[hit].y) {
   m->selected=i;return i;
  }
 }
 return -1;
}
int fwm_input(FeWorldMap *m,int in,FeMapDestination *out) {
 if(in==FWM_IN_BACK)return FWM_EV_LEAVE;
 if(!m)return FWM_EV_NONE;
 if(in==FWM_IN_NEXT || in==FWM_IN_PREVIOUS) {
  int step=in==FWM_IN_NEXT?1:-1;
  for(int j=1;j<=m->n;j++) {
   int base=m->selected>=0?m->selected:(step>0?-1:0);
   int i=(base+step*j+m->n)%m->n;
   if(visible(&m->projection,m->icon[i].x,m->icon[i].y)){m->selected=i;break;}
  }
  return FWM_EV_NONE;
 }
 if(in==FWM_IN_ACCEPT){if(m->selected<0||m->selected>=m->n||!out)return FWM_EV_NONE;FeMapIcon *q=&m->icon[m->selected];if(!visible(&m->projection,q->x,q->y))return FWM_EV_NONE;*out=(FeMapDestination){q->x,q->y,q->kind,q->id};return FWM_EV_CONFIRM;}
 if(in!=FWM_IN_LEFT&&in!=FWM_IN_RIGHT&&in!=5&&in!=6)return FWM_EV_NONE;
 if(m->selected<0||m->selected>=m->n)return FWM_EV_NONE;
 float sx,sy;if(!fwm_project(&m->projection,m->icon[m->selected].x,m->icon[m->selected].y,&sx,&sy))return FWM_EV_NONE;
 int best=-1;double bd=HUGE_VAL;
 for(int i=0;i<m->n;i++){float x,y;if(i==m->selected||!visible(&m->projection,m->icon[i].x,m->icon[i].y)||!fwm_project(&m->projection,m->icon[i].x,m->icon[i].y,&x,&y))continue;
  double dx=x-sx,dy=y-sy,forward=in==FWM_IN_LEFT?-dx:in==FWM_IN_RIGHT?dx:in==5?-dy:dy;
  if(forward<=0)continue;
  double d=dx*dx+dy*dy, perpendicular=(in==FWM_IN_LEFT||in==FWM_IN_RIGHT)?dy:dx;
  double score=d*(1+4*perpendicular*perpendicular/(forward*forward));
  if(score<bd){best=i;bd=score;}}
 if(best>=0)m->selected=best;
 return FWM_EV_NONE;
}

struct FeWorldMapView { int map_attempted,map,mini,highlight,car,mini_node,highlight_node; };
typedef struct MapRead { int count,bad; double x,y,extent; } MapRead;
static uint32_t rd32(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static float rdf(const unsigned char *p){uint32_t v=rd32(p);float f;memcpy(&f,&v,4);return f;}
static int metadata(void *u,const UgChunkRef *c){
 MapRead *r=u;if(c->id!=0x34201u)return 0;if(c->size%296){r->bad=1;return 1;}
 for(size_t i=0;i<c->size;i+=296){const unsigned char *p=c->payload+i;if(rd32(p+140)==4000){r->count++;r->x=rdf(p+172);r->y=rdf(p+176);r->extent=rdf(p+180);}}
 return 1;
}
/* Authored object name hashes in UI_InGame_WorldMap.fng. */
#define WM_MAP 0x90fe80f3u      /* Track4000_map.tga */
#define WM_ICON 0x2c225880u     /* Minimap_Icon_Circuit.tga */
#define WM_SELECTOR 0x4f649313u /* Minimap_GPS_Selector.tga */
static int find_name(GvScreen *s,uint32_t h){
 int found=-1;
 for(int i=0;i<s->scene.n;i++)if(s->scene.nodes[i].obj->name_hash==h){if(found>=0)return -1;found=i;}
 return found;
}
static int fail(FeWorldMap *m,GvScreen *s,const char *msg){snprintf(m->status,sizeof m->status,"%s",msg);if(s)snprintf(s->status,sizeof s->status,"%s",msg);return 0;}
/* Map art is small; reject damaged dimensions before the shared lazy decoder. */
static int map_texture(UgAssets *a,uint32_t key) {
 int at=ug_texlib_find(&a->tex,key);if(at<0)return 0;
 const UgTexture *t=&a->tex.t[at];
 if(t->w<=0 || t->h<=0 || t->w>4096 || t->h>4096 ||
    (size_t)t->w>SIZE_MAX/4/(size_t)t->h)return 0;
 return ug_texlib_pixels(&a->tex,at)?at+1:0;
}
int fwm_bind(FeWorldMap *m,GvScreen *s,UgAssets *a){
 if(!m||!s||!a)return 0;
 if(!isfinite(m->player_x)||!isfinite(m->player_y)||!isfinite(m->heading))return fail(m,s,"world map player pose invalid");
 if(!m->view){m->view=calloc(1,sizeof *m->view);if(!m->view)return fail(m,s,"world map allocation failed");}
 /* Use the driving package from the already loaded in-game assets. */
 if(!gv_screen_load(s,a,"UI_InGame_WorldMap.fng")){snprintf(m->status,sizeof m->status,"%s",s->status);return 0;}
 const UgAssetPackage *pkg=ug_assets_package(a,"UI_InGame_WorldMap.fng");
 if(!pkg || pkg->source<0 || pkg->source>=a->nfiles)return fail(m,s,"world map bundle unavailable");
 const UgBuf *data=&a->files[pkg->source];char err[160];MapRead r={0};
 int ok=ug_chunks_walk(data->data,data->len,metadata,&r,err,sizeof err);
 if(!ok||r.bad||r.count!=1||!isfinite(r.x)||!isfinite(r.y)||!isfinite(r.extent)||r.extent<=0)return fail(m,s,"world map TrackInfo 4000 invalid or ambiguous");
 m->origin_x=r.x;m->origin_y=r.y;m->extent=r.extent;
 struct FeWorldMapView *v=m->view;
 v->map=map_texture(a,ug_hash_upper("TRACKMAP4000"));
 if(!v->map && !v->map_attempted){
  v->map_attempted=1;ug_assets_add_textures(a,"TRACKS/TRACKMAP4000.BIN");
  v->map=map_texture(a,ug_hash_upper("TRACKMAP4000"));
 }
 v->car=map_texture(a,ug_texture_key("Minimap_Icon_Car.tga"));
 if(!v->map||!v->car) {
  char message[180];snprintf(message,sizeof message,"world map retail texture unavailable (map=%d mini=%d highlight=%d player=%d)",v->map,v->mini,v->highlight,v->car);
  return fail(m,s,message);
 }
 UgTexture *map=&a->tex.t[v->map-1];if(map->fmt==UG_PF_DXT3){int zero=1;size_t count=(size_t)map->w*map->h;for(size_t i=0;i<count;i++)if(map->rgba[4*i+3]){zero=0;break;}if(zero)for(size_t i=0;i<count;i++)map->rgba[4*i+3]=255;}
 int node=find_name(s,WM_MAP);if(node<0)return fail(m,s,"world map node missing");s->scene.nodes[node].tex_override=v->map;
 v->mini_node=find_name(s,WM_ICON);v->highlight_node=find_name(s,WM_SELECTOR);
 if(v->mini_node<0||v->highlight_node<0)return fail(m,s,"world map icon templates missing or ambiguous");
 int templates[]={v->mini_node,v->highlight_node};
 for(int i=0;i<2;i++){
  const UgFngObject *o=s->scene.nodes[templates[i]].obj;
  if(o->type!=UG_OBJ_IMAGE || !isfinite(o->size[0]) || !isfinite(o->size[1]) ||
     o->size[0]<=0 || o->size[1]<=0)return fail(m,s,"world map icon geometry invalid");
 }
 /* The in-game package draws InGameCommon minimap art (selector, car, icons). */
 int sel=map_texture(a,ug_texture_key("Minimap_GPS_Selector.tga")),icon=map_texture(a,ug_texture_key("Minimap_Icon_Circuit.tga"));
 if(!sel||!icon)return fail(m,s,"world map InGameCommon minimap art unavailable");
 v->mini=icon;v->highlight=sel;
 for(int i=0;i<s->scene.n;i++){UgNode *q=&s->scene.nodes[i];if(q->tex)continue;
  if(q->obj->name_hash==0x4f649313u||q->obj->name_hash==0x4f649314u)q->tex_override=sel;
  else if(q->obj->name_hash==0x7e34c30fu||q->obj->name_hash==0x83f0594bu)q->tex_override=v->car;}
 for(int i=0;i<m->n;i++)if(m->icon[i].texture_key && !map_texture(a,m->icon[i].texture_key))
  return fail(m,s,"world map category texture unavailable");
 m->status[0]=0;return fwm_sync(m,s);
}
/* Bind each present category to one authored row, in first-occurrence order. */
static uint32_t category_template(uint32_t label){
 static const struct {const char *key;uint32_t tmpl;} t[]={
  {"QR_CIRCUIT",0x2c225881u},{"QR_SPRINT",0xf7ec30aeu},{"QR_DRAG",0x6e8333acu},{"QR_DRIFT",0xe24c8387u},
  {"QR_STREET_CROSS",0x19ef4e85u},{"QR_URL",0x79498f01u},{"MINIMAP_CARLOT",0x62451571u},{"MINIMAP_GARAGE",0x409c6eecu},
  {"MINIMAP_BODY",0x84c55e10u},{"MINIMAP_GRAPHICS",0xc11804c2u},{"MINIMAP_PERFORMANCE",0xb65634b8u}};
 for(unsigned i=0;i<sizeof t/sizeof t[0];i++)if(ug_hash_upper(t[i].key)==label)return t[i].tmpl;
 return label==0xa4e5ee6cu?0xa71e35f7u:0;
}
/* The page's own symbol of a category: the legend row and the map markers share its picture and colour. */
static int category_symbol(GvScreen *s,uint32_t label,UgColor *color){
 uint32_t hash=label?category_template(label):0;int i=hash?find_name(s,hash):-1;
 if(i<0||s->scene.nodes[i].tex<=0)return 0;
 *color=s->scene.nodes[i].obj->color;return s->scene.nodes[i].tex;
}
static int rows(FeWorldMap *m,GvScreen *s){
 char name[24];uint32_t seen[14];int nrow=0;
 for(int r=1;r<=14;r++)for(int c=0;c<4;c++){
  snprintf(name,sizeof name,"DATA_%c_%d","ABCD"[c],r);int i=find_name(s,ug_hash_upper(name));
  if(i>=0){s->scene.nodes[i].app_hidden=1;s->scene.nodes[i].text_override=NULL;}
 }
 uint32_t on=ug_hash_upper("Button_Highlight"),off=ug_hash_upper("Button_UnHighlight");
 for(int i=0;i<s->scene.n;i++){UgNode *q=&s->scene.nodes[i];int has=0;
  for(int k=0;k<q->obj->nscripts;k++)if(q->obj->scripts[k].id==on||q->obj->scripts[k].id==off)has=1;
  if(!has)continue;
  int top=i;while(s->scene.nodes[top].parent>=0)top=s->scene.nodes[top].parent;
  const UgFngObject *g=s->scene.nodes[top].obj;
  uint32_t target=g->type==UG_OBJ_GROUP&&g->pos[0]==-224.f&&g->pos[1]==-113.f?on:off;
  if(!q->pl.cur||q->pl.cur->id!=target)ug_scene_start_script(&s->scene,i,target);
 }
 int tick=gv_texture(s->assets,0x62bc0dfcu);
 for(int k=0;s->assets && k<m->n&&nrow<14;k++){uint32_t key=m->icon[k].label_key;int dup=0;
  for(int j=0;j<nrow;j++)if(seen[j]==key)dup=1;
  if(dup||!key)continue;
  const char *label=ug_strtab_get(&s->assets->strings,key);UgColor c0;int tex=category_symbol(s,key,&c0);
  if(!label||!*label||!tex)continue;
  int row=nrow+1;
  snprintf(name,sizeof name,"DATA_C_%d",row);int t=find_name(s,ug_hash_upper(name));
  snprintf(name,sizeof name,"DATA_B_%d",row);int b=find_name(s,ug_hash_upper(name));
  snprintf(name,sizeof name,"DATA_A_%d",row);int a=find_name(s,ug_hash_upper(name));
  if(t<0||b<0)continue;
  seen[nrow++]=key;
  s->scene.nodes[t].app_hidden=0;s->scene.nodes[t].text_override=label;
  UgNode *q=&s->scene.nodes[b];q->app_hidden=0;q->tex_override=tex;
  float c[4]={c0.r,c0.g,c0.b,c0.a};ug_scene_app_write(&s->scene,b,UG_P_COLOR,4,c);
  if(a>=0&&tick>0){s->scene.nodes[a].app_hidden=0;s->scene.nodes[a].tex_override=tick;}
 }
 return nrow;
}
int fwm_sync(FeWorldMap *m,GvScreen *s){
 if(!m||!m->view||!s||!s->loaded)return 0;
 int index=find_name(s,WM_MAP);if(index<0)return fail(m,s,"world map node missing");
 UgNode *n=&s->scene.nodes[index];
 if(n->obj->type!=UG_OBJ_IMAGE)return fail(m,s,"world map image missing");
 float w=n->props.w[UG_P_SIZE],h=n->props.w[UG_P_SIZE+1];
 m->projection.origin_x=m->origin_x;m->projection.origin_y=m->origin_y;m->projection.extent=m->extent;
 m->projection.cx=n->we;m->projection.cy=n->wf;m->projection.a=n->wa*w;m->projection.b=n->wb*w;m->projection.c=n->wc*h;m->projection.d=n->wd*h;
 if(!valid_projection(&m->projection))return fail(m,s,"world map node transform invalid");
 /* Authored template pools sit below the 480-line frame (y >= 270); the code-driven
  * "Event Handler" marker is never shown. */
 uint32_t row_highlight=ug_hash_upper("Highlight");
 for(int i=0;i<s->scene.n;i++){UgNode *q=&s->scene.nodes[i];
  if((q->parent<0&&q->obj->pos[1]>=270.f)||q->obj->name_hash==0x47ff4e7cu)q->app_hidden=1;
  /* Both authored selector images are replaced by the clipped selection marker. */
  if(q->obj->name_hash==WM_SELECTOR || q->obj->name_hash==WM_SELECTOR+1u ||
     (m->view->highlight>0 && (q->tex==m->view->highlight || q->tex_override==m->view->highlight)))q->app_hidden=1;
 }
 if(m->legend){
 int nrow=rows(m,s);
 for(int i=0;i<s->scene.n;i++){UgNode *q=&s->scene.nodes[i];
  if(q->obj->type!=UG_OBJ_GROUP)continue;
  for(int j=0;j<q->obj->nscripts;j++)if(q->obj->scripts[j].id==row_highlight){
   int row=(int)lroundf((q->obj->pos[1]+113.f)/22.f)+1;
   q->app_hidden=q->parent>=0 || (q->obj->pos[0]!=-224.f && q->obj->pos[0]!=-253.f) ||
    row<1 || row>nrow || fabsf(q->obj->pos[1]-(-113.f+22.f*(row-1)))>2.f;
   if(!q->app_hidden){uint32_t target=row==1?row_highlight:ug_hash_upper("Init");
    if(!q->pl.cur||q->pl.cur->id!=target)ug_scene_start_script(&s->scene,i,target);}
  }
 }
 } else {
 for(int i=0;i<s->scene.n;i++){UgNode *q=&s->scene.nodes[i];
  if(q->obj->type==UG_OBJ_GROUP)for(int j=0;j<q->obj->nscripts;j++)
   if(q->obj->scripts[j].id==row_highlight)q->app_hidden=1;
 }
 for(int r=1;r<=14;r++)for(int col=0;col<4;col++) {
  char name[24];snprintf(name,sizeof name,"DATA_%c_%d","ABCD"[col],r);
  gv_set_hidden(s,ug_hash_upper(name),1);
 }
 }
 s->scene.nodes[m->view->mini_node].app_hidden=1;
 s->scene.nodes[m->view->highlight_node].app_hidden=1;
 if(!(m->zoom>=1))m->zoom=1;
 double size=m->projection.extent;
 m->projection.origin_x+=m->pan_u*size;m->projection.origin_y-=m->pan_v*size;
 m->projection.extent=size/m->zoom;
 float uv[4]={m->pan_u,m->pan_v,m->pan_u+1/m->zoom,m->pan_v+1/m->zoom};
 ug_scene_app_write(&s->scene,index,UG_P_UV0,4,uv);
 ug_scene_relayout(&s->scene);
 return 1;
}
/* Clip icon triangles to the map frame, interpolating texture coordinates. */
static double clip_axis(const FeMapProjection *p, const UgVertex *v, int axis) {
 double det=(double)p->a*p->d-(double)p->b*p->c;
 double x=(double)v->x-p->cx,y=(double)v->y-p->cy;
 return axis ? (-p->b*x+p->a*y)/det : (p->d*x-p->c*y)/det;
}
static int clip_images(UgCanvas *cv,int first,const FeMapProjection *p) {
 if(cv->n==first)return ug_cv_visual_status(cv)==UG_VIS_OK;
 UgVertex result[64]; int written=0;
 for(int at=first;at+2<cv->n;at+=3) {
  UgVertex poly[12],next[12]; int count=3;
  memcpy(poly,cv->v+at,3*sizeof poly[0]);
  for(int i=0;i<3;i++)if(!isfinite(poly[i].x)||!isfinite(poly[i].y))return 0;
  for(int edge=0;edge<4 && count;edge++) {
   int n=0,axis=edge/2; double bound=(edge&1)?.5:-.5;
   for(int i=0;i<count;i++) {
    UgVertex a=poly[i],b=poly[(i+1)%count];
    double av=clip_axis(p,&a,axis),bv=clip_axis(p,&b,axis);
    int ai=(edge&1)?av<=bound:av>=bound,bi=(edge&1)?bv<=bound:bv>=bound;
    if(ai)next[n++]=a;
    if(ai!=bi) {
     float t=(float)((bound-av)/(bv-av)); UgVertex v=a;
     v.x=(float)(a.x+t*((double)b.x-a.x));v.y=(float)(a.y+t*((double)b.y-a.y));
     v.lx=a.lx+t*(b.lx-a.lx);v.ly=a.ly+t*(b.ly-a.ly);
     next[n++]=v;
    }
   }
   count=n;memcpy(poly,next,(size_t)n*sizeof poly[0]);
  }
  for(int i=1;i+1<count;i++) {
   if(written+3>(int)(sizeof result/sizeof result[0]))return 0;
   result[written++]=poly[0];result[written++]=poly[i];result[written++]=poly[i+1];
  }
 }
 if(first+written>cv->cap) {
  int cap=first+written; UgVertex *grown=realloc(cv->v,(size_t)cap*sizeof *grown);
  if(!grown)return 0;
  cv->v=grown;cv->cap=cap;
 }
 memcpy(cv->v+first,result,(size_t)written*sizeof result[0]);cv->n=first+written;
 return 1;
}
int fwm_draw(FeWorldMap *m,GvScreen *s,UgCanvas *cv){
 if(!m||!m->view||!s||!cv||m->status[0]||!valid_projection(&m->projection))return 0;
 struct FeWorldMapView *v=m->view;
 const UgFngObject *mini=s->scene.nodes[v->mini_node].obj;
 const UgFngObject *highlight=s->scene.nodes[v->highlight_node].obj;
 for(int i=0;i<m->n;i++){FeMapIcon *q=&m->icon[i];float x,y;if(!visible(&m->projection,q->x,q->y)||!fwm_project(&m->projection,q->x,q->y,&x,&y))continue;
  UgColor color=UG_RGBA(q->rgb[0],q->rgb[1],q->rgb[2],mini->color.a);
  int tex=m->legend?category_symbol(s,q->label_key,&color):0;
  if(!tex)tex=q->texture_key?gv_texture(s->assets,q->texture_key):v->mini;
  if(!tex)return fail(m,s,"world map category texture unavailable");
  int first=cv->n;
  if(i==m->selected)ug_cv_image_rect(cv,UG_RECT_C(x,y,highlight->size[0],highlight->size[1]),v->highlight,highlight->color);
  ug_cv_image_rect(cv,UG_RECT_C(x,y,mini->size[0],mini->size[1]),tex,color);
  if(!clip_images(cv,first,&m->projection))return fail(m,s,"world map icon clipping allocation failed");
 }
 float x,y;if(isfinite(m->heading)&&visible(&m->projection,m->player_x,m->player_y)&&fwm_project(&m->projection,m->player_x,m->player_y,&x,&y)){
  float dx=m->projection.a*cosf(m->heading)-m->projection.c*sinf(m->heading);
  float dy=m->projection.b*cosf(m->heading)-m->projection.d*sinf(m->heading);
  int first=cv->n;
  ug_cv_push(cv);ug_cv_translate(cv,x,y);ug_cv_rotate(cv,atan2f(dx,-dy));ug_cv_image_rect(cv,UG_RECT_C(0,0,16,16),v->car,UG_RGBA(48,207,48,255));ug_cv_pop(cv);
  if(!clip_images(cv,first,&m->projection))return fail(m,s,"world map player clipping allocation failed");
 }
 return ug_cv_visual_status(cv)==UG_VIS_OK;
}
void fwm_destroy(FeWorldMap *m){if(m){free(m->view);m->view=NULL;}}

/* Keep the camera window inside the full texture. */
void fwm_camera(FeWorldMap *m,float dx,float dy,float factor) {
 if(!m||!isfinite(dx)||!isfinite(dy)||!isfinite(factor)||factor<=0)return;
 float old=m->zoom>=1?m->zoom:1;
 m->zoom=fminf(8,fmaxf(1,old*factor));
 float shift=(1/old-1/m->zoom)*.5f;
 float limit=1-1/m->zoom;
 m->pan_u=fminf(limit,fmaxf(0,m->pan_u+dx/old+shift));
 m->pan_v=fminf(limit,fmaxf(0,m->pan_v+dy/old+shift));
}
