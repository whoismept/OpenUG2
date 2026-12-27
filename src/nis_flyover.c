#include "nis_flyover.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

static uint32_t rd32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static float rdf(const unsigned char *p) {
    uint32_t v=rd32(p); float f; memcpy(&f,&v,4); return f;
}
static uint32_t name_hash(const char *name) {
    const unsigned char *p=(const unsigned char *)name; uint32_t h=~0u;
    while(*p) h=h*33u+*p++;
    return h;
}
static int parse_group(NisFlyoverTrack *t,const unsigned char *p,size_t n,uint32_t hash,int track) {
    char name[8]={0};
    if(track<0 || track>9) return 0;
    memcpy(name,"Track 0",7); name[6]=(char)('0'+track);
    if(n<8 || rd32(p)!=hash) return 0;
    uint32_t count=rd32(p+4); size_t off=8;
    if(count>128) return 0;
    for(uint32_t j=0;j<count;j++) {
        if(n-off<32) return 0;
        int keys=p[off+16];
        if(keys<1 || keys>NIS_FLYOVER_MAX_KEYS || (size_t)keys>(n-off-32)/136) return 0;
        if(!memcmp(p+off+18,name,8)) {
            for(int i=0;i<keys;i++) {
                const unsigned char *q=p+off+32+(size_t)i*136;
                NisFlyoverKey *k=&t->keys[i];
                k->eye_curve=q[2]; k->look_curve=q[3]; k->eye_space=q[4]; k->look_space=q[5];
                k->time=rdf(q+12); k->tangent[0]=rdf(q+16); k->tangent[1]=rdf(q+20);
                for(int a=0;a<2;a++) for(int c=0;c<3;c++) {
                    k->eye[a][c]=rdf(q+24+a*12+c*4);
                    k->look[a][c]=rdf(q+48+a*12+c*4);
                }
                k->lens[0]=rdf(q+72); k->lens[1]=rdf(q+76);
                if(!isfinite(k->time) || k->time<0 || k->time>1 ||
                   (i && k->time<=t->keys[i-1].time) || k->eye_space!=k->look_space ||
                   (k->eye_space!=1 && k->eye_space!=3) || k->eye_space!=t->keys[0].eye_space ||
                   !isfinite(k->tangent[0]) || !isfinite(k->tangent[1]) ||
                   fabsf(k->tangent[0])>10000 || fabsf(k->tangent[1])>10000) return 0;
                for(int a=0;a<2;a++) {
                    if(!isfinite(k->lens[a]) || k->lens[a]<0.01f || k->lens[a]>1000000) return 0;
                    for(int c=0;c<3;c++) if(!isfinite(k->eye[a][c]) || !isfinite(k->look[a][c]) ||
                        fabsf(k->eye[a][c])>1000000 || fabsf(k->look[a][c])>1000000) return 0;
                }
            }
            t->count=keys; t->local=t->keys[0].eye_space==3; return 1;
        }
        off+=32+(size_t)keys*136;
    }
    return 0;
}
/* Follow only chunk containers, never arbitrary payloads. */
static int find_track(NisFlyoverTrack *t,const unsigned char *p,size_t n,int depth,uint32_t hash,int track) {
    if(depth>32) return 0;
    for(size_t at=0;at<n;) {
        if(n-at<8) return 0;
        uint32_t tag=rd32(p+at),size=rd32(p+at+4); at+=8;
        if(size>n-at) return 0;
        if(tag==0x0003b210 && parse_group(t,p+at,size,hash,track)) return 1;
        if((tag&0x80000000u) && find_track(t,p+at,size,depth+1,hash,track)) return 1;
        at+=size;
    }
    return 0;
}
static unsigned scene_frames(const unsigned char *p,size_t n,int depth,uint32_t hash) {
    if(depth>32) return 0;
    for(size_t at=0;at<n;) {
        if(n-at<8) return 0;
        uint32_t tag=rd32(p+at),size=rd32(p+at+4); at+=8;
        if(size>n-at) return 0;
        if(tag==0x00037030 && size>=0x34 && rd32(p+at)==hash) {
            uint32_t frames=rd32(p+at+0x30); return frames>0 && frames<18000?frames:0;
        }
        if(tag&0x80000000u) { unsigned f=scene_frames(p+at,size,depth+1,hash); if(f)return f; }
        at+=size;
    }
    return 0;
}
int nis_scene_camera_load_track(NisFlyoverTrack *t,const char *name,const unsigned char *camera,size_t camera_size,
                                const unsigned char *scene,size_t scene_size,int track) {
    NisFlyoverTrack tmp={0}; unsigned frames; uint32_t hash;
    if(!t) return 0;
    memset(t,0,sizeof *t);
    if(!name || !camera || !scene) return 0;
    hash=name_hash(name);
    if(!(frames=scene_frames(scene,scene_size,0,hash)) || !find_track(&tmp,camera,camera_size,0,hash,track)) return 0;
    /* Scene length is frames / 30; the simulation advances at 60 Hz. */
    tmp.ticks=(int)frames*2;
    *t=tmp; return 1;
}
static float lerp(float a,float b,float t) { return a+(b-a)*t; }
static float hermite(float a,float b,float ma,float mb,float t) {
    float t2=t*t,t3=t2*t;
    return (2*t3-3*t2+1)*a+(t3-2*t2+t)*ma+(-2*t3+3*t2)*b+(t3-t2)*mb;
}
static void sample_curve(const NisFlyoverKey *key,float u,int look,float out[3]) {
    const float *p=look?key->look[0]:key->eye[0];
    const float *q=look?key->look[1]:key->eye[1];
    int curve=look?key->look_curve:key->eye_curve;
    for(int c=0;c<3;c++) {
        float chord=q[c]-p[c];
        out[c]=curve?hermite(p[c],q[c],chord*key->tangent[0],chord*key->tangent[1],u):lerp(p[c],q[c],u);
    }
}
static void sample_track(const NisFlyoverTrack *t,float tick,const NisFlyoverPose *end,NisFlyoverPose *out) {
    if(!t || t->count<1 || t->ticks<=0) {*out=*end;return;}
    float x=tick/t->ticks; if(x<0)x=0; if(x>1)x=1;
    int i=0; while(i+1<t->count && x>=t->keys[i+1].time)i++;
    const NisFlyoverKey *a=&t->keys[i];
    float finish=i+1<t->count?t->keys[i+1].time:1.0f;
    float u=finish>a->time?(x-a->time)/(finish-a->time):1.0f;
    if(u<0)u=0;
    if(u>1)u=1;
    sample_curve(a,u,0,out->eye); sample_curve(a,u,1,out->look);
    out->fov=2*atanf(15.96f/lerp(a->lens[0],a->lens[1],u));
    float distance=0;
    for(int c=0;c<3;c++) {
        float d=out->look[c]-out->eye[c]; distance+=d*d;
    }
    if(!isfinite(distance) || distance<0.000001f) *out=*end;
}
static void to_world(const NisAnchor *a,const float in[3],float out[3]) {
    float c=cosf(a->yaw),s=sinf(a->yaw);
    out[0]=a->pos[0]+c*in[0]-s*in[1]; out[1]=a->pos[1]+s*in[0]+c*in[1]; out[2]=a->pos[2]+in[2];
}
void nis_scene_camera_sample(const NisFlyoverTrack *t,float tick,const NisAnchor *anchor,NisFlyoverPose *out) {
    NisFlyoverPose end={{0,0,0},{0,1,0},0.9f};
    sample_track(t,tick,&end,out);
    if(t && t->local && anchor) {
        float e[3],l[3]; to_world(anchor,out->eye,e); to_world(anchor,out->look,l);
        memcpy(out->eye,e,sizeof e); memcpy(out->look,l,sizeof l);
    }
}
