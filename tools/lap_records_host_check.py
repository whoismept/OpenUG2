"""Exercise the production ordering of failed drag finishes and lap records."""
import pathlib
import sys

source = pathlib.Path(sys.argv[1]).read_text()

def block(start):
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

lap = source.index("{   /* the player's lap records;")
early = source.index('int early_drag_failure=race_drag_failure(')
early_end = source.index('drag_failure_checked=1;', early) + len('drag_failure_checked=1;')
drag = source.index('int drag_failure=drag_failure_checked ?')
steps = '\n'.join(text for _, text in sorted(((lap, block(lap)),
    (early, source[early:early_end]), (drag, block(drag)))))
pathlib.Path(sys.argv[2]).write_text('''
#include "world.h"
#include "lap_records.h"
#include <assert.h>
static World world;
static LapRecords laps;
static LapTimer lap_timer;
static PhysManual drag_gear;
static struct { double elapsed; } hud_race_clock;
static int ai_race=1, race_state, drag_active, finish_place, nai=3, laps_writable;
static float wall_impulse, race_contact;
static const char *laps_file="build/lap-records-host-unused.sav";
static void cam_mkdir_parents(const char *file) { (void)file; }
static void save_notice_report(int ok, int automatic) { (void)ok; (void)automatic; }
static struct { int n; } drift_targets;   /* nobody else on the road only in a downhill drift */
static void step(void) {
    int drag_failure_checked=0;
STEPS
}
static void prepare(int drag) {
    memset(&world,0,sizeof world);
    world.city.ev[0].id=7123;
    world.city.race=(WRace){.active=1,.kind=drag?N2_RACE_DRAG:N2_RACE_CIRCUIT,
        .lap=1,.maxlaps=1,.finished=1};
    world.city.ev[0].circuit=!drag;
    laps=(LapRecords){0};lap_timer=(LapTimer){.lap=1};
    drag_gear=(PhysManual){0};wall_impulse=race_contact=0;
    race_state=1;drag_active=drag;hud_race_clock.elapsed=42;
}
int main(void) {
    for(int failure=0;failure<3;failure++) {
        prepare(1);
        drag_gear.failed=failure==0;wall_impulse=failure==1?9:0;race_contact=failure==2?9:0;
        step();
        assert(race_state==2 && world.city.race.failed);
        assert(!lap_record(&laps,7123));
    }
    prepare(1);step();assert(lap_record(&laps,7123)==42);
    prepare(0);wall_impulse=9;step();assert(lap_record(&laps,7123)==42);
    prepare(1);race_state=0;step();assert(!lap_record(&laps,7123));
    puts("lap records host: PASS (blown engine, wrecks, successful finish, circuit, countdown)");
    return 0;
}
'''.replace('STEPS', steps))
