#include "gps_retail.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned u16(const unsigned char *p) { return p[0] | (unsigned)p[1]<<8; }
static uint32_t u32(const unsigned char *p) { return u16(p) | (uint32_t)u16(p+2)<<16; }
void gps_retail_free(GpsRetailNetwork *n) {
    if (!n) return;
    road_sectors_free(&n->roads); free(n->connections); memset(n,0,sizeof *n);
}
void gps_retail_route_free(GpsRetailRoute *r) {
    if (!r) return;
    free(r->points); memset(r,0,sizeof *r);
}
int gps_retail_load(GpsRetailNetwork *n, const char *path) {
    GpsRetailNetwork tmp={0}; unsigned char *buf=NULL; FILE *f=NULL; long len; size_t pos=0; int have_roads=0, have_conn=0;
    if (!n || !path || n->roads.sectors || n->roads.segments || n->connections ||
        n->roads.sector_count || n->roads.segment_count || n->connection_count) return 0;
    f=fopen(path,"rb"); if (!f) return 0;
    if (fseek(f,0,SEEK_END) || (len=ftell(f))<0 || len>64L*1024*1024 || fseek(f,0,SEEK_SET)) goto fail;
    buf=malloc((size_t)len); if (!buf || fread(buf,1,(size_t)len,f)!=(size_t)len) goto fail;
    fclose(f); f=NULL;
    while ((size_t)len-pos>=8) {
        uint32_t kind=u32(buf+pos), size=u32(buf+pos+4);
        if (size>(size_t)len-pos-8) goto fail;
        if (kind==0x34121) {
            if (have_roads++ || !road_sectors_parse(&tmp.roads,buf+pos,(size_t)size+8)) goto fail;
        } else if (kind==0x34122) {
            if (have_conn++ || size<4 || (size-4)%32) goto fail;
            tmp.connection_count=(size-4)/32;
            if (tmp.connection_count>65535) goto fail;
            tmp.connections=calloc(tmp.connection_count,sizeof *tmp.connections);
            if (tmp.connection_count && !tmp.connections) goto fail;
            for (size_t i=0;i<tmp.connection_count;i++) {
                const unsigned char *p=buf+pos+12+i*32; GpsRetailConnection *c=&tmp.connections[i];
                c->index[0]=(int16_t)u16(p+4); c->index[1]=(int16_t)u16(p+6);
                c->sector[0]=(int16_t)u16(p+8); c->sector[1]=(int16_t)u16(p+10);
            }
        }
        pos+=8+(size_t)size;
    }
    if (pos!=(size_t)len || !have_roads || !have_conn || !tmp.roads.segment_count) goto fail;
    free(buf); *n=tmp; return 1;
fail:
    if (f) fclose(f);
    free(buf); gps_retail_free(&tmp); return 0;
}
/* Host routing policy: an undirected graph of consecutive sector samples and
 * explicit endpoint pairs. Costs are XY distances; no traffic flags or original
 * search rules are interpreted. A zero heuristic makes this Dijkstra search. */
typedef struct { int to, next; float cost; } Edge;
typedef struct { int *heap, *position, count; float *distance; } Queue;
static void queue_up(Queue *q,int at) {
    int v=q->heap[at];
    while (at && q->distance[v]<q->distance[q->heap[(at-1)/2]]) {
        q->heap[at]=q->heap[(at-1)/2]; q->position[q->heap[at]]=at; at=(at-1)/2;
    }
    q->heap[at]=v; q->position[v]=at;
}
static int queue_pop(Queue *q) {
    int result=q->heap[0],v=q->heap[--q->count],at=0;
    while (at*2+1<q->count) {
        int child=at*2+1;
        if (child+1<q->count && q->distance[q->heap[child+1]]<q->distance[q->heap[child]]) child++;
        if (q->distance[v]<=q->distance[q->heap[child]]) break;
        q->heap[at]=q->heap[child]; q->position[q->heap[at]]=at; at=child;
    }
    if (q->count) { q->heap[at]=v; q->position[v]=at; }
    q->position[result]=-2; return result;
}
/* A closed road lies between them. */
static int apart(const CareerRoads *closures,const RoadSegment *a,float x,float y) {
    return career_roads_cross(closures,(float[2]){a->x,a->y},(float[2]){x,y});
}
/* The nearest sample on the same side of every closure: in front of a closed road the
 * nearest one of all may lie behind it. */
static int nearest(const RoadSectors *r,const CareerRoads *closures,GpsRetailPoint p) {
    double best=INFINITY; int found=-1;
    for (size_t i=0;i<r->segment_count;i++) {
        double x=(double)p.x-r->segments[i].x,y=(double)p.y-r->segments[i].y,d=x*x+y*y;
        if (d<best && !apart(closures,&r->segments[i],p.x,p.y)) { best=d; found=(int)i; }
    }
    return found;
}
static void link_edge(const RoadSectors *r,const CareerRoads *closures,Edge *edges,int *head,int *used,int a,int b) {
    if (apart(closures,&r->segments[a],r->segments[b].x,r->segments[b].y)) return;
    float cost=hypotf(r->segments[a].x-r->segments[b].x,r->segments[a].y-r->segments[b].y);
    edges[*used]=(Edge){b,head[a],cost}; head[a]=(*used)++;
    edges[*used]=(Edge){a,head[b],cost}; head[b]=(*used)++;
}
static int search(const GpsRetailNetwork *n,GpsRetailPoint start,GpsRetailPoint goal,int mode,
                  const CareerRoads *closures,GpsRetailRoute *out,size_t *closed_count) {
    int *owner=NULL,*lookup=NULL,*head=NULL,*parent=NULL,*heap=NULL,*position=NULL;
    float *distance=NULL; Edge *edges=NULL; int used=0,result=0;
    size_t expanded=0;
    if (closed_count) *closed_count=0;
    if (!n || !out || out->points || out->count || mode<0 || mode>2 ||
        !isfinite(start.x) || !isfinite(start.y) || !isfinite(start.z) ||
        !isfinite(goal.x) || !isfinite(goal.y) || !isfinite(goal.z)) return 0;
    const RoadSectors *r=&n->roads; size_t count=r->segment_count;
    /* Bounds cover allocation and the signed indices used by the queue. */
    if (!count || count>1000000 || !r->segments || !r->sectors || r->sector_count>65536 ||
        n->connection_count>65535 || (n->connection_count && !n->connections)) return 0;
    owner=malloc(count*sizeof *owner); lookup=malloc(65536*sizeof *lookup);
    head=malloc(count*sizeof *head); parent=malloc(count*sizeof *parent);
    heap=malloc(count*sizeof *heap); position=malloc(count*sizeof *position);
    distance=malloc(count*sizeof *distance);
    edges=malloc(2*(count+n->connection_count)*sizeof *edges);
    if (!owner || !lookup || !head || !parent || !heap || !position || !distance || !edges) goto done;
    for (int i=0;i<65536;i++) lookup[i]=-1;
    for (size_t i=0;i<count;i++) {
        if (!isfinite(r->segments[i].x) || !isfinite(r->segments[i].y)) goto done;
        owner[i]=head[i]=parent[i]=position[i]=-1; distance[i]=INFINITY;
    }
    for (size_t i=0;i<r->sector_count;i++) {
        const RoadSector *s=&r->sectors[i];
        if (lookup[s->id]>=0 || s->first_segment>count || s->segment_count>count-s->first_segment || s->segment_count>65535) goto done;
        lookup[s->id]=(int)i;
        for (size_t j=0;j<s->segment_count;j++) {
            size_t k=s->first_segment+j;
            if (owner[k]>=0) goto done;
            owner[k]=(int)i;
            if (j) link_edge(r,closures,edges,head,&used,(int)k-1,(int)k);
        }
    }
    for (size_t i=0;i<count;i++) if (owner[i]<0) goto done;
    for (size_t i=0;i<n->connection_count;i++) {
        const GpsRetailConnection *c=&n->connections[i]; int at[2],valid=1;
        for (int j=0;j<2;j++) {
            int sid=c->sector[j],idx=c->index[j];
            if (sid<0 || idx<0 || lookup[sid]<0 || (size_t)idx>=r->sectors[lookup[sid]].segment_count) { valid=0; break; }
            at[j]=(int)r->sectors[lookup[sid]].first_segment+idx;
        }
        if (valid) link_edge(r,closures,edges,head,&used,at[0],at[1]);
    }
    int seed=nearest(r,closures,start),target=nearest(r,closures,goal);
    if (seed<0 || target<0) goto done;
    Queue q={heap,position,1,distance}; heap[0]=seed; position[seed]=0; distance[seed]=0;
    while (q.count) {
        int a=queue_pop(&q); expanded++;
        if (a==target) break;
        for (int e=head[a];e>=0;e=edges[e].next) {
            int b=edges[e].to; float cost=distance[a]+edges[e].cost;
            if (position[b]==-2 || !isfinite(cost) || cost>=distance[b]) continue;
            distance[b]=cost; parent[b]=a;
            if (position[b]<0) { position[b]=q.count; heap[q.count++]=b; }
            queue_up(&q,position[b]);
        }
    }
    if (position[target]!=-2) goto done;
    size_t total=0;
    for (int a=target;a>=0;a=parent[a]) if (++total>8191) goto done;
    out->points=malloc(total*sizeof *out->points);
    if (!out->points) { gps_retail_route_free(out); goto done; }
    out->count=total; out->cost=distance[target];
    for (int a=target;a>=0;a=parent[a]) {
        const RoadSegment *p=&r->segments[a];
        --total; out->points[total]=(GpsRetailPoint){p->x,p->y,0};
    }
    result=1;
done:
    if (closed_count) *closed_count=expanded;
    free(owner); free(lookup); free(head); free(parent); free(heap); free(position); free(distance); free(edges);
    return result;
}
/* A destination behind a closure still gets a route, as in world_route. */
int gps_retail_branch_search(const GpsRetailNetwork *n,GpsRetailPoint start,
                             GpsRetailPoint goal,int mode,const CareerRoads *closures,
                             GpsRetailRoute *out,size_t *closed_count) {
    return (closures && search(n,start,goal,mode,closures,out,closed_count)) ||
           search(n,start,goal,mode,NULL,out,closed_count);
}
int gps_retail_open(const GpsRetailNetwork *n,GpsRetailPoint start,GpsRetailPoint goal,
                    const CareerRoads *closures,float *length) {
    GpsRetailRoute route={0};
    int open=search(n,start,goal,0,closures,&route,NULL);
    if (open) *length=route.cost;
    gps_retail_route_free(&route); return open;
}
