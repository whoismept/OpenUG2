/* Synthetic career records and a recording movie host. */
#include "career_movie.h"
#include "movie_screen.h"
#include <assert.h>
#include <stdlib.h>

static int opens, plays, available, quit;
static const char *saved;
static const char *expected;
static Career restored;
MovieScreen *ms_open(const char *root, const char *name) {
    (void)root;
    opens++;
    assert(saved && career_load(&restored, saved) == 1);
    assert(career_owns(&restored, expected)); /* durable before opening */
    if (available == 1 && strstr(name, "_en")) return (MovieScreen *)1;
    if (available == 2 && !strstr(name, "_en")) return (MovieScreen *)1;
    return NULL;
}
int ms_play(MovieScreen *movie, SDL_AudioDeviceID device) {
    (void)device;
    if (movie) plays++;
    return movie ? !quit : 1;
}
static void put32(unsigned char *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8*i));
}
static void test_data(void) {
    unsigned char data[8 + 8 + 64 + 8 + 136 + 8 + 160] = {0};
    unsigned char *p = data;
    put32(p, 0x80034A10u); put32(p+4, sizeof data - 8); p += 8;
    put32(p, 0x34A1Du); put32(p+4, 64); p += 8;
    memcpy(p+1, "MADE_UP_RACE", 13); memcpy(p+20, "Story_A", 8); p += 64;
    put32(p, 0x34A11u); put32(p+4, 136); p += 8;
    unsigned char *race = p;
    p[0] = 1; p[4] = 20; p[8] = 7; p[24] = 1; p[55] = 2; p[126] = 1; p += 136;
    put32(p, 0x34A12u); put32(p+4, 160);
    ShopCareer cd;
    assert(shop_career_read(data, sizeof data, &cd));
    assert(cd.nev == 1 && cd.ev[0].hash == 7 && cd.ev[0].track[0] == 1);
    assert(!strcmp(cd.ev[0].win_movie, "Story_A"));
    assert(!strcmp(career_movie_stage(&cd.ev[0], 2, 3), "Story_A"));
    assert(!*career_movie_stage(&cd.ev[0], 2, 2));
    assert(!*career_movie_stage(&cd.ev[0], 3, 4));
    assert(!*career_movie_stage(NULL, 2, 3));
    const unsigned offsets[] = {0, 64, 65535, 40};
    for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; i++) {
        race[4] = offsets[i]; race[5] = offsets[i] >> 8;
        assert(shop_career_read(data, sizeof data, &cd) && !cd.ev[0].win_movie[0]);
    }
    race[4] = 20; race[5] = 0; data[8+8+20] = '/';
    assert(shop_career_read(data, sizeof data, &cd) && !cd.ev[0].win_movie[0]);
    memset(data+8+8+20, 'X', 30);
    assert(shop_career_read(data, sizeof data, &cd) && !cd.ev[0].win_movie[0]);
}
int main(int argc, char **argv) {
    char path[512];
    static Career career, loaded;
    assert(argc == 2);
    snprintf(path, sizeof path, "%s/career_movie_test.sav", argv[1]); saved = path;
    test_data();
    FILE *f = fopen(path, "w"); assert(f);
    fputs(CAREER_FILE_MAGIC "\nmoney 123\nevent 71 1 1 1\nown CAR/EXAMPLE\n", f); fclose(f);
    assert(career_load(&career, path) == 1 && career.money == 123 && career.nowned == 1);
    assert(career_event_won(&career, 71) && career_owns(&career, "CAR/EXAMPLE"));
    available = 1; expected = "MOVIE/STORY_A";
    assert(career_movie_play(&career, ".", "Story_A", 0, path));
    assert(opens == 1 && plays == 1);
    assert(career_load(&loaded, path) == 1 && loaded.money == 123 && career_event_won(&loaded, 71));
    assert(career_movie_play(&loaded, ".", "story_a", 0, path) && opens == 1 && plays == 1);
    available = 0; expected = "MOVIE/ABSENT";
    assert(career_movie_play(&loaded, ".", "Absent", 0, path) && opens == 3 && plays == 1);
    assert(career_movie_play(&loaded, ".", "Absent", 0, path) && opens == 3);
    available = 2; expected = "MOVIE/DISTRICT"; quit = 1;
    assert(!career_movie_play(&loaded, ".", "District", 0, path) && opens == 5 && plays == 2);
    assert(career_movie_play(&loaded, ".", "District", 0, path) && opens == 5);
    assert(!career_movie_take(&loaded, "../bad") && !career_movie_take(&loaded, "") && !career_movie_take(NULL, "Movie"));
    assert(!career_movie_take(&loaded, "123456789012345678901234"));
    career_new(&loaded);
    assert(career_movie_take(&loaded, "Story_A")); /* new career resets playback */
    assert(!career_has_car(&loaded));
    assert(career_grant(&loaded, "CAR/EXAMPLE") && career_has_car(&loaded));
    assert(career_grant(&loaded, CAREER_LOAN_KEY) && career_on_loan(&loaded));
    assert(career_choose_first_car(&loaded, "CAR/OTHER") && !career_on_loan(&loaded));
    assert(career_has_car(&loaded) && career_owns(&loaded, "MOVIE/STORY_A"));
    career_new(&loaded);
    for (int i = 0; i < CAREER_MAX_OWNED; i++) {
        char key[32]; snprintf(key, sizeof key, "PART/%d", i); assert(career_grant(&loaded, key));
    }
    assert(!career_movie_take(&loaded, "Story_A")); /* cannot play unrecorded */
    assert(!remove(path));
    puts("career movies: data validation, stage gates, old saves, durable one-shot, missing files, fallback, quit and reset passed");
    return 0;
}
