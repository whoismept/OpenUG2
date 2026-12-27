#ifndef OPENUG2_DRIFT_FINISH_POLICY_H
#define OPENUG2_DRIFT_FINISH_POLICY_H
#include "host_finish_policy.h"
#include "race_rules.h"
#include "host_result_caption.h"
typedef char host_invalid_failure_code_matches[((int)HOST_FAIL_INVALID_RESULT == (int)RR_FAIL_INVALID_RULES) ? 1 : -1];
static inline int drift_finish_rank(void *user, WRace *race, AiRace *drivers, int nai) {
    (void)user;
    int place;
    if(race->kind==N2_RACE_DRIFT) {
        RrDrift *scores[RR_MAX_CARS]={&race->drift};
        if(nai>=0 && nai<RR_MAX_CARS) {
            for(int k=0;k<nai;k++)scores[k+1]=&drivers[k].progress.drift;
            place=rr_drift_finish(scores,nai+1,0);
        } else place=0;
        if(!place){race->failed=RR_FAIL_INVALID_RULES;place=nai+1;}
    } else {
        place=1;
        for(int k=0;k<nai;k++)if(drivers[k].progress.finished)place++;
    }
    return place;
}
#endif
