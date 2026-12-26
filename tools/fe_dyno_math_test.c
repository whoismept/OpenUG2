#include "fe_dyno_math.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    float torque[9], gain[9];
    FeDynoCurve a, b;
    for (int i=0; i<9; i++) { torque[i]=.2f; gain[i]=.1f; }
    fe_dyno_curve(&a,torque,NULL,1000,7000);
    assert(a.valid && a.points[0].rpm==1000 && a.points[128].rpm==7000);
    assert(fabsf(a.peak_torque-200)<.001f);
    assert(fabsf(a.peak_power-146.60766f)<.001f);
    fe_dyno_curve(&b,torque,gain,1000,7000);
    assert(b.valid && fabsf(b.peak_torque-300)<.001f);
    for(int i=0;i<129;i++) assert(fabsf(b.points[i].power/a.points[i].power-1.5f)<.00001f);
    for(int i=0;i<9;i++) torque[i]=.1f+.02f*i;
    fe_dyno_curve(&b,torque,NULL,1000,7000);
    for(int i=0;i<9;i++) assert(fabsf(b.points[16*i].torque-1000*torque[i])<.001f);
    /* A different car cannot retain the preceding car's curve. */
    fe_dyno_curve(&b,NULL,NULL,1000,7000);
    FeDynoCurve empty={0}; assert(!memcmp(&b,&empty,sizeof b));
    torque[3]=NAN; fe_dyno_curve(&b,torque,NULL,1000,7000); assert(!b.valid);
    torque[3]=-.2f; fe_dyno_curve(&b,torque,NULL,1000,7000); assert(!b.valid);
    fe_dyno_curve(&b,gain,NULL,7000,1000); assert(!b.valid);
    fe_dyno_curve(&b,gain,NULL,0,INFINITY); assert(!b.valid);
    puts("dyno math: stock, fitted gain, knots, units and invalidation passed");
    return 0;
}
