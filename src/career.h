/* career.h -- OpenUG2's own career state: bank balance and event results.
 *
 * Header-only, GL-free and data-free: tools/career_test.c drives it directly.
 * This is not the retail career. The retail save's career region is opaque and
 * stays untouched (settings.c preserves it); this state lives in its own text
 * file next to camera.cfg (PROVENANCE[CAR-04]). Payouts and the starting balance
 * are guesses, listed in docs/PROVENANCE.md as CAR-01..03. */
#ifndef OPENUG2_CAREER_H
#define OPENUG2_CAREER_H

#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data_path.h"
#include "save_replace.h"
#include "save_text.h"

#define CAREER_MAX_EVENTS 512
#define CAREER_MAX_OWNED 1024
#define CAREER_KEY 48   /* owned-item key: letters, digits and _ - . / only */
#define CAREER_FILE_MAGIC "openug2-career 1"

typedef struct { uint32_t id; int best_place, wins, starts; } CareerEvent;

typedef struct {
    int64_t money;
    int nevents;
    CareerEvent events[CAREER_MAX_EVENTS];
    int nowned;
    char owned[CAREER_MAX_OWNED][CAREER_KEY];   /* bought shop items and cars */
} Career;

static void career_new(Career *c) {
    memset(c, 0, sizeof *c);
    c->money = 0;   /* PROVENANCE[CAR-01]: starting balance is a guess */
}

static const CareerEvent *career_event(const Career *c, uint32_t id) {
    for (int i = 0; c && i < c->nevents; i++)
        if (c->events[i].id == id) return &c->events[i];
    return NULL;
}

static int career_event_won(const Career *c, uint32_t id) {
    const CareerEvent *e = career_event(c, id);
    return e && e->wins > 0;
}

static int career_wins(const Career *c) {
    int n = 0;
    for (int i = 0; c && i < c->nevents; i++) n += c->events[i].wins > 0;
    return n;
}

/* PROVENANCE[CAR-02]: only a win pays, by race kind; the amounts are guesses.
 * PROVENANCE[CAR-03]: winning an event again pays a quarter. */
static int career_payout(int kind, int place, int already_won) {
    /* indexed by race.h's N2_RACE_*: circuit, sprint, drag, drift, Street X, URL */
    static const int first[] = { 0, 400, 300, 250, 350, 400, 1000 };
    if (place != 1 || kind < 1 || kind > 6) return 0;
    return already_won ? first[kind] / 4 : first[kind];
}

/* Record a finished event and bank its payout. place is 1-based; failed is a
 * blown engine or wreck, which counts as a start and nothing else. Returns the
 * money added, or -1 when the event table is full or the input is invalid. */
static int career_race_result(Career *c, uint32_t id, int kind, int place, int failed) {
    if (!c || id == 0 || place < 1) return -1;
    CareerEvent *e = (CareerEvent *)career_event(c, id);
    if (!e) {
        if (c->nevents >= CAREER_MAX_EVENTS) return -1;
        e = &c->events[c->nevents++];
        memset(e, 0, sizeof *e);
        e->id = id;
    }
    if (e->starts == INT_MAX || (!failed && place == 1 && e->wins == INT_MAX)) return -1;
    e->starts++;
    if (failed) return 0;
    int pay = career_payout(kind, place, e->wins > 0);
    if (!e->best_place || place < e->best_place) e->best_place = place;
    if (place == 1) e->wins++;
    if (pay > INT64_MAX - c->money) pay = (int)(INT64_MAX - c->money);
    c->money += pay;
    return pay;
}

static int career_key_valid(const char *key) {
    size_t n = key ? strlen(key) : 0;
    if (n == 0 || n >= CAREER_KEY) return 0;
    for (size_t i = 0; i < n; i++) {
        char ch = key[i];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
              ch == '_' || ch == '-' || ch == '.' || ch == '/')) return 0;
    }
    return 1;
}

/* In any case: older files have car names as their folders were spelled. */
static int career_owns(const Career *c, const char *key) {
    for (int i = 0; c && key && i < c->nowned; i++)
        if (n2_path_equal(c->owned[i], key)) return 1;
    return 0;
}

/* Record ownership without charging (the starting car, a prize). 1 on success. */
static int career_grant(Career *c, const char *key) {
    if (!c || !career_key_valid(key)) return 0;
    if (career_owns(c, key)) return 1;
    if (c->nowned >= CAREER_MAX_OWNED) return 0;
    memcpy(c->owned[c->nowned++], key, strlen(key) + 1);   /* valid keys fit */
    return 1;
}

/* Forget an owned key. 1 when it was there. */
static int career_revoke(Career *c, const char *key) {
    int found = 0;
    for (int i = 0; c && key && i < c->nowned; i++) {
        if (!n2_path_equal(c->owned[i], key)) continue;
        memmove(c->owned[i], c->owned[i + 1], (size_t)(c->nowned - i - 1) * sizeof c->owned[0]);
        c->nowned--; i--; found = 1;   /* an older file may have it in two spellings */
    }
    return found;
}

/* The opening of a new career (CAR-05): Rachel's 350Z is borrowed until the player has chosen a first car
 * at a car lot. The key marks the loan; the first six car records of GLOBALB are the cars to choose from. */
#define CAREER_LOAN_KEY "INTRO/350Z"
#define CAREER_LOAN_CAR "350Z"
static const char *const career_starters[] = { "PEUGOT", "FOCUS", "COROLLA", "240SX", "MIATA", "CIVIC" };
#define CAREER_STARTERS ((int)(sizeof career_starters / sizeof career_starters[0]))
static int career_on_loan(const Career *c) { return career_owns(c, CAREER_LOAN_KEY); }
/* Bookkeeping keys do not count as a starting car. */
static int career_has_car(const Career *c) {
    if (career_on_loan(c)) return 1;
    for (int i = 0; c && i < c->nowned; i++)
        if (!strncmp(c->owned[i], "CAR/", 4)) return 1;
    return 0;
}
/* The first car: owned, and the loan is over. */
static int career_choose_first_car(Career *c, const char *car_key) {
    if (!career_on_loan(c) || !career_grant(c, car_key)) return 0;
    return career_revoke(c, CAREER_LOAN_KEY);
}

/* Buy an item once. CAREER_BUY_OWNED: already owned, nothing charged.
 * CAREER_BUY_DONE: charged and recorded. CAREER_BUY_FUNDS: balance too low.
 * CAREER_BUY_FAIL: invalid key or price, or the owned list is full. */
enum { CAREER_BUY_FAIL, CAREER_BUY_FUNDS, CAREER_BUY_OWNED, CAREER_BUY_DONE };
static int career_buy(Career *c, const char *key, int64_t price) {
    if (!c || !career_key_valid(key) || price < 0) return CAREER_BUY_FAIL;
    if (career_owns(c, key)) return CAREER_BUY_OWNED;
    if (c->nowned >= CAREER_MAX_OWNED) return CAREER_BUY_FAIL;
    if (price > c->money) return CAREER_BUY_FUNDS;
    c->money -= price;
    career_grant(c, key);
    return CAREER_BUY_DONE;
}

/* 1 and the balance drops if it covers the price; otherwise 0 and no change. */
static int career_spend(Career *c, int64_t price) {
    if (!c || price < 0 || price > c->money) return 0;
    c->money -= price;
    return 1;
}

static int career_path(char *out, size_t cap) {
    const char *d = getenv("OPENUG2_CONFIG_DIR");
    if (d && *d) return snprintf(out, cap, "%s/career.sav", d) < (int)cap;
    d = getenv("XDG_CONFIG_HOME");
    if (d && *d) return snprintf(out, cap, "%s/openug2/career.sav", d) < (int)cap;
    d = getenv("HOME");
    if (d && *d) return snprintf(out, cap, "%s/.config/openug2/career.sav", d) < (int)cap;
    return 0;
}

/* Written to a sibling file first, so a crash or power cut keeps the old save. */
static int career_save(const Career *c, const char *path) {
    char tmp[1024];
    if (!c || !path || snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return 0;
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "%s\nmoney %lld\n", CAREER_FILE_MAGIC, (long long)c->money);
    for (int i = 0; i < c->nevents; i++)
        fprintf(f, "event %u %d %d %d\n", (unsigned)c->events[i].id, c->events[i].best_place,
                c->events[i].wins, c->events[i].starts);
    for (int i = 0; i < c->nowned; i++) fprintf(f, "own %s\n", c->owned[i]);
    return save_replace(f, tmp, path);
}

/* 1 on a valid file, 0 when there is none, -1 when one exists but cannot be
 * read. All but 1 leave a new career. On -1 the caller should not save over
 * the file: it may hold progress a later version or a hand repair can recover. */
static int career_load(Career *c, const char *path) {
    career_new(c);
    if (!path) return -1;
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    char line[128];
    int ok = save_line(f, line, sizeof line) == 1;
    const char *p = line;
    ok = ok && save_word(&p, CAREER_FILE_MAGIC) && save_end(p);
    int have_money = 0, rc = 0;
    while (ok && (rc = save_line(f, line, sizeof line)) > 0) {
        p = line; save_space(&p);
        if (!*p || *p == '#') continue;
        if (save_word(&p, "money")) {
            long long money;
            if (have_money || !save_number(&p, 0, INT64_MAX, &money) || !save_end(p)) ok = 0;
            else { c->money = money; have_money = 1; }
        } else if (save_word(&p, "event")) {
            long long id; int best, wins, starts;
            if (!save_number(&p, 1, UINT32_MAX, &id) || !save_int(&p, &best) || !save_int(&p, &wins) ||
                !save_int(&p, &starts) || !save_end(p) || best < 0 || wins < 0 || starts < wins ||
                career_event(c, (uint32_t)id) || c->nevents >= CAREER_MAX_EVENTS) ok = 0;
            else c->events[c->nevents++] = (CareerEvent){ (uint32_t)id, best, wins, starts };
        } else if (save_word(&p, "own")) {
            char key[CAREER_KEY + 1];
            if (!save_name(&p, key, sizeof key) || !save_end(p) || !career_key_valid(key) ||
                c->nowned >= CAREER_MAX_OWNED) ok = 0;
            for (int i = 0; ok && i < c->nowned; i++) if (!strcmp(c->owned[i], key)) ok = 0;   /* listed twice */
            if (ok) memcpy(c->owned[c->nowned++], key, strlen(key) + 1);
        } else ok = 0;
    }
    if (rc < 0) ok = 0;
    if (fclose(f)) ok = 0;
    if (ok && have_money) return 1;
    career_new(c);
    return -1;
}

#endif
