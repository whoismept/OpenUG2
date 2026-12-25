#include "music_trax.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
int main(void)
{
    StProfile p = {0}; MusicTrax t = {0};
    p.trax[0] = (StTraxEntry){5, 1};
    p.trax[1] = (StTraxEntry){3, 2};
    p.trax[2] = (StTraxEntry){8, 3};
    p.trax[3] = (StTraxEntry){99, 3};
    assert(music_trax_configure(&t, &p));
    assert(music_trax_next(&t, 0) == 5);
    assert(music_trax_next(&t, 1) == 3);
    assert(music_trax_next(&t, 0) == 8);
    assert(music_trax_next(&t, 1) == 8);
    assert(music_trax_next(&t, 0) == 5);
    assert(!music_trax_configure(&t, &p));
    p.audio.trax_order = 1;
    assert(music_trax_configure(&t, &p));
    srand(123);
    int expected = rand();
    srand(123);
    for (int i = 0; i < 100; i++) {
        int a = music_trax_next(&t, 0), b = music_trax_next(&t, 1);
        assert(a == 5 || a == 8); assert(b == 3 || b == 8);
    }
    assert(rand() == expected);
    for (int i = 0; i < ST_TRAX_COUNT; i++) p.trax[i].mode = 0;
    assert(music_trax_configure(&t, &p));
    assert(music_trax_next(&t, 0) == -1 && music_trax_next(&t, 1) == -1);
    puts("music trax: PASS");
    return 0;
}
