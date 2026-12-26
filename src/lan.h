/* Two-player local UDP rooms. Complete snapshots tolerate packet loss. */
#ifndef OPENUG2_LAN_H
#define OPENUG2_LAN_H
#include <stddef.h>
#include <stdint.h>
#define LAN_PLAYERS 2
#define LAN_PACKET 512
#define LAN_PROTOCOL 3
#define LAN_NAME 16
#define LAN_CAR 16
#define LAN_PORT 23017
#define LAN_FOUND 8
enum { LAN_OFF, LAN_SEARCHING, LAN_JOINING, LAN_LOBBY, LAN_LOADING, LAN_COUNTDOWN, LAN_RACE, LAN_RESULTS, LAN_LOST };
enum { LAN_WHY_NONE, LAN_WHY_FULL, LAN_WHY_VERSION, LAN_WHY_RACING, LAN_WHY_TIMEOUT, LAN_WHY_HOST_LEFT };
enum { LAN_BRAKE = 1, LAN_NITROUS = 2, LAN_LIGHTS = 4 };
typedef struct {                       /* a car at one race tick; metres, radians, metres per second */
    uint32_t tick;
    float pos[3], heading, pitch, roll, vel[3], steer, lift;     /* lift: the body's reference plane above pos */
    uint16_t rpm; uint8_t flags;
} LanPose;
typedef struct {
    int present, ready, loaded, finished, quit;
    char name[LAN_NAME], car[LAN_CAR];
    uint32_t finish_tick;
    int has_pose; LanPose pose, before;      /* the last two poses heard */
    double heard;                            /* when the last pose came in */
} LanPlayer;
typedef struct { uint32_t event, seed; uint8_t laps, reverse, traffic, opponents, grid_ready; float grid[2][4]; } LanRace;
typedef struct { char name[LAN_NAME]; int players, open, ms; LanRace race; uint32_t id; unsigned char addr[4]; uint16_t port; double heard; } LanGame;   /* ms: time to its answer */
typedef struct Lan Lan;

/* Only loopback, RFC1918 and link-local IPv4 destinations are supported. */
int lan_local_address(const unsigned char addr[4]);
int lan_address(const char *text, unsigned char addr[4]);
Lan *lan_create(void);
void lan_destroy(Lan *l);
int lan_host(Lan *l, const char *name, const char *car, uint16_t port);   /* port 0 = any free one (tests) */
int lan_search(Lan *l, uint16_t port);                                    /* asks the local network for games on this port */
void lan_ask(Lan *l, const unsigned char addr[4]);                        /* while searching: ask only this address, every second */
int lan_games(const Lan *l, LanGame *out, int max);
int lan_join(Lan *l, const LanGame *game, const char *name, const char *car);
void lan_leave(Lan *l);
/* Call every frame; now is a steadily rising time in seconds. */
void lan_update(Lan *l, double now);

int lan_state(const Lan *l);
int lan_why(const Lan *l);
int lan_is_host(const Lan *l);
int lan_slot(const Lan *l);                   /* this player's number, -1 outside a game */
uint16_t lan_port(const Lan *l);
const LanPlayer *lan_player(const Lan *l, int slot);
const LanRace *lan_race(const Lan *l);
double lan_go_in(const Lan *l, double now);   /* seconds until the race starts, during the countdown */
double lan_race_time(const Lan *, double now);     /* seconds since the common start, 0 before it */

void lan_set_car(Lan *l, const char *car);
void lan_set_ready(Lan *l, int ready);
void lan_set_race(Lan *l, const LanRace *race);   /* host, in the lobby: what the others see before the start */
int lan_start(Lan *l, const LanRace *race);   /* host: everybody ready -> loading */
/* Host publishes its supported source grid while loading; guests use these exact poses. */
int lan_set_grid(Lan *l, const float grid[2][4]);
void lan_loaded(Lan *l);                      /* the track is up; the host starts the countdown when all are */
void lan_pose(Lan *l, const LanPose *pose);
void lan_finished(Lan *l, uint32_t tick);
void lan_lobby(Lan *l);                       /* host: back from the results */
/* Another player's car at the given race tick: between its last two poses, or up to a quarter second beyond them. */
int lan_sample(const LanPlayer *p, double tick, double ticks_per_second, LanPose *out);
/* Tests: hands a raw packet to the reader as if it came from this address. */
void lan_receive(Lan *l, const unsigned char *data, size_t len, const unsigned char addr[4], uint16_t port, double now);
#endif
