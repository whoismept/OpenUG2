/* Compare indexed point queries with the original ordered scan. */
#include <assert.h>
#include "../src/world.c"

static unsigned seed = 937;
static float rnd(void) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0f; }
static void same_hit(const WGroundHit *a, const WGroundHit *b) {
    assert(a->mesh == b->mesh && a->tri == b->tri && a->cat == b->cat);
    if (a->cat) {
        assert(fabsf(a->z-b->z) < 1e-5f);
        for (int i=0;i<3;i++) assert(fabsf(a->normal[i]-b->normal[i]) < 1e-5f);
    }
}
int main(void) {
    enum { N = 600, Q = 10000 };
    float *v = calloc(N*15, sizeof *v); uint16_t *idx = malloc(N*3*sizeof *idx);
    assert(v && idx);
    for (int t=0;t<N;t++) {
        float x=(int)(rnd()*30)*4, y=(int)(rnd()*30)*4, z=(int)(rnd()*4);
        for (int k=0;k<3;k++) {
            int j=t*3+k; idx[j]=(uint16_t)j;
            v[j*5]=x+(k==1 ? 2+rnd() : 0); v[j*5+1]=y+(k==2 ? 2+rnd() : 0);
            v[j*5+2]=z+(k==1 ? .2f*rnd() : 0);
        }
        if (t && t%10==0) memcpy(v+t*15,v+(t-1)*15,15*sizeof *v);
    }
    N2Mesh m={0}; m.verts=v; m.idx=idx; m.nverts=N*3; m.nidx=N*3; m.cat=N2_ROAD;
    N2Scene s={&m,1,1}; int map=0; long full=0, bucket=0;
#ifdef WG_TRI_INDEX_MIN
    WTriIndex ix; wg_tri_index_build(&ix,&m); assert(ix.list);
    WGroundGrid grid={0}; grid.tri=&ix; grid.mesh_count=1; g_active_grid=&grid;
#endif
    for (int q=0;q<Q;q++) {
        int t=(int)(rnd()*N); float x=rnd()*122, y=rnd()*122;
        if (q%4==0) { x=v[t*15]; y=v[t*15+1]; }
        if (q%4==1) { x=(v[t*15]+v[t*15+5])*.5f; y=(v[t*15+1]+v[t*15+6])*.5f; }
        float z=rnd()*5, za=0,zb=0,na[3]={0},nb[3]={0};
        WGroundHit a={.mesh=-1,.tri=-1},b=a,c=a,d=a,an=a,bn=a;
        int ca=wg_pick(&s,NULL,x,y,z,&za,na,&a), cb=wg_pick(&s,&map,x,y,z,&zb,nb,&b);
        assert(ca==cb); same_hit(&a,&b); if(ca) { assert(za==zb); for(int k=0;k<3;k++) assert(na[k]==nb[k]); }
        float da=1e30f, db=1e30f;
        ca=wws_pick(&s,NULL,x,y,z,1,1,&c,&an,&da); cb=wws_pick(&s,&map,x,y,z,1,1,&d,&bn,&db);
        assert(ca==cb); same_hit(&c,&d); same_hit(&an,&bn); assert(da==db);
        full+=N;
#ifdef WG_TRI_INDEX_MIN
        const int *candidates=NULL; int n=wg_tri_cands(0,&m,x,y,&candidates); assert(n>=0); bucket+=n;
#else
        bucket+=N;
#endif
    }
    printf("triangles visited: full %ld, bucket %ld\n",full,bucket);
    assert(bucket < full/2);
#ifdef WG_TRI_INDEX_MIN
    { const int *candidates=NULL; N2Mesh changed=m; changed.idx=malloc(N*3*sizeof *idx); assert(changed.idx);
      assert(wg_tri_cands(0,&changed,1,1,&candidates)==-1); free(changed.idx); }
    free(ix.start); free(ix.list); g_active_grid=&g_empty_grid;
#endif
    free(v); free(idx); return 0;
}
