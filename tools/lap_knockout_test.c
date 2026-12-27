#include "lap_knockout.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    LapKnockout r, saved;
    float p[6]={10,9,8,7,6,5};
    assert(!lap_knockout_init(NULL,4));
    assert(!lap_knockout_init(&r,0) && !r.count);
    assert(!lap_knockout_init(&r,7));
    assert(lap_knockout_init(&r,4));
    memcpy(&saved,&r,sizeof r);assert(lap_knockout_lap(&r,0,p)==-1 && !memcmp(&r,&saved,sizeof r));
    assert(lap_knockout_lap(&r,1,p)==3 && r.place[3]==4 && r.remaining==3);
    memcpy(&saved,&r,sizeof r);assert(lap_knockout_lap(&r,1,p)==-1 && !memcmp(&r,&saved,sizeof r));
    assert(lap_knockout_place(&r,3,p)==4);
    assert(lap_knockout_lap(&r,2,p)==2 && r.place[2]==3);
    assert(lap_knockout_lap(&r,3,p)==1 && r.place[1]==2 && r.place[0]==1);
    memcpy(&saved,&r,sizeof r);assert(lap_knockout_lap(&r,4,p)==-1 && !memcmp(&r,&saved,sizeof r));
    /* A player eliminated on the first lap retains fourth place. */
    assert(lap_knockout_init(&r,4));p[0]=0;
    assert(lap_knockout_lap(&r,1,p)==0 && !r.alive[0] && r.place[0]==4);
    assert(lap_knockout_place(&r,0,p)==4);
    /* Exact ties use stable entrant IDs, including the final pair. */
    assert(lap_knockout_init(&r,2));p[0]=p[1]=5;
    assert(lap_knockout_place(&r,0,p)==1 && lap_knockout_place(&r,1,p)==2);
    assert(lap_knockout_lap(&r,1,p)==1 && r.place[0]==1);
    /* Invalid samples are transactional, and restarting clears every place. */
    assert(lap_knockout_init(&r,6));memcpy(&saved,&r,sizeof r);p[2]=NAN;
    assert(lap_knockout_lap(&r,1,p)==-1 && !memcmp(&r,&saved,sizeof r));
    p[2]=-1;assert(lap_knockout_lap(&r,1,p)==-1 && !memcmp(&r,&saved,sizeof r));
    for(int k=0;k<6;k++)p[k]=(float)k;
    for(int lap=1;lap<6;lap++)assert(lap_knockout_lap(&r,lap,p)==lap-1);
    assert(r.place[5]==1 && r.place[0]==6);
    assert(lap_knockout_init(&r,3) && r.remaining==3 && !r.place[0] && !r.last_lap);
    puts("lap knockout: PASS");return 0;
}
