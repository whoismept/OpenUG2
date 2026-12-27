"""Exercise the two production return guards with held and accepted results."""
import pathlib
import shlex
import subprocess
import sys

source_path = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'src/main.c')
source = source_path.read_text()
adapter_source = (source_path.parent / 'postrace_return_policy.h').read_text()
adapter = adapter_source[adapter_source.index('typedef struct PostRaceReturnPolicy'):adapter_source.rindex('#endif')]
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
marker = '        /* Results can open after the frame pause decision. */'
begin = source.index(marker)
freeze = source[begin:source.index('        int beam_keys=', begin)]
assert '.points={world.city.race.drift.bank}' in source
assert 'sample.points[k+1]=race_drivers[k].progress.drift.bank + race_drivers[k].progress.drift.chain;' in source
code = r'''
#include <stdio.h>
#include "host_return_policy.h"
typedef void PostRace;
typedef int PostRaceInfo;
#define PHYS_TICKRATE 60
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "return guard failed at line %d\n", __LINE__); return 1; } } while (0)
static int holding, hold_calls, result_open, audio_paused;
static int pr_hold(PostRace **p, const char *root, int enabled, const PostRaceInfo *info) {
    (void)p; (void)root; (void)info;
    hold_calls++;
    if (enabled && holding) result_open=1;
    return enabled && holding;
}
static int pr_is_open(PostRace *p) { (void)p; return result_open; }
static void SDL_PauseAudioDevice(int device, int paused) { (void)device; audio_paused=paused; }
POSTRACE_POLICY_ADAPTER
int main(void) {
    struct { struct { struct { int active; } race; } city; } world = {{{1}}};
    int quick_ev=1, race_state=2, racetimer=301, career_race_live=1, career_recorded=1;
    int deterministic_sim=0; PostRaceInfo results_info=1; PostRace *postrace=NULL; const char *dataroot="";
    int pause_frame=1, sim_steps=4, adev=1;
    PostRaceReturnPolicy postrace_return={&postrace,dataroot,!deterministic_sim,&results_info,&pause_frame};
    HostReturnPolicy return_policy={0};
    return_policy.blocked=postrace_return_blocked; return_policy.blocked_user=&postrace_return;
    holding=1; hold_calls=0;
    CHECK(!QUICK_GUARD && !CAREER_GUARD && hold_calls==0);
    pause_frame=0;
    holding=1;
    CHECK(!QUICK_GUARD && !CAREER_GUARD);
    holding=0;
    CHECK(QUICK_GUARD && CAREER_GUARD);
    deterministic_sim=1; postrace_return.enabled=!deterministic_sim; holding=1;
    CHECK(QUICK_GUARD && CAREER_GUARD);
    deterministic_sim=0; postrace_return.enabled=!deterministic_sim; race_state=1;
    CHECK(!QUICK_GUARD && !CAREER_GUARD);
    race_state=2; racetimer=300;
    CHECK(!QUICK_GUARD && !CAREER_GUARD);
    racetimer=301; holding=0; career_recorded=0;
    CHECK(QUICK_GUARD && !CAREER_GUARD);
    result_open=0; holding=1; career_recorded=1;
    CHECK(!QUICK_GUARD && result_open);
    FREEZE_FRAME
    CHECK(pause_frame && sim_steps==0 && audio_paused);
    result_open=0; pause_frame=1; FREEZE_FRAME
    CHECK(pause_frame && audio_paused);
    pause_frame=0; sim_steps=4; FREEZE_FRAME
    CHECK(!pause_frame && sim_steps==4 && !audio_paused);
    puts("postrace host return guards: PASS (Quick Race, career, captures, deadline, credit gate)");
    return 0;
}
'''
code = code.replace('POSTRACE_POLICY_ADAPTER', adapter)
code = code.replace('QUICK_GUARD', guards[0]).replace('CAREER_GUARD', guards[1])
code = code.replace('FREEZE_FRAME', freeze)
stem = 'postrace_host_test' if source_path.name == 'main.c' else 'postrace_host_before'
path = pathlib.Path('build') / (stem + '.c')
executable = pathlib.Path('build') / stem
path.write_text(code)
subprocess.run(shlex.split(sys.argv[2] if len(sys.argv) > 2 else 'cc') +
               ['-std=c99', '-Wall', '-Wextra', '-I', str(source_path.parent), str(path), '-o', str(executable)], check=True)
subprocess.run([str(executable)], check=True)
