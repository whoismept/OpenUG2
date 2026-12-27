#ifndef LAP_KNOCKOUT_H
#define LAP_KNOCKOUT_H

#define LAP_KNOCKOUT_MAX_CARS 6
#define LAP_KNOCKOUT_FAILED 3
/* Entrant zero is the player. These are local race policies: eliminate the
 * least progressed survivor on a new leader lap; highest ID loses exact ties.
 * Eliminated places count down; the last survivor wins. */
typedef struct {
    int count, remaining, last_lap;
    unsigned char alive[LAP_KNOCKOUT_MAX_CARS];
    int place[LAP_KNOCKOUT_MAX_CARS];
} LapKnockout;
int lap_knockout_init(LapKnockout *race, int count);
/* Returns eliminated entrant, or -1 for no change/invalid sample. */
int lap_knockout_lap(LapKnockout *race, int completed_lap, const float *progress);
int lap_knockout_place(const LapKnockout *race, int entrant, const float *progress);
#endif
