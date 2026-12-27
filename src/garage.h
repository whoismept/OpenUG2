/* garage.h -- what is installed on each car, kept between sessions (garage.sav beside career.sav).
 *
 * Header-only, GL-free and data-free: tools/shop_test.c drives it. A record holds what the shops
 * installed, by intent (the request the shop made), so it can be replayed when the car is loaded
 * again. -1 means "never changed: keep the car's own". OpenUG2's own state (PROVENANCE CAR-04). */
#ifndef OPENUG2_GARAGE_H
#define OPENUG2_GARAGE_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "save_replace.h"

#define GARAGE_MAX_CARS 64
#define GARAGE_PARTS 12          /* N2_PART_COUNT */
#define GARAGE_PARTS_LISTED 11   /* those after "parts" in the file; the wide body came later, as " wide n" */
#define GARAGE_KIT_CLEARS 8      /* N2_PART_SPOILER: a kit resets the slots before it */
#define GARAGE_FILE_MAGIC "openug2-garage 1"

typedef struct {
    char car[32];
    int kit;                     /* -1 unchanged */
    int parts[GARAGE_PARTS];     /* -1 unchanged */
    int wheel_brand, wheel_style;
    int paint_on; float paint[3];   /* paint_on -1 unchanged, 0 stock, 1 custom */
    int neon_on; float neon[3];
    int rim_on; float rim[3];
    int vinyl;                   /* -1 unchanged, 0 none, n catalogue entry */
    int performance[10];         /* SHOP_PERF_*: additional categories, 0 stock */
    int engine, gearbox;         /* -1 unchanged, 0..3 */
    int spec[5];                 /* Car Specialties (SPEC_*): -1 unchanged, else the option */
    int vcol[3];                 /* the vinyl's colours, places in the 60 of the catalogue; -1 unchanged */
} GarageFit;

typedef struct {
    char current[32];            /* car last driven */
    int n;
    GarageFit fit[GARAGE_MAX_CARS];
} Garage;

static void garage_fit_clear(GarageFit *f, const char *car) {
    memset(f, 0, sizeof *f);
    size_t n = car ? strlen(car) : 0;
    if (n >= sizeof f->car) n = sizeof f->car - 1;
    if (n) memcpy(f->car, car, n);
    f->car[n] = 0;
    f->kit = -1;
    for (int p = 0; p < GARAGE_PARTS; p++) f->parts[p] = -1;
    f->wheel_brand = f->wheel_style = -1;
    f->paint_on = f->neon_on = f->rim_on = -1;
    f->vinyl = f->engine = f->gearbox = -1;
    for (int s = 0; s < 5; s++) f->spec[s] = -1;
    f->vcol[0] = f->vcol[1] = f->vcol[2] = -1;
}

static void garage_new(Garage *g) { memset(g, 0, sizeof *g); }

static int garage_name_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n >= 32) return 0;
    for (size_t i = 0; i < n; i++) if (s[i] <= ' ' || s[i] > '~') return 0;
    return 1;
}

static GarageFit *garage_find(Garage *g, const char *car) {
    for (int i = 0; g && car && i < g->n; i++) if (!strcmp(g->fit[i].car, car)) return &g->fit[i];
    return NULL;
}
/* The car's record, created when missing; NULL for a bad name or a full garage. */
static GarageFit *garage_fit(Garage *g, const char *car) {
    GarageFit *f = garage_find(g, car);
    if (f || !g || !garage_name_ok(car) || g->n >= GARAGE_MAX_CARS) return f;
    f = &g->fit[g->n++];
    garage_fit_clear(f, car);
    return f;
}

static int garage_remove(Garage *g, const char *car) {   /* 1 when the car had a record */
    GarageFit *f = garage_find(g, car);
    if (!f) return 0;
    *f = g->fit[--g->n];
    return 1;
}

/* A body kit replaces the slots it covers, as the engine does. */
static void garage_set_kit(GarageFit *f, int kit) {
    if (!f) return;
    f->kit = kit;
    for (int p = 0; p < GARAGE_KIT_CLEARS; p++) if (p != 6 && p != 7) f->parts[p] = 0;   /* engine, audio kept */
}

static int garage_save(const Garage *g, const char *path) {
    char tmp[1024];
    if (!g || !path || snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return 0;
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "%s\n", GARAGE_FILE_MAGIC);
    if (g->current[0]) fprintf(f, "current %s\n", g->current);
    for (int i = 0; i < g->n; i++) {
        const GarageFit *x = &g->fit[i];
        fprintf(f, "car %s kit %d parts", x->car, x->kit);
        for (int p = 0; p < GARAGE_PARTS_LISTED; p++) fprintf(f, " %d", x->parts[p]);
        fprintf(f, " wheel %d %d paint %d %.4f %.4f %.4f neon %d %.4f %.4f %.4f rim %d %.4f %.4f %.4f vinyl %d perf %d %d",
                x->wheel_brand, x->wheel_style, x->paint_on, x->paint[0], x->paint[1], x->paint[2],
                x->neon_on, x->neon[0], x->neon[1], x->neon[2], x->rim_on, x->rim[0], x->rim[1], x->rim[2],
                x->vinyl, x->engine, x->gearbox);
        fprintf(f, " spec %d %d %d %d %d", x->spec[0], x->spec[1], x->spec[2], x->spec[3], x->spec[4]);
        fprintf(f, " vcol %d %d %d wide %d", x->vcol[0], x->vcol[1], x->vcol[2], x->parts[GARAGE_PARTS_LISTED]);
        fprintf(f, " performance");
        for (int c = 0; c < 10; c++) fprintf(f, " %d", x->performance[c]);
        fputc('\n', f);
    }
    return save_replace(f, tmp, path);
}

static int garage_colour_ok(const float c[3]) {
    for (int a = 0; a < 3; a++) if (!isfinite(c[a]) || c[a] < 0 || c[a] > 1) return 0;
    return 1;
}

/* 1 valid, 0 no file, -1 present but unreadable; all but 1 leave an empty garage. */
static int garage_load(Garage *g, const char *path) {
    garage_new(g);
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f) return 0;
    char line[512];
    int ok = fgets(line, sizeof line, f) && !strncmp(line, GARAGE_FILE_MAGIC, strlen(GARAGE_FILE_MAGIC));
    while (ok && fgets(line, sizeof line, f)) {
        char name[64]; int used = 0;
        if (line[0] == '\n' || line[0] == '#') continue;
        if (sscanf(line, "current %63s", name) == 1) { ok = garage_name_ok(name); if (ok) memcpy(g->current, name, strlen(name) + 1); continue; }
        if (sscanf(line, "car %63s kit %*d parts%n", name, &used) < 1 || !used || !garage_name_ok(name) ||
            garage_find(g, name) || g->n >= GARAGE_MAX_CARS) { ok = 0; break; }
        GarageFit x; garage_fit_clear(&x, name);
        const char *p = line + used;
        sscanf(line, "car %*s kit %d", &x.kit);
        int n = 0;
        for (int k = 0; k < GARAGE_PARTS_LISTED && ok; k++) { if (sscanf(p, "%d%n", &x.parts[k], &n) != 1) ok = 0; p += n; }
        if (ok && sscanf(p, " wheel %d %d paint %d %f %f %f neon %d %f %f %f rim %d %f %f %f vinyl %d perf %d %d",
                         &x.wheel_brand, &x.wheel_style, &x.paint_on, &x.paint[0], &x.paint[1], &x.paint[2],
                         &x.neon_on, &x.neon[0], &x.neon[1], &x.neon[2], &x.rim_on, &x.rim[0], &x.rim[1], &x.rim[2],
                         &x.vinyl, &x.engine, &x.gearbox) != 17) ok = 0;
        const char *sp = ok ? strstr(p, " spec ") : NULL;   /* optional: files before the specialties lack it */
        if (sp && sscanf(sp, " spec %d %d %d %d %d", &x.spec[0], &x.spec[1], &x.spec[2], &x.spec[3], &x.spec[4]) != 5) ok = 0;
        const char *pp = ok ? strstr(p, " performance") : NULL;
        if (pp) {
            pp += strlen(" performance");
            for (int c = 0; ok && c < 10; c++) {
                pp += strspn(pp, " \t\r\n");
                if (*pp < '0' || *pp > '3') { ok = 0; break; }
                x.performance[c] = *pp++ - '0';
                if (*pp && !strchr(" \t\r\n", *pp)) ok = 0;
            }
            if (pp[strspn(pp, " \t\r\n")]) ok = 0;
        }
        for (int s = 0; ok && s < 5; s++) if (x.spec[s] < -1 || x.spec[s] > 63) ok = 0;
        const char *vc = ok ? strstr(p, " vcol ") : NULL;   /* optional too */
        if (vc && sscanf(vc, " vcol %d %d %d", &x.vcol[0], &x.vcol[1], &x.vcol[2]) != 3) ok = 0;
        for (int s = 0; ok && s < 3; s++) if (x.vcol[s] < -1 || x.vcol[s] > 59) ok = 0;
        const char *wb = ok ? strstr(p, " wide ") : NULL;
        if (wb && (sscanf(wb, " wide %d", &x.parts[GARAGE_PARTS_LISTED]) != 1 || x.parts[GARAGE_PARTS_LISTED] < -1)) ok = 0;
        if (ok && (x.kit < -1 || x.engine < -1 || x.engine > 3 || x.gearbox < -1 || x.gearbox > 3 ||
                   !garage_colour_ok(x.paint) || !garage_colour_ok(x.neon) || !garage_colour_ok(x.rim))) ok = 0;
        if (ok) g->fit[g->n++] = x;
    }
    fclose(f);
    if (ok) return 1;
    garage_new(g);
    return -1;
}

#endif
