#ifndef OPENUG2_DRAG_SHIFT_RULES_H
#define OPENUG2_DRAG_SHIFT_RULES_H
#include <math.h>
#include <stddef.h>

enum { RR_SHIFT_NONE, RR_SHIFT_EARLY, RR_SHIFT_GOOD, RR_SHIFT_PERFECT, RR_SHIFT_LATE };
/* Local feedback choices, not measured original-game timing. The host uses
 * the car's decoded redline as the target; no torque bonus is applied. */
#define RR_SHIFT_WINDOW_RPM 750.0f
#define RR_SHIFT_FEEDBACK_SECONDS 1.0f
static inline int rr_drag_grade_value(float rpm,float target,float window,int from,int to) {
    if(!isfinite(rpm) || rpm<0 || !isfinite(target) || target<=0 ||
       !isfinite(window) || window<=0 || from<1 || from>5 || to<2 || to>6 || to!=from+1)
        return RR_SHIFT_NONE;
    float delta=rpm-target;
    if(fabsf(delta)<=window/3)return RR_SHIFT_PERFECT;
    if(delta>0)return RR_SHIFT_LATE;
    return -delta<=window?RR_SHIFT_GOOD:RR_SHIFT_EARLY;
}
static inline const char *rr_drag_grade_text(int grade) {
    switch(grade) {
    case RR_SHIFT_EARLY:return "Short Shift!";
    case RR_SHIFT_GOOD:return "Good Shift!";
    case RR_SHIFT_PERFECT:return "Perfect Shift!";
    case RR_SHIFT_LATE:return "Over Rev!";
    default:return NULL;
    }
}
#endif
