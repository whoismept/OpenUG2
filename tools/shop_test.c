/* shop_test.c -- shop sites, menu navigation and purchases (src/shop.h, src/career.h). */
#include <stdio.h>
#include "shop.h"
#include "career.h"
#include "garage.h"
#include "shop_cam.h"

static int checks, failed;
#define CHECK(cond, what) do { checks++; if (!(cond)) { failed++; printf("FAIL: %s\n", what); } } while (0)

static uint32_t won_set[8]; static int nwon;
static int test_won(uint32_t h, void *x) { (void)x; for (int i = 0; i < nwon; i++) if (won_set[i] == h) return 1; return 0; }
static int saved_won(uint32_t h, void *ctx) {
    char key[24]; snprintf(key, sizeof key, "CEV/%08x", h);
    return career_owns((const Career *)ctx, key);
}

int main(int argc, char **argv) {
    {   /* shop preview cameras (SHOP-12): car at the origin facing +x */
        const float base[3] = { 0, 0, SHOP_TURNTABLE_TOP };   /* on the turntable: the room's floor is z 0 */
        float eye[3], aim[3], view;
        ShopCamPreset p = shop_cam_static[0];
        /* The camera solved from the original PC frame (shop_cam.h): eye 9.3 m before the turntable's centre and
           1.42 m over the floor, looking 0.67 degrees down through a 35.2 degree lens. */
        p.turn = 90; shop_cam_pose(&p, base, 0, eye, aim, &view);
        CHECK(fabsf(-eye[0] - 9.3f) < 0.2f && fabsf(eye[1]) < 1e-3f, "measured distance: 90 stands behind the car");
        CHECK(fabsf(eye[2] - 1.42f) < 0.05f, "measured eye height");
        CHECK(fabsf(atan2f(eye[2] - aim[2], hypotf(aim[0] - eye[0], aim[1] - eye[1])) * 57.29578f - 0.67f) < 0.1f, "measured pitch");
        CHECK(fabsf(p.fov * 1.1f - 35.2f) < 0.1f, "measured lens");
        CHECK(fabsf(view) < 1e-3f, "the room runs from the eye past the car");
        p.turn = 270; shop_cam_pose(&p, base, 0, eye, aim, &view);
        CHECK(eye[0] > 9.3f && fabsf(eye[1]) < 1e-3f, "270: camera ahead of the car");
        p.turn = 0; shop_cam_pose(&p, base, 0, eye, aim, &view);
        CHECK(eye[1] < -9.3f, "0: camera on the right");
        p.turn = 180; shop_cam_pose(&p, base, 0, eye, aim, &view);
        CHECK(eye[1] > 9.3f, "180: camera on the left");
        /* where the line of sight passes the turntable: the front brake row meets the front right wheel's side,
           the quarter decal rows the car's rear on both sides */
        shop_cam_pose(&shop_cam_part[0][SCAM_FRONT_BRAKE], base, 0, eye, aim, &view);
        CHECK(aim[0] > 0.5f && eye[1] < -4.0f && aim[2] < 0.7f, "front brake looks low and ahead of the centre");
        shop_cam_pose(&shop_cam_part[0][SCAM_DECAL_LEFT_QUARTER], base, 0, eye, aim, &view);
        CHECK(eye[1] > 0 && aim[0] < 0, "left quarter aims behind the centre");
        shop_cam_pose(&shop_cam_part[0][SCAM_DECAL_RIGHT_QUARTER], base, 0, eye, aim, &view);
        CHECK(eye[1] < 0 && aim[0] < 0.3f, "right quarter aims behind the front");
        shop_cam_pose(&shop_cam_part[0][SCAM_TRUNK_AUDIO], base, 0, eye, aim, &view);
        CHECK(eye[0] < 0 && eye[2] > 3.9f && aim[2] < 1.0f, "trunk audio looks down from behind");
        CHECK(shop_cam_part[0][SCAM_DECAL_LEFT_DOOR].turn > 90 && shop_cam_part[0][SCAM_DECAL_LEFT_DOOR].turn < 180, "left door decal turn");
        CHECK(shop_cam_part[1][SCAM_FRONT_BUMPER].fov == 30.0f && shop_cam_part[0][SCAM_FRONT_BUMPER].fov == 24.0f, "SUV row differs");
        CHECK(shop_cam_preset(SCAM_ENGINE, "HUMMER") == &shop_cam_hummer_engine, "hummer engine");
        CHECK(shop_cam_preset(SCAM_ENGINE, "ESCALADE") == &shop_cam_part[1][SCAM_ENGINE], "SUV engine");
        CHECK(shop_cam_preset(SCAM_STATIC, "navigator") == &shop_cam_static[1], "SUV whole car");
        CHECK(shop_cam_preset(SCAM_HOOD, "RX8") == &shop_cam_part[0][SCAM_HOOD], "car row");
        CHECK(!shop_cam_is_suv("HUMMERX") && !shop_cam_is_suv(NULL), "suv names exact");
        ShopCamPreset a = shop_cam_static[0], b = a; a.turn = 350; b.turn = 10;
        for (int k = 0; k < 200; k++) shop_cam_ease(&a, &b, 0.1f);
        CHECK(fabsf(a.turn - 10) < 0.01f, "ease reaches its target");
        a.turn = 350; shop_cam_ease(&a, &b, 0.5f);
        CHECK(fabsf(a.turn - 0) < 0.01f || fabsf(a.turn - 360) < 0.01f, "turn eases the short way");
        int rows_ok = 1;
        for (int g = 0; g < 2; g++) for (int r = 0; r < SCAM_ROWS; r++) {
            const ShopCamPreset *q = &shop_cam_part[g][r];
            if (!(q->fov > 10 && q->fov < 45 && q->turn >= 0 && q->turn < 360 && q->xlook - q->zoom > 5)) rows_ok = 0;
        }
        CHECK(rows_ok, "preset rows in range");
    }
    const char *dir = argc > 1 ? argv[1] : "build";
    CHECK(shop_kind_of("XO_SHOPBEAM_BODY_1A_RR_00") == SHOP_BODY, "body beam");
    CHECK(shop_kind_of("xo_ShopBeam_PERFORMANCE_1a_") == SHOP_PERFORMANCE, "case-insensitive, truncated name");
    CHECK(shop_kind_of("XO_SHOPBEAM_SPECIALTIES_1A_") == SHOP_SPECIALTIES, "specialties");
    CHECK(shop_kind_of("XO_SHOPBEAM_GRAPHICS_1A_RR_") == SHOP_GRAPHICS, "graphics");
    CHECK(shop_kind_of("XO_SHOPBEAM_CARLOT_1B_RR_00") == SHOP_CARLOT, "car lot");
    CHECK(shop_kind_of("XO_SHOPBEAM_GARAGE_1A_RR_00") == SHOP_GARAGE, "garage");
    CHECK(shop_kind_of("XO_SHOPBEAM_BODYX_1A") == -1, "token must end at an underscore");
    CHECK(shop_kind_of("EL_XO_SHOPBEAM_BODY_01") == -1, "effect-layer names are not beams");
    CHECK(shop_kind_of("XO_TUNNELBEAM_1A_JM_00") == -1 && shop_kind_of(NULL) == -1, "other meshes");
    CHECK(shop_hash("") == 0xFFFFFFFFu && shop_hash("A") == 0xFFFFFFFFu * 33u + 'A', "archive hash convention");

    ShopSite s[4]; int n = 0;
    float a[3] = {100, 100, 10}, b[3] = {120, 100, 12}, c[3] = {300, 100, 10}, d[3] = {118, 100, 10};
    float e2[3] = {170, 100, 10};
    n = shop_site_add(s, n, 4, SHOP_BODY, a);
    n = shop_site_add(s, n, 4, SHOP_BODY, b);
    CHECK(n == 1 && s[0].beams == 2 && s[0].pos[0] == 110 && s[0].pos[2] == 11, "beams of one door merge at their mean");
    n = shop_site_add(s, n, 4, SHOP_BODY, c);
    n = shop_site_add(s, n, 4, SHOP_GRAPHICS, d);
    CHECK(n == 3 && s[0].icon && s[1].icon && s[2].icon, "far beam and other kind start new sites with icons");
    ShopSite two[2]; int n2 = shop_site_add(two, 0, 2, SHOP_SPECIALTIES, a);
    n2 = shop_site_add(two, n2, 2, SHOP_SPECIALTIES, e2);
    CHECK(n2 == 2 && two[0].icon && !two[1].icon, "a second door 70 m away is a site without its own icon");
    float bad[3] = {NAN, 0, 0};
    n = shop_site_add(s, n, 4, SHOP_BODY, bad);
    n = shop_site_add(s, n, 4, SHOP_KINDS, a);
    CHECK(n == 3, "non-finite positions and unknown kinds are ignored");
    n = shop_site_add(s, n, 4, SHOP_CARLOT, c);
    n = shop_site_add(s, n, 4, SHOP_GARAGE, a);
    CHECK(n == 4, "capacity is respected");
    float p[3] = {113, 104, 11};
    CHECK(shop_site_near(s, n, p, SHOP_ENTER_M) == 0, "nearest site in range");
    float q[3] = {118, 104, 30};
    CHECK(shop_site_near(s, n, q, SHOP_ENTER_M) == -1, "a road 19 m above does not open the shop");
    float r[3] = {200, 100, 10};
    CHECK(shop_site_near(s, n, r, SHOP_ENTER_M) == -1, "out of range");

    ShopMenu m; shop_menu_begin(&m, 0, SHOP_BODY);
    shop_menu_category(&m, "BODY KIT");
    shop_menu_item(&m, "Kit 00 stock", "", SHOP_DO_KIT, 0, 0, 0);
    shop_menu_item(&m, "kit 01", "MIATA/KIT/1", SHOP_DO_KIT, 1, 0, shop_price(SHOP_DO_KIT, 0));
    shop_menu_category(&m, "EMPTY");
    shop_menu_category(&m, "Rims");
    shop_menu_item(&m, "5zigen 1", "RIM/5ZIGEN/1", SHOP_DO_RIM, 0, 1, shop_price(SHOP_DO_RIM, 0));
    CHECK(m.ncat == 3 && m.nitem == 3 && !strcmp(m.item[0].label, "Kit 00 stock") && !strcmp(m.cat[2].title, "Rims"),
          "labels keep their case for the authored font");
    CHECK(shop_menu_input(&m, SHOP_IN_UP) == -1 && m.cat_sel == 2, "up wraps to the last category");
    CHECK(shop_menu_input(&m, SHOP_IN_DOWN) == -1 && m.cat_sel == 0, "down wraps to the first");
    shop_menu_input(&m, SHOP_IN_DOWN);
    CHECK(shop_menu_input(&m, SHOP_IN_CONFIRM) == -1 && m.depth == 0, "an empty category does not open");
    shop_menu_input(&m, SHOP_IN_DOWN);
    CHECK(shop_menu_input(&m, SHOP_IN_CONFIRM) == -1 && m.depth == 1, "category opens");
    CHECK(shop_menu_input(&m, SHOP_IN_CONFIRM) == 2, "confirm returns the global item index");
    shop_menu_input(&m, SHOP_IN_BACK);
    CHECK(m.open && m.depth == 0, "back returns to the category list");
    shop_menu_input(&m, SHOP_IN_BACK);
    CHECK(!m.open && shop_menu_input(&m, SHOP_IN_CONFIRM) == -1, "back again closes; a closed menu ignores input");

    /* authored marker effects: a synthetic 0x35020 record inside a container */
    int part = -1;
    CHECK(shop_effect_of("XEE_Event_BODYSHOP_IconA_02", &part) == SHOP_BODY && part == SHOP_FX_ICON, "body icon effect");
    CHECK(shop_effect_of("XEE_Event_CARLOT_SmokeB_01", &part) == SHOP_CARLOT && part == SHOP_FX_SMOKEB, "car lot smoke B");
    CHECK(shop_effect_of("XEE_Event_Circuit_IconA_01", &part) == -1 && shop_effect_of("XEE_Event_GARAGE_Beam_01", &part) == -1,
          "race markers and unknown parts are not shops");
    {
        static unsigned char d[8 + 8 + 4 * 208];
        uint32_t w;
        w = 0x80035000u; memcpy(d, &w, 4); w = 8 + 4 * 208; memcpy(d + 4, &w, 4);
        w = 0x35020u; memcpy(d + 8, &w, 4); w = 4 * 208; memcpy(d + 12, &w, 4);
        static const char *const names[4] = { "XEE_Event_GRAPHICS_IconA_01", "XEE_Event_GRAPHICS_RingA_01",
                                              "XEE_Event_GRAPHICS_SmokeA_01", "XEE_Event_PERFORMANCE_RingA_01" };
        const float pos[4][3] = { {454.6f, -1554.1f, 16.2f}, {454.6f, -1554.1f, 13.6f}, {462.2f, -1551.1f, 21.7f}, {839.4f, -1404.5f, 9.2f} };
        for (int r = 0; r < 4; r++) {
            unsigned char *rec = d + 16 + r * 208;
            float m[16] = { -0.37f, 0.93f, 0, 0,  -0.93f, -0.37f, 0, 0,  0, 0, 1, 0,  pos[r][0], pos[r][1], pos[r][2], 1 };
            memcpy(rec + 88, m, sizeof m);
            memcpy(rec + 168, names[r], strlen(names[r]));
        }
        ShopSite fx[8]; int nf = shop_sites_from_effects(d, (long)sizeof d, fx, 0, 8);
        CHECK(nf == 2 && fx[0].kind == SHOP_GRAPHICS && fx[1].kind == SHOP_PERFORMANCE, "one site per shop");
        CHECK(fx[0].have[SHOP_FX_ICON] && fx[0].have[SHOP_FX_RING] && fx[0].have[SHOP_FX_SMOKEA] && !fx[0].have[SHOP_FX_SMOKEB],
              "parts within 20 m join their shop");
        CHECK(fx[0].pos[2] == 13.6f && fx[0].fx[SHOP_FX_ICON][2] == 16.2f, "the site stands on its ground ring");
        CHECK(fabsf(fx[0].out[0] + 0.37f) < 1e-3f && fabsf(fx[0].out[1] - 0.93f) < 1e-3f, "facing from the transform's first row");
        CHECK(shop_sites_from_effects(d, 12, fx, 0, 8) == 0, "a truncated bundle yields nothing");
        CHECK(fabsf(fx[0].axis[SHOP_FX_SMOKEA][2] - 1.0f) < 1e-4f, "each part keeps its emission axis");
    }
    /* marker particle definitions: a synthetic 0x35021 chunk, padding, header, two records */
    {
        enum { PAD = 8, REC = SHOP_FXDEF_BYTES };
        static unsigned char d[8 + PAD + 16 + 2 * REC];
        uint32_t w; float f;
        w = 0x35021u; memcpy(d, &w, 4); w = PAD + 16 + 2 * REC; memcpy(d + 4, &w, 4);
        memset(d + 8, 0x11, PAD);
        w = 2; memcpy(d + 8 + PAD + 12, &w, 4);
        static const char *const names[2] = { "XEE_Event_BODYSHOP_SmokeA_01", "XE_IP_Smelt_SmokeA_01" };
        for (int r = 0; r < 2; r++) {
            unsigned char *rec = d + 8 + PAD + 16 + r * REC;
            f = 5; memcpy(rec + 0x34, &f, 4); f = 2; memcpy(rec + 0x3c, &f, 4);
            f = 8; memcpy(rec + 0x44, &f, 4); f = 0.2f; memcpy(rec + 0x48, &f, 4);
            for (int k = 0; k < 4; k++) {
                f = 200; memcpy(rec + 0xa0 + 16 * k, &f, 4);
                f = (float)(50 * k); memcpy(rec + 0xa0 + 16 * k + 12, &f, 4);
                f = (float)(1 + 3 * k); memcpy(rec + 0xe0 + 4 * k, &f, 4);
            }
            memcpy(rec + 0x180, names[r], strlen(names[r]));
        }
        static ShopFxDef def[SHOP_KINDS][SHOP_FX_PARTS];
        int got = shop_fx_defs_from_bundle(d, (long)sizeof d, def);
        const ShopFxDef *s = &def[SHOP_BODY][SHOP_FX_SMOKEA];
        CHECK(got == 1 && s->have && s->rate == 5 && s->life == 2 && s->speed == 8, "smoke definition read by name");
        CHECK(fabsf(s->rgba[0][0] - 200 / 255.0f) < 1e-5f && fabsf(s->rgba[3][3] - 150 / 255.0f) < 1e-5f && s->size[3] == 10,
              "colour and size keys");
        CHECK(fabsf(shop_fx_key(s->size, 0.5f) - 5.5f) < 1e-4f && shop_fx_key(s->size, 2) == 10, "keys evenly spaced, clamped");
        memset(def, 0, sizeof def);
        w = 3; memcpy(d + 8 + PAD + 12, &w, 4);
        CHECK(shop_fx_defs_from_bundle(d, (long)sizeof d, def) == 0, "a record count past the chunk is refused");
    }

    /* career price tables: one performance block and one unlock group, inside a container */
    {
        static unsigned char d[8 + 8 + 380 + 8 + 40];
        uint32_t w; int32_t s; int16_t h;
        w = 0x80034A10u; memcpy(d, &w, 4); w = 8 + 380 + 8 + 40; memcpy(d + 4, &w, 4);
        w = 0x34A15u; memcpy(d + 8, &w, 4); w = 380; memcpy(d + 12, &w, 4);
        unsigned char *blk = d + 16;
        w = SHOP_PERF_ENGINE; memcpy(blk, &w, 4); w = 2; memcpy(blk + 4, &w, 4); w = 3; memcpy(blk + 8, &w, 4);
        for (int k = 0; k < 3; k++) { w = 19 + k; memcpy(blk + 12 + 92 * k, &w, 4); w = 0xABC0 + k; memcpy(blk + 16 + 92 * k, &w, 4);
                                      s = k ? 500 : 1000; memcpy(blk + 20 + 92 * k, &s, 4); }
        unsigned char *g = d + 16 + 380;
        w = 0x34A1Cu; memcpy(g, &w, 4); w = 40; memcpy(g + 4, &w, 4);
        w = 36; memcpy(g + 8, &w, 4);
        for (int k = 0; k < 3; k++) { h = (int16_t)(100 * (k + 1)); memcpy(g + 12 + 12 * k, &h, 2);
                                      h = (int16_t)(k == 0 ? 750 : k == 1 ? 1100 : -1); memcpy(g + 14 + 12 * k, &h, 2); g[16 + 12 * k] = 1; g[17 + 12 * k] = (unsigned char)(k + 1); }
        static ShopPriceBook b;
        CHECK(shop_price_book(d, (long)sizeof d, &b) == 2, "both price tables found inside the container");
        CHECK(shop_perf_price(&b, SHOP_PERF_ENGINE, 2) == 2000 && b.nperf[SHOP_PERF_ENGINE][2] == 3 && b.perf[SHOP_PERF_ENGINE][2][0].name == 0xABC0,
              "a performance level costs the sum of its parts");
        CHECK(shop_perf_price(&b, SHOP_PERF_ENGINE, 1) == -1 && shop_perf_price(&b, SHOP_PERF_TURBO, 2) == -1, "absent levels have no price");
        CHECK(shop_group_price(&b, 36, 1) == 750 && shop_group_price(&b, 36, 2) == 1100 && shop_group_price(&b, 36, 3) == -1 &&
              shop_group_price(&b, 35, 1) == -1, "group prices by level; -1 where none is set");
        w = 2; memcpy(blk + 4, &w, 4); w = 9; memcpy(blk + 8, &w, 4);   /* a count past four: the block is refused */
        CHECK(shop_price_book(d, (long)sizeof d, &b) == 1 && !b.have_perf, "a malformed performance table is ignored");
    }
    /* career progress and unlocks */
    {   /* a career row that is not kept (stage 9) must not leave its tracks to the next one */
        static ShopCareer c; unsigned char d[8 + 8 + 32 + 8 + 136 * 2 + 8 + 160] = {0}; uint32_t w; long o = 8;
        w = 0x80034A10u; memcpy(d, &w, 4); w = sizeof d - 8; memcpy(d + 4, &w, 4);
        w = 0x34A1Du; memcpy(d + o, &w, 4); w = 32; memcpy(d + o + 4, &w, 4); memcpy(d + o + 8, "ROW", 4); o += 8 + 32;
        w = 0x34A11u; memcpy(d + o, &w, 4); w = 136 * 2; memcpy(d + o + 4, &w, 4);
        unsigned char *a = d + o + 8, *b = a + 136; o += 8 + 136 * 2;
        a[55] = 9; a[126] = 4; for (int t = 0; t < 4; t++) a[24 + 4*t] = (unsigned char)(11 + t);
        b[55] = 1; b[126] = 1; b[24] = 21;
        w = 0x34A12u; memcpy(d + o, &w, 4); w = 160; memcpy(d + o + 4, &w, 4);
        CHECK(shop_career_read(d, (long)sizeof d, &c) && c.nev == 1 && c.ev[0].ntrack == 1 && c.ev[0].track[0] == 21,
              "a skipped career row leaves nothing in the next");
    }
    {
        static unsigned char d[8 + 8 + 32 + 8 + 136 * 3 + 8 + 160 + 8 + 12 * 3];
        uint32_t w; long o = 0;
        w = 0x80034A10u; memcpy(d, &w, 4); w = sizeof d - 8; memcpy(d + 4, &w, 4); o = 8;
        w = 0x34A1Du; memcpy(d + o, &w, 4); w = 32; memcpy(d + o + 4, &w, 4);
        memcpy(d + o + 8, "S2_SPON_1\0S2_URL_1\0S2_CIRC_1\0", 30); o += 8 + 32;
        w = 0x34A11u; memcpy(d + o, &w, 4); w = 136 * 3; memcpy(d + o + 4, &w, 4);
        static const int name_at[3] = { 0, 10, 19 }, track[3] = { 4001, 4002, 4003 };
        for (int k = 0; k < 3; k++) {
            unsigned char *r = d + o + 8 + 136 * k;
            r[0] = (unsigned char)name_at[k]; w = 0x1000u + (uint32_t)k; memcpy(r + 8, &w, 4);
            r[24] = (unsigned char)(track[k] & 0xFF); r[25] = (unsigned char)(track[k] >> 8); r[55] = 2;
        }
        o += 8 + 136 * 3;
        w = 0x34A12u; memcpy(d + o, &w, 4); w = 160; memcpy(d + o + 4, &w, 4);
        memcpy(d + o + 8, "UC_BODYSHOP", 12); d[o + 8 + 80] = 2; d[o + 8 + 157] = 2;
        o += 8 + 160;
        w = 0x34A1Fu; memcpy(d + o, &w, 4); w = 12 * 3; memcpy(d + o + 4, &w, 4);
        const uint32_t unlock[9] = { shop_hash("CAR_A"), 0x1000u, 0x1001u,
                                      shop_hash("CAR_B"), 0, 0x1002u,
                                      shop_hash("CAR_C"), 0x1002u, 0 };
        for (int k = 0; k < 9; k++) {
            uint32_t v = unlock[k];
            for (int j = 0; j < 4; j++) d[o + 8 + k*4 + j] = (unsigned char)(v >> (8*j));
        }
        static ShopCareer c;
        CHECK(shop_career_read(d, (long)sizeof d, &c) && c.nev == 3 && c.nshop == 1, "career events and shops read");
        CHECK(c.ev[0].kind == SHOP_RACE_SPONSOR && c.ev[1].kind == SHOP_RACE_URL && c.ev[2].kind == SHOP_RACE_REGULAR &&
              c.ev[2].stage == 2 && c.ev[2].track[0] == 4003 && c.shop[0].hash == shop_hash("UC_BODYSHOP") && c.shop[0].type == 2,
              "kind from the name, stage, tracks, shop hash and type");
        CHECK(c.ncar == 3 && c.car[0].car == shop_hash("CAR_A") && c.car[0].event[1] == 0x1001u,
              "optional car references read in file order");
        nwon = 0;
        CHECK(!shop_car_unlocked(&c, shop_hash("CAR_A"), test_won, NULL), "referenced car starts locked");
        CHECK(!shop_car_unlocked(&c, shop_hash("CAR_A"), NULL, NULL), "no results cannot open a referenced car");
        c.ev[0].backward[0] = c.ev[1].backward[0] = 1;
        CHECK(shop_car_unlocked(&c, shop_hash("CAR_A"), NULL, NULL), "unsupported backward prerequisites keep availability");
        c.ev[1].backward[0] = 0;
        CHECK(!shop_car_unlocked(&c, shop_hash("CAR_A"), NULL, NULL), "one forward prerequisite still gates the car");
        c.ev[0].backward[0] = 0;
        won_set[nwon++] = 0x9999u;
        CHECK(!shop_car_unlocked(&c, shop_hash("CAR_A"), test_won, NULL), "unrelated event cannot open a car");
        won_set[nwon++] = 0x1000u;
        CHECK(shop_car_unlocked(&c, shop_hash("CAR_A"), test_won, NULL), "first reference opens the car");
        won_set[1] = 0x1001u;
        CHECK(shop_car_unlocked(&c, shop_hash("CAR_A"), test_won, NULL), "second reference also opens the car");
        CHECK(shop_car_unlocked(&c, shop_hash("CAR_B"), NULL, NULL) &&
              shop_car_unlocked(&c, shop_hash("CAR_C"), NULL, NULL), "zero in either column needs no win");
        CHECK(shop_car_unlocked(&c, shop_hash("OTHER"), NULL, NULL) &&
              shop_car_unlocked(NULL, shop_hash("OTHER"), NULL, NULL), "unlisted cars and absent data keep availability");
        static Career old;
        char old_path[512]; snprintf(old_path, sizeof old_path, "%s/car_unlock_old.sav", dir);
        FILE *old_file = fopen(old_path, "w");
        if (old_file) { fputs("openug2-career 1\nmoney 123\nown CAR/CAR_A\nown CEV/00001000\n", old_file); fclose(old_file); }
        CHECK(career_load(&old, old_path) == 1 && old.money == 123 && career_owns(&old, "CAR/CAR_A") &&
              shop_car_unlocked(&c, shop_hash("CAR_A"), saved_won, &old), "old save opens car through existing event key");
        remove(old_path);
        static ShopCareer fallback;
        /* The container size must match a deliberately omitted optional table. */
        uint32_t full_size = (uint32_t)sizeof d - 8;
        w = (uint32_t)o - 8; memcpy(d + 4, &w, 4);
        CHECK(shop_career_read(d, o, &fallback) && !fallback.ncar, "career without optional table still reads");
        memcpy(d + 4, &full_size, 4);
        w = 35; memcpy(d + o + 4, &w, 4);
        CHECK(shop_career_read(d, (long)sizeof d, &fallback) && !fallback.ncar &&
              shop_car_unlocked(&fallback, shop_hash("CAR_A"), NULL, NULL), "partial car row ignored without locking catalogue");
        w = 36; memcpy(d + o + 4, &w, 4);
        static unsigned char large[sizeof d + 12 * SHOP_CAREER_CARS];
        memcpy(large, d, (size_t)o + 8);
        w = (uint32_t)o + 12 * (SHOP_CAREER_CARS + 1); memcpy(large + 4, &w, 4);
        w = 12 * (SHOP_CAREER_CARS + 1); memcpy(large + o + 4, &w, 4);
        CHECK(shop_career_read(large, (long)o + 8 + w, &fallback) && !fallback.ncar,
              "oversized optional table keeps old availability");
        nwon = 0;
        ShopProgress g; memset(&g, 0, sizeof g); for (int k = 0; k < 8; k++) g.found[k] = -1;
        shop_progress(&c, NULL, NULL, &g);
        CHECK(g.stage == 1, "nothing won: stage 1");
        g.stage = 1; int ev1 = shop_career_event_for(&c, &g, 4003, NULL, NULL);
        g.stage = 2; int ev2 = shop_career_event_for(&c, &g, 4003, NULL, NULL);
        CHECK(ev1 == -1 && ev2 == 2, "a win counts only for an event of the player's stage or earlier");
        c.ev[2].cond = 3; c.ev[2].param[0] = 2; c.ev[2].param[2] = 2;   /* two ordinary wins in stage 2 first */
        CHECK(shop_career_event_for(&c, &g, 4003, NULL, NULL) == -1, "an event not yet opened takes no win");
        g.wins[2][SHOP_RACE_REGULAR] = 2;
        CHECK(shop_career_event_for(&c, &g, 4003, NULL, NULL) == 2, "and takes it once opened");
        c.ev[2].cond = 0; memset(c.ev[2].param, 0, 4); g.wins[2][SHOP_RACE_REGULAR] = 0;
        /* stages: 1 ends on its region message (two ordinary wins here), 2 on its last event */
        c.region_kind[1] = SHOP_RACE_REGULAR; c.region_count[1] = 2; c.last[2] = 0x1001u;
        c.ev[2].stage = 1;
        shop_progress(&c, test_won, NULL, &g);
        CHECK(g.stage == 1, "no wins: stage 1");
        won_set[nwon++] = 0x1002u;   /* the stage-1 ordinary race */
        shop_progress(&c, test_won, NULL, &g);
        CHECK(g.stage == 1 && g.wins[1][SHOP_RACE_REGULAR] == 1, "one of two region wins: still stage 1");
        c.region_count[1] = 1;
        shop_progress(&c, test_won, NULL, &g);
        CHECK(g.stage == 2, "the region message's count passes stage 1");
        won_set[nwon++] = 0x1000u;   /* a stage-2 race that is not the last */
        shop_progress(&c, test_won, NULL, &g);
        CHECK(g.stage == 2, "stage 2 waits for its last event");
        won_set[nwon++] = 0x1001u;
        shop_progress(&c, test_won, NULL, &g);
        CHECK(g.stage == 3, "its last event passes stage 2");
        {   /* the last event of stage 2 begins backward: it has to be offered like any other */
            g.stage = 2; nwon = 0; c.ev[1].backward[0] = 1; c.cap[2][0] = 3;
            int out[4], n = shop_career_offers(&c, &g, test_won, NULL, out, 4), seen = 0;
            CHECK(n == 2, "no sponsor signed: its race is not offered");
            for (int s = 0; s < 8; s++) { g.signed_on[s] = 1; for (int k = 0; k < 3; k++) g.sponsor_ev[s][k] = k; }
            n = shop_career_offers(&c, &g, test_won, NULL, out, 4);
            for (int i = 0; i < n; i++) seen |= out[i] == 1;
            CHECK(n == 3 && seen, "a race that starts backward is offered");
        }
        g.stage = 2;
        ShopUnlockLevel u = { 100, 300, 2, 2, (2u << 16) | 1u }; char why[48];
        g.stage = 2;
        CHECK(!shop_unlocked(&u, &c, &g, why, sizeof why) && strstr(why, "stage 2"), "one ordinary win in stage 2 needed");
        g.wins[2][SHOP_RACE_REGULAR] = 1;
        CHECK(shop_unlocked(&u, &c, &g, why, sizeof why), "and then unlocked");
        ShopUnlockLevel f = { 100, 300, 1, 1, shop_hash("UC_BODYSHOP") };
        CHECK(!shop_unlocked(&f, &c, &g, why, sizeof why), "a shop not yet found locks");
        g.found[2] = 2;
        CHECK(shop_unlocked(&f, &c, &g, why, sizeof why), "found at its stage unlocks");
        g.found[2] = -1; g.stage = 1; g.shops = 1u << 0;
        CHECK(!shop_unlocked(&f, &c, &g, why, sizeof why), "entered before its stage: not yet");
        g.stage = 2; CHECK(shop_unlocked(&f, &c, &g, why, sizeof why), "that very shop entered");
        g.shops = ~1u; CHECK(!shop_unlocked(&f, &c, &g, why, sizeof why), "every other shop entered");
        g.shops = 0; g.found[2] = 2;
        ShopUnlockLevel z = { 100, 300, 6, 1, 0 };
        CHECK(shop_unlocked(&z, &c, &g, why, sizeof why), "kind 6 is open from the start");
    }
    /* catalogue colours: a type, a finish, RGB through the attribute lists, and the lookup by name hash */
    {
        static unsigned char d[8 + 8 + 14 * 4 + 8 + 32 + 8 + 8 * 6 + 8 + 2 * 16]; memset(d, 0, sizeof d);
        uint32_t w = 0x80034602u; long o = 8; memcpy(d, &w, 4); w = sizeof d - 8; memcpy(d + 4, &w, 4);
        #define LEAF(tag, size) do { w = tag; memcpy(d + o, &w, 4); w = size; memcpy(d + o + 4, &w, 4); o += 8; } while (0)
        LEAF(0x34604u, 14 * 4); unsigned char *rows = d + o; o += 14 * 4;
        LEAF(0x34606u, 32); memcpy(d + o, "RED_A\0\0\0BLUE\0\0\0\0", 16); o += 32;
        LEAF(0x34605u, 8 * 6); unsigned char *pairs = d + o; o += 8 * 6;
        LEAF(0x3460Cu, 2 * 16); unsigned char *list = d + o;
        #undef LEAF
        const char *key[6] = { "RED", "GREEN", "BLUE", "BRAND_NAME", "BRAND_NAME", "RED" };
        uint32_t val[6] = { 200, 10, 20, shop_hash("GLOSS"), shop_hash("METAL"), 300 };
        for (int k = 0; k < 6; k++) { w = shop_hash(key[k]); memcpy(pairs + 8 * k, &w, 4); memcpy(pairs + 8 * k + 4, &val[k], 4); }
        static const unsigned short lists[16] = { 4, 0, 1, 2, 3,  4, 0, 1, 2, 4,  4, 5, 1, 2, 3,  9 };
        for (int k = 0; k < 16; k++) { list[2 * k] = (unsigned char)lists[k]; list[2 * k + 1] = 0; }
        static const int type[4] = { 48, 48, 48, 54 }, at[4] = { 0, 5, 10, 15 };   /* the third has a value past 255, the fourth a list past its end */
        for (int k = 0; k < 4; k++) {
            w = 0x500u + (uint32_t)k; memcpy(rows + 14 * k, &w, 4); rows[14 * k + 4] = (unsigned char)type[k];
            rows[14 * k + 5] = (unsigned char)((k + 1) << 5); rows[14 * k + 8] = k == 1 ? 2 : 0; rows[14 * k + 10] = (unsigned char)at[k];
        }
        ShopColour c[4], one;
        CHECK(shop_catalog_colours(d, (long)sizeof d, SHOP_CAT_PAINT, "GLOSS", c, 4) == 1 && c[0].rgb[0] == 200 && c[0].rgb[1] == 10 && c[0].rgb[2] == 20 &&
              c[0].level == 1 && !strcmp(c[0].name, "RED_A"), "one gloss paint, its colour, level and name");
        CHECK(shop_catalog_colours(d, (long)sizeof d, SHOP_CAT_PAINT, NULL, c, 4) == 2 && !strcmp(c[1].name, "BLUE") && c[1].level == 2, "both finishes, not the broken row");
        CHECK(shop_catalog_colours(d, (long)sizeof d, SHOP_CAT_NEON, NULL, c, 4) == 0, "a list running past its end has no colour");
        CHECK(shop_catalog_find_colour(d, (long)sizeof d, 0x501u, &one) && one.hash == 0x501u && !shop_catalog_find_colour(d, (long)sizeof d, 0x503u, &one) &&
              !shop_catalog_find_colour(d, (long)sizeof d, 0, &one), "paints by their name hash");
        CHECK(c[0].material == 0, "a paint without a light material");
        w = SHOP_ATTR_MATERIAL; memcpy(pairs + 8 * 3, &w, 4); w = 0x77u; memcpy(pairs + 8 * 3 + 4, &w, 4);
        CHECK(shop_catalog_find_colour(d, (long)sizeof d, 0x500u, &one) && one.material == 0x77u, "the light material a paint names");
        rows[4] = SHOP_CAT_VINYL; rows[5] = 3 << 5 | 26;   /* the first row as a design: its list has no REMAP */
        ShopVinyl v[4];
        CHECK(shop_catalog_vinyls(d, (long)sizeof d, v, 4) == 1 && v[0].kind == 26 && v[0].level == 3 && v[0].remap == 0 && v[0].hash == 0x500u &&
              !strcmp(v[0].name, "RED_A"), "a design: kind, level, name, its own colours");
        w = shop_hash("REMAP"); memcpy(pairs + 8 * 3, &w, 4); w = 1; memcpy(pairs + 8 * 3 + 4, &w, 4);
        w = shop_hash("NUMREMAPCOLOURS"); memcpy(pairs + 8 * 2, &w, 4); w = 2; memcpy(pairs + 8 * 2 + 4, &w, 4);
        CHECK(shop_catalog_vinyls(d, (long)sizeof d, v, 4) == 1 && v[0].remap == 2, "and one that takes two of the player's");
        unsigned char px[12] = { 255,0,0, 0,100,0, 50,50,0, 9,9,9 }, al[4] = { 255, 100, 100, 0 };
        const float pick[3][3] = { { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } };
        shop_vinyl_colour(px, al, 4, pick);
        CHECK(px[0] == 255 && px[2] == 0 && px[3] == 0 && px[5] == 255 && px[6] == 128 && px[8] == 128 && px[9] == 0,
              "weights over alpha: one colour, the other, half of each, nothing where it is clear");
        CHECK(shop_catalog_level(d, (long)sizeof d, 48, "blue") == 2 && shop_catalog_level(d, (long)sizeof d, 48, "green") == -1, "levels by name, whatever the case");
    }
    /* a career event's trigger in the city: the record of its name and of type 13, centre, height and road point */
    {
        static unsigned char d[8 + 8 + 8 + 100 * 3]; uint32_t w; memset(d, 0x11, sizeof d);
        w = 0x80034147u; memcpy(d, &w, 4); w = sizeof d - 8; memcpy(d + 4, &w, 4);
        w = 0x3414Au; memcpy(d + 8, &w, 4); w = sizeof d - 16; memcpy(d + 12, &w, 4);
        for (int k = 0; k < 3; k++) {
            unsigned char *r = d + 24 + 100 * k; memset(r, 0, 100);
            float at[2] = { 100.0f * (float)k, -5 }, z = 7; int32_t road[2] = { 100 * k + 9, -20 };
            w = k ? 13 : 14; memcpy(r, &w, 4); memcpy(r + 4, at, 8); memcpy(r + 20, &z, 4);
            w = k == 2 ? 0xBB : 0xAA; memcpy(r + 48, &w, 4); memcpy(r + 52, road, 8); r[64] = 4; r[66] = 100;
        }
        float p[3], road[2];
        CHECK(shop_event_place(d, (long)sizeof d, 0xAA, p, road) && p[0] == 100 && p[1] == -5 && p[2] == 7 && road[0] == 109 && road[1] == -20,
              "a race's place: its own trigger, not the shop's of that name");
        CHECK(shop_event_place(d, (long)sizeof d, 0xBB, p, road) && p[0] == 200, "found past other records");
        CHECK(!shop_event_place(d, (long)sizeof d, 0xCC, p, road) && !shop_event_place(d, (long)sizeof d, 0, p, road) &&
              !shop_event_place(NULL, 0, 0xAA, p, road), "no trigger, no place");
        d[24 + 66] = 0;
        CHECK(!shop_event_place(d, (long)sizeof d, 0xAA, p, road), "a record without a size ends the search");
        static ShopCareer c; memset(&c, 0, sizeof c); c.nev = 3; c.cap[1][0] = 3;
        for (int k = 0; k < 3; k++) { c.ev[k].stage = 1; c.ev[k].ntrack = 1; c.ev[k].hash = 0x2000u + (uint32_t)k; c.ev[k].cond = 1; c.ev[k].place = k < 2 ? 5 : 6; }
        ShopProgress g; memset(&g, 0, sizeof g); g.stage = 1; int out[4];
        CHECK(shop_career_offers(&c, &g, NULL, NULL, out, 4) == 2 && out[0] == 0 && out[1] == 2, "one race waits at a place");
        g.stage = 0; CHECK(shop_career_offers(&c, &g, NULL, NULL, out, 4) == 0, "none before stage 1");
    }
    /* garage: the specialties survive a save and load; a line without them still reads */
    {
        Garage g; garage_new(&g);
        GarageFit *f = garage_fit(&g, "RX8");
        f->spec[SPEC_TINT] = 9; f->spec[SPEC_HEADLIGHT] = 4; f->vcol[1] = 59;
        CHECK(garage_save(&g, "build/garage_spec.sav") == 1, "garage with specialties saves");
        Garage h; CHECK(garage_load(&h, "build/garage_spec.sav") == 1, "and loads");
        const GarageFit *r = garage_find(&h, "RX8");
        CHECK(r && r->spec[SPEC_TINT] == 9 && r->spec[SPEC_HEADLIGHT] == 4 && r->spec[SPEC_DOORS] == -1, "specialties kept");
        CHECK(r && r->vcol[0] == -1 && r->vcol[1] == 59, "and the vinyl's colours");
        garage_fit(&h, "MIATA"); garage_fit(&h, "A3");
        CHECK(garage_remove(&h, "RX8") && !garage_find(&h, "RX8") && h.n == 2 && garage_find(&h, "MIATA") && garage_find(&h, "A3") && !garage_remove(&h, "RX8"), "a removed car leaves the others");
        FILE *o = fopen("build/garage_old.sav", "w");
        if (o) { fprintf(o, "openug2-garage 1\ncar MIATA kit -1 parts -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 wheel -1 -1 paint -1 0 0 0 neon -1 0 0 0 rim -1 0 0 0 vinyl -1 perf -1 -1\n"); fclose(o); }
        CHECK(garage_load(&h, "build/garage_old.sav") == 1 && garage_find(&h, "MIATA")->spec[0] == -1, "older garage files still load");
        CHECK(shop_price(SHOP_DO_SPECIAL, 2) > shop_price(SHOP_DO_SPECIAL, 1), "specialty price rises with level");
    }
    CHECK(shop_price(SHOP_DO_ENGINE, 3) == 3000 && shop_price(SHOP_DO_NONE, 0) == 0, "engine price scales with level");

    static Career cr; career_new(&cr);
    cr.money = 2000;
    CHECK(career_buy(&cr, "MIATA/KIT/1", 1500) == CAREER_BUY_DONE && cr.money == 500, "buy charges once");
    CHECK(career_buy(&cr, "MIATA/KIT/1", 1500) == CAREER_BUY_OWNED && cr.money == 500, "owned items are free");
    CHECK(career_buy(&cr, "RIM/5ZIGEN/1", 800) == CAREER_BUY_FUNDS && !career_owns(&cr, "RIM/5ZIGEN/1"), "too expensive");
    CHECK(career_buy(&cr, "BAD KEY", 1) == CAREER_BUY_FAIL && career_buy(&cr, "X", -1) == CAREER_BUY_FAIL, "bad key or price");
    CHECK(career_grant(&cr, "CAR/MIATA") && career_owns(&cr, "CAR/MIATA") && cr.money == 500, "grant is free");
    char path[512]; snprintf(path, sizeof path, "%s/shop_test.sav", dir);
    static Career back;
    CHECK(career_save(&cr, path) && career_load(&back, path) == 1 && back.nowned == 2 &&
          career_owns(&back, "MIATA/KIT/1") && career_owns(&back, "CAR/MIATA") && back.money == 500,
          "owned items round-trip");
    FILE *f = fopen(path, "w");
    if (f) { fprintf(f, "%s\nmoney 1\nown has space\n", CAREER_FILE_MAGIC); fclose(f); }
    CHECK(career_load(&back, path) == -1 && back.nowned == 0, "a key with a space marks the file damaged");
    f = fopen(path, "w");
    if (f) { fprintf(f, "%s\nmoney 1\nown A\nown A\n", CAREER_FILE_MAGIC); fclose(f); }
    CHECK(career_load(&back, path) == -1, "a duplicate owned item marks the file damaged");
    f = fopen(path, "w");
    if (f) { fprintf(f, "%s\nmoney 1\nown A*B\n", CAREER_FILE_MAGIC); fclose(f); }
    CHECK(career_load(&back, path) == -1, "an invalid key marks the file damaged");
    remove(path);

    {   /* garage: installed setup per car */
        static Garage gg, back2; garage_new(&gg);
        GarageFit *mf = garage_fit(&gg, "MIATA");
        CHECK(mf && mf->kit == -1 && mf->parts[0] == -1 && mf->vinyl == -1, "a new record changes nothing");
        mf->parts[0] = 5; mf->parts[7] = 3;
        garage_set_kit(mf, 2);
        CHECK(mf->kit == 2 && mf->parts[0] == 0 && mf->parts[7] == 3, "a kit resets its slots, audio kept");
        mf->paint_on = 1; mf->paint[0] = .7f; mf->paint[1] = .05f; mf->paint[2] = .05f; mf->paint_name = -5; mf->engine = 2;
        CHECK(garage_fit(&gg, "MIATA") == mf && !garage_fit(&gg, "BAD NAME"), "one record per car; names have no spaces");
        snprintf(gg.current, sizeof gg.current, "MIATA");
        char gp[512]; snprintf(gp, sizeof gp, "%s/garage_test.sav", dir);
        CHECK(garage_save(&gg, gp) && garage_load(&back2, gp) == 1, "garage round-trip");
        const GarageFit *bf = garage_find(&back2, "MIATA");
        CHECK(bf && bf->kit == 2 && bf->parts[0] == 0 && bf->parts[7] == 3 && bf->engine == 2 &&
              fabsf(bf->paint[0] - .7f) < 1e-3f && bf->paint_on == 1 && bf->neon_on == -1 && !strcmp(back2.current, "MIATA"),
              "every field comes back");
        CHECK(bf && bf->paint_name == -5, "the paint's name too: a gloss and a metallic may share one colour");
        FILE *gf = fopen(gp, "w");
        if (gf) { fprintf(gf, "%s\ncar MIATA kit 2 parts 1 2 3\n", GARAGE_FILE_MAGIC); fclose(gf); }
        CHECK(garage_load(&back2, gp) == -1 && back2.n == 0, "a short record marks the file damaged");
        CHECK(garage_load(&back2, "/nonexistent/garage.sav") == 0, "no file: empty garage");
        remove(gp);
    }

    printf("shop_test: %d checks, %d failed -> %s\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed != 0;
}
