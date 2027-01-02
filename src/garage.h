/* garage.h -- what is installed on each car, kept between sessions (garage.sav beside career.sav).
 *
 * Header-only, GL-free and data-free: tools/shop_test.c drives it. A record holds what the shops
 * installed, by intent (the request the shop made), so it can be replayed when the car is loaded
 * again. -1 means "never changed: keep the car's own". OpenUG2's own state (PROVENANCE CAR-04). */
#ifndef OPENUG2_GARAGE_H
#define OPENUG2_GARAGE_H

#include <math.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data_path.h"
#include "save_replace.h"
#include "save_text.h"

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
    int paint_name;              /* its name hash in the catalogue: a gloss and a metallic may share one colour; 0 not known */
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

static GarageFit *garage_find_exact(Garage *g, const char *car) {
    for (int i = 0; g && car && i < g->n; i++) if (!strcmp(g->fit[i].car, car)) return &g->fit[i];
    return NULL;
}
/* Else in any case: older files have car names as their folders were spelled. */
static GarageFit *garage_find(Garage *g, const char *car) {
    GarageFit *f = garage_find_exact(g, car);
    for (int i = 0; !f && g && car && i < g->n; i++) if (n2_path_equal(g->fit[i].car, car)) f = &g->fit[i];
    return f;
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
    int found = 0;
    for (GarageFit *f; (f = garage_find(g, car)) != NULL; found = 1) *f = g->fit[--g->n];
    return found;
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
        if (x->paint_name) fprintf(f, " finish %d", x->paint_name);
        fputc('\n', f);
    }
    return save_replace(f, tmp, path);
}

static int garage_colour_ok(const float c[3]) {
    for (int a = 0; a < 3; a++) if (!isfinite(c[a]) || c[a] < 0 || c[a] > 1) return 0;
    return 1;
}
static int garage_next(const char *p, const char *word) { return save_word(&p, word); }

/* 1 valid, 0 no file, -1 present but unreadable; all but 1 leave an empty garage. */
static int garage_load(Garage *g, const char *path) {
    garage_new(g);
    if (!path) return -1;
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    char line[512];
    int ok = save_line(f, line, sizeof line) == 1, rc = 0, have_current = 0;
    const char *p = line;
    ok = ok && save_word(&p, GARAGE_FILE_MAGIC) && save_end(p);
    while (ok && (rc = save_line(f, line, sizeof line)) > 0) {
        char name[64]; p = line; save_space(&p);
        if (!*p || *p == '#') continue;
        if (save_word(&p, "current")) {
            ok = !have_current && save_name(&p, name, sizeof name) && save_end(p) && garage_name_ok(name);
            if (ok) { strcpy(g->current, name); have_current = 1; }
            continue;
        }
        if (!save_word(&p, "car") || !save_name(&p, name, sizeof name) || !garage_name_ok(name) ||
            garage_find_exact(g, name) || g->n >= GARAGE_MAX_CARS) { ok = 0; break; }
        GarageFit x; garage_fit_clear(&x, name);
        ok = save_word(&p, "kit") && save_int(&p, &x.kit) && save_word(&p, "parts");
        for (int k = 0; k < GARAGE_PARTS_LISTED && ok; k++) ok = save_int(&p, &x.parts[k]) && x.parts[k] >= -1;
        ok = ok && save_word(&p, "wheel") && save_int(&p, &x.wheel_brand) && save_int(&p, &x.wheel_style);
        const char *colors[] = { "paint", "neon", "rim" };
        int *on[] = { &x.paint_on, &x.neon_on, &x.rim_on };
        float *rgb[] = { x.paint, x.neon, x.rim };
        for (int k = 0; k < 3 && ok; k++) {
            ok = save_word(&p, colors[k]) && save_int(&p, on[k]) && *on[k] >= -1 && *on[k] <= 1;
            for (int j = 0; j < 3 && ok; j++) {
                double value;
                ok = save_real(&p, &value) && value >= 0 && value <= 1;
                if (ok) rgb[k][j] = (float)value;
            }
        }
        ok = ok && save_word(&p, "vinyl") && save_int(&p, &x.vinyl) && save_word(&p, "perf") &&
             save_int(&p, &x.engine) && save_int(&p, &x.gearbox);
        if (ok && !save_end(p)) {
            ok = save_word(&p, "spec");
            for (int k = 0; k < 5 && ok; k++) ok = save_int(&p, &x.spec[k]) && x.spec[k] >= -1 && x.spec[k] <= 63;
        }
        if (ok && !save_end(p) && !garage_next(p, "performance")) {
            ok = save_word(&p, "vcol");
            for (int k = 0; k < 3 && ok; k++) ok = save_int(&p, &x.vcol[k]) && x.vcol[k] >= -1 && x.vcol[k] <= 59;
        }
        if (ok && !save_end(p) && !garage_next(p, "performance"))
            ok = save_word(&p, "wide") && save_int(&p, &x.parts[GARAGE_PARTS_LISTED]) && x.parts[GARAGE_PARTS_LISTED] >= -1;
        if (ok && !save_end(p)) {   /* the shop's further upgrades; files before them lack it */
            ok = save_word(&p, "performance");
            for (int k = 0; k < 10 && ok; k++) ok = save_int(&p, &x.performance[k]) && x.performance[k] >= 0 && x.performance[k] <= 3;
        }
        if (ok && !save_end(p)) ok = save_word(&p, "finish") && save_int(&p, &x.paint_name);
        ok = ok && save_end(p) && x.kit >= -1 && x.wheel_brand >= -1 && x.wheel_style >= -1 &&
             x.vinyl >= -1 && x.engine >= -1 && x.engine <= 3 && x.gearbox >= -1 && x.gearbox <= 3;
        if (ok) g->fit[g->n++] = x;
    }
    if (rc < 0) ok = 0;
    if (fclose(f)) ok = 0;
    if (ok) return 1;
    garage_new(g);
    return -1;
}

#endif
