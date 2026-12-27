/* tournament_test.c -- scoring of an event run over several races (src/tournament.h). */
#include <stdio.h>
#include "tournament.h"

static int checks, failed;
#define CHECK(cond, what) do { checks++; if (!(cond)) { failed++; printf("FAIL: %s\n", what); } } while (0)

int main(void) {
    Tournament t; const float level[TOUR_CARS] = {0};
    tour_begin(&t, 1, 6); CHECK(t.races == 0, "a single race is no tournament");
    tour_begin(&t, 2, 6); CHECK(t.races == 2 && t.cars == 6 && !t.done, "two races");
    CHECK(tour_points(1) == 8 && tour_points(6) == 1 && tour_points(0) == 0 && tour_points(7) == 0, "points of a place");
    CHECK(tour_points(4) == 3 && tour_points(5) == 2, "fourth is worth more than fifth");
    tour_crossed(&t, 5); tour_race_again(&t);
    tour_crossed(&t, 3); tour_crossed(&t, 0); tour_crossed(&t, 3); tour_crossed(&t, 9);
    const float far[TOUR_CARS] = { 0, 2.5f, 7, 0, 7.5f, 1 };
    tour_score(&t, far);
    CHECK(t.last[3] == 1 && t.last[0] == 2 && t.last[4] == 3 && t.last[2] == 4 && t.last[1] == 5 && t.last[5] == 6,
          "over the line in their order, the rest by how far they came");
    CHECK(t.points[0] == 6 && t.points[3] == 8 && tour_place(&t, 0) == 2 && t.done == 1 && !t.ncrossed && !t.crossed[0], "standings after one race");
    tour_crossed(&t, 0);
    const float again[TOUR_CARS] = { 0, 0, 0, 4, 3, 2 };
    tour_score(&t, again);
    CHECK(t.points[0] == 14 && t.points[3] == 14 && tour_place(&t, 0) == 1 && tour_place(&t, 3) == 2, "a tie with the player goes to the player");
    t.last[0] = 6; t.last[3] = 1;
    CHECK(tour_place(&t, 0) == 1 && tour_place(&t, 3) == 2, "also after a worse last race");
    t.points[1] = t.points[2] = 5; t.last[1] = 4; t.last[2] = 3;
    CHECK(tour_place(&t, 2) < tour_place(&t, 1), "between opponents the latest race decides");
    tour_begin(&t, 3, 4); tour_score(&t, level);
    CHECK(t.last[0] == 1 && t.last[3] == 4 && t.points[4] == 0 && tour_place(&t, 3) == 4, "nobody moved: grid order, absent cars score nothing");
    CHECK(tour_ordinal(1)[0] == 's' && tour_ordinal(3)[0] == 'r' && tour_ordinal(4)[0] == 't', "ordinals");
    printf("tournament_test: %d checks, %d failed -> %s\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed != 0;
}
