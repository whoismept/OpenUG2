/* race_standings_test.c -- src/race_standings.h: who stands where on the leaderboard. */
#include "race_standings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void is(const RaceStandingCar *car, int n, const int *want) {
    int order[8]; race_standings_order(car, n, order);
    assert(!memcmp(order, want, (size_t)n * sizeof *want));
}
int main(void) {
    is((RaceStandingCar[]){{.place=0}, {.place=0}, {.place=0}, {.place=0}}, 4, (int[]){0, 1, 2, 3});   /* on the grid */
    is((RaceStandingCar[]){{.progress=2}, {.progress=3.5f}, {.progress=1}, {.progress=3}}, 4, (int[]){1, 3, 0, 2});
    is((RaceStandingCar[]){{.progress=9}, {.progress=9, .place=2}, {.progress=9, .place=1}, {.progress=8}}, 4, (int[]){2, 1, 0, 3});   /* two are in */
    is((RaceStandingCar[]){{.progress=1}, {.progress=5, .out=1}, {.progress=0}}, 3, (int[]){0, 2, 1});   /* a wreck is last */
    is((RaceStandingCar[]){{.progress=NAN}, {.progress=0}}, 2, (int[]){1, 0});
    int place[RACE_BOARD_ROWS];
    assert(race_board_rows(2, 1, place) == 2 && place[0] == 1 && place[1] == 2);
    assert(race_board_rows(4, 4, place) == 4 && place[3] == 4);
    assert(race_board_rows(6, 2, place) == 4 && place[3] == 4);
    assert(race_board_rows(6, 6, place) == 4 && place[2] == 3 && place[3] == 6);
    assert(race_board_rows(6, 0, place) == 4 && place[3] == 4 && race_board_rows(-1, 0, place) == 0);
    puts("race_standings_test: PASS"); return 0;
}
