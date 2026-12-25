#include "replay.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    Replay r; ReplayFrame f, out; double a,b;
    assert(sizeof(ReplayCar) <= 56);
    assert(replay_init(&r, REPLAY_FIVE_MINUTES, REPLAY_MAX_CARS));
    printf("car %zu bytes; full-field five-minute allocation %zu bytes\n", sizeof(ReplayCar), replay_bytes(&r));
    assert(replay_bytes(&r) <= 32u * 1024u * 1024u); replay_free(&r);
    assert(replay_init(&r,4,REPLAY_MAX_CARS)); memset(&f,0,sizeof f);
    for(int tick=0;tick<6;tick++) {
        f.time=tick;
        for(int car=0;car<REPLAY_MAX_CARS;car++) {
            f.cars[car].pos[0]=(float)(tick*100+car);
            f.cars[car].flags=REPLAY_PRESENT|REPLAY_RIDE;
            f.cars[car].travel[3]=(int16_t)(car+tick);
        }
        assert(replay_push(&r,&f));
    }
    assert(replay_seek(&r,4) && replay_sample(&r,0,&out));
    for(int car=0;car<REPLAY_MAX_CARS;car++) {
        assert(out.cars[car].pos[0]==400+car && out.cars[car].travel[3]==car+4);
        assert(out.cars[car].flags==(REPLAY_PRESENT|REPLAY_RIDE));
    }
    assert(!replay_seek(&r,NAN)); f.time=NAN; assert(!replay_push(&r,&f));
    replay_free(&r);
    assert(replay_init(&r, 4, 1)); memset(&f, 0, sizeof f); f.cars[0].flags = REPLAY_PRESENT;
    for (int i = 0; i < 6; i++) { f.time = i; f.cars[0].pos[0] = (float)i; assert(replay_push(&r, &f)); }
    assert(replay_count(&r) == 4 && replay_range(&r,&a,&b) && a == 2 && b == 5);
    assert(replay_seek(&r, 3)); assert(replay_sample(&r, .5f, &out)); assert(fabsf(out.cars[0].pos[0] - 3.5f) < .001f);
    replay_clear(&r); f.time = 0; f.cars[0].pos[0] = 0; f.cars[0].heading = 3.1f; assert(replay_push(&r, &f)); f.time = 1; f.cars[0].pos[0] = 10; f.cars[0].heading = -3.1f; assert(replay_push(&r, &f));
    assert(replay_sample(&r, .5f, &out)); assert(fabsf(out.cars[0].heading - 3.14159265f) < .01f);
    replay_clear(&r); f.time = 0; f.cars[0].pos[0] = 0; assert(replay_push(&r, &f)); f.time = 1; f.cars[0].pos[0] = 16; assert(replay_push(&r, &f)); assert(replay_sample(&r, .5f, &out) && out.cars[0].pos[0] == 0);
    replay_play(&r, 1); replay_slow(&r, 1); replay_advance(&r,3); assert(r.cursor == 0 && r.playing); replay_advance(&r, 1); assert(r.cursor == 1 && !r.playing); replay_play(&r,1); assert(!r.playing);
    replay_free(&r); assert(replay_init(&r, 1000, 1)); memset(&f,0,sizeof f);
    for (int i=0;i<901;i++) { f.time=i/60.0; f.lap_marker = i == 420; assert(replay_push(&r,&f)); }
    { double marks[5]; assert(replay_markers(&r, marks, 5) == 5); assert(marks[0] == 0 && marks[1] == 5 && marks[2] == 7 && marks[3] == 10 && marks[4] == 15); }
    assert(replay_seek(&r, 8)); assert(replay_skip_back(&r)); assert(replay_sample(&r,0,&out) && out.time == 7); assert(replay_skip_back(&r)); assert(replay_sample(&r,0,&out) && out.time == 5);
    assert(replay_skip_forward(&r)); assert(replay_sample(&r,0,&out) && out.time == 7); assert(replay_skip_forward(&r)); assert(replay_sample(&r,0,&out) && out.time == 10);
    replay_free(&r); puts("replay-test: ok"); return 0;
}
