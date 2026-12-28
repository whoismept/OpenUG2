/* The words, labels and colours of gear changes, the shift light and the end of a race. No game data. */
#include "hud_words.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    const float red = 7000;
    assert(hud_shift_light(5000, red, 1, 6) == HUD_LIGHT_OFF && hud_shift_light(6400, red, 1, 6) == HUD_LIGHT_BLUE);
    assert(hud_shift_light(7000, red, 3, 6) == HUD_LIGHT_GREEN && hud_shift_light(7400, red, 5, 6) == HUD_LIGHT_RED);
    assert(!hud_shift_light(7000, red, 6, 6) && !hud_shift_light(7000, red, 0, 6) && !hud_shift_light(NAN, red, 1, 6));
    /* the light shows what a change made now is called */
    for (float rpm = 5000; rpm < 8000; rpm += 10) {
        int grade = rr_drag_grade_value(rpm, red, RR_SHIFT_WINDOW_RPM, 2, 3), light = hud_shift_light(rpm, red, 2, 6);
        assert((grade == RR_SHIFT_PERFECT) == (light == HUD_LIGHT_GREEN) && (grade == RR_SHIFT_LATE) == (light == HUD_LIGHT_RED));
        assert((grade == RR_SHIFT_EARLY) == (light == HUD_LIGHT_OFF));
    }
    const unsigned char *early = hud_shift_rgb(RR_SHIFT_EARLY), *perfect = hud_shift_rgb(RR_SHIFT_PERFECT), *late = hud_shift_rgb(RR_SHIFT_LATE);
    assert(early[2] > early[1] && early[1] > early[0]);
    assert(perfect[1] == 220 && !perfect[0] && !perfect[2] && late[0] == 220 && !late[1] && !late[2]);
    assert(hud_shift_rgb(99)[0] == 220 && hud_shift_rgb(-1)[1] == 220 && !hud_shift_label(0) && !hud_shift_label(5));
    assert(!strcmp(hud_shift_label(RR_SHIFT_LATE), "HUD_SHIFT_OVER"));
    assert(!strcmp(hud_end_label(1, 1, 0, 4, 4), "HUD_DNF_BLOWN_ENGINE") && !strcmp(hud_end_label(1, 2, 0, 4, 4), "HUD_DNF_TOTALLED"));
    assert(!hud_end_label(1, 0, 0, 1, 4) && !strcmp(hud_end_label(1, 3, 1, 4, 4), "HUD_DNF_KNOCKED_OUT"));
    assert(!strcmp(hud_end_label(0, 0, 0, 1, 1), "HUD_FINISH_WIN") && !strcmp(hud_end_label(0, 0, 0, 2, 2), "HUD_FINISH_SECOND"));
    assert(!strcmp(hud_end_label(0, 0, 0, 4, 4), "HUD_FINISH_LAST") && !strcmp(hud_end_label(0, 0, 0, 4, 6), "HUD_FINISH_FOURTH"));
    assert(!strcmp(hud_end_label(0, 0, 0, 0, 0), "FINISHED") && !strcmp(hud_end_label(0, 0, 0, 7, 9), "FINISHED"));
    puts("hud words ok");
    return 0;
}
