/* The order of a running race, for the HUD's leaderboard. Header-only and pure; tools/race_standings_test.c drives it. */
#ifndef OPENUG2_RACE_STANDINGS_H
#define OPENUG2_RACE_STANDINGS_H
#include <math.h>

#define RACE_BOARD_ROWS 4   /* rows in the race HUD packages */
typedef struct {
    float progress;         /* distance through the course, or points in a drift race */
    int place;              /* place already decided, 0 while still racing */
    int out;                /* wrecked or knocked out without a place */
} RaceStandingCar;

/* 1 when car a stands ahead of car b. Equal cars keep the order of the field, the player first. */
static inline int race_standing_ahead(const RaceStandingCar *car, int a, int b) {
    const RaceStandingCar *x = &car[a], *y = &car[b];
    if (!x->out != !y->out) return !x->out;
    if (x->place > 0 && y->place > 0 && x->place != y->place) return x->place < y->place;
    if (!x->place != !y->place) return x->place > 0;
    float p = isfinite(x->progress) ? x->progress : -INFINITY, q = isfinite(y->progress) ? y->progress : -INFINITY;
    return p != q ? p > q : a < b;
}
static inline void race_standings_order(const RaceStandingCar *car, int n, int *order) {
    for (int k = 0; k < n; k++) {
        int j = k;
        while (j > 0 && race_standing_ahead(car, k, order[j-1])) { order[j] = order[j-1]; j--; }
        order[j] = k;
    }
}
/* The places (from 1) on show: the first four, but always the own one, on the last row if it is further back. */
static inline int race_board_rows(int n, int own, int place[RACE_BOARD_ROWS]) {
    int rows = n < 0 ? 0 : n > RACE_BOARD_ROWS ? RACE_BOARD_ROWS : n;
    for (int k = 0; k < rows; k++) place[k] = k + 1;
    if (rows == RACE_BOARD_ROWS && own > RACE_BOARD_ROWS && own <= n) place[rows-1] = own;
    return rows;
}
#endif
