/* A car's performance class from its own record (S1-12): how much acceleration its engine has to spare over the air from
 * rest to top speed, summed, and sorted into four classes. In first gear the class decides how hard the clutch drags a
 * falling engine down (S1-7.7). The spec leaves open how the 64 samples of the curve are made. Here: full throttle, each
 * gear held to its own shift speed, up to the limiter in the last one; checked against the spec's scores of the 31 stock
 * cars, 1% off on average, 2.2 at most, every class the same. PROVENANCE[PHY-01]. Pure; tools/perf_class_test.c drives it. */
#ifndef OPENUG2_PERF_CLASS_H
#define OPENUG2_PERF_CLASS_H
#include <math.h>
#include "drivetrain.h"
#include "resistance.h"

#define PERF_CLASS_SAMPLES 64
/* rpm of the engine per m/s of the car in this gear, by the driven wheels */
static inline double perf_class_rpm(const DrvCar *c, int gear) {
    double s = c->rear_share, r = (1 - s) * c->wheel_radius[0] + s * c->wheel_radius[3];
    double f = (1 - s) * c->final_front + s * c->final_rear;
    return c->ratio[gear] * f / r * 60 / (2 * 3.14159265358979323846);
}
static inline float perf_class_score(const DrvCar *c, const ResCar *air) {
    const double step = 1.3410818576812744;
    int gear = 2, last = c->gear_count + 1;
    double top = perf_class_rpm(c, last), a[PERF_CLASS_SAMPLES], score = 0;
    if (!(top > 0) || !(c->mass > 0)) return 0;
    top = c->max_rpm / top;
    for (int i = 0; i < PERF_CLASS_SAMPLES; i++) {
        double v = top * i / (PERF_CLASS_SAMPLES - 1);
        while (gear < last && v * perf_class_rpm(c, gear) > c->up_rpm[gear]) gear++;
        double k = perf_class_rpm(c, gear), at = (v * k - c->idle_rpm) / (c->max_rpm - c->idle_rpm) * (DRV_TORQUE_SAMPLES - 1);
        at = fmax(0, fmin(DRV_TORQUE_SAMPLES - 1, at));
        int j = (int)fmin(at, DRV_TORQUE_SAMPLES - 2);
        double torque = c->torque[j] + (c->torque[j + 1] - c->torque[j]) * (at - j);
        a[i] = torque * k * (2 * 3.14159265358979323846) / 60 / c->mass;
    }
    for (double v = 0; v <= top; v += step) {
        double at = v / top * (PERF_CLASS_SAMPLES - 1);
        int j = (int)fmin(at, PERF_CLASS_SAMPLES - 2);
        double own = a[j] + (a[j + 1] - a[j]) * (at - j), drag = v * air->drag * v / c->mass;
        if (own < drag) break;
        score += (own - drag) * step;
    }
    return (float)score;
}
static inline int perf_class_of(const DrvCar *c, const ResCar *air) {
    return drv_perf_class_resolve(c->forced_class, perf_class_score(c, air));
}
#endif
