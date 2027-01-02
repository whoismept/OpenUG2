"""Exercise the production ordering of failed drag finishes, lap records and split times."""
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
#include "ai.h"
#include "lap_records.h"
#include "split_times.h"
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
/* The block's own state, cut down from main.c's. */
static SplitTimes splits;
static double race_best_lap;
static struct { double lap; int best, laps, splits; float split; } news;
static float carpos[3];
static AiCar ais[N_RACE_AI];
static AiRace race_drivers[N_RACE_AI];
static struct { struct { struct { int split_time; } player[1]; } *profile; } g_cx;   /* no profile: against the leader */
/* Instead of world.c's: here a car's x is the number of gates it has passed. */
float world_race_progress_value(const WRace *r, float x, float y) { (void)r; (void)y; return x; }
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
    world.city.race.ngate=1;carpos[0]=0;
    memset(ais,0,sizeof ais);memset(race_drivers,0,sizeof race_drivers);memset(&news,0,sizeof news);
    splits=(SplitTimes){0};race_best_lap=0;
    race_state=1;drag_active=drag;hud_race_clock.elapsed=42;
}
/* One tick of a race: the lap, the clock, and the gates the player and a rival have passed. */
static void drive(int lap,int finished,double elapsed,float player,float rival) {
    world.city.race.lap=lap;world.city.race.finished=finished;
    hud_race_clock.elapsed=elapsed;carpos[0]=player;ais[0].pos[0]=rival;
    step();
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
    prepare(0);wall_impulse=9;step();assert(lap_record(&laps,7123)==42 && !news.laps);   /* one lap is no news */
    prepare(1);race_state=0;step();assert(!lap_record(&laps,7123));
    prepare(0);world.city.race.maxlaps=3;world.city.race.ngate=3;
    drive(1,0,10,.5f,1);assert(!news.splits && !news.laps);
    drive(1,0,12,1,1.5f);assert(news.splits==1 && fabsf(news.split-2)<.01f);      /* two seconds behind the rival */
    drive(2,0,40,3,3);assert(news.laps==1 && news.lap==40 && !news.best && lap_record(&laps,7123)==40);
    drive(3,0,75,6,6);assert(news.laps==2 && news.lap==35 && news.best && lap_record(&laps,7123)==35);
    drive(3,1,115,9,9);assert(news.laps==3 && news.lap==40 && !news.best && lap_record(&laps,7123)==35);
    race_state=2;step();assert(splits.parts && race_best_lap==35);               /* kept for the results */
    race_state=0;step();assert(!splits.parts && !race_best_lap);                 /* the next race starts afresh */
    prepare(1);world.city.race.finished=0;
    drive(1,0,10,0,1);drive(1,0,12,1,1);assert(!news.splits);                    /* a drag race has no splits */
    puts("lap records host: PASS (blown engine, wrecks, successful finish, circuit, countdown, laps, splits)");
    return 0;
}
'''.replace('STEPS', steps))
