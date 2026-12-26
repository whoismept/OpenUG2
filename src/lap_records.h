/* lap_records.h -- the player's best time per track: the Best Lap of Quick Race's track list.
 *
 * Header-only and GL-free (tools/lap_records_test.c). OpenUG2's own text file, laps.sav beside career.sav;
 * the retail save's records are not read. A circuit's record is one lap, any other course's the whole run;
 * drifting is scored, not timed, and keeps none. */
#ifndef OPENUG2_LAP_RECORDS_H
#define OPENUG2_LAP_RECORDS_H
#include <math.h>
#include <errno.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "save_replace.h"
#include "save_text.h"

#define LAP_BACKWARD 10000       /* added to the track id for its reverse direction */
#define LAP_RECORDS_MAX 512
#define LAP_RECORDS_MAGIC "openug2-laps 1"
typedef struct { int id; double seconds; } LapRecord;
typedef struct { int n; LapRecord r[LAP_RECORDS_MAX]; } LapRecords;

static double lap_record(const LapRecords *l, int id) {   /* 0 when the track has none */
    for (int i = 0; i < l->n; i++) if (l->r[i].id == id) return l->r[i].seconds;
    return 0;
}
static int lap_record_offer(LapRecords *l, int id, double seconds) {   /* 1 when it is a new record */
    if (id <= 0 || !isfinite(seconds) || seconds < 1 || seconds >= 36000) return 0;
    int i = 0;
    while (i < l->n && l->r[i].id != id) i++;
    if (i == LAP_RECORDS_MAX || (i < l->n && l->r[i].seconds <= seconds)) return 0;
    if (i == l->n) l->n++;
    l->r[i] = (LapRecord){ id, seconds };
    return 1;
}

/* One lap or run at a time: feed it every tick of a race with the race clock. Returns the time when the player
 * has just completed one, else 0. `lap` counts from 1 and stays at the last one when the race is finished. */
typedef struct { int lap; double from; } LapTimer;
static double lap_timer_step(LapTimer *t, int racing, int lap, int finished, int circuit, double elapsed) {
    if (!racing) { *t = (LapTimer){ 1, 0 }; return 0; }
    if (!finished && (!circuit || lap <= t->lap)) return 0;
    double s = elapsed - t->from;
    t->lap = lap; t->from = elapsed;
    return s;
}

static int lap_records_save(const LapRecords *l, const char *path) {
    char tmp[1024];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return 0;
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "%s\n", LAP_RECORDS_MAGIC);
    for (int i = 0; i < l->n; i++) fprintf(f, "track %d %.4f\n", l->r[i].id, l->r[i].seconds);
    return save_replace(f, tmp, path);
}
/* 1 loaded, 0 no file, -1 not this kind of file (leave it alone). */
static int lap_records_load(LapRecords *l, const char *path) {
    memset(l, 0, sizeof *l);
    if (!path) return -1;
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    char line[128]; int id; double s;
    int ok = save_line(f, line, sizeof line) == 1, rc = 0;
    const char *p = line;
    ok = ok && save_word(&p, LAP_RECORDS_MAGIC) && save_end(p);
    while (ok && (rc = save_line(f, line, sizeof line)) > 0) {
        p = line; save_space(&p);
        if (!*p || *p == '#') continue;
        ok = save_word(&p, "track") && save_int(&p, &id) && save_real(&p, &s) && save_end(p) &&
             !lap_record(l, id) && lap_record_offer(l, id, s);
    }
    if (rc < 0) ok = 0;
    if (fclose(f)) ok = 0;
    if (!ok) memset(l, 0, sizeof *l);
    return ok ? 1 : -1;
}
#endif
