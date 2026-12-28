/* Performance configuration over the existing car readers. No source file is
 * changed: one framed car record is copied and rebuilt from stock on each fit.
 * Composition follows the car targets and package shares. */
#ifndef OPENUG2_SHOP_PERFORMANCE_H
#define OPENUG2_SHOP_PERFORMANCE_H
#include "shop.h"
#include "drive_stage1.h"
#include "physics.h"

typedef struct { int cat, group, chassis; const char *title, *key, *icon; } ShopPerformanceCategory;
static const ShopPerformanceCategory shop_performance_categories[] = {
    { SHOP_PERF_WEIGHT, 6, 0, "Weight Reduction", "WEIGHT", "SHOP_ICON_PERFORMANCE" },
    { SHOP_PERF_NITROUS, 4, 1, "Nitrous", "NITROUS", "PERFORMANCE_NITROUS" },
    { SHOP_PERF_TURBO, 9, 0, "Turbo", "TURBO", "PERFORMANCE_TURBO" },
    { SHOP_PERF_SUSPENSION, 3, 1, "Suspension", "SUSPENSION", "PERFORMANCE_SUSPENSION" },
    { SHOP_PERF_BRAKES, 8, 1, "Brakes", "BRAKES", "PERFORMANCE_BRAKES" },
    { SHOP_PERF_ECU, 2, 0, "ECU", "ECU", "PERFORMANCE_ECU" },
    { SHOP_PERF_TIRES, 7, 1, "Tires", "TIRES", "PERFORMANCE_TIRES" }
};
#define SHOP_PERFORMANCE_COUNT ((int)(sizeof shop_performance_categories / sizeof *shop_performance_categories))
typedef struct { unsigned char data[16 + N2_GLOBAL_CAR_STRIDE]; char name[32]; int valid; } ShopPerformanceSource;
typedef struct {
    N2PhysicsAttr legacy;
    DrvCar drive; ResCar resistance; BrkCar brakes; LatCar lateral; CtCar contacts; BodyCar body;
    float nitrous_capacity, nitrous_scale; int nitrous_stage;   /* NOS-01; all 0 without a bottle */
} ShopPerformanceCar;

static int shop_performance_source(ShopPerformanceSource *s, const unsigned char *data, long len, const char *name) {
    memset(s, 0, sizeof *s);
    long row = n2_global_car_record(data, len, name);
    if (row < 0) return 0;
    uint32_t tag = 0x34600, size = 8 + N2_GLOBAL_CAR_STRIDE;
    memcpy(s->data, &tag, 4); memcpy(s->data + 4, &size, 4); memset(s->data + 8, 0x11, 8);
    memcpy(s->data + 16, data + row, N2_GLOBAL_CAR_STRIDE);
    snprintf(s->name, sizeof s->name, "%s", name); s->valid = 1;
    return 1;
}

/* Tiers are cumulative; unused package axes are -1. */
static int shop_performance_share(const ShopPriceBook *b, int cat, int tier, int axes, float u[3]) {
    memset(u, 0, 3 * sizeof *u);
    if (cat < 0 || cat >= SHOP_PERF_CATS || axes < 1 || axes > 3 ||
        tier < 0 || tier > 3 || !b || (tier && !b->have_perf)) return 0;
    for (int l = 1; l <= tier; l++) {
        if (b->nperf[cat][l] < 1 || b->nperf[cat][l] > 4) return 0;
        for (int k = 0; k < b->nperf[cat][l]; k++)
            for (int a = 0; a < axes; a++) {
                float v = b->perf[cat][l][k].share[a];
                if (!isfinite(v) || (v < 0 && v != -1)) return 0;
                if (v != -1) u[a] += v;
            }
    }
    for (int a = 0; a < axes; a++) {
        if (!isfinite(u[a])) return 0;
        u[a] = fmaxf(0, fminf(1, u[a]));
    }
    return 1;
}
static void shop_performance_put(unsigned char *r, int at, float value) { memcpy(r + at, &value, 4); }
static void shop_performance_blend(unsigned char *r, int at, int target, float u) {
    float stock = shop_rd_f32(r + at), end = shop_rd_f32(r + target);
    shop_performance_put(r, at, stock + (end - stock) * u);
}

/* New categories use package axis shares and the car's own upgrade targets.
 * Gearboxes keep the existing upstream tier interpretation. */
static int shop_performance_read(const ShopPerformanceSource *s, const ShopPriceBook *b,
                                 const int level[SHOP_PERF_CATS], int chassis, ShopPerformanceCar *out) {
    if (!s || !s->valid || !out) return 0;
    unsigned char data[sizeof s->data]; memcpy(data, s->data, sizeof data);
    unsigned char *r = data + 16;
    for (int i = 0; i < SHOP_PERFORMANCE_COUNT; i++) {
        int c = shop_performance_categories[i].cat, l = level[c];
        float u[3];
        if (!shop_performance_share(b, c, l, c == SHOP_PERF_SUSPENSION ? 3 : 1, u)) return 0;
        if (!l) continue; /* stock must not touch unused target fields */
        switch (c) {
        case SHOP_PERF_WEIGHT:
            shop_performance_put(r, 0x220, shop_rd_f32(r + 0x220) * (1 + (shop_rd_f32(r + 0x450) - 1) * u[0]));
            shop_performance_blend(r, 0x270, 0x458, u[0]);
            break;
        case SHOP_PERF_TURBO:
            for (int k = 0; k < 9; k++) shop_performance_blend(r, 0x334 + 4 * k, 0x620 + 4 * k, u[0]);
            break;
        case SHOP_PERF_SUSPENSION:
            shop_performance_put(r, 0x118, shop_rd_f32(r + 0x118) - shop_rd_f32(r + 0x710) * u[0]);
            for (int a = 0; a < 2; a++) {
                shop_performance_blend(r, 0x280 + 32 * a, 0x6d0 + 32 * a, u[0]);
                shop_performance_blend(r, 0x284 + 32 * a, 0x6d4 + 32 * a, u[0]);
                shop_performance_blend(r, 0x290 + 32 * a, 0x6e0 + 32 * a, u[1]);
            }
            break;
        case SHOP_PERF_BRAKES:
            shop_performance_blend(r, 0x384, 0x6c0, u[0]);
            shop_performance_blend(r, 0x388, 0x6c4, u[0]);
            break;
        case SHOP_PERF_ECU: {
            int tier = (int)(3 * u[0] + .5f);
            if (tier > 3) return 0;
            for (int k = 0; k < 9; k++)
                shop_performance_put(r, 0x310 + 4 * k, shop_rd_f32(r + 0x310 + 4 * k) + shop_rd_f32(r + 0x5f0 + 4 * k) * u[0]);
            if (tier) for (int k = 0; k < 3; k++)
                shop_performance_put(r, 0x300 + 4 * k, shop_rd_f32(r + 0x300 + 4 * k) + shop_rd_f32(r + 0x560 + 64 * (tier - 1) + 4 * k));
            for (int l = 1; l <= level[c]; l++) for (int k = 0; k < b->nperf[c][l]; k++) {
                int id = b->perf[c][l][k].id;
                if (id == 45 || id == 46 || id == 51) shop_performance_put(r, 0x3a0, 0);
            }
            break;
        }
        case SHOP_PERF_TIRES:
            for (int a = 0; a < 2; a++) {
                shop_performance_blend(r, 0x1ec + 32 * a, 0x65c + 32 * a, u[0]);
                shop_performance_blend(r, 0x1f0 + 32 * a, 0x660 + 32 * a, u[0]);
            }
            break;
        }
    }
    ShopPerformanceCar t; memset(&t, 0, sizeof t);
    int bottle = level[SHOP_PERF_NITROUS];
    if (bottle) {   /* a bigger bottle replaces the smaller: its own share of the car's full capacity, not the sum */
        if (!b->nperf[SHOP_PERF_NITROUS][bottle]) return 0;
        t.nitrous_capacity = shop_rd_f32(r + 0x3b0) + (shop_rd_f32(r + 0x690) - shop_rd_f32(r + 0x3b0)) * b->perf[SHOP_PERF_NITROUS][bottle][0].share[0];
        t.nitrous_scale = shop_rd_f32(r + 0x69c); t.nitrous_stage = bottle;
        if (!isfinite(t.nitrous_capacity) || t.nitrous_capacity <= 0 || t.nitrous_capacity > 60 ||
            !isfinite(t.nitrous_scale) || t.nitrous_scale <= 0 || t.nitrous_scale > 5) t.nitrous_capacity = t.nitrous_scale = (float)(t.nitrous_stage = 0);
    }
    /* Legacy selects engine/gearbox in physics.c. Its old engine tier arrays
     * overlap ECU fields; use the engine target with package shares so
     * buying ECU does not add the same torque twice. Retain the
     * upstream fallback when package data is missing. */
    if (!n2_global_physics_attr(data, sizeof data, s->name, &t.legacy)) return 0;
    for (int l = 1; l <= 3; l++) {
        float u[3];
        if (shop_performance_share(b, SHOP_PERF_ENGINE, l, 1, u))
            for (int k = 0; k < 9; k++)
                t.legacy.torque_gain[l][k] = shop_rd_f32(r + 0x530 + 4 * k) * u[0];
    }
    if (chassis) {
        int engine = level[SHOP_PERF_ENGINE], gearbox = level[SHOP_PERF_TRANSMISSION];
        if (engine < 0 || engine > 3 || gearbox < 0 || gearbox > 3) return 0;
        if (engine) for (int k = 0; k < 9; k++)
            shop_performance_put(r, 0x310 + 4 * k, shop_rd_f32(r + 0x310 + 4 * k) + t.legacy.torque_gain[engine][k]);
        if (gearbox) {
            int at = 0x460 + 64 * (gearbox - 1);
            memcpy(r + 0x2c8, r + at + 8, 12);
            memcpy(r + 0x2d8, r + at + 0x18, 4);
            memcpy(r + 0x2e0, r + at + 0x20, 32);
        }
        if (!stage1_car_read(data, sizeof data, s->name, &t.drive) ||
            !stage2_car_read(data, sizeof data, s->name, &t.resistance) ||
            !stage3_car_read(data, sizeof data, s->name, &t.brakes) ||
            !stage4_car_read(data, sizeof data, s->name, &t.lateral) ||
            !stage5_car_read(data, sizeof data, s->name, &t.contacts) ||
            !stage5_body_car_read(data, sizeof data, s->name, &t.body)) return 0;
    }
    *out = t;
    return 1;
}

/* Preview quantities use the same configured drivetrain as driving. These are
 * upstream comparison bars, not a reconstruction of the retail rating solver. */
static int shop_performance_stats(const DrvCar *c, float raw[3]) {
    if (c->gear_count < 1 || c->gear_count > 6 || !isfinite(c->mass) ||
        c->mass <= 0 || c->wheel_radius[2] <= 0) return 0;
    float peak = 0, fin = c->rear_share >= .5f ? c->final_rear : c->final_front;
    float first = fabsf(c->ratio[2]), top = fabsf(c->ratio[c->gear_count + 1]), r = c->wheel_radius[2];
    if (fin <= 0 || first <= 0 || top <= 0) return 0;
    for (int k = 0; k < DRV_TORQUE_SAMPLES; k++) peak = fmaxf(peak, c->torque[k]);
    raw[0] = peak * first * fin / r / c->mass;
    raw[1] = c->max_rpm * .10471976f * r / (top * fin);
    raw[2] = .5f * (c->mu_peak[0] + c->mu_peak[1]);
    return isfinite(raw[0]) && isfinite(raw[1]) && isfinite(raw[2]);
}

static int shop_performance_effect(const ShopPerformanceCar *a, const ShopPerformanceCar *b, int cat, int chassis) {
    switch (cat) {
    case SHOP_PERF_WEIGHT: return a->legacy.mass_tonnes != b->legacy.mass_tonnes;
    case SHOP_PERF_TURBO: return memcmp(a->legacy.torque, b->legacy.torque, sizeof a->legacy.torque) != 0;
    case SHOP_PERF_ECU: return memcmp(a->legacy.torque, b->legacy.torque, sizeof a->legacy.torque) != 0 ||
        a->legacy.idle_rpm != b->legacy.idle_rpm || a->legacy.redline_rpm != b->legacy.redline_rpm ||
        a->legacy.limiter_rpm != b->legacy.limiter_rpm || (chassis && a->resistance.limit_mph != b->resistance.limit_mph);
    case SHOP_PERF_NITROUS: return chassis && a->nitrous_capacity != b->nitrous_capacity;
    case SHOP_PERF_BRAKES: return chassis && memcmp(&a->brakes, &b->brakes, sizeof a->brakes) != 0;
    case SHOP_PERF_SUSPENSION: return chassis && memcmp(&a->contacts, &b->contacts, sizeof a->contacts) != 0;
    case SHOP_PERF_TIRES: return chassis && (memcmp(a->drive.mu_peak, b->drive.mu_peak, sizeof a->drive.mu_peak) != 0 ||
        memcmp(a->drive.mu_slide, b->drive.mu_slide, sizeof a->drive.mu_slide) != 0);
    default: return 0;
    }
}

static int shop_performance_live_effect(const ShopPerformanceCar *a, const ShopPerformanceCar *b, int cat, int chassis, int engine, int gearbox) {
    if (!chassis && (cat == SHOP_PERF_WEIGHT || cat == SHOP_PERF_TURBO || cat == SHOP_PERF_ECU)) {
        /* Legacy thrust is capped. Do not sell a mass/curve change that the current
         * engine/gearbox and that cap would completely hide in ordinary driving. */
        PhysVehicle before = phys_vehicle_from_source(&a->legacy, engine, gearbox, 0, 0, 0, 0);
        PhysVehicle after = phys_vehicle_from_source(&b->legacy, engine, gearbox, 0, 0, 0, 0);
        return before.accel != after.accel;
    }
    return shop_performance_effect(a, b, cat, chassis);
}
static void shop_performance_options(const ShopPerformanceSource *source, const ShopPriceBook *prices,
                                     int chassis, int engine, int gearbox, int available[SHOP_PERF_CATS]) {
    memset(available, 0, SHOP_PERF_CATS * sizeof *available);
    int level[SHOP_PERF_CATS] = {0}; ShopPerformanceCar stock;
    if (!shop_performance_read(source, prices, level, chassis, &stock)) return;
    for (int i = 0; i < SHOP_PERFORMANCE_COUNT; i++) {
        const ShopPerformanceCategory *c = &shop_performance_categories[i];
        if (c->chassis && !chassis) continue;
        ShopPerformanceCar previous = stock;
        for (int l = 1; l <= 3; l++) {
            ShopPerformanceCar fitted;
            level[c->cat] = l;
            if (shop_perf_price(prices, c->cat, l) >= 0 &&
                shop_performance_read(source, prices, level, chassis, &fitted) &&
                shop_performance_live_effect(&stock, &fitted, c->cat, chassis, engine, gearbox) &&
                shop_performance_live_effect(&previous, &fitted, c->cat, chassis, engine, gearbox) &&
                (c->cat != SHOP_PERF_BRAKES ||
                 (fitted.brakes.service >= previous.brakes.service && fitted.brakes.handbrake >= previous.brakes.handbrake))) {
                available[c->cat] |= 1 << l;
                previous = fitted;
            }
        }
        level[c->cat] = 0;
    }
}
static void shop_performance_drive_apply(Stage1Drive *drive, const ShopPerformanceCar *fitted,
                                         const float velocity[2], float heading) {
    /* Rebuild motion with the fitted tuning and the existing host policy. */
    drive->drivetrain.car = fitted->drive;
    drive->resistance_car = fitted->resistance;
    drive->drivetrain.brakes.car = fitted->brakes;
    drive->lateral_car = fitted->lateral;
    drive->inverse_yaw_inertia = 1 / lat_inertia(fitted->drive.mass, fitted->lateral.dimensions);
    drive->contacts.car = fitted->contacts;
    drive->body_car = fitted->body;
    stage1_drive_reset(drive, velocity, heading);
}

static void shop_performance_menu(ShopMenu *m, const ShopPriceBook *b, const char *car,
                                   const int available[SHOP_PERF_CATS]) {
    static const char *const names[4] = { "Stock", "Street", "Pro", "Extreme" };
    for (int i = 0; i < SHOP_PERFORMANCE_COUNT; i++) {
        const ShopPerformanceCategory *c = &shop_performance_categories[i];
        if (!(available[c->cat] & 14)) continue;
        if (!shop_menu_category(m, c->title)) continue;
        shop_set_icon(m->cat[m->ncat - 1].icon, c->icon);
        for (int l = 0; l < 4; l++) {
            if (l && !(available[c->cat] & (1 << l))) continue;
            int price = l ? shop_perf_price(b, c->cat, l) : 0;
            if (price < 0) continue;
            char key[48]; snprintf(key, sizeof key, "%s/%s/%d", car, c->key, l);
            ShopItem *it = shop_menu_item(m, names[l], l ? key : "", SHOP_DO_PERFORMANCE, c->cat, l, price);
            if (!it || !l) continue;
            it->nparts = b->nperf[c->cat][l];
            for (int k = 0; k < it->nparts; k++) {
                it->part_name[k] = b->perf[c->cat][l][k].name;
                it->part_price[k] = b->perf[c->cat][l][k].price;
            }
        }
    }
}
#endif
