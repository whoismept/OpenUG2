/* Headless production shop/garage/configuration tests. All tuning and prices
 * below are synthetic; no game records or tables are embedded in this test. */
static int shop_application_main(int argc, char **argv);
#define main shop_application_main
#ifndef SHOP_TEST_MAIN
#define SHOP_TEST_MAIN "../src/main.c"
#endif
#include SHOP_TEST_MAIN
#undef main
void save_notice_report(int ok, int automatic) { (void)ok; (void)automatic; }   /* no screen here */

static int checks, failures;
#define CHECK(c, text) do { checks++; if (!(c)) { failures++; printf("FAIL: %s\n", text); } } while (0)
static unsigned char source[16 + 0x890];
static void putf(unsigned char *r, int o, float f) { memcpy(r + o, &f, 4); }
static void puti(unsigned char *r, int o, uint32_t i) { memcpy(r + o, &i, 4); }
static void tuning(void) {
    memset(source, 0, sizeof source);
    puti(source, 0, 0x34600); puti(source, 4, sizeof source - 8); memset(source + 8, 0x11, 8);
    unsigned char *r = source + 16;
    strcpy((char *)r, "SYNTH"); strcpy((char *)r + 0x40, "CARS\\SYNTH\\GEOMETRY.BIN");
    putf(r, 0x220, 1.2f); putf(r, 0x224, 4); putf(r, 0x228, 1.6f); putf(r, 0x22c, 1.4f);
    putf(r, 0x230, 1); putf(r, 0x244, 1); putf(r, 0x258, 1); putf(r, 0x270, 1);
    for (int k = 0; k < 4; k++) {
        int o = 0x120 + 48 * k;
        putf(r, o, k < 2 ? 1 : -1); putf(r, o + 4, k & 1 ? -.7f : .7f);
        putf(r, o + 16, .3f); putf(r, o + 20, .2f); puti(r, o + 24, k);
    }
    for (int a = 0; a < 2; a++) {
        int o = 0x1e0 + 32 * a;
        putf(r, o, .1f); putf(r, o + 4, .2f); putf(r, o + 8, 1);
        putf(r, o + 12, 1); putf(r, o + 16, .8f);
        o = 0x280 + 32 * a;
        putf(r, o, 1); putf(r, o + 4, 20); putf(r, o + 8, 1); putf(r, o + 12, 1);
        putf(r, o + 16, 1); putf(r, o + 20, .2f); putf(r, o + 24, -.2f);
        o = 0x6d0 + 32 * a;
        putf(r, o, 1.2f); putf(r, o + 4, 30); putf(r, o + 16, 1.5f);
        putf(r, 0x65c + 32 * a, 1.3f); putf(r, 0x660 + 32 * a, 1);
    }
    putf(r, 0x2c0, .3f); putf(r, 0x2c8, 3); putf(r, 0x2cc, 3);
    putf(r, 0x2d0, 0); putf(r, 0x2d4, .01f); puti(r, 0x2d8, 5); putf(r, 0x2dc, 1);
    const float ratios[8] = { -3, 0, 3, 2, 1.5f, 1, .8f, 0 };
    memcpy(r + 0x2e0, ratios, sizeof ratios);
    putf(r, 0x300, 800); putf(r, 0x304, 6000); putf(r, 0x308, 7000); putf(r, 0x30c, .2f);
    for (int k = 0; k < 9; k++) {
        putf(r, 0x310 + 4 * k, .12f); putf(r, 0x334 + 4 * k, .02f); putf(r, 0x620 + 4 * k, .08f);
        for (int l = 0; l < 4; l++) putf(r, 0x530 + 64 * l + 4 * k, .02f * (l + 1));
    }
    for (int l = 0; l < 3; l++) {
        memcpy(r + 0x460 + 64 * l, r + 0x2c0, 64);
        putf(r, 0x468 + 64 * l, 3.2f + .2f * l); putf(r, 0x46c + 64 * l, 3.2f + .2f * l);
        for (int k = 0; k < 3; k++) putf(r, 0x560 + 64 * l + 4 * k, (l + 1) * 100);
    }
    putf(r, 0x370, .0007f); putf(r, 0x374, .1f); putf(r, 0x378, .1f); putf(r, 0x380, 1.1f);
    putf(r, 0x384, .5f); putf(r, 0x388, .2f); putf(r, 0x38c, .4f);
    putf(r, 0x398, 1); putf(r, 0x39c, 1); putf(r, 0x3a0, 130);
    putf(r, 0x450, .9f); putf(r, 0x458, 1.2f);
    putf(r, 0x6c0, .8f); putf(r, 0x6c4, .3f); putf(r, 0x710, .05f);
}
static void prices(void) {
    static unsigned char data[8 + 30 * 380];
    memset(data, 0, sizeof data); puti(data, 0, 0x34a15); puti(data, 4, sizeof data - 8);
    for (int c = 0; c < SHOP_PERF_CATS; c++) for (int l = 1; l <= 3; l++) {
        unsigned char *r = data + 8 + (3 * c + l - 1) * 380;
        puti(r, 0, c); puti(r, 4, l); puti(r, 8, 1);
        puti(r, 12, c == SHOP_PERF_ECU ? 45 : 10 + c); puti(r, 16, 123 + c);
        puti(r, 20, 100 + 10 * c + 200 * l);
        for (int a = 0; a < 4; a++) putf(r, 60 + 4 * a, a < 3 ? 1.0f / 3 : -1);
    }
    CHECK(shop_price_book(data, sizeof data, &g_prices) == 1, "synthetic package table reads");
    g_prices.have_groups = 1;
    for (int g = 1; g <= 10; g++) {
        g_prices.have_group[g] = 1;
        for (int l = 0; l < 3; l++) g_prices.group[g][l] = (ShopUnlockLevel){0, 0, 2, l + 1, 1u << 16 | 1u};
    }
}
static CtGround test_ground(void *user, const float point[3], int wheel) {
    (void)user; (void)point; (void)wheel;
    return (CtGround){.found = 1, .surface = CT_SURFACE_ID_DEFAULT, .normal = {0, 0, 1}};
}
static void setup(Career *career) {
    tuning(); prices(); memset(&g_dbg, 0, sizeof g_dbg);
    strcpy(g_dbg.car_name, "SYNTH");
    static const char cars[1][64] = { "SYNTH" }; g_dbg.car_list = cars; g_dbg.n_cars = 1;
    g_gdata = source; g_glen = sizeof source;
    publish_performance_source(NULL, source, sizeof source, "SYNTH");
    CHECK(n2_global_physics_attr(source, sizeof source, "SYNTH", &g_vehicle_source), "legacy stock reads");
    g_dbg.perf_source_available = g_vehicle_source_valid = 1;
    DrvCar drive; ResCar air; BrkCar brakes; LatCar lat; CtCar contacts; BodyCar body;
    CHECK(stage1_car_read(source, sizeof source, "SYNTH", &drive) && stage2_car_read(source, sizeof source, "SYNTH", &air) &&
        stage3_car_read(source, sizeof source, "SYNTH", &brakes) && stage4_car_read(source, sizeof source, "SYNTH", &lat) &&
        stage5_car_read(source, sizeof source, "SYNTH", &contacts) && stage5_body_car_read(source, sizeof source, "SYNTH", &body), "all stock readers accept fixture");
    CHECK(!stage1_drive_init(&g_stage1, &drive, &air, 0) && !stage3_drive_brakes(&g_stage1, &brakes, 0, 0) &&
        !stage4_drive_lateral(&g_stage1, &lat, 1, 0) && !stage5_drive_contacts(&g_stage1, &contacts, test_ground, NULL) &&
        !stage5_drive_body(&g_stage1, &body, 1, 0, 0), "production drivetrain configured");
    g_stage1_requested = 1;
    career_new(career); career->money = 100000;
    g_shop_career = career; memset(&g_career_data, 0, sizeof g_career_data); g_career_data_ok = 1; g_unlock_all = 0;
    garage_new(&g_garage); g_garage_on = 1; strcpy(g_garage_file, "build/performance_garage.sav");
}
static int item(const ShopMenu *m, const char *title, int l) {
    for (int c = 0; c < m->ncat; c++) if (!strcmp(m->cat[c].title, title))
        return m->cat[c].count > l ? m->cat[c].first + l : -1;
    return -1;
}
static int file_has(const char *path, const char *text) {
    FILE *f = fopen(path, "r"); if (!f) return 0;
    char line[1024]; int found = 0;
    while (fgets(line, sizeof line, f)) if (strstr(line, text)) found = 1;
    fclose(f); return found;
}
static void save_test(void) {
    /* This behavior check also compiles against the old garage implementation. */
    FILE *f = fopen("build/performance_input.sav", "w");
    CHECK(f != NULL, "save fixture opens"); if (!f) return;
    fprintf(f, "%s\ncar SYNTH kit -1 parts -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 wheel -1 -1 paint -1 0 0 0 neon -1 0 0 0 rim -1 0 0 0 vinyl -1 perf 2 3 spec 1 2 3 4 5 performance 1 0 0 0 2 3 1 2 3 0\n", GARAGE_FILE_MAGIC);
    fclose(f);
    Garage garage; CHECK(garage_load(&garage, "build/performance_input.sav") == 1, "extended save loads");
    CHECK(garage_save(&garage, "build/performance_output.sav"), "extended save writes");
    CHECK(file_has("build/performance_output.sav", " performance 1 0 0 0 2 3 1 2 3 0"), "all added levels survive round trip");
    CHECK(garage_find(&garage, "SYNTH") && garage_find(&garage, "SYNTH")->engine == 2 &&
        garage_find(&garage, "SYNTH")->gearbox == 3 && garage_find(&garage, "SYNTH")->spec[4] == 5, "existing save fields preserved");
#ifdef OPENUG2_SHOP_PERFORMANCE_H
    f = fopen("build/performance_input.sav", "r"); char header[64] = {0}, line[1024] = {0};
    CHECK(f && fgets(header, sizeof header, f) && fgets(line, sizeof line, f), "read old-save fixture prefix");
    if (f) fclose(f);
    char *suffix = strstr(line, " performance");
    CHECK(suffix != NULL, "old-save fixture has extension to remove");
    if (suffix) {
        strcpy(suffix, "\n");
        f = fopen("build/performance_old.sav", "w");
        if (f) { fputs(header, f); fputs(line, f); fclose(f); }
        CHECK(garage_load(&garage, "build/performance_old.sav") == 1, "save predating extra categories loads");
        const GarageFit *fit = garage_find(&garage, "SYNTH");
        int stock = fit != NULL;
        for (int c = 0; fit && c < SHOP_PERF_CATS; c++) if (fit->performance[c]) stock = 0;
        CHECK(stock && fit->engine == 2 && fit->gearbox == 3 && fit->spec[4] == 5, "old save keeps existing fields and added categories are stock");
        strcpy(suffix, " performance 9\n");
        f = fopen("build/performance_invalid.sav", "w");
        if (f) { fputs(header, f); fputs(line, f); fclose(f); }
        CHECK(garage_load(&garage, "build/performance_invalid.sav") == -1 && !garage.n, "invalid added level is rejected atomically");
        strcpy(suffix, " performance 1 2\n");
        f = fopen("build/performance_invalid.sav", "w");
        if (f) { fputs(header, f); fputs(line, f); fclose(f); }
        CHECK(garage_load(&garage, "build/performance_invalid.sav") == -1 && !garage.n, "truncated added levels are rejected atomically");
        static const char *const damaged[] = {
            " performance 4294967297 0 0 0 0 0 0 0 0 0\n",
            " performance 1 0 0 0 0 0 0 0 0 0junk\n",
            " performance 1 0 0 0 0 0 0 0 0 0 performance 0\n"
        };
        for (int i = 0; i < 3; i++) {
            strcpy(suffix, damaged[i]);
            f = fopen("build/performance_invalid.sav", "w");
            if (f) { fputs(header, f); fputs(line, f); fclose(f); }
            CHECK(garage_load(&garage, "build/performance_invalid.sav") == -1 && !garage.n,
                "damaged performance suffix is rejected atomically");
        }
    }
#endif
}
#ifdef OPENUG2_SHOP_PERFORMANCE_H
static void retail_test(const char *root) {
    long len = 0; unsigned char *data = load_global_car_data(root, &len);
    if (!data) { puts("SKIP: optional local car data unavailable"); return; }
    ShopPriceBook book; N2GlobalCarTable table;
    CHECK(shop_price_book(data, len, &book) > 0 && book.have_perf, "local package table reads");
    CHECK(n2_global_car_table(data, len, &table), "local car table reads");
    if (!n2_global_car_table(data, len, &table)) { free(data); return; }
    for (int cat = 0; cat < SHOP_PERF_CATS; cat++) {
        int used = 0, unit = 0;
        for (int a = 0; a < 4; a++) {
            float total = 0; int have = 0;
            for (int l = 1; l <= 3; l++) for (int k = 0; k < book.nperf[cat][l]; k++) {
                float v = book.perf[cat][l][k].share[a];
                if (v != -1) { total += v; have = 1; }
            }
            used += have;
            unit += have && isfinite(total) && fabsf(total - 1) < .01f;
        }
        printf("local category %d: %d used axes, %d sum within 1%% of one across three tiers\n", cat, used, unit);
    }
    int lighter = 0, engine = 0, turbo = 0, ecu = 0, grip = 0, braking = 0;
    int spring = 0, roll = 0, lower = 0, yaw = 0, rpm = 0, gearbox = 0;
    int cars = 0, tiers = 0, brake_offers = 0;
    for (long row = table.beg; row < table.end; row += N2_GLOBAL_CAR_STRIDE) {
        if (n2_u32(data + row + 0x844)) continue; /* same player-car filter as the shop */
        const unsigned char *r = data + row;
        lighter += shop_rd_f32(r + 0x450) > 0 && shop_rd_f32(r + 0x450) < 1;
        yaw += shop_rd_f32(r + 0x458) < shop_rd_f32(r + 0x270);
        int eng = 1, tur = 1, ec = 1, gr = 1, br = 1, sp = 1, ar = 1, rp = 1, gb = 1;
        float turbo_total = 0, stock_total = 0;
        for (int k = 0; k < 9; k++) {
            turbo_total += shop_rd_f32(r + 0x620 + 4 * k);
            stock_total += shop_rd_f32(r + 0x334 + 4 * k);
            eng &= shop_rd_f32(r + 0x530 + 4 * k) > 0;
            tur &= shop_rd_f32(r + 0x620 + 4 * k) >= shop_rd_f32(r + 0x334 + 4 * k);
            ec &= shop_rd_f32(r + 0x5f0 + 4 * k) > 0;
        }
        for (int a = 0; a < 2; a++) {
            gr &= shop_rd_f32(r + 0x65c + 32 * a) > shop_rd_f32(r + 0x1ec + 32 * a) &&
                  shop_rd_f32(r + 0x660 + 32 * a) > shop_rd_f32(r + 0x1f0 + 32 * a);
            br &= shop_rd_f32(r + 0x6c0 + 4 * a) > shop_rd_f32(r + 0x384 + 4 * a);
            sp &= shop_rd_f32(r + 0x6d4 + 32 * a) > shop_rd_f32(r + 0x284 + 32 * a);
            ar &= shop_rd_f32(r + 0x6e0 + 32 * a) >= shop_rd_f32(r + 0x290 + 32 * a);
        }
        for (int l = 0; l < 3; l++) {
            for (int k = 0; k < 3; k++) rp &= shop_rd_f32(r + 0x560 + 64 * l + 4 * k) >= 0;
            gb &= shop_rd_f32(r + 0x468 + 64 * l) > 0 && shop_rd_u32(r + 0x478 + 64 * l) >= 3 &&
                  shop_rd_u32(r + 0x478 + 64 * l) <= 6;
        }
        engine += eng; turbo += tur && turbo_total > stock_total; ecu += ec; grip += gr; braking += br;
        spring += sp; roll += ar; lower += shop_rd_f32(r + 0x710) > 0; rpm += rp; gearbox += gb;
        const char *name = (const char *)data + row;
        ShopPerformanceSource src; ShopPerformanceCar stock, fitted;
        int levels[SHOP_PERF_CATS] = {0};
        int source_ok = shop_performance_source(&src, data, len, name);
        CHECK(source_ok, "local player source reads");
        if (!source_ok) continue;
        int stock_ok = shop_performance_read(&src, &book, levels, 1, &stock);
        CHECK(stock_ok, "local stock configuration reads");
        if (!stock_ok) continue;
        int offered[SHOP_PERF_CATS];
        shop_performance_options(&src, &book, 1, 0, 0, offered);
        brake_offers += !!(offered[SHOP_PERF_BRAKES] & 14);
        for (int c = 0; c < SHOP_PERFORMANCE_COUNT; c++) {
            int cat = shop_performance_categories[c].cat;
            for (int l = 1; l <= 3; l++) {
                levels[cat] = l;
                int valid = shop_performance_read(&src, &book, levels, 1, &fitted);
                CHECK(valid, "local tier validates through existing readers");
                if (valid && (offered[cat] & (1 << l)))
                    CHECK(shop_performance_effect(&stock, &fitted, cat, 1), "local offered tier changes a supported car value");
                tiers++;
            }
            levels[cat] = 0;
        }
        for (int c = 0; c < SHOP_PERFORMANCE_COUNT; c++) levels[shop_performance_categories[c].cat] = 3;
        CHECK(shop_performance_read(&src, &book, levels, 1, &fitted), "local combined upgrades validate");
        cars++;
    }
    printf("local data: %d player cars, %d added category tiers checked\n", cars, tiers);
    printf("local directions over %d cars: lighter %d, engine increments positive %d, turbo no lower with higher total %d, ECU increments positive %d, both grip fields higher on both axles %d, both brake strengths higher %d\n",
        cars, lighter, engine, turbo, ecu, grip, braking);
    printf("local other targets over %d cars: yaw lower %d, springs stiffer %d, anti-roll no lower %d, centre lowering positive %d, RPM increments nonnegative %d, gearbox blocks valid %d\n",
        cars, yaw, spring, roll, lower, rpm, gearbox);
    printf("local brake packages offered: %d of %d cars\n", brake_offers, cars);
    free(data);
}
#endif
int main(int argc, char **argv) {
    static Career career; static ShopMenu menu;
    static const char *const titles[] = { "Weight Reduction", "Turbo", "Suspension", "Brakes", "ECU", "Tires" };
    static const int cats[] = { SHOP_PERF_WEIGHT, SHOP_PERF_TURBO, SHOP_PERF_SUSPENSION, SHOP_PERF_BRAKES, SHOP_PERF_ECU, SHOP_PERF_TIRES };
    static const int groups[] = { 6, 9, 3, 8, 2, 7 };
    save_test(); setup(&career);
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    for (int c = 0; c < 6; c++) for (int l = 1; l <= 3; l++) {
        int at = item(&menu, titles[c], l);
        CHECK(at >= 0, "supported category/tier is offered"); if (at < 0) continue;
        const ShopItem *it = &menu.item[at];
        CHECK(it->price == 100 + 10 * cats[c] + 200 * l, "category/tier has its own package price");
        CHECK(it->nparts == 1 && it->part_name[0] == (uint32_t)(123 + cats[c]) && it->part_price[0] == it->price, "package contents use the price record");
        CHECK(it->locked && it->why[0], "category/tier observes its level lock");
        Career before = career; Garage garage = g_garage; DbgState debug = g_dbg;
        shop_choose(&menu, at, &career, 1, 0, NULL);
        CHECK(!memcmp(&before, &career, sizeof career) && !memcmp(&garage, &g_garage, sizeof garage) && !memcmp(&debug, &g_dbg, sizeof debug), "locked purchase changes nothing");
        /* Unlock only this category and this tier, then rebuild through main.c. */
        g_prices.group[groups[c]][l - 1].kind = 0;
        shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1); at = item(&menu, titles[c], l);
        CHECK(at >= 0 && !menu.item[at].locked, "category uses the mapped unlock group and tier");
        g_prices.group[groups[c]][l - 1].kind = 2;
        shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    }
#ifdef OPENUG2_SHOP_PERFORMANCE_H
    const float stopped[2] = {0};
    for (int c = 0; c < 6; c++) {
        setup(&career);
        for (int l = 1; l <= 3; l++) {
            g_prices.group[groups[c]][l - 1].kind = 0;
            shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
            int at = item(&menu, titles[c], l); CHECK(at >= 0, "unlocked tier exists"); if (at < 0) continue;
            ShopItem selected = menu.item[at];
            shop_car_stats(&menu, "build");
            CHECK(menu.item[at].has_stat, "offered tier has preview bars");
            career.money = selected.price - 1;
            Career before = career; Garage garage = g_garage; DbgState debug = g_dbg;
            shop_choose(&menu, at, &career, 1, 0, NULL);
            CHECK(!memcmp(&before, &career, sizeof career) && !memcmp(&garage, &g_garage, sizeof garage) && !memcmp(&debug, &g_dbg, sizeof debug), "insufficient funds changes nothing");
            career.money = 100000;
            int64_t money = career.money;
            shop_performance_refresh(stopped, 0); ShopPerformanceCar old, fitted;
            int levels[SHOP_PERF_CATS]; shop_performance_levels(levels);
            CHECK(shop_performance_read(&g_performance_source, &g_prices, levels, 1, &old), "current setup reads");
            shop_choose(&menu, at, &career, 1, 0, NULL); shop_performance_refresh(stopped, 0);
            CHECK(career.money == money - selected.price && career_owns(&career, selected.key) && shop_item_fitted(&selected), "purchase charges once and fits the tier");
            shop_performance_levels(levels);
            CHECK(shop_performance_read(&g_performance_source, &g_prices, levels, 1, &fitted) && shop_performance_effect(&old, &fitted, cats[c], 1), "each bought tier changes the configured car");
            float share = (float)l / 3;
            switch (cats[c]) {
            case SHOP_PERF_WEIGHT:
                CHECK(fabsf(fitted.drive.mass - (1.2f - .12f * share)) < 1e-6f && fitted.body.inertia[0] < old.body.inertia[0], "weight changes mass and rebuilt inertia"); break;
            case SHOP_PERF_TURBO:
                CHECK(fabsf(fitted.drive.torque[4] - (.14f + .06f * share)) < 1e-6f, "turbo blends the secondary torque curve"); break;
            case SHOP_PERF_SUSPENSION: {
                CHECK(fabsf(fitted.contacts.axle[0].stiffness - (20 + 10 * share)) < 1e-5f &&
                    fabsf(fitted.contacts.centre[2] + .05f * share) < 1e-6f, "suspension changes stiffness and centre height");
                CtWheel a = {.contact = 1}, b = a;
                ct_spring(&a, &old.contacts.axle[0], .1f, 0, 0, .01f);
                ct_spring(&b, &fitted.contacts.axle[0], .1f, 0, 0, .01f);
                CHECK(b.scalar != a.scalar, "suspension changes the contact force"); break;
            }
            case SHOP_PERF_BRAKES: {
                CHECK(fabsf(fitted.brakes.service - (.5f + .3f * share)) < 1e-6f, "brakes blend the service strength");
                BrkPedals pedal = {.service = 1}; BrkFrame a, b;
                brk_distribute(&old.brakes, &pedal, 30, &a); brk_distribute(&fitted.brakes, &pedal, 30, &b);
                CHECK(b.service[0] > a.service[0], "brake purchase changes wheel braking"); break;
            }
            case SHOP_PERF_ECU:
                CHECK(fabsf(fitted.drive.torque[4] - (.14f + .08f * share)) < 1e-6f &&
                    fitted.drive.max_rpm == 7000 + 100 * l && fitted.resistance.limit_mph == 0, "ECU changes torque, RPM limits and governor"); break;
            case SHOP_PERF_TIRES:
                CHECK(fabsf(fitted.drive.mu_peak[0] - (1 + .3f * share)) < 1e-6f &&
                    fabsf(fitted.drive.mu_slide[1] - (.8f + .2f * share)) < 1e-6f, "tires change both axles' peak and sliding grip"); break;
            }
            CHECK(!memcmp(&g_stage1.drivetrain.car, &fitted.drive, sizeof fitted.drive) &&
                !memcmp(&g_stage1.drivetrain.brakes.car, &fitted.brakes, sizeof fitted.brakes) &&
                !memcmp(&g_stage1.contacts.car, &fitted.contacts, sizeof fitted.contacts) &&
                !memcmp(&g_stage1.body_car, &fitted.body, sizeof fitted.body) && g_stage1.body.mass == fitted.drive.mass,
                "driving receives the effective drivetrain, brakes, contact and body values");
            Garage loaded; CHECK(garage_load(&loaded, g_garage_file) == 1 && garage_find(&loaded, "SYNTH") &&
                garage_find(&loaded, "SYNTH")->performance[cats[c]] == l, "purchased tier survives production save");
            money = career.money; shop_choose(&menu, at, &career, 1, 0, NULL);
            CHECK(career.money == money, "fitted tier cannot be charged again");
            shop_choose(&menu, item(&menu, titles[c], 0), &career, 1, 0, NULL);
            CHECK(g_dbg.perf_level[cats[c]] == 0 && career.money == money, "stock refit is free");
            shop_choose(&menu, at, &career, 1, 0, NULL); shop_performance_refresh(stopped, 0);
            CHECK(shop_item_fitted(&selected) && career.money == money, "owned tier refits free after removal");
        }
    }
    setup(&career);
    g_prices.group[1][1].kind = g_prices.group[5][2].kind = 0;
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    shop_choose(&menu, item(&menu, "Engine", 2), &career, 1, 0, NULL);
    shop_choose(&menu, item(&menu, "Transmission", 3), &career, 1, 0, NULL);
    shop_performance_refresh(stopped, 0);
    CHECK(g_stage1.drivetrain.car.torque[4] > .14f && g_stage1.drivetrain.car.final_front > 3,
        "existing engine and gearbox levels also reach the dynamic drivetrain");
    for (int c = 0; c < 6; c++) {
        g_prices.group[groups[c]][2].kind = 0;
        shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
        shop_choose(&menu, item(&menu, titles[c], 3), &career, 1, 0, NULL);
    }
    shop_performance_refresh(stopped, 0);
    DrvCar installed = g_stage1.drivetrain.car; CtCar installed_contact = g_stage1.contacts.car;
    Garage reloaded;
    CHECK(garage_load(&reloaded, g_garage_file) == 1, "combined purchases reload");
    memset(g_dbg.perf_level, 0, sizeof g_dbg.perf_level);
    g_dbg.perf_power_level = g_dbg.perf_transmission_level = 0;
    shop_performance_refresh(stopped, 0);
    shop_restore_performance(garage_find(&reloaded, "SYNTH"));
    shop_performance_refresh(stopped, 0);
    CHECK(!memcmp(&installed, &g_stage1.drivetrain.car, sizeof installed) &&
        !memcmp(&installed_contact, &g_stage1.contacts.car, sizeof installed_contact), "reload restores the same fitted physics");
    CHECK(career_save(&career, "build/performance_career.sav"), "purchase ownership saves");
    Career career_back; CHECK(career_load(&career_back, "build/performance_career.sav") == 1 &&
        career_back.money == career.money && career_back.nowned == career.nowned, "purchase ownership and cash reload");
    GarageFit *other = garage_fit(&reloaded, "OTHER");
    CHECK(other != NULL, "second car has its own garage record");
    if (other) {
        other->performance[SHOP_PERF_WEIGHT] = 1;
        other->engine = 1; other->gearbox = 1;
        strcpy((char *)source + 16, "OTHER");
        strcpy((char *)source + 16 + 0x40, "CARS\\OTHER\\GEOMETRY.BIN");
        putf(source + 16, 0x220, 1.8f);
        publish_performance_source(NULL, source, sizeof source, "OTHER");
        CHECK(g_performance_source.valid, "second car source validates");
        shop_restore_performance(other); shop_performance_refresh(stopped, 0);
        CHECK(fabsf(g_stage1.drivetrain.car.mass - 1.74f) < 1e-6f &&
            !g_dbg.perf_level[SHOP_PERF_TIRES] && g_dbg.perf_power_level == 1,
            "changing cars applies its own source and levels");
        tuning(); publish_performance_source(NULL, source, sizeof source, "SYNTH");
        shop_restore_performance(garage_find(&reloaded, "SYNTH"));
        shop_performance_refresh(stopped, 0);
        CHECK(!memcmp(&installed, &g_stage1.drivetrain.car, sizeof installed) &&
            !memcmp(&installed_contact, &g_stage1.contacts.car, sizeof installed_contact),
            "returning to the first car keeps all its fitted levels");
    }
    setup(&career);
    shop_performance_refresh(stopped, 0);
    g_stage1.body.momentum[0] = 17;
    g_stage1.drivetrain.omega_e = 42;
    shop_performance_refresh(stopped, 0);
    CHECK(g_stage1.body.momentum[0] == 17 && g_stage1.drivetrain.omega_e == 42,
        "unchanged levels do not reset driving state");
    g_stage1.damage_mask = 3; g_stage1.resistance_input.reduction = .25f;
    g_dbg.perf_level[SHOP_PERF_WEIGHT] = 1;
    shop_performance_refresh(stopped, 0);
    CHECK(g_stage1.damage_mask == 3 && g_stage1.resistance_input.reduction == .25f &&
        g_stage1.contact_query == test_ground && g_stage1.inertia_selector == 1,
        "refitting preserves host damage, resistance, contacts and body policy");
    memset(source, 0, sizeof source);
    int copied_levels[SHOP_PERF_CATS] = {0}; ShopPerformanceCar copied;
    CHECK(shop_performance_read(&g_performance_source, &g_prices, copied_levels, 1, &copied),
        "source owns its record after the caller releases or replaces the input");
    setup(&career);
    g_prices.group[6][0].kind = 0;
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    int damaged_tier = item(&menu, "Weight Reduction", 1);
    putf(g_performance_source.data + 16, 0x450, NAN);
    Career undamaged_career = career; Garage undamaged_garage = g_garage;
    shop_choose(&menu, damaged_tier, &career, 1, 0, NULL);
    CHECK(!memcmp(&career, &undamaged_career, sizeof career) &&
        !memcmp(&g_garage, &undamaged_garage, sizeof g_garage) && !g_dbg.perf_level[SHOP_PERF_WEIGHT],
        "a damaged target cannot be charged or installed from a stale menu");
    setup(&career);
    float share[3];
    g_prices.perf[SHOP_PERF_SUSPENSION][1][0].share[0] = 2;
    g_prices.perf[SHOP_PERF_SUSPENSION][1][0].share[1] = 0;
    g_prices.perf[SHOP_PERF_SUSPENSION][1][0].share[2] = 0;
    CHECK(shop_performance_share(&g_prices, SHOP_PERF_SUSPENSION, 1, 3, share) && share[0] == 1,
        "one oversized axis cannot extrapolate past its target");
    g_prices.perf[SHOP_PERF_SUSPENSION][1][0].share[0] = NAN;
    CHECK(!shop_performance_share(&g_prices, SHOP_PERF_SUSPENSION, 1, 3, share), "nonfinite share is rejected");
    g_prices.nperf[SHOP_PERF_SUSPENSION][1] = 5;
    CHECK(!shop_performance_share(&g_prices, SHOP_PERF_SUSPENSION, 1, 3, share), "invalid part count is rejected");
    CHECK(!shop_performance_share(&g_prices, -1, 1, 1, share) &&
        !shop_performance_share(&g_prices, SHOP_PERF_WEIGHT, 1, 4, share), "invalid share dimensions are rejected");
    DrvCar bad_preview = g_stage1.drivetrain.car; float raw[3];
    bad_preview.gear_count = 100;
    CHECK(!shop_performance_stats(&bad_preview, raw), "preview rejects out-of-range gear count");
    setup(&career);
    int engine_ecu[SHOP_PERF_CATS] = {0}; ShopPerformanceCar combined;
    engine_ecu[SHOP_PERF_ENGINE] = engine_ecu[SHOP_PERF_ECU] = 3;
    CHECK(shop_performance_read(&g_performance_source, &g_prices, engine_ecu, 1, &combined) &&
        fabsf(combined.drive.torque[4] - (.14f + .02f + .08f)) < 1e-6f &&
        fabsf(combined.legacy.torque[4] + combined.legacy.torque_gain[3][4] - combined.drive.torque[4]) < 1e-6f,
        "engine and ECU use separate targets exactly once in both backends");
    setup(&career);
    g_stage1_requested = 0;
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    CHECK(item(&menu, "Brakes", 1) < 0 && item(&menu, "Tires", 1) < 0 && item(&menu, "Suspension", 1) < 0, "legacy mode offers no unsupported chassis parts");
    setup(&career);
    g_stage1_requested = 0;
    for (int k = 0; k < 9; k++) putf(g_performance_source.data + 16, 0x310 + 4 * k, 1);
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    CHECK(item(&menu, "Weight Reduction", 1) < 0, "legacy thrust cap cannot hide a sold weight upgrade");
    setup(&career);
    for (int k = 0; k < 9; k++) putf(g_performance_source.data + 16, 0x620 + 4 * k, .02f);
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    CHECK(item(&menu, "Turbo", 1) < 0, "a car with no turbo improvement cannot buy turbo tiers");
    setup(&career);
    putf(g_performance_source.data + 16, 0x6c4, .1f);
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    CHECK(item(&menu, "Brakes", 1) < 0, "a brake package cannot weaken either brake");
    setup(&career);
    g_prices.nperf[SHOP_PERF_WEIGHT][1] = 0;
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    CHECK(item(&menu, "Weight Reduction", 1) < 0, "missing package data does not produce invented prices or effects");
    CHECK(item(&menu, "Nitrous", 1) < 0 && item(&menu, "Aero", 1) < 0, "unimplemented categories are absent");
    setup(&career);
    g_prices.group[6][0].kind = 0;
    shop_build(&menu, 0, SHOP_PERFORMANCE, &career, 1);
    int refused = item(&menu, "Weight Reduction", 1);
    career.nowned = CAREER_MAX_OWNED;
    for (int i = 0; i < career.nowned; i++) snprintf(career.owned[i], CAREER_KEY, "FULL/%d", i);
    Career full = career; Garage unchanged = g_garage; DbgState unchanged_debug = g_dbg;
    shop_choose(&menu, refused, &career, 1, 0, NULL);
    CHECK(!memcmp(&full, &career, sizeof full) && !memcmp(&unchanged, &g_garage, sizeof unchanged) &&
        !memcmp(&unchanged_debug, &g_dbg, sizeof unchanged_debug), "full ownership table refuses without changing anything");
    if (argc > 1) retail_test(argv[1]);
#else
    (void)argc; (void)argv;
#endif
    printf("shop_performance_test: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
