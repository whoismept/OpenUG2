/* tournament.h -- points of a career event run over several races (URL).
 * Car 0 is the player; the others keep their number from race to race. */
#ifndef OPENUG2_TOURNAMENT_H
#define OPENUG2_TOURNAMENT_H
#include <string.h>

#define TOUR_CARS 6
typedef struct {
    int races, done, cars;             /* races of the event (0: no tournament), races scored, cars in it */
    int points[TOUR_CARS], last[TOUR_CARS];   /* totals, and the places of the latest race */
    int crossed[TOUR_CARS], ncrossed;  /* this race: the order the cars crossed the line in, 0 not yet */
} Tournament;

/* Points of a finishing place, as in the original game's own table. */
static int tour_points(int place) {
    static const int points[TOUR_CARS] = { 8, 6, 4, 3, 2, 1 };
    return place >= 1 && place <= TOUR_CARS ? points[place - 1] : 0;
}
static void tour_begin(Tournament *t, int races, int cars) {
    memset(t, 0, sizeof *t);
    t->races = races > 1 ? races : 0;
    t->cars = cars < 1 ? 1 : cars > TOUR_CARS ? TOUR_CARS : cars;
}
/* The race is driven over again. */
static void tour_race_again(Tournament *t) { memset(t->crossed, 0, sizeof t->crossed); t->ncrossed = 0; }
static void tour_crossed(Tournament *t, int car) {
    if (car >= 0 && car < t->cars && !t->crossed[car]) t->crossed[car] = ++t->ncrossed;
}
/* Score the race that just ended: the cars over the line in their order, then the rest by how far each has come. */
static void tour_score(Tournament *t, const float progress[TOUR_CARS]) {
    for (int k = 0; k < t->cars; k++) {
        t->last[k] = 1;
        for (int j = 0; j < t->cars; j++) {
            if (j == k) continue;
            int ahead = t->crossed[j] && t->crossed[k] ? t->crossed[j] < t->crossed[k]
                      : t->crossed[j] || t->crossed[k] ? t->crossed[j] != 0
                      : progress[j] > progress[k] || (progress[j] == progress[k] && j < k);
            t->last[k] += ahead;
        }
    }
    for (int k = 0; k < t->cars; k++) t->points[k] += tour_points(t->last[k]);
    memset(t->crossed, 0, sizeof t->crossed); t->ncrossed = 0;
    t->done++;
}
/* A car's place in the standings; on equal points the player is ahead, otherwise the better place in the latest race counts. */
static int tour_place(const Tournament *t, int car) {
    int place = 1;
    for (int j = 0; j < t->cars; j++)
        place += j != car && (t->points[j] > t->points[car] ||
                              (t->points[j] == t->points[car] && car && (!j || t->last[j] < t->last[car])));
    return place;
}
static const char *tour_ordinal(int n) { return n == 1 ? "st" : n == 2 ? "nd" : n == 3 ? "rd" : "th"; }

#endif
