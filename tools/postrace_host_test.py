"""Exercise the two production return guards with held and accepted results."""
import pathlib
import shlex
import subprocess
import sys

source_path = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'src/main.c')
source = source_path.read_text()
guards = []
for start in ('if (quick_ev && world.city.race.active && race_state == 2',
              'if (career_race_live && world.city.race.active && race_state == 2'):
    begin = source.index(start) + 3
    depth = 1
    at = begin + 1
    while depth:
        depth += (source[at] == '(') - (source[at] == ')')
        at += 1
    guards.append(source[begin:at])
code = r'''
#include <stdio.h>
#define PHYS_TICKRATE 60
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "return guard failed at line %d\n", __LINE__); return 1; } } while (0)
static int holding;
static int pr_hold(void **p, const char *root, int enabled, const int *info) {
    (void)p; (void)root; (void)info;
    return enabled && holding;
}
int main(void) {
    struct { struct { struct { int active; } race; } city; } world = {{{1}}};
    int quick_ev=1, race_state=2, racetimer=301, career_race_live=1, career_recorded=1;
    int deterministic_sim=0, results_info=1; void *postrace=NULL; const char *dataroot="";
    holding=1;
    CHECK(!QUICK_GUARD && !CAREER_GUARD);
    holding=0;
    CHECK(QUICK_GUARD && CAREER_GUARD);
    deterministic_sim=1; holding=1;
    CHECK(QUICK_GUARD && CAREER_GUARD);
    deterministic_sim=0; race_state=1;
    CHECK(!QUICK_GUARD && !CAREER_GUARD);
    race_state=2; racetimer=300;
    CHECK(!QUICK_GUARD && !CAREER_GUARD);
    racetimer=301; holding=0; career_recorded=0;
    CHECK(QUICK_GUARD && !CAREER_GUARD);
    puts("postrace host return guards: PASS (Quick Race, career, captures, deadline, credit gate)");
    return 0;
}
'''
code = code.replace('QUICK_GUARD', guards[0]).replace('CAREER_GUARD', guards[1])
stem = 'postrace_host_test' if source_path.name == 'main.c' else 'postrace_host_before'
path = pathlib.Path('build') / (stem + '.c')
executable = pathlib.Path('build') / stem
path.write_text(code)
subprocess.run(shlex.split(sys.argv[2] if len(sys.argv) > 2 else 'cc') +
               ['-std=c99', '-Wall', '-Wextra', str(path), '-o', str(executable)], check=True)
subprocess.run([str(executable)], check=True)
