#ifndef OPENUG2_REPLAY_H
#define OPENUG2_REPLAY_H
#include <stddef.h>
#include <stdint.h>

#define REPLAY_MAX_CARS 26
#define REPLAY_HZ 60
#define REPLAY_FIVE_MINUTES (5 * 60 * REPLAY_HZ)
enum { REPLAY_BRAKING = 1, REPLAY_NITROUS = 2, REPLAY_PRESENT = 4, REPLAY_LIGHTS = 8, REPLAY_RIDE = 16 };
typedef struct ReplayCar {
    float pos[3], heading, pitch, roll, steer, spin, speed;
    uint8_t flags;
    float ride_z;
    int16_t body_roll, travel[4];   /* 1/10000 rad; 1/10 mm of each wheel's travel */
} ReplayCar;
typedef struct ReplayFrame {
    double time;
    uint32_t race_state;
    uint8_t lap_marker;
    ReplayCar cars[REPLAY_MAX_CARS];
} ReplayFrame;
typedef struct Replay {
    unsigned char *data;
    size_t capacity, count, head, cursor, stride;
    unsigned cars, phase;
    double origin;
    int playing, slow;
} Replay;
/* Frames must be pushed in nondecreasing race-time order. cars is 1..REPLAY_MAX_CARS. */
int replay_init(Replay *r, size_t capacity, unsigned cars);
void replay_free(Replay *r);
void replay_clear(Replay *r);
int replay_push(Replay *r, const ReplayFrame *frame);
size_t replay_count(const Replay *r);
size_t replay_bytes(const Replay *r);
int replay_range(const Replay *r, double *start, double *end);
int replay_seek(Replay *r, double time);
void replay_play(Replay *r, int playing);
void replay_slow(Replay *r, int slow);
void replay_advance(Replay *r, unsigned ticks);
/* alpha interpolates cursor to next tick; discrete values come from the earlier tick. */
int replay_sample(const Replay *r, float alpha, ReplayFrame *out);
/* 0..1: how far slow motion has advanced from the cursor tick to the next, alpha being the fraction of the current tick. */
float replay_fraction(const Replay *r, float alpha);
/* Writes up to capacity marker times and returns the total number available. */
size_t replay_markers(const Replay *r, double *times, size_t capacity);
int replay_skip_back(Replay *r);
int replay_skip_forward(Replay *r);
#endif
