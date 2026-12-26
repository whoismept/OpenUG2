#include "render.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static int near(float a,float b) { return fabsf(a-b)<0.0001f; }
int main(void) {
    const float position[3]={10,20,3};
    const float model[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 10,20,3,1};
    float origin[3],forward[3],right[3],shape[4];
    render_headlight_projector(position,model,origin,forward,right,shape);
    assert(near(origin[0],10) && near(origin[1],20) && near(origin[2],3.75f));
    assert(near(forward[0],0.995037f) && near(forward[1],0) && near(forward[2],-0.099504f));
    assert(near(right[0],0) && near(right[1],-1) && near(right[2],0));
    assert(near(shape[0],0.332377f) && near(shape[1],1.072969f));
    assert(near(shape[2],1) && near(shape[3],100));
    N2Batch b={0};
    b.bbox_min[0]=10; b.bbox_max[0]=11; b.bbox_min[1]=b.bbox_max[1]=20;
    b.bbox_min[2]=b.bbox_max[2]=3.75f;
    assert(!render_headlight_pool_batch(&b,origin,forward));
    b.bbox_min[0]=12; b.bbox_max[0]=13;
    assert(render_headlight_pool_batch(&b,origin,forward));
    b.bbox_min[0]=63; b.bbox_max[0]=64;
    assert(!render_headlight_pool_batch(&b,origin,forward));
    b.bbox_min[0]=60; b.bbox_max[0]=64;
    assert(render_headlight_pool_batch(&b,origin,forward));
    puts("headlight projector and batch range: PASS");
    return 0;
}
