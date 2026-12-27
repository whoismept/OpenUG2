#include <assert.h>
#include <stdio.h>
enum { N2_SKY_SUNRISE, N2_SKY_SUNSET, N2_SKY_NIGHT };
#include "sky_morph.h"
int main(void) {
    SkyMorph s;
    sky_morph_reset(&s);
    assert(s.current == N2_SKY_NIGHT && !s.moving);
    sky_morph_step(&s, 45.0f);
    assert(s.moving && s.previous == N2_SKY_NIGHT && s.current == N2_SKY_SUNRISE);
    sky_morph_step(&s, 5.0f);
    assert(s.moving && s.elapsed == 5.0f);
    sky_morph_step(&s, 55.0f);
    assert(s.moving && s.previous == N2_SKY_SUNRISE && s.current == N2_SKY_NIGHT);
    sky_morph_step(&s, 60.0f);
    assert(s.moving && s.previous == N2_SKY_NIGHT && s.current == N2_SKY_SUNSET);
    puts("sky morph: ok");
    return 0;
}
