/* Which words the race HUD says and in which colour: gear changes and the shift light of a drag race, and the end of a
   race. Labels are the language file's. Header-only and pure; tools/hud_words_test.c drives it. */
#ifndef OPENUG2_HUD_WORDS_H
#define OPENUG2_HUD_WORDS_H
#include <math.h>
#include <stddef.h>
#include "drag_shift_rules.h"

/* The three animations of the drag package's shift light, by their script. */
enum { HUD_LIGHT_OFF, HUD_LIGHT_BLUE, HUD_LIGHT_GREEN, HUD_LIGHT_RED, HUD_LIGHT_COUNT };
static const unsigned hud_light_script[HUD_LIGHT_COUNT] = {0, 0x75a0bdb0u, 0x2a15f4b9u, 0xa6797f23u};

/* The light for a gear change made now: blue as the red line comes near, green on it, red past it. */
static inline int hud_shift_light(float rpm, float target, int gear, int top) {
    if (gear < 1 || gear >= top) return HUD_LIGHT_OFF;
    switch (rr_drag_grade_value(rpm, target, RR_SHIFT_WINDOW_RPM, 1, 2)) {
    case RR_SHIFT_GOOD: return HUD_LIGHT_BLUE;
    case RR_SHIFT_PERFECT: return HUD_LIGHT_GREEN;
    case RR_SHIFT_LATE: return HUD_LIGHT_RED;
    default: return HUD_LIGHT_OFF;
    }
}
static inline const char *hud_shift_label(int grade) {
    static const char *const label[] = {NULL, "HUD_SHIFT_SHORT", "HUD_SHIFT_GOOD", "HUD_SHIFT_PERFECT", "HUD_SHIFT_OVER"};
    return grade > RR_SHIFT_NONE && grade <= RR_SHIFT_LATE ? label[grade] : NULL;
}
/* The words' colours: the light's three hues (0,128,192; 0,255,0; 128,0,0) and the text's own resting green for a good
   change, each as bright as the text's animation is authored (220). */
static inline const unsigned char *hud_shift_rgb(int grade) {
    static const unsigned char rgb[][3] = {{220,220,220}, {0,147,220}, {182,220,124}, {0,220,0}, {220,0,0}};
    return rgb[grade > RR_SHIFT_NONE && grade <= RR_SHIFT_LATE ? grade : 0];
}
enum { HUD_END_BLOWN = 1, HUD_END_TOTALLED = 2 };   /* WRace.failed */
/* What a finished or failed race says; NULL where the language file has nothing for it. */
static inline const char *hud_end_label(int failed_race, int why, int knocked_out, int position, int cars) {
    if (knocked_out) return "HUD_DNF_KNOCKED_OUT";
    if (failed_race) return why == HUD_END_BLOWN ? "HUD_DNF_BLOWN_ENGINE" : why == HUD_END_TOTALLED ? "HUD_DNF_TOTALLED" : NULL;
    if (position < 1 || cars < 1 || position > cars) return "FINISHED";
    static const char *const place[] = {"HUD_FINISH_WIN", "HUD_FINISH_SECOND", "HUD_FINISH_THIRD", "HUD_FINISH_FOURTH", "HUD_FINISH_FIFTH"};
    if (position == cars && cars > 2) return "HUD_FINISH_LAST";
    return position <= 5 ? place[position - 1] : "FINISHED";
}
#endif
