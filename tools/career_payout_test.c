/* Event purses, fallback awards and unchanged version-1 saves. */
#include "career.h"
#include "shop.h"

static int checks, failed;
#define CHECK(c, text) do { checks++; if (!(c)) { failed++; printf("FAIL: %s\n", text); } } while (0)

/* Optional installed-file check: emit parsed fields for an independent reader. */
static int dump_purses(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 1;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return 1; }
    long size = ftell(f);
    if (size <= 0 || size > 32 * 1024 * 1024 || fseek(f, 0, SEEK_SET)) { fclose(f); return 1; }
    unsigned char *data = malloc((size_t)size);
    if (!data) { fclose(f); return 1; }
    int ok = fread(data, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    static ShopCareer cd;
    ok = ok && shop_career_read(data, size, &cd);
    free(data);
    if (!ok) return 1;
    for (int i = 0; i < cd.nev; i++)
        printf("%08x %d %d\n", cd.ev[i].hash, cd.ev[i].stage, cd.ev[i].purse);
    return 0;
}

static int test_won(uint32_t hash, void *ctx) {
    char key[24]; snprintf(key, sizeof key, "CEV/%08x", hash);
    return career_owns((const Career *)ctx, key);
}

int main(int argc, char **argv) {
    if (argc == 2) return dump_purses(argv[1]);
    Career c, saved;
    career_new(&c);
    CHECK(career_race_result_purse(&c, 7101, 1, 1, 0, 1237, 0) == 1237 && c.money == 1237,
          "first win banks the event record instead of the kind guess");
    CHECK(career_race_result_purse(&c, 7101, 1, 1, 0, 1237, 1) == 309 && c.money == 1546,
          "repeat uses a quarter of the purse, rounded down");
    CHECK(career_race_result_purse(&c, 7101, 1, 1, 0, 2241, 0) == 2241 && c.money == 3787,
          "another career event on the same track gets its own full purse");
    CHECK(career_race_result_purse(&c, 7102, 6, 1, 0, 0, 0) == 0 && c.money == 3787,
          "zero is a valid purse, not a missing record");
    CHECK(career_race_result_purse(&c, 7103, 2, 2, 0, 987, 0) == 0 && c.money == 3787,
          "second place is recorded without cash");
    CHECK(career_race_result_purse(&c, 7104, 3, 1, 1, 987, 0) == 0 && c.money == 3787 &&
          career_event(&c, 7104)->starts == 1 && !career_event_won(&c, 7104),
          "failed race counts only as a start");
    CHECK(career_race_result_purse(&c, 7105, 1, 1, 0, -1, 1) == 400 &&
          career_race_result_purse(&c, 7105, 1, 1, 0, -1, 0) == 100,
          "missing record keeps guessed cash and track-based repeats");
    CHECK(career_race_result_purse(&c, 0, 1, 1, 0, 1237, 0) == -1 &&
          career_race_result_purse(&c, 7106, 1, 0, 0, 1237, 0) == -1,
          "invalid results still fail");
    const char *path = "build/career_payout_test.sav";
    FILE *f = fopen(path, "w");
    CHECK(f != NULL, "old save fixture opens");
    if (f) {
        fputs("openug2-career 1\nmoney 8765\nevent 7101 1 2 3\nown CEV/12345678\nown CAR/EXAMPLE\n", f);
        fclose(f);
        CHECK(career_load(&c, path) == 1 && c.money == 8765 && c.nevents == 1 &&
              career_event(&c, 7101)->wins == 2 && c.nowned == 2 && career_owns(&c, "CEV/12345678"),
              "old balance, race results and ownership load unchanged");
        CHECK(career_race_result_purse(&c, 7101, 1, 1, 0, 1777, 0) == 1777 && c.money == 10542,
              "old track win does not discount a new career event");
        CHECK(career_save(&c, path) && career_load(&saved, path) == 1 &&
              saved.money == c.money && saved.nevents == c.nevents && saved.nowned == c.nowned,
              "save still round-trips with the same format");
    }
    remove(path);
    ShopCareer d; memset(&d, 0, sizeof d);
    d.nev = 3;
    for (int i = 0; i < 3; i++) {
        d.ev[i].hash = 0x100u + (uint32_t)i; d.ev[i].stage = i + 1;
        d.ev[i].ntrack = 1; d.ev[i].track[0] = i == 1 ? 7202 : 7201;
    }
    career_new(&c);
    CHECK(shop_career_event_repeat(&d, 7201, test_won, &c) == -1, "nothing won: no repeat");
    career_grant(&c, "CEV/00000100");
    CHECK(shop_career_event_repeat(&d, 7201, test_won, &c) == 0 &&
          shop_career_event_repeat(&d, 7202, test_won, &c) == -1, "a repeat finds the won event of its own track");
    career_grant(&c, "CEV/00000102");
    CHECK(shop_career_event_repeat(&d, 7201, test_won, &c) == 2, "of two won events the later stage counts");
    career_new(&c);
    for (int i = 1; i <= CAREER_MAX_EVENTS; i++) career_race_result(&c, (uint32_t)i, 1, 2, 0);
    CHECK(career_race_result_purse(&c, 9999, 1, 1, 0, 1237, 0) == -1 && c.money == 0,
          "full event table refuses a result without banking its purse");
    printf("career_payout_test: %d checks, %d failed -> %s\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed != 0;
}
