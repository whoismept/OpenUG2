#include "replay.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct ReplayHeader { double time; uint32_t state; uint8_t lap; } ReplayHeader;
static unsigned char *slot(const Replay *r, size_t i) { return r->data + ((r->head + i) % r->capacity) * r->stride; }
static ReplayHeader header(const Replay *r, size_t i) { ReplayHeader h; memcpy(&h, slot(r, i), sizeof h); return h; }
int replay_init(Replay *r, size_t capacity, unsigned cars) {
    if (!r) return 0;
    memset(r, 0, sizeof *r);
    if (!capacity || !cars || cars > REPLAY_MAX_CARS) return 0;
    r->stride = sizeof(ReplayHeader) + cars * sizeof(ReplayCar);
    if (capacity > (size_t)-1 / r->stride) return 0;
    r->data = calloc(capacity, r->stride);
    if (!r->data) return 0;
    r->capacity = capacity; r->cars = cars; return 1;
}
void replay_free(Replay *r) { if (r) { free(r->data); memset(r, 0, sizeof *r); } }
void replay_clear(Replay *r) { if (r) { r->count = r->head = r->cursor = r->phase = 0; r->playing = r->slow = 0; } }
int replay_push(Replay *r, const ReplayFrame *f) {
    ReplayHeader h;
    if (!r || !r->data || !f || !isfinite(f->time) || (r->count && f->time < header(r, r->count - 1).time)) return 0;
    if (!r->count) r->origin = f->time;
    if (r->count == r->capacity) { r->head = (r->head + 1) % r->capacity; if (r->cursor) r->cursor--; r->count--; }
    memset(&h, 0, sizeof h); h.time = f->time; h.state = f->race_state; h.lap = f->lap_marker;
    memcpy(slot(r, r->count), &h, sizeof h);
    memcpy(slot(r, r->count) + sizeof h, f->cars, r->cars * sizeof(ReplayCar));
    r->count++; return 1;
}
size_t replay_count(const Replay *r) { return r ? r->count : 0; }
size_t replay_bytes(const Replay *r) { return r ? r->capacity * r->stride : 0; }
int replay_range(const Replay *r, double *start, double *end) { if (!r || !r->count) return 0; if (start) *start = header(r, 0).time; if (end) *end = header(r, r->count - 1).time; return 1; }
int replay_seek(Replay *r, double time) {
    size_t lo = 0, hi;
    if (!r || !r->count || !isfinite(time)) return 0;
    hi = r->count;
    while (lo + 1 < hi) { size_t mid = lo + (hi - lo) / 2; if (header(r, mid).time <= time) lo = mid; else hi = mid; }
    r->cursor = lo; r->phase = 0; return 1;
}
void replay_play(Replay *r, int playing) { if (r) { r->playing = playing && r->count && r->cursor + 1 < r->count; r->phase = 0; } }
void replay_slow(Replay *r, int slow) { if (r && r->playing) { r->slow = !!slow; r->phase = 0; } }
void replay_advance(Replay *r, unsigned ticks) {
    size_t steps;
    if (!r || !r->playing || !r->count) return;
    if (r->slow) { steps = ticks / 4; r->phase += ticks % 4; steps += r->phase / 4; r->phase %= 4; } else steps = ticks;
    if (steps >= r->count - 1 - r->cursor) { r->cursor = r->count - 1; r->playing = 0; r->phase = 0; } else r->cursor += steps;
}
static float angle(float a, float b, float t) { const float pi = 3.14159265358979323846f; float d = fmodf(b - a, 2 * pi); if (d > pi) d -= 2 * pi; if (d < -pi) d += 2 * pi; return a + d * t; }
int replay_sample(const Replay *r, float t, ReplayFrame *out) {
    ReplayHeader a, b;
    if (!r || !r->count || !out) return 0;
    if (!(t >= 0)) t = 0;
    if (t > 1) t = 1;
    memset(out, 0, sizeof *out); a = header(r, r->cursor); b = header(r, r->cursor + (r->cursor + 1 < r->count));
    out->time = a.time + (b.time - a.time) * t; out->race_state = a.state; out->lap_marker = a.lap;
    memcpy(out->cars, slot(r, r->cursor) + sizeof a, r->cars * sizeof(ReplayCar));
    if (r->cursor + 1 < r->count) for (unsigned i = 0; i < r->cars; i++) {
        ReplayCar next, *c = &out->cars[i]; float d = 0;
        memcpy(&next, slot(r, r->cursor + 1) + sizeof a + i * sizeof next, sizeof next);
        for (int j = 0; j < 3; j++) { float x = next.pos[j] - c->pos[j]; d += x * x; }
        if (!(c->flags & REPLAY_PRESENT) || !(next.flags & REPLAY_PRESENT) || d > 225) continue;
        for (int j = 0; j < 3; j++) c->pos[j] += (next.pos[j] - c->pos[j]) * t;
        c->heading = angle(c->heading, next.heading, t); c->pitch = angle(c->pitch, next.pitch, t); c->roll = angle(c->roll, next.roll, t); c->steer = angle(c->steer, next.steer, t); c->spin = angle(c->spin, next.spin, t); c->speed += (next.speed - c->speed) * t;
        c->ride_z += (next.ride_z - c->ride_z) * t; c->body_roll = (int16_t)(c->body_roll + (next.body_roll - c->body_roll) * t);
        for (int j = 0; j < 4; j++) c->travel[j] = (int16_t)(c->travel[j] + (next.travel[j] - c->travel[j]) * t);
    }
    return 1;
}
static int marker(const Replay *r, size_t i) {
    double t = header(r, i).time;
    if (header(r, i).lap || i == 0) return 1;
    return floor((t - r->origin) / 5.0) > floor((header(r, i - 1).time - r->origin) / 5.0);
}
size_t replay_markers(const Replay *r, double *times, size_t capacity) {
    size_t n = 0;
    if (!r) return 0;
    for (size_t i = 0; i < r->count; i++) if (marker(r, i)) {
        if (times && n < capacity) times[n] = header(r, i).time;
        n++;
    }
    return n;
}
int replay_skip_back(Replay *r) {
    double now; size_t i;
    if (!r || !r->count) return 0;
    now = header(r, r->cursor).time; i = r->cursor;
    while (i) { --i; if (marker(r, i) && header(r, i).time <= now - 1.0) { r->cursor = i; r->phase = 0; return 1; } }
    return 0;
}
int replay_skip_forward(Replay *r) {
    if (!r || !r->count) return 0;
    for (size_t i = r->cursor + 1; i < r->count; i++) if (marker(r, i) && header(r, i).time > header(r, r->cursor).time) { r->cursor = i; r->phase = 0; return 1; }
    return 0;
}
float replay_fraction(const Replay *r, float alpha) {
    if (!r || !r->playing) return 0;
    return r->slow ? (r->phase + alpha) / 4 : alpha;
}
