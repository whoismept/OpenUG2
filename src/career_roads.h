#ifndef OPENUG2_CAREER_ROADS_H
#define OPENUG2_CAREER_ROADS_H
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "asset_chunks.h"

/* Project policy: use the named group's authored XY lines for road choices.
 * This belongs to the city, so resident streaming cannot open a closed road. */
#define CAREER_ROAD_MAX 128
typedef struct { float xy[4]; unsigned stages; } CareerRoadLine;
typedef struct {
    CareerRoadLine lines[CAREER_ROAD_MAX];
    int count, selection;
} CareerRoads;

static inline unsigned career_road_hash(const char *s) {
    unsigned h=0xffffffffu;
    for(;*s;s++)h=h*33u+(unsigned char)*s;
    return h;
}

/* PathsFreeRoam line records: XY endpoints and up to four group hashes.
 * Ignore the active byte: the caller selects the career group explicitly. */
static int career_roads_chunk(const unsigned char *data,uint32_t tag,
                              long beg,long end,void *context) {
    CareerRoads *roads=context;
    if(tag!=0x3414du)return (tag&0x80000000u)!=0;
    unsigned names[5];
    for(int s=0;s<5;s++) {
        char name[32];snprintf(name,sizeof name,"BARRIERS_CAREER%d",s);
        names[s]=career_road_hash(name);
    }
    for(long p=beg+(end-beg)%36;p+36<=end;p+=36) {
        const unsigned char *r=data+p;
        if(r[17]>4)continue;
        CareerRoadLine line={0};
        for(unsigned k=0;k<r[17];k++)for(int s=0;s<5;s++)
            if(asset_chunk_u32(r+20+4*k)==names[s])line.stages|=1u<<s;
        if(!line.stages)continue;
        int valid=1;
        for(int k=0;k<4;k++) {
            uint32_t bits=asset_chunk_u32(r+4*k);
            memcpy(line.xy+k,&bits,4);valid&=isfinite(line.xy[k]);
        }
        if(valid && roads->count<CAREER_ROAD_MAX)roads->lines[roads->count++]=line;
    }
    return 0;
}

/* Append a file atomically; malformed framing or overflow keeps prior files. */
static inline int career_roads_read(CareerRoads *roads,const unsigned char *data,long len) {
    CareerRoads next=*roads;
    if(!asset_chunks_walk(data,0,len,career_roads_chunk,&next))return 0;
    /* A full table may be truncated: decline this optional file conservatively. */
    if(next.count>=CAREER_ROAD_MAX)return 0;
    *roads=next;return 1;
}

static inline int career_roads_select(CareerRoads *roads,int selection) {
    if(!roads->count || selection>-2 || selection<-6)selection=-1;
    if(roads->selection==selection)return 0;
    roads->selection=selection;return 1;
}

static inline int career_roads_cross(const CareerRoads *roads,const float a[2],const float b[2]) {
    if(!roads || roads->selection>-2 || roads->selection<-6)return 0;
    unsigned stage=1u<<(-2-roads->selection);
    double dx=(double)b[0]-a[0],dy=(double)b[1]-a[1];
    for(int i=0;i<roads->count;i++) {
        const CareerRoadLine *line=roads->lines+i;
        if(!(line->stages&stage))continue;
        const float *c=line->xy;
        double ex=(double)c[2]-c[0],ey=(double)c[3]-c[1];
        double qx=(double)c[0]-a[0],qy=(double)c[1]-a[1];
        double det=dx*ey-dy*ex;
        if(fabs(det)<1e-10) {
            /* Collinear contact, including a node exactly on a barrier. */
            if(fabs(qx*dy-qy*dx)>1e-10 || (dx==0 && dy==0))continue;
            double lo=dx!=0?qx/dx:qy/dy;
            double hi=dx!=0?(qx+ex)/dx:(qy+ey)/dy;
            if(fmin(lo,hi)<=1 && fmax(lo,hi)>=0)return 1;
        } else {
            double t=(qx*ey-qy*ex)/det,u=(qx*dy-qy*dx)/det;
            if(t>=0 && t<=1 && u>=0 && u<=1)return 1;
        }
    }
    return 0;
}
#endif
