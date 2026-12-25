#include "race_rules.h"

int rr_points_place(const float *points,int count,int player) {
    if(!points || count<1 || count>RR_MAX_CARS || player<0 || player>=count)return 0;
    for(int k=0;k<count;k++)if(!isfinite(points[k]) || points[k]<0)return 0;
    int place=1;for(int k=0;k<count;k++)if(points[k]>points[player])place++;
    return place;
}

int rr_drift_finish(RrDrift *const *entrants,int count,int player) {
    float points[RR_MAX_CARS];
    if(!entrants || count<1 || count>RR_MAX_CARS || player<0 || player>=count)return 0;
    for(int k=0;k<count;k++) {
        const RrDrift *d=entrants[k];
        if(!rr_drift_valid(d))return 0;
        for(int j=0;j<k;j++)if(entrants[j]==d)return 0;
    }
    for(int k=0;k<count;k++) {
        rr_drift_bank(entrants[k]);points[k]=entrants[k]->bank;
    }
    return rr_points_place(points,count,player);
}
