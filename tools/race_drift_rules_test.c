#ifdef NDEBUG
#undef NDEBUG
#endif
#include "race_rules.h"
#include "race.h"
#include <string.h>
#include <assert.h>
#include <stdio.h>
int main(void) {
    const float slip[2]={20,15},straight[2]={25,0};
    RrDrift one={0},many={0};
    rr_drift_step(&one,slip,0,100,1,0,4);
    for(int k=0;k<600;k++)rr_drift_step(&many,slip,0,100/600.f,1,0,4/600.f);
    assert(fabsf(one.chain-20000)<.01f && one.bank==0);
    assert(fabsf(one.chain-many.chain)<1);
    rr_drift_step(&one,straight,0,25,1,0,1);
    assert(one.chain==0 && one.bank>0 && one.raw_chain==0);
    float bank=one.bank;
    rr_drift_step(&one,slip,0,10,1,0,.4f);assert(one.chain>0);
    rr_drift_step(&one,slip,0,10,1,1,.4f);
    assert(one.bank==bank && one.chain==0 && one.raw_chain==0);
    rr_drift_bank(&one);assert(one.bank==bank);
    RrDrift none={0};rr_drift_step(&none,slip,0,25,0,0,1);assert(none.bank==0 && none.chain==0);
    const float slow[2]={1,1},backwards[2]={-20,15},bad[2]={NAN,1};
    rr_drift_step(&none,slow,0,1,1,0,1);rr_drift_step(&none,backwards,0,1,1,0,1);
    rr_drift_step(&none,bad,0,1,1,0,1);assert(none.bank==0 && none.chain==0);
    rr_drift_step(&none,slip,0,1e30f,1,0,1);assert(none.chain==RR_SCORE_LIMIT);
    rr_drift_bank(&none);assert(none.bank<=RR_SCORE_LIMIT);
    float points[3]={100,500,300};assert(rr_points_place(points,3,0)==3);
    points[0]=500;assert(rr_points_place(points,3,0)==1 && rr_points_place(points,3,1)==1);
    assert(rr_points_place(points,3,3)==0);points[1]=NAN;assert(rr_points_place(points,3,0)==0);
    /* The host adapter must preserve the SI kernel's result. */
    RaceDrift host={0};RrDrift si={0};
    const float per_tick[2]={20/60.f,15/60.f};
    race_drift_step(&host,per_tick,0,50,1,0,2);
    rr_drift_step(&si,slip,0,50,1,0,2);
    assert(fabsf(host.chain-si.chain)<.01f);
    /* Crossing 1000 raw points applies x2 only to the next 500. */
    RrDrift crossing={0};rr_drift_step(&crossing,slip,0,25,1,0,1);
    assert(fabsf(crossing.raw_chain-1500)<.01f);
    assert(fabsf(crossing.chain-2000)<.01f);
    /* Finishing banks every pending rival as well as the player, once. */
    RrDrift p={.bank=100,.chain=200},r={.bank=50,.chain=300};
    RrDrift *field[2]={&p,&r};
    assert(rr_drift_finish(field,2,0)==2 && p.bank==300 && r.bank==350);
    assert(p.chain==0 && r.chain==0);
    RrDrift p_final=p,r_final=r;
    assert(rr_drift_finish(field,2,0)==2);
    assert(!memcmp(&p_final,&p,sizeof p) && !memcmp(&r_final,&r,sizeof r));
    p.bank=350;assert(rr_drift_finish(field,2,0)==1);
    RrDrift saved=p;r.chain=NAN;
    assert(rr_drift_finish(field,2,0)==0 && !memcmp(&saved,&p,sizeof p));
    field[1]=&p;assert(rr_drift_finish(field,2,0)==0);
    assert(rr_drift_finish(field,7,0)==0 && rr_drift_finish(NULL,2,0)==0);
    /* Invalid samples leave the complete state untouched. */
    saved=crossing;
    rr_drift_step(&crossing,slip,0,1,1,0,NAN);
    rr_drift_step(&crossing,slip,NAN,1,1,0,1);
    assert(!memcmp(&saved,&crossing,sizeof saved));
    /* Damaged state never reaches an unchecked float-to-int conversion. */
    const float damaged[]={NAN,INFINITY,-1,-1e30f,1e30f};
    for(int member=0;member<5;member++)
    for(unsigned k=0;k<sizeof damaged/sizeof *damaged;k++) {
        RrDrift invalid={0};
        float *members[]={&invalid.bank,&invalid.chain,&invalid.raw_chain,
                          &invalid.quiet,&invalid.angle};
        if(member==4 && isfinite(damaged[k]))continue;
        *members[member]=damaged[k];
        RrDrift before=invalid;
        rr_drift_step(&invalid,slip,0,1,1,0,1);
        assert(!memcmp(&before,&invalid,sizeof invalid));
        rr_drift_bank(&invalid);
        assert(!memcmp(&before,&invalid,sizeof invalid));
        field[0]=&p;field[1]=&invalid;saved=p;
        assert(rr_drift_finish(field,2,0)==0 && !memcmp(&saved,&p,sizeof p));
    }
    /* Zero-time and negative-distance samples cannot bank or cancel a chain. */
    saved=crossing;
    race_drift_step(&crossing,per_tick,0,-1,1,1,1);
    race_drift_step(&crossing,per_tick,0,1,1,1,0);
    assert(!memcmp(&saved,&crossing,sizeof saved));
    /* A fresh race has no inherited chain or multiplier state. */
    crossing=(RrDrift){0};race_drift_step(&crossing,per_tick,0,10,1,0,1);
    assert(fabsf(crossing.chain-600)<.01f);
    puts("race_drift_rules_test: PASS (cadence/multiplier/bank/crash/invalid/point ranking)");
    return 0;
}
