#ifndef LOT_CUE_H
#define LOT_CUE_H
#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float start, duration, initial; int valid; } LotCue;

static int lot_cue_number(const char *s, float *value) {
    char *end;
    float v = strtof(s, &end);
    if (end == s || (*end && !(*end == 'f' && !end[1])) || !isfinite(v)) return 0;
    *value = v; return 1;
}
static int lot_cue_load(LotCue *cue, const unsigned char *data, size_t size, int leaving, int ticks) {
    LotCue result = {0, 0, 0, 0};
    int snaps = 0, moves = 0;
    if (!cue) return 0;
    *cue = result;
    if (!data || !size || size > 4194304 || ticks <= 0 || (leaving != 0 && leaving != 1)) return 0;
    if (data[size - 1] == 0) size--;
    for (size_t p = 0; p < size;) {
        char tok[7][128]; int n = 0, door = 0, extra = 0;
        size_t end = p;
        while (end < size && data[end] != '\n') { if (!data[end] || end - p >= 4096) return 0; end++; }
        while (p < end) {
            size_t len = 0, begin;
            while (p < end && isspace(data[p])) p++;
            begin = p;
            while (p < end && !isspace(data[p])) { p++; len++; }
            if (!len) break;
            if (len >= sizeof tok[0]) return 0;
            if (len == 13 && !memcmp(data + begin, "DOOR_POSITION", 13)) door = 1;
            if (n < 7) { memcpy(tok[n], data + begin, len); tok[n++][len] = 0; }
            else extra = 1;
        }
        if (door) {
            float frame, target, duration;
            if (n != 6 || extra || strcmp(tok[0], "EVENT:") || strcmp(tok[2], "WORLD_MESSAGE") ||
                strcmp(tok[3], "DOOR_POSITION") || !lot_cue_number(tok[1], &frame) ||
                !lot_cue_number(tok[4], &target) || !lot_cue_number(tok[5], &duration) ||
                frame < 0 || (double)frame * 2 >= ticks || duration < 0) return 0;
            if (frame == 0 && duration == 0 && target == (float)leaving) { snaps++; result.initial = target; }
            else if (frame > 0 && duration > 0 && target == (float)(1 - leaving)) {
                moves++; result.start = frame; result.duration = duration;
            } else return 0;
        }
        p = end < size ? end + 1 : end;
    }
    /* The opening instruction extends beyond the arrival shot. The separate
       exit track sets the initial position again before closing. */
    if (snaps != 1 || moves != 1 || (leaving && (double)result.start + result.duration > ticks * .5)) return 0;
    result.valid = 1; *cue = result; return 1;
}
static float lot_cue_open(const LotCue *cue, int tick) {
    if (!cue || !cue->valid) return 0;
    float t = ((tick > 0 ? (float)tick : 0.0f) * 0.5f - cue->start) / cue->duration;
    if (t < 0) t = 0; else if (t > 1) t = 1;
    return cue->initial + (1.0f - 2.0f * cue->initial) * t;
}
#endif
