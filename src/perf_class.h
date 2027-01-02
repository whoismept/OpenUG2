/* S1-12. The acceleration left after drag determines the first-gear clutch
 * response (S1-7.7). See PROVENANCE[PHY-01] and tools/perf_class_test.c. */
#ifndef OPENUG2_PERF_CLASS_H
#define OPENUG2_PERF_CLASS_H
#include <math.h>
#include "drivetrain.h"
#include "resistance.h"

#define PERF_CLASS_SAMPLES 64
static inline float perf_class_sample(const float *values, int count, float at) {
    if (!(at > 0)) return values[0];
    if (at >= count - 1) return values[count - 1];
    int i = (int)at;
    float t = at - i;
    return (1 - t) * values[i] + t * values[i + 1];
}

static inline float perf_class_score(const DrvCar *c, const ResCar *air) {
    const float step = 1.3410818576812744f;
    if (c->gear_count < 1 || c->gear_count > DRV_MAX_FORWARD ||
        !(c->mass > 0) || !(c->max_rpm > c->idle_rpm)) return 0;
    double rear = c->rear_share;
    float radius = (float)((1 - rear) * c->wheel_radius[0] + rear * c->wheel_radius[2]);
    float final = (float)((1 - rear) * c->final_front + rear * c->final_rear);
    if (!(radius > 0) || !(final > 0)) return 0;
    float inv_radius = 1 / radius;
    float torque_scale = (DRV_TORQUE_SAMPLES - 1) / (c->max_rpm - c->idle_rpm);

    /* Walk speed in equal steps. At a shift the new ratio acts on the
     * torque sampled at the old gear's rpm. The last point is zero. */
    float grid[92], end = 0;
    int n = 0, gear = 2, last = c->gear_count + 1;
    while (n < (int)(sizeof grid / sizeof grid[0])) {
        float rpm = (float)((double)end * inv_radius * c->ratio[gear] * final * 9.549304008483887);
        float shift = gear == last ? c->max_rpm + 500 : c->shift_rpm - 100;
        if (rpm >= shift) {
            if (gear == last) break;
            gear++;
        }
        float torque = perf_class_sample(c->torque, DRV_TORQUE_SAMPLES, (rpm - c->idle_rpm) * torque_scale);
        grid[n++] = (float)((double)torque * c->ratio[gear] * final * inv_radius / c->mass);
        end += step;
    }
    if (!n) return 0;
    grid[n - 1] = 0;

    /* The score integrates a resampled curve. Even the intermediate
     * values on the original speed grid can change at this stage. */
    float curve[PERF_CLASS_SAMPLES], scale = (n - 1) / end;
    for (int i = 0; i < PERF_CLASS_SAMPLES; i++)
        curve[i] = perf_class_sample(grid, n, (i * end / (PERF_CLASS_SAMPLES - 1)) * scale);
    float score = 0;
    for (float v = 0; v <= end; v += step) {
        float accel = perf_class_sample(curve, PERF_CLASS_SAMPLES, v * ((PERF_CLASS_SAMPLES - 1) / end));
        float drag = v * air->drag * v / c->mass;
        if (accel < drag) break;
        score += (accel - drag) * step;
    }
    return score;
}

static inline int perf_class_of(const DrvCar *c, const ResCar *air) {
    return drv_perf_class_resolve(c->forced_class, perf_class_score(c, air));
}
#endif
