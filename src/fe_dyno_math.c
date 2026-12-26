#include "fe_dyno_math.h"
#include "drivetrain.h"
#include <math.h>
#include <string.h>

void fe_dyno_curve(FeDynoCurve *out, const float torque[9], const float gain[9],
                   float idle, float maximum) {
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!torque || !isfinite(idle) || !isfinite(maximum) || idle < 0 || maximum <= idle) return;
    DrvCar car = {0};
    DrvTune tune = {0};
    car.idle_rpm = idle; car.max_rpm = maximum;
    tune.torque_scale = 1;
    for (int i = 0; i < 9; i++) {
        car.torque[i] = torque[i] + (gain ? gain[i] : 0);
        if (!isfinite(car.torque[i]) || car.torque[i] < 0) return;
    }
    FeDynoCurve curve = {0};
    /* Project choice: a fixed grid including both endpoints and all nine
     * source knots. Independent of elapsed time and simulation state. */
    for (int i = 0; i < FE_DYNO_POINTS; i++) {
        FeDynoPoint *p = &curve.points[i];
        p->rpm = idle + (maximum - idle) * ((float)i / (FE_DYNO_POINTS - 1));
        p->torque = 1000 * drv_engine_torque_at(&car, &tune, 2, 0, p->rpm, 1);
        /* P = torque * angular velocity; Nm and RPM give watts. */
        p->power = p->torque * p->rpm * (6.283185307179586 / 60000.0);
        if (!isfinite(p->torque) || !isfinite(p->power)) return;
        curve.peak_torque = fmaxf(curve.peak_torque, p->torque);
        curve.peak_power = fmaxf(curve.peak_power, p->power);
    }
    curve.valid = 1;
    *out = curve;
}
