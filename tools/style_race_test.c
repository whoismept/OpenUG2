#include "style_race.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    StyleConfig cfg={.valid=1};
    for(int row=0;row<STYLE_ROW_COUNT;row++) {
        cfg.row[row].modes=1;cfg.row[row].flags[0]=1;cfg.row[row].rate=100+row;
    }
    StyleRace a={0},b={0};StyleRaceAward award;
#define STEP(s,en,run,event,time,place,n,speed) style_race_step(s,&cfg,1,en,run,event,time,place,n,speed)
    assert(!STEP(&a,1,1,10,1,1,2,3).event.phase);
    assert(!STEP(&a,1,1,10,1.1,1,1,3).event.phase);
    assert(!STEP(&a,1,1,10,1.1,2,2,3).event.phase);
    award=STEP(&a,1,1,10,1.2,1,2,3);assert(award.row==24 && award.event.delta==124 && a.banked==124);
    assert(!STEP(&a,1,1,10,1.3,1,2,3).event.phase);
    assert(!STEP(&b,1,1,10,1.3,2,2,3).event.phase && !b.banked);
    assert(!STEP(&a,1,1,10,1.6,6,6,3).event.phase);
    assert(!STEP(&a,1,1,10,1.7,5,6,3).event.phase);
    award=STEP(&a,1,1,10,1.8,4,6,3);assert(award.row==29 && award.event.delta==129);
    assert(!STEP(&b,1,1,10,1.8,4,6,3).event.phase);
    assert(!STEP(&a,1,1,10,2,4,6,3).event.phase);
    assert(!STEP(&a,1,0,10,2.1,1,6,3).event.phase);
    assert(!STEP(&a,0,1,10,2.2,1,6,3).event.phase && !a.banked);
    assert(!STEP(&a,1,0,10,0,1,6,3).event.phase);
    award=STEP(&a,1,1,10,1.2,1,2,3);assert(award.row==24);
    assert(!STEP(&a,1,1,11,0,1,2,3).event.phase && !a.banked);
    cfg.row[24].modes=2;
    assert(!STEP(&a,1,1,11,1.2,1,2,3).event.phase);
    assert(!style_language_text(NULL,0,1));
    unsigned char malformed[12]={0};assert(!style_language_text(malformed,sizeof malformed,1));
    puts("style_race_test: PASS");return 0;
}
