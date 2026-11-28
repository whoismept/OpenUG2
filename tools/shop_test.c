/* shop_test.c -- shop sites, menu navigation and purchases (src/shop.h, src/career.h). */
#include <stdio.h>
#include "shop.h"
#include "career.h"

static int checks, failed;
#define CHECK(cond, what) do { checks++; if (!(cond)) { failed++; printf("FAIL: %s\n", what); } } while (0)

int main(int argc, char **argv) {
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
    CHECK(m.ncat == 3 && m.nitem == 3 && !strcmp(m.item[0].label, "KIT 00 STOCK") && !strcmp(m.cat[2].title, "RIMS"),
          "items and categories are upper-cased for the menu font");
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

    printf("shop_test: %d checks, %d failed -> %s\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed != 0;
}
