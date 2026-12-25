/* lap_records_test DIR: records, the lap timer and the file. */
#include "lap_records.h"
#include <assert.h>
int main(int argc, char **argv) {
    static LapRecords l, m;
    assert(lap_record_offer(&l, 4001, 95.5) && !lap_record_offer(&l, 4001, 95.5) && !lap_record_offer(&l, 4001, 99));
    assert(lap_record_offer(&l, 4001, 90.25) && lap_record_offer(&l, 4101, 61) && l.n == 2);
    assert(!lap_record_offer(&l, 0, 50) && !lap_record_offer(&l, 4002, NAN) && !lap_record_offer(&l, 4002, 0));
    assert(lap_record(&l, 4001) == 90.25 && lap_record(&l, 4002) == 0);
    LapTimer t = { 0 };                                        /* a circuit of two laps */
    assert(lap_timer_step(&t, 0, 0, 0, 1, 0) == 0 && lap_timer_step(&t, 1, 1, 0, 1, 40) == 0);
    assert(lap_timer_step(&t, 1, 2, 0, 1, 50) == 50 && lap_timer_step(&t, 1, 2, 0, 1, 51) == 0);
    assert(lap_timer_step(&t, 1, 2, 1, 1, 95) == 45);          /* the last lap ends with the race */
    lap_timer_step(&t, 0, 0, 0, 0, 0);                         /* a sprint: only the finish */
    assert(lap_timer_step(&t, 1, 1, 0, 0, 30) == 0 && lap_timer_step(&t, 1, 1, 1, 0, 70) == 70);
    char path[512]; snprintf(path, sizeof path, "%s/laps_test.sav", argc > 1 ? argv[1] : "build");
    remove(path);
    assert(lap_records_load(&m, path) == 0 && lap_records_save(&l, path) && lap_records_load(&m, path) == 1);
    assert(m.n == 2 && lap_record(&m, 4001) == 90.25 && lap_record(&m, 4101) == 61);
    FILE *f = fopen(path, "w"); assert(f); fputs("something else\ntrack 1 5\n", f); fclose(f);
    assert(lap_records_load(&m, path) == -1 && m.n == 0);
    remove(path);
    puts("lap_records_test: PASS");
    return 0;
}
