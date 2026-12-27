/* save_import_test.c -- src/save_import.h on made-up saves. With SAVE=FILE it also reports a player's own save. */
#include <stdio.h>
#include "save_import.h"
#ifndef _WIN32
#include <sys/stat.h>
#endif

static int checks, failed;
#define CHECK(cond, what) do { checks++; if (!(cond)) { failed++; printf("FAIL: %s\n", what); } } while (0)

static uint8_t payload[ST_PAYLOAD_SIZE], file[ST_PROFILE_FILE_SIZE];
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static void put_car(int slot, const char *name, int bought) {
    uint8_t *r = payload + SAVE_IMPORT_CAR + slot * SAVE_IMPORT_CAR_SIZE;
    put32(r + SAVE_IMPORT_CAR_ID, name ? save_import_hash(name) : 0);
    r[SAVE_IMPORT_CAR_BOUGHT] = (uint8_t)bought;
}
static size_t build(uint32_t version) {
    uint8_t a[8]; put32(a, version); put32(a + 4, ST_PAYLOAD_SIZE);
    return st_container_build(file, sizeof file, a, 8, payload, ST_PAYLOAD_SIZE);
}
static void write_file(const char *path, const void *d, size_t n) {
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(d, 1, n, f); fclose(f); }
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "build";
    char sav[512], career[512], garage[512];
    snprintf(sav, sizeof sav, "%s/save_import_test.bin", dir);
    snprintf(career, sizeof career, "%s/save_import_career.sav", dir);
    snprintf(garage, sizeof garage, "%s/save_import_garage.sav", dir);
    remove(sav); remove(career); remove(garage);
    char cars[3][64] = { "ALPHA", "Beta", "GAMMA" };
    SaveImport in; static Career c; static Garage g; int missing;

    put32(payload + SAVE_IMPORT_BANK, 12345);
    put_car(0, "BETA", 1); put_car(1, "ALPHA", 1); put_car(2, "ALPHA", 1); put_car(3, "GAMMA", 0); put_car(4, "UNKNOWN", 1);
    size_t n = build(ST_PROFILE_VERSION);
    CHECK(n == ST_PROFILE_FILE_SIZE, "a made-up save has the known size");
    CHECK(save_import_parse(file, n, &in) && in.money == 12345 && in.ncars == 3, "money and bought cars, doubles once");

    CHECK(save_import_run(sav, career, garage, cars, 3, &in, &missing) && !save_import_exists(career), "no file: nothing written");
    write_file(sav, file, n);
    CHECK(!save_import_run(sav, career, garage, cars, 3, &in, &missing) && missing == 1, "imported, one car not installed");
    CHECK(career_load(&c, career) == 1 && c.money == 12345 && c.nowned == 2 && c.nevents == 0, "the career loads");
    CHECK(career_owns(&c, "CAR/Beta") && career_owns(&c, "CAR/ALPHA") && !career_owns(&c, "CAR/GAMMA") && !career_on_loan(&c),
          "bought cars owned under their folder names, others not");
    CHECK(garage_load(&g, garage) == 1 && !strcmp(g.current, "Beta"), "the first bought car is driven");
    put32(payload + SAVE_IMPORT_BANK, 99); write_file(sav, file, build(ST_PROFILE_VERSION));
    CHECK(save_import_run(sav, career, garage, cars, 3, &in, &missing) != NULL, "an existing career is refused");
    CHECK(career_load(&c, career) == 1 && c.money == 12345, "and stays as it was");
    remove(career);
    CHECK(save_import_run(sav, career, garage, cars, 3, &in, &missing) && !save_import_exists(career), "an existing garage is refused too");
    remove(garage);
#ifndef _WIN32
    /* A career that cannot be opened now is still a career. */
    career_new(&c); c.money = 777;
    CHECK(career_save(&c, career) && !chmod(career, 0), "a locked career for the test");
    if (geteuid() != 0) {
        CHECK(save_import_run(sav, career, garage, cars, 3, &in, &missing) && !save_import_exists(garage), "a locked career is refused");
        CHECK(!chmod(career, 0600) && career_load(&c, career) == 1 && c.money == 777, "and stays as it was");
    }
    remove(career);
#endif
    CHECK(save_import_run(sav, career, "/nonexistent/x/garage.sav", cars, 3, &in, &missing) && !save_import_exists(career),
          "a failed garage write leaves no career");
    CHECK(save_import_run(sav, career, garage, cars, 0, &in, &missing) && !save_import_exists(career) && !save_import_exists(garage),
          "no installed car: nothing written");
    CHECK(save_import_run(sav, "/nonexistent/x/career.sav", garage, cars, 3, &in, &missing) && !save_import_exists(garage),
          "a failed career write leaves no garage");

    n = build(ST_PROFILE_VERSION);
    file[5000] ^= 1; CHECK(!save_import_parse(file, n, &in), "a changed byte is refused"); file[5000] ^= 1;
    CHECK(!save_import_parse(file, n - 1, &in) && !save_import_parse(file, 10, &in) && !save_import_parse(file, 0, &in), "short files");
    n = build(ST_PROFILE_VERSION + 1); CHECK(!save_import_parse(file, n, &in), "another version is refused");
    put32(payload + SAVE_IMPORT_BANK, 0x80000000u); n = build(ST_PROFILE_VERSION);
    CHECK(!save_import_parse(file, n, &in), "a negative balance is refused");
    remove(sav);

    if (argc > 2 && argv[2][0]) {
        FILE *f = fopen(argv[2], "rb"); static uint8_t own[ST_PROFILE_FILE_SIZE + 1];
        n = f ? fread(own, 1, sizeof own, f) : 0; if (f) fclose(f);
        CHECK(save_import_parse(own, n, &in), "the player's own save is read");
        printf("own save: $%lld, %d bought car model(s)\n", (long long)in.money, in.ncars);
    }
    printf("save_import_test: %d checks, %d failed -> %s\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed != 0;
}
