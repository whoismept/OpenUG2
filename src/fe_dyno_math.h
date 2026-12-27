/* Read-only engine chart. Source torque uses the drivetrain's kN m units. */
#ifndef FE_DYNO_MATH_H
#define FE_DYNO_MATH_H
#define FE_DYNO_POINTS 129

typedef struct { float rpm, torque, power; } FeDynoPoint;
typedef struct {
    FeDynoPoint points[FE_DYNO_POINTS];
    float peak_torque, peak_power;
    int valid;
} FeDynoCurve;
/* Full throttle, no limiter or losses. Gain is the fitted upstream power
 * package, or NULL for stock. Invalid input clears the entire result. */
void fe_dyno_curve(FeDynoCurve *out, const float torque[9], const float gain[9],
                   float idle, float maximum);
#endif
