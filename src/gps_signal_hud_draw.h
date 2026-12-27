/* Drawing functions are local to the native HUD so they use its package,
 * projection, fonts and viewport without storing pointers to player state. */
#ifndef GPS_SIGNAL_HUD_DRAW_H
#define GPS_SIGNAL_HUD_DRAW_H
static void gps_hud_props(HaNode *n,const UgProps *p) {
 memcpy(n->position,p->w+UG_P_POS,sizeof n->position);
 memcpy(n->quaternion,p->w+UG_P_ROT,sizeof n->quaternion);
 memcpy(n->size,p->w+UG_P_SIZE,sizeof n->size);
 for(int k=0;k<4;k++)n->color[k]=ug_clamp8(p->w[UG_P_COLOR+k]);
}
static int gps_hud_visible(const Hud *h,const HudState *s) {
 return h->gps_signal.package.name && !s->racing && !s->nav_active &&
  s->gps_destination_active && s->gps_satellite_state>=0 && s->gps_satellite_state<=2;
}
static void gps_hud_image(Hud *h,int i,int w,int height) {
 if(i<0)return;
 HaNode *n=h->package.nodes+i;
 float rect[]={-n->size[0]/2,-n->size[1]/2,n->size[0]/2,n->size[1]/2};
 quad(h,i,rect,n->uv,node_texture(h,i),0,w,height,0,0,NULL,0);
}
static void gps_hud_draw_dish(Hud *h,const HudState *s,int w,int height) {
 GpsHud *g=&h->gps_signal;if(!gps_hud_visible(h,s))return;
 h->tint_on=0;h->clip[3]=0;
 if(g->back[0]>=0) {
  HaNode *root=h->package.nodes+g->back[0], saved=*root;
  gps_hud_props(root,&g->decoration[0].props);
  for(int k=1;k<3;k++)if(g->back[k]>=0) {
   HaNode *n=h->package.nodes+g->back[k],old=*n;
   gps_hud_props(n,&g->decoration[k].props);gps_hud_image(h,g->back[k],w,height);*n=old;
  }
  *root=saved;
 }
 gps_hud_image(h,g->dish,w,height);
}
static void gps_hud_lines(Hud *h,int i,const char *s,int w,int height) {
 if(i<0||!s)return;
 HaNode *n=h->package.nodes+i;Font *font=font_for(h,n);if(!font)return;
 float saved=n->position[1];char line[1024];
 if(n->justification&8u){ /* bottom: the authored anchor is below the last line */
  int rows=1;for(const char *q=s;*q;q++)rows+=*q=='^'||*q=='\n';
  n->position[1]-=(float)rows*(float)font->metrics.line*n->size[1];
 }
 while(*s){size_t len=0;while(s[len]&&s[len]!='^'&&s[len]!='\n'&&len+1<sizeof line)len++;
  memcpy(line,s,len);line[len]=0;text(h,i,line,w,height);s+=len;
  if(*s=='^'||*s=='\n')s++;
  n->position[1]+=(float)font->metrics.line*n->size[1];
 }
 n->position[1]=saved;
}
static void gps_hud_draw_text(Hud *h,const HudState *s,int w,int height) {
 GpsHud *g=&h->gps_signal;if(!gps_hud_visible(h,s))return;
 h->tint_on=0;h->clip[3]=0;
 gps_hud_lines(h,g->heading,ug_strtab_get(&g->language,0x96d596bcu),w,height);
 uint32_t key=s->gps_satellite_state==1?0x155409e8u:s->gps_satellite_state==2?0x31139b65u:0;
 if(key&&g->message>=0){HaNode *n=h->package.nodes+g->message,saved=*n;
  gps_hud_props(n,&g->status.props);
  gps_hud_lines(h,g->message,ug_strtab_get(&g->language,key),w,height);*n=saved;
 }
}
static void gps_hud_draw_circle(Hud *h,const HudState *s) {
 GpsHud *g=&h->gps_signal;
 if(!g->package.name||s->racing||!s->gps_destination_active||g->circle[0]<0)return;
 double point[2];if(!hud_race_map_point(&h->pick_frame,s->nav_target_x,s->nav_target_y,point))return;
 /* Use the existing map overlay margin for destinations beyond the mask. */
 double dx=point[0]-h->pick_frame.center[0],dy=point[1]-h->pick_frame.center[1];
 double xradius=hypot(h->pick_frame.basis[0],h->pick_frame.basis[1])*h->pick_frame.size[0];
 double yradius=hypot(h->pick_frame.basis[2],h->pick_frame.basis[3])*h->pick_frame.size[1];
 double distance=hypot(dx,dy),radius=.82*.5*fmin(xradius,yradius);
 if(distance>radius&&distance>0){point[0]=h->pick_frame.center[0]+dx*radius/distance;point[1]=h->pick_frame.center[1]+dy*radius/distance;}
 int w=h->pick_frame.width,height=h->pick_frame.height;double scale=fmin(w/640.0,height/480.0);
 if(scale<=0)return;
 HaNode *root=h->package.nodes+g->circle[0],saved=*root;
 gps_hud_props(root,&g->selector[0].props);
 float zero[3]={0},origin[3];ha_point(&h->package,(size_t)g->circle[0],zero,origin,0);
 root->position[0]+=(float)(point[0]-origin[0]-fit_shift(h,g->circle[0],w,height));
 root->position[1]+=(float)(point[1]-origin[1]);
 h->tint_on=0;h->clip[3]=0;
 for(int k=1;k<3;k++)if(g->circle[k]>=0){HaNode *n=h->package.nodes+g->circle[k],old=*n;
  gps_hud_props(n,&g->selector[k].props);gps_hud_image(h,g->circle[k],w,height);*n=old;}
 *root=saved;
}
#endif
