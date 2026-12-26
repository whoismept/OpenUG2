/* Transactional profile load around upstream's own save formats. */
#ifndef OPENUG2_CAREER_HOST_H
#define OPENUG2_CAREER_HOST_H
#include "career.h"
#include "garage.h"
#include "lap_records.h"
#include "fe_profile.h"
#include "controls_sdl.h"
typedef struct CareerHost {
    Career career;
    Garage garage, custom;
    LapRecords laps;
    char career_file[512], garage_file[512], custom_file[512], laps_file[512], directory[512];
    int saved;
} CareerHost;
/* NULL on any failed load; no live state or files change. */
CareerHost *ch_load(const FeProfile *p, const char *name);
enum { CH_LOAD, CH_CREATE, CH_DELETE };
typedef struct ChBinding {
    Career *career; Garage *garage; LapRecords *laps; CxInput *input;
    char *career_file, *garage_file, *laps_file;
    int *saved;
    Garage *custom; char *custom_file;
} ChBinding;
/* The menu owns confirmation; no live values change until every load succeeds. */
int ch_change(FeProfile *p, const char *name, int operation, const ChBinding *b);
#endif
