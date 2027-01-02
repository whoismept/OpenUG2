/* S1-12: the performance class of a car from its record. With DATA, against the spec's score of every stock car. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nfsu2.h"
#include "drive_stage1.h"
#include "perf_class.h"

static DrvCar made_up(void) {
    DrvCar c = { .mass = 1.2f, .wheel_radius = { .3f, .3f, .3f, .3f }, .launch_fraction = .8f, .final_front = 4, .final_rear = 4,
        .rear_share = 1, .clutch_k = .05f, .gear_count = 5, .clutch_rate = 4, .ratio = { -3, 0, 3.2f, 2, 1.4f, 1, .8f },
        .idle_rpm = 800, .shift_rpm = 6800, .max_rpm = 7200, .engine_inertia = .0003f };
    for (int i = 0; i < DRV_TORQUE_SAMPLES; i++) c.torque_primary[i] = .2f;
    assert(!drv_car_finalize(&c));
    return c;
}

int main(int argc, char **argv) {
    ResCar air = { .drag = .0004f, .limit_mph = 140 };
    DrvCar c = made_up();
    float stock = perf_class_score(&c, &air);
    assert(stock > 150 && stock < 500);
    /* More engine raises the score, more weight and more air lower it. */
    DrvCar more = c; for (int i = 0; i < DRV_TORQUE_SAMPLES; i++) more.torque_primary[i] *= 3;
    assert(!drv_car_finalize(&more) && perf_class_score(&more, &air) > 2.9f * stock && perf_class_of(&more, &air) == 0);
    DrvCar heavy = c; heavy.mass *= 2; assert(perf_class_score(&heavy, &air) < .51f * stock && perf_class_of(&heavy, &air) == 3);
    ResCar thick = air; thick.drag *= 4; assert(perf_class_score(&c, &thick) < stock);
    more.forced_class = 2; assert(perf_class_of(&more, &air) == 3);
    for (int i = 0; i < DRV_TORQUE_SAMPLES; i++) more.torque[i] = 0;
    assert(perf_class_score(&more, &air) == 0);
    /* The drive gets it at the start and keeps it over a reset. */
    static Stage1Drive s; float still[2] = { 0, 0 };
    ResCar full = { .drag = .0004f, .front = .1f, .rear = .1f, .limit_mph = 140 };
    c.theta_max[0] = c.theta_max[1] = 12; c.mu_peak[0] = c.mu_peak[1] = 1.7f; c.mu_slide[0] = c.mu_slide[1] = 1.5f;
    assert(!stage1_drive_init(&s, &c, &full, 0));
    assert(s.drivetrain.perf_class == perf_class_of(&c, &full) && s.drivetrain.perf_class != DRV_PERF_CLASS_UNSET);
    int kept = s.drivetrain.perf_class; stage1_drive_reset(&s, still, 0); assert(s.drivetrain.perf_class == kept);

    char path[512], line[256]; long n = 0; unsigned char *data = NULL;
    if (argc > 2) { snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", argv[2]); data = n2_read_file(path, &n); }
    if (!data) { puts("perf-class-test: ok (no game data: stock cars not compared)"); return 0; }
    FILE *f = fopen(argv[1], "r"); assert(f);
    int cars = 0, forced = 0, synthetic = 0; double worst = 0, sum = 0, max_abs = 0;
    while (fgets(line, sizeof line, f)) {
        char name[64], source[64]; int flag, want; float score = 0;   /* the traffic's rows give no score */
        if (sscanf(line, "%63[^,],%63[^,],%d,%f,%d", name, source, &flag, &score, &want) != 5 &&
            sscanf(line, "%63[^,],%63[^,],%d,%*[^0-9],%d", name, source, &flag, &want) != 4 &&
            sscanf(line, "%63[^,],%63[^,],%d,,%d", name, source, &flag, &want) != 4) continue;
        if (!strcmp(source, "synthetic")) {
            float scale; int used = 0;
            assert(sscanf(name, "350Z_scale_%f%n", &scale, &used) == 1 && name[used] == '\0');
            assert(isfinite(scale) && scale >= 0 && !flag);
            DrvCar car; ResCar res;
            assert(stage1_car_read(data, n, "350Z", &car) && stage2_car_read(data, n, "350Z", &res));
            for (int i = 0; i < DRV_TORQUE_SAMPLES; i++) {
                car.torque_primary[i] *= scale;
                car.torque_secondary[i] *= scale;
            }
            assert(!drv_car_finalize(&car));
            double error = fabs((double)perf_class_score(&car, &res) - score);
            max_abs = fmax(max_abs, error);
            assert(error <= .001 && perf_class_of(&car, &res) == want);
            synthetic++;
            continue;
        }
        if (strcmp(source, "retail_stock")) continue;
        DrvCar car; ResCar res;
        if (!stage1_car_read(data, n, name, &car) || !stage2_car_read(data, n, name, &res)) { printf("no record: %s\n", name); continue; }
        assert((car.forced_class != 0) == (flag != 0) && perf_class_of(&car, &res) == want);
        if (flag) { forced++; continue; }
        double actual = perf_class_score(&car, &res);
        double error = fabs(actual - score);
        assert(isfinite(actual) && score > 0 && error <= .001);
        double off = error / score;
        cars++; sum += off; worst = fmax(worst, off); max_abs = fmax(max_abs, error);
    }
    fclose(f); free(data);
    assert(cars == 31 && forced == 15 && synthetic == 11);
    printf("perf-class-test: ok, %d cars, %d traffic and %d synthetic; mean %.5f%%, worst %.5f%%, max absolute %.6f\n",
        cars, forced, synthetic, 100 * sum / cars, 100 * worst, max_abs);
    return 0;
}
