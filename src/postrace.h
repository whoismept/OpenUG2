#ifndef OPENUG2_POSTRACE_H
#define OPENUG2_POSTRACE_H
#include <SDL.h>

#define PR_MAX_CARS 6
enum { PR_STAND_RUNNING, PR_STAND_FINISHED, PR_STAND_OUT };
typedef struct {
    char name[32], car[64];
    int place, status;
    double seconds;
} PostRaceStanding;
typedef struct {
    unsigned serial;
    int phase, count, complete, timed, finishers;
    PostRaceStanding standing[PR_MAX_CARS]; /* player, then stable opponent slots */
} PostRaceInfo;
typedef struct {
    int phase, timed, place, failed, count;
    double seconds;
    const char *car;
    const char *name[PR_MAX_CARS];   /* player, then opponents; NULL or empty for "Player", "Opponent 1" ... */
    int finished[PR_MAX_CARS-1], out[PR_MAX_CARS-1];
    float points[PR_MAX_CARS]; /* player, then opponents */
} PostRaceSample;
typedef struct PostRace PostRace;

/* Sample existing simulation results; never estimate an unfinished entrant's time.
 * Countdown starts a new capture. The first player result freezes the table. */
void pr_sample(PostRaceInfo *, const PostRaceSample *);
/* Called only at the host's existing return deadline. Disabled and unavailable
 * presentations return immediately. Continue releases the same host return. */
int pr_hold(PostRace **, const char *root, int enabled, const PostRaceInfo *);
int pr_is_open(const PostRace *);
void pr_event(PostRace *, const SDL_Event *, SDL_Window *);
void pr_update(PostRace *, float seconds);
void pr_draw(PostRace *, int width, int height);
void pr_destroy(PostRace *);
#endif
