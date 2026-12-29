"""Compile the production Drag runout gate against isolated host states."""
import pathlib
import re
import shlex
import subprocess
import sys
import tempfile

source = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'src/main.c').read_text()
def extract(pattern):
    found = re.findall(pattern, source)
    if len(found) != 1:
        raise SystemExit('expected one match for ' + pattern)
    return found[0]


declaration = extract(r'\bconst int solo_drag\s*=[^;]*;\s*const int drag_runout\s*=[^;]*;')
delay = extract(r'if\s*\(quick_ev && solo_drag[^;]*\)\s*racetimer=0;')
code = r'''
#include <stdio.h>
#include "host_return_policy.h"
typedef struct {
    int race_state, ai_race, drag_active, failed, network, p2;
    int career_race_live, quick_ev, career_on, path_count;
} Case;
static int step(Case c,int failure,int *timer) {
    int race_state=c.race_state, ai_race=c.ai_race, drag_active=c.drag_active;
    int career_race_live=c.career_race_live, quick_ev=c.quick_ev, career_on=c.career_on;
    struct { struct { struct { int failed; } race; } city; } world = {{{c.failed}}};
    struct { int on; } g_net={c.network};
    struct { int active; } g_p2={c.p2};
    struct { int n; } aipath={c.path_count};
    int racetimer=*timer;
    PRODUCTION_GATE
    if (failure) { race_state=2; world.city.race.failed=failure; }
    PRODUCTION_DELAY
    *timer=racetimer;
    return drag_runout;
}
static int gate(Case c) {
    int t=449;
    return step(c,0,&t);
}
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"runout gate failed at line %d\n",__LINE__); return 1; } } while (0)
int main(void) {
    const Case base={2,1,1,1,0,0,0,0,0,2};
    Case c=base; CHECK(gate(c)); /* direct event, no career */
    c=base;c.quick_ev=4212;c.career_on=1;CHECK(gate(c)); /* Quick Race with profile */
    c=base;c.race_state=1;CHECK(!gate(c));
    c=base;c.race_state=0;CHECK(!gate(c));
    c=base;c.race_state=3;CHECK(!gate(c));
    c=base;c.ai_race=0;CHECK(!gate(c));
    c=base;c.drag_active=0;CHECK(!gate(c));
    c=base;c.failed=0;CHECK(!gate(c));
    c=base;c.failed=2;CHECK(!gate(c));
    c=base;c.failed=3;CHECK(!gate(c));
    c=base;c.failed=-1;CHECK(!gate(c));
    c=base;c.network=1;CHECK(!gate(c));
    c=base;c.p2=1;CHECK(!gate(c));
    c=base;c.career_race_live=1;CHECK(!gate(c));
    c=base;c.career_on=1;CHECK(!gate(c));
    c=base;c.path_count=1;CHECK(!gate(c));
    c=base;c.path_count=0;CHECK(!gate(c));
    c=base;c.path_count=-1;CHECK(!gate(c));
    c=base;c.path_count=3;CHECK(gate(c));
    /* A race longer than the delay must still show the failure first.
       Count down exactly once, then allow the results screen to pause play. */
    HostReturnPolicy policy={0};
    int t=449;
    c=base; c.quick_ev=4201; c.career_on=1; c.race_state=1; c.failed=0;
    CHECK(!step(c,1,&t) && t==0);
    c.race_state=2; c.failed=1;
    for (int tick=1;tick<=300;tick++) {
        ++t; CHECK(step(c,0,&t) && t==tick);
        CHECK(!host_return_ready(&policy,t,300));
    }
    ++t; CHECK(host_return_ready(&policy,t,300));
    t=449; c.race_state=1; c.failed=0;
    CHECK(!step(c,2,&t) && t==449);
    c.network=1; CHECK(!step(c,1,&t) && t==449);
    c.network=0; c.quick_ev=0; CHECK(!step(c,1,&t) && t==449);
    puts("drag runout host gate: PASS");return 0;
}
'''.replace('PRODUCTION_GATE', declaration).replace('PRODUCTION_DELAY', delay)
compiler = shlex.split(sys.argv[2] if len(sys.argv) > 2 else 'cc')
with tempfile.TemporaryDirectory(prefix='drag-runout-host-') as tmp:
    fixture = pathlib.Path(tmp) / 'gate.c'
    executable = pathlib.Path(tmp) / 'gate'
    fixture.write_text(code)
    subprocess.run(compiler + ['-std=c99', '-Wall', '-Wextra', '-Werror', '-Isrc', str(fixture), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
