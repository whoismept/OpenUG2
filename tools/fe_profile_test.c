/* Synthetic save fixtures only; no game data or window. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "career_host.h"
#include "controls_sdl.h"
#include "controls_store.h"

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "wb"); assert(f);
    assert(fputs(text, f) >= 0); assert(fclose(f) == 0);
}
static void intact(const char *path, const char *text) {
    char buf[128] = ""; FILE *f = fopen(path, "rb"); assert(f);
    size_t n = fread(buf, 1, sizeof buf - 1, f); assert(!ferror(f));
    assert(fclose(f) == 0); assert(n == strlen(text) && !strcmp(buf, text));
}
static void saves(CareerHost *h, int money, const char *car, double lap) {
    h->career.money = money;
    assert(career_grant(&h->career, "CAR/SYNTHETIC"));
    assert(career_save(&h->career, h->career_file));
    strcpy(h->garage.current, car);
    GarageFit *fit = garage_fit(&h->garage, car); assert(fit); fit->kit = money;
    assert(garage_save(&h->garage, h->garage_file));
    assert(lap_record_offer(&h->laps, 7123, lap));
    assert(lap_records_save(&h->laps, h->laps_file));
}
int main(void) {
    char root[] = "build/profile-test-XXXXXX"; assert(mkdtemp(root));
    char file[512], alpha[512], beta[512], path[600];
    snprintf(file, sizeof file, "%s/career.sav", root);
    setenv("HOME", root, 1); unsetenv("XDG_DATA_HOME"); unsetenv("XDG_CONFIG_HOME");
    setenv("LOCALAPPDATA", root, 1); setenv("USERPROFILE", root, 1);
    assert(SDL_Init(SDL_INIT_JOYSTICK) == 0);
    CxInput input; cx_init(&input);
    input.b.kb.e[0].key = SDL_SCANCODE_F13;
    assert(cx_save(&input) == 0);
    FeProfile p; assert(fep_init(&p, file, 1));
    assert(p.count == 1 && !strcmp(p.active, FEP_LEGACY));
    CareerHost *legacy = ch_load(&p, FEP_LEGACY); assert(legacy);
    saves(legacy, 101, "SYNTH_A", 71.25);
    assert(fep_new(&p, "Alpha") && fep_new(&p, "Beta"));
    assert(!fep_new(&p, "Alpha") && !fep_new(&p, "../escape") && !fep_new(&p, FEP_LEGACY));
    const char *invalid[] = { "alpha", "player", "CON", "con.txt", "LPT9", "NUL", ".hidden", "bad.", "bad ", "caf\xc3\xa9" };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) assert(!fep_new(&p, invalid[i]));
    assert(fep_directory(&p, "Alpha", alpha, sizeof alpha));
    assert(fep_directory(&p, "Beta", beta, sizeof beta));
    assert(!fep_directory(&p, "Missing", path, sizeof path));
    CareerHost *a = ch_load(&p, "Alpha"), *b = ch_load(&p, "Beta"); assert(a && b);
    assert(!a->saved && a->career.money == 0 && !a->garage.n && !a->laps.n);
    saves(a, 202, "SYNTH_B", 62.5); saves(b, 303, "SYNTH_C", 83.75);
    assert(cx_profile(&input, alpha, 1));
    assert(input.b.kb.e[0].key != SDL_SCANCODE_F13);
    input.b.pad[0].present = 1; input.b.pad[0].guid[0] = 23;
    input.b.pad[0].info.buttons = 12;
    cb_pad_defaults(&input.b.pad[0].dev, &input.b.pad[0].info);
    input.b.pad[0].dev.binding[0] = 7;
    input.b.kb.e[0].key = SDL_SCANCODE_F14;
    /* The options pages edit this selected profile and cx_save persists it. */
    input.profile->audio.master = .35f;
    input.profile->audio.sfx = .6f;
    input.profile->gameplay.speedo_units = 0;
    input.profile->player[0].gauges = 0;
    assert(cx_save(&input) == 0);
    assert(cx_profile(&input, beta, 1));
    assert(input.b.kb.e[0].key != SDL_SCANCODE_F14);
    assert(input.profile->audio.master != .35f && input.profile->player[0].gauges);
    assert(input.profile->gameplay.speedo_units == 1);
    input.b.pad[0].dev.binding[0] = 9;
    input.b.kb.e[0].key = SDL_SCANCODE_F15; assert(cx_save(&input) == 0);
    assert(cx_profile(&input, alpha, 1)); assert(input.b.kb.e[0].key == SDL_SCANCODE_F14);
    assert(input.b.pad[0].dev.binding[0] == 7);
    assert(input.profile->audio.master == .35f && input.profile->audio.sfx == .6f);
    assert(!input.profile->gameplay.speedo_units && !input.profile->player[0].gauges);
    assert(cx_profile(&input, NULL, 1)); assert(input.b.kb.e[0].key == SDL_SCANCODE_F13);
    free(a); free(b); a = ch_load(&p, "Alpha"); b = ch_load(&p, "Beta"); assert(a && b);
    assert(a->career.money == 202 && b->career.money == 303);
    assert(!strcmp(a->garage.current, "SYNTH_B") && a->garage.fit[0].kit == 202);
    assert(lap_record(&a->laps, 7123) == 62.5 && lap_record(&b->laps, 7123) == 83.75);
    Career c; assert(career_load(&c, file) == 1 && c.money == 101); /* downgrade path */
    Garage g; snprintf(path, sizeof path, "%s/garage.sav", root);
    assert(garage_load(&g, path) == 1 && !strcmp(g.current, "SYNTH_A"));
    /* older files have car names as their folders were spelled, perhaps in two ways */
    Garage cases = {0}; garage_fit_clear(&cases.fit[0], "synth_c"); garage_fit_clear(&cases.fit[1], "SYNTH_C");
    cases.n = 2; cases.fit[0].kit = 1; cases.fit[1].kit = 2;
    snprintf(path, sizeof path, "%s/cases.sav", root);
    assert(garage_save(&cases, path) && garage_load(&g, path) == 1 && g.n == 2);
    assert(garage_find(&g, "SYNTH_C")->kit == 2 && garage_find(&g, "synth_c")->kit == 1);
    assert(garage_find(&g, "Synth_C") && !garage_find(&g, "SYNTH_D"));
    assert(garage_remove(&g, "SYNTH_C") && g.n == 0);
    remove(path);
    LapRecords laps; snprintf(path, sizeof path, "%s/laps.sav", root);
    assert(lap_records_load(&laps, path) == 1 && lap_record(&laps, 7123) == 71.25);

    CareerHost *live = ch_load(&p, FEP_LEGACY); assert(live);
    ChBinding binding = { &live->career, &live->garage, &live->laps, &input,
        live->career_file, live->garage_file, live->laps_file, &live->saved, &live->custom, live->custom_file };
    /* Equal-size customized garages remain isolated across profile switches. */
    assert(garage_fit(&a->custom, "CUSTOM_A")); assert(garage_save(&a->custom, a->custom_file));
    assert(garage_fit(&b->custom, "CUSTOM_B")); assert(garage_save(&b->custom, b->custom_file));
    assert(garage_fit(&legacy->custom, "CUSTOM_LEGACY")); assert(garage_save(&legacy->custom, legacy->custom_file));
    assert(ch_change(&p, "Alpha", CH_LOAD, &binding));
    assert(live->custom.n == 1 && garage_find(&live->custom, "CUSTOM_A"));
    assert(!strcmp(live->custom_file, a->custom_file));
    assert(ch_change(&p, "Beta", CH_LOAD, &binding));
    assert(live->custom.n == 1 && garage_find(&live->custom, "CUSTOM_B"));
    assert(!garage_find(&live->custom, "CUSTOM_A") && !strcmp(live->custom_file, b->custom_file));
    garage_find(&live->custom, "CUSTOM_B")->kit = 3;
    assert(garage_save(&live->custom, live->custom_file));
    assert(ch_change(&p, FEP_LEGACY, CH_LOAD, &binding));
    assert(live->custom.n == 1 && garage_find(&live->custom, "CUSTOM_LEGACY"));
    assert(ch_change(&p, "Alpha", CH_LOAD, &binding));
    assert(live->custom.n == 1 && garage_find(&live->custom, "CUSTOM_A"));
    assert(live->career.money == 202 && input.b.kb.e[0].key == SDL_SCANCODE_F14);
    char last[ST_NAME_MAX + 1];
    assert(fep_last(&p, last) && !strcmp(last, "Alpha"));
    snprintf(path, sizeof path, "%s/active-profile", root);
    intact(path, "Alpha\n");
    put(path, "../escape\n"); assert(!fep_last(&p, last));
    put(path, "Alpha\nextra\n"); assert(!fep_last(&p, last));
    assert(unlink(path) == 0 && symlink("missing", path) == 0);
    assert(!fep_last(&p, last) && !fep_remember(&p)); assert(unlink(path) == 0);
    assert(fep_remember(&p));
    assert(!ch_change(&p, "NeverCreated", -1, &binding));
    assert(!fep_directory(&p, "NeverCreated", path, sizeof path));
    assert(ch_change(&p, FEP_LEGACY, CH_LOAD, &binding));
    assert(ch_change(&p, "Gamma", CH_CREATE, &binding));
    assert(!strcmp(p.active, "Gamma") && !live->saved && live->career.money == 0 && !live->garage.n && !live->laps.n);
    assert(input.b.kb.e[0].key != SDL_SCANCODE_F13);
    assert(ch_change(&p, FEP_LEGACY, CH_LOAD, &binding));
    assert(ch_change(&p, "Gamma", CH_DELETE, &binding));
    assert(!strcmp(p.active, FEP_LEGACY) && live->career.money == 101);
    assert(!ch_load(&p, "Gamma"));
    /* Failure in any member refuses the bundle and preserves both the bytes and live controls. */
    const char *bad = "future-save-version\n";
    const char *members[] = { a->career_file, a->garage_file, a->laps_file };
    for (int i = 0; i < 3; i++) {
        put(members[i], bad); assert(!ch_load(&p, "Alpha"));
        assert(!ch_change(&p, "Alpha", CH_LOAD, &binding));
        assert(!ch_change(&p, "Alpha", CH_DELETE, &binding));
        assert(live->career.money == 101 && !strcmp(p.active, FEP_LEGACY));
        intact(members[i], bad);
        assert(input.b.kb.e[0].key == SDL_SCANCODE_F13 && legacy->career.money == 101);
        assert(career_save(&a->career, a->career_file)); assert(garage_save(&a->garage, a->garage_file));
        assert(lap_records_save(&a->laps, a->laps_file));
    }
    /* Damaged numeric tokens must not wrap, truncate or load a partial bundle. */
    const char *bad_career[] = {
        "openug2-career 10\nmoney 1\n", "openug2-career 1\nmoney 1 junk\n",
        "openug2-career 1\nmoney 99999999999999999999999999\n",
        "openug2-career 1\nmoney 1\nmoney 2\n",
        "openug2-career 1\nmoney 1\nevent 4294967296 1 1 1\n",
        "openug2-career 1\nmoney 1\nevent 1 999999999999999999999999 1 1\n"
    };
    for (size_t i = 0; i < sizeof bad_career / sizeof *bad_career; i++) {
        put(a->career_file, bad_career[i]); assert(!ch_change(&p, "Alpha", CH_LOAD, &binding));
        assert(live->career.money == 101 && !strcmp(p.active, FEP_LEGACY));
        intact(a->career_file, bad_career[i]);
    }
    assert(career_save(&a->career, a->career_file));
    Career limits; career_new(&limits); limits.money = INT64_MAX;
    assert(career_race_result(&limits, 1, 1, 1, 0) == 0 && limits.money == INT64_MAX);
    limits.events[0].starts = limits.events[0].wins = INT_MAX;
    assert(career_race_result(&limits, 1, 1, 1, 0) == -1 && limits.events[0].starts == INT_MAX);
    const char *bad_laps[] = { "openug2-laps 10\n", "openug2-laps 1\ntrack 2147483648 10\n",
        "openug2-laps 1\ntrack 1 nan\n", "openug2-laps 1\ntrack 1 10 junk\n",
        "openug2-laps 1\ntrack 1 10\ntrack 1 9\n" };
    for (size_t i = 0; i < sizeof bad_laps / sizeof *bad_laps; i++) {
        put(a->laps_file, bad_laps[i]); assert(!ch_load(&p, "Alpha")); intact(a->laps_file, bad_laps[i]);
    }
    assert(lap_records_save(&a->laps, a->laps_file));
    const char *bad_garage[] = { "openug2-garage 10\n", "openug2-garage 1\ncurrent A junk\n",
        "openug2-garage 1\ncar A kit 999999999999999999999999999 parts\n" };
    for (size_t i = 0; i < sizeof bad_garage / sizeof *bad_garage; i++) {
        put(a->garage_file, bad_garage[i]); assert(!ch_load(&p, "Alpha")); intact(a->garage_file, bad_garage[i]);
    }
    assert(garage_save(&a->garage, a->garage_file));
    /* A bad custom save or sibling blocks the whole switch without altering live data. */
    put(a->custom_file, "future-save-version\n");
    assert(!ch_change(&p, "Alpha", CH_LOAD, &binding));
    assert(!strcmp(p.active, FEP_LEGACY) && garage_find(&live->custom, "CUSTOM_LEGACY"));
    intact(a->custom_file, "future-save-version\n");
    assert(unlink(a->custom_file) == 0);
    assert(symlink("missing", a->custom_file) == 0);
    assert(!ch_change(&p, "Alpha", CH_LOAD, &binding)); assert(unlink(a->custom_file) == 0);
    snprintf(path, sizeof path, "%s.tmp", a->custom_file);
    assert(symlink("missing", path) == 0);
    assert(!ch_change(&p, "Alpha", CH_LOAD, &binding)); assert(unlink(path) == 0);
    assert(ch_change(&p, "Alpha", CH_LOAD, &binding));
    assert(!live->custom.n); /* missing custom.sav starts empty */
    assert(ch_change(&p, FEP_LEGACY, CH_LOAD, &binding));
    assert(garage_save(&a->custom, a->custom_file));
    /* NUL bytes cannot conceal a second version or an extra token. */
    FILE *nul = fopen(a->career_file, "wb"); assert(nul);
    const char hidden[] = "openug2-career 1\nmoney 1\0junk\n";
    assert(fwrite(hidden, 1, sizeof hidden - 1, nul) == sizeof hidden - 1 && fclose(nul) == 0);
    assert(!ch_load(&p, "Alpha")); assert(career_save(&a->career, a->career_file));
    snprintf(path, sizeof path, "%s/controls.ini", alpha); put(path, "ControlsKeyboard=broken\n");
    assert(!cx_profile(&input, alpha, 1)); assert(input.b.kb.e[0].key == SDL_SCANCODE_F13);
    intact(path, "ControlsKeyboard=broken\n"); assert(unlink(path) == 0);
    snprintf(path, sizeof path, "%s/OPENUG2/OPENUG2", alpha); put(path, bad);
    assert(!cx_profile(&input, alpha, 1)); intact(path, bad); assert(unlink(path) == 0);
    assert(cx_profile(&input, alpha, 1)); assert(cx_save(&input) == 0);
    snprintf(path, sizeof path, "%s/controls.ini", alpha); assert(unlink(path) == 0);
    assert(symlink("missing", path) == 0); assert(!cx_profile(&input, alpha, 1)); assert(unlink(path) == 0);
    assert(unlink(a->career_file) == 0); assert(symlink("missing", a->career_file) == 0);
    assert(!ch_load(&p, "Alpha")); assert(unlink(a->career_file) == 0);
    assert(career_save(&a->career, a->career_file));
    /* Refuse temporary links before a profile can become writable. */
    snprintf(path, sizeof path, "%s.tmp", a->career_file);
    assert(symlink("missing", path) == 0); assert(!ch_load(&p, "Alpha")); assert(unlink(path) == 0);
    /* A failed sibling write keeps the complete old save. */
    snprintf(path, sizeof path, "%s.tmp", a->career_file); assert(mkdir(path, 0700) == 0);
    a->career.money = 999; assert(!career_save(&a->career, a->career_file));
    assert(career_load(&c, a->career_file) == 1 && c.money == 202); assert(rmdir(path) == 0);
    assert(!fep_delete(&p, FEP_LEGACY)); strcpy(p.active, "Alpha"); assert(!fep_delete(&p, "Alpha"));
    snprintf(path, sizeof path, "%s/unknown", beta); put(path, "retain me");
    assert(!fep_delete(&p, "Beta")); intact(path, "retain me"); assert(unlink(path) == 0);
    assert(fep_delete(&p, "Beta")); assert(!ch_load(&p, "Beta"));
    p.writable = 0; assert(!fep_new(&p, "ReadOnly") && !fep_delete(&p, "Alpha"));
    FeProfile reopened; assert(fep_init(&reopened, file, 1)); assert(reopened.count == 2);
    assert(fep_last(&reopened, last) && !strcmp(last, FEP_LEGACY));
    free(a); free(b); free(legacy); free(live); cx_shutdown(&input); SDL_Quit();
    printf("profile-test: PASS (isolation, downgrade paths, corrupt loads, links, failed writes, deletion, read-only)\n");
    return 0;
}
