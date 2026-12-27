/* Exercise production purchase/settlement code with synthetic cars and no renderer. */
#include <stdio.h>
#include <string.h>
#include "career.h"
#include "garage.h"
#include "shop.h"

typedef struct { int open, notices; } ShopUi;
static struct {
    const char *car_name;
    int body_kit_request, mod_request_slot;
    char body_kit_status[128];
} g_dbg;
static Garage g_garage, g_custom;
static int g_fit_pending; static GarageFit g_fit_restore;
enum { SETUP_CAREER, SETUP_CUSTOM, SETUP_STOCK };
static int g_custom_on = 1, g_customizing, g_fit_setup;
static char g_custom_file[512];
static int g_garage_on = 1, g_shop_car_chosen, g_shop_car_committed;
static char g_garage_file[512];
static int shop_ui_is_open(ShopUi *ui) { return ui && ui->open; }
static void shop_ui_notice(ShopUi *ui, const char *message) { (void)message; ui->notices++; }
static void cam_mkdir_parents(const char *file) { (void)file; }
static int shop_item_fitted(const ShopItem *it) { (void)it; return 0; }
static void shop_apply(const ShopItem *it) {
    if (it->action == SHOP_DO_KIT) g_dbg.body_kit_request = it->a;
    else g_dbg.mod_request_slot = it->a;
}
static int rewards;
static void challenge_reward_taken(ShopMenu *m, const ShopItem *it, Career *c, int writable, const char *file) {
    (void)m; (void)it; (void)c; (void)writable; (void)file; rewards++;
}
static void save_notice_report(int ok, int progress) { (void)ok; (void)progress; }
static int shop_performance_can_fit(const ShopItem *it) { (void)it; return 1; }
#include "shop_transaction_impl.inc"

static int failed, checks;
#define CHECK(c, text) do { checks++; if (!(c)) { failed++; printf("FAIL: %s\n", text); } } while (0)
static ShopMenu menu;
static ShopUi ui;
static Career career, other;
static int test_career_on = 1;
static char career_file[512];

static void begin(int kit, int price, const char *key) {
    career_new(&career); career.money = 10000;
    career_new(&other); other.money = 9000;
    garage_new(&g_garage);
    g_shop_txn = g_shop_txn_result = 0; g_fit_pending = g_fit_setup = 0;
    g_dbg.car_name = "CAR_A";
    g_dbg.body_kit_request = g_dbg.mod_request_slot = -1;
    shop_menu_begin(&menu, 0, SHOP_BODY);
    shop_menu_category(&menu, "Body");
    shop_menu_item(&menu, "Test part", key, kit ? SHOP_DO_KIT : SHOP_DO_PART, kit ? 2 : 1, 7, price);
    ui.open = 1; ui.notices = 0;
    shop_choose(&menu, 0, &career, test_career_on, 1, career_file);
    CHECK(g_shop_txn && !g_shop_txn_result && career.money == 10000, "request holds the money until installation");
    menu.depth = 1;
    shop_menu_input(&menu, SHOP_IN_BACK); shop_menu_input(&menu, SHOP_IN_BACK);
    ui.open = 0;
    CHECK(!menu.open, "Back closes the shop with a request pending");
}

static void settle(Career *owner) { shop_settle(&menu, &ui, owner, 1, career_file); }

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    snprintf(career_file, sizeof career_file, "%s/txn-career.sav", argv[1]);
    snprintf(g_garage_file, sizeof g_garage_file, "%s/txn-garage.sav", argv[1]);
    snprintf(g_custom_file, sizeof g_custom_file, "%s/txn-custom.sav", argv[1]);
    for (int kit = 0; kit < 2; kit++) {
        begin(kit, 600, "TEST/PART");
        CHECK(!test_car_can_change(1), "car transition waits for requesting car's installation");
        CHECK(!test_track_can_change(1), "track transition waits for installation");
        settle(&career);
        CHECK(g_shop_txn && career.money == 10000, "unresolved request is not settled");
        g_shop_txn_result = 1;
        /* Even a different displayed car cannot redirect the saved part. */
        g_dbg.car_name = "CAR_B";
        settle(&career); settle(&career);
        GarageFit *fit = garage_find(&g_garage, "CAR_A");
        CHECK(fit && (kit ? fit->kit == 2 : fit->parts[1] == 7), "save belongs to the purchasing car");
        CHECK(!garage_find(&g_garage, "CAR_B"), "displayed car has no purchased part");
        CHECK(career.money == 9400 && career_owns(&career, "TEST/PART"), "charge exactly once after Back");
        CHECK(!g_shop_txn && ui.notices == 0, "closed shop settles without a notice");
        Garage disk; Career bank;
        CHECK(garage_load(&disk, g_garage_file) == 1, "garage save reloads");
        fit = garage_find(&disk, "CAR_A");
        CHECK(fit && (kit ? fit->kit == 2 : fit->parts[1] == 7) && !garage_find(&disk, "CAR_B"), "intended car and part persisted to disk");
        CHECK(career_load(&bank, career_file) == 1 && bank.money == 9400, "single charge persisted to disk");
        CHECK(test_car_can_change(1) && test_track_can_change(1), "transitions resume after settlement");
    }
    begin(0, 600, "TEST/FAIL"); g_shop_txn_result = -1; settle(&career);
    CHECK(career.money == 10000 && !g_garage.n && !g_shop_txn, "failed install neither charged nor saved");
    begin(0, 600, "TEST/FOREIGN"); g_shop_txn_result = 1; settle(&other);
    CHECK(other.money == 9000 && career.money == 10000 && !g_garage.n && !g_shop_txn, "foreign career cannot receive or pay for request");
    begin(0, 600, "TEST/FOREIGN-PENDING"); settle(&other);
    CHECK(other.money == 9000 && !g_garage.n && !g_shop_txn && g_dbg.mod_request_slot == -1, "foreign career discards unresolved engine request");
    begin(0, 600, "TEST/RESET"); g_fit_pending = 5; test_new_career(&career);
    CHECK(!g_fit_pending, "New Career discards the old setup still waiting to restore");
    CHECK(!g_shop_txn && g_dbg.mod_request_slot == -1, "New Career clears request before replacing owner");
    g_shop_txn_result = 1; settle(&career);
    CHECK(career.money == 0 && !g_garage.n, "late result for removed owner has no effect");
    begin(0, 0, ""); g_shop_txn_result = 1; settle(&career);
    CHECK(career.money == 10000 && garage_find(&g_garage, "CAR_A"), "stock fit is saved without charge");
    begin(0, 600, "TEST/OWNED"); career_grant(&career, "TEST/OWNED"); g_shop_txn_result = 1; settle(&career);
    CHECK(career.money == 10000 && garage_find(&g_garage, "CAR_A"), "already owned item is not charged twice");
    begin(0, 600, "TEST/FUNDS"); career.money = 0; g_shop_txn_result = 1; settle(&career);
    CHECK(!g_garage.n && !g_shop_txn, "failed payment is not recorded as installed");
    begin(0, 600, "TEST/QUIT"); g_shop_txn_result = 1;
    test_shutdown(&menu, &ui, &career, career_file);
    test_shutdown(&menu, &ui, &career, career_file);
    CHECK(career.money == 9400 && garage_find(&g_garage, "CAR_A") && !g_shop_txn, "quit saves completed work once");
    begin(0, 600, "TEST/QUIT-PENDING");
    test_shutdown(&menu, &ui, &career, career_file);
    CHECK(career.money == 10000 && !g_garage.n && !g_shop_txn && g_dbg.mod_request_slot == -1, "quit discards unresolved work");
    begin(0, 600, "TEST/OPEN"); g_shop_txn_result = 1; ui.open = 1;
    settle(&career); settle(&career);
    CHECK(career.money == 9400 && ui.notices == 1, "open shop receives one purchase notice");
    /* Customize: free, into its own setup, also when the shop is left before the part is on the car. */
    g_customizing = 1; garage_new(&g_custom);
    begin(0, 0, ""); g_customizing = 0; settle(&career);
    CHECK(g_shop_txn && !g_custom.n, "a Customize part still on its way is kept after leaving");
    g_shop_txn_result = 1; settle(&career);
    CHECK(garage_find(&g_custom, "CAR_A") && garage_find(&g_custom, "CAR_A")->parts[1] == 7 && !g_garage.n, "it lands in the Customize setup, not the career's");
    CHECK(career.money == 10000 && !g_shop_txn, "and costs nothing");
    { Garage disk; CHECK(garage_load(&disk, g_custom_file) == 1 && garage_find(&disk, "CAR_A"), "Customize setup saved to disk"); }
    for (int custom = 0; custom < 2; custom++) {
        g_customizing = custom; garage_new(&g_custom);
        begin(0, 0, "");
        GarageFit *fit = garage_fit(custom ? &g_custom : &g_garage, "CAR_A");
        fit->kit = 1; fit->parts[1] = 2;
        g_fit_restore = *fit; g_fit_pending = 5; g_fit_setup = custom ? SETUP_CUSTOM : SETUP_CAREER;
        g_shop_txn_result = 1; settle(&career);
        CHECK(g_fit_pending == 5 && g_fit_restore.kit == 1 && g_fit_restore.parts[1] == 7,
            "purchase updates delayed restore while keeping the rest of the saved setup");
        test_car_loaded();
        CHECK(!g_fit_pending, "loading another car cancels the previous car's delayed restore");
    }
    g_customizing = 1; garage_new(&g_custom);
    begin(0, 0, "");
    GarageFit *career_fit = garage_fit(&g_garage, "CAR_A");
    career_fit->parts[1] = 3; g_fit_restore = *career_fit; g_fit_pending = 5; g_fit_setup = SETUP_CAREER;
    g_customizing = 0; g_shop_txn_result = 1; settle(&career);
    CHECK(!g_fit_pending && g_fit_restore.parts[1] == 3, "different setup restore is cancelled without being overwritten");
    CHECK(g_fit_setup == SETUP_CUSTOM && garage_find(&g_custom, "CAR_A")->parts[1] == 7,
        "first customized part creates an independent setup");
    test_delete("CAR_A"); CHECK(!garage_find(&g_custom, "CAR_A"), "completed customized setup can be deleted");
    settle(&career); CHECK(!garage_find(&g_custom, "CAR_A"), "settlement does not recreate a deleted setup");
    g_customizing = 1; garage_new(&g_custom);
    begin(0, 0, ""); garage_fit(&g_custom, "CAR_A");
    test_delete("CAR_A"); CHECK(!g_shop_txn && g_dbg.mod_request_slot == -1, "Delete cancels unfinished work for that custom car");
    g_shop_txn_result = 1; settle(&career); CHECK(!g_custom.n, "late completion cannot recreate the deleted setup");
    g_customizing = 1; g_custom_on = 0; test_career_on = 0; garage_new(&g_custom);
    begin(0, 0, ""); g_customizing = 0; g_shop_txn_result = 1; settle(&career);
    CHECK(garage_find(&g_custom, "CAR_A") && !g_garage.n && career.money == 10000,
        "customization works without career persistence");
    g_custom_on = 1; test_career_on = 1; g_customizing = 0;
    CHECK(test_settles_before_menu, "completed install settles before New Career or menu action");
    CHECK(test_settles_at_shutdown && test_cancels_at_shutdown, "quit settles completed work and discards unresolved work");
    remove(career_file); remove(g_garage_file); remove(g_custom_file);
    CHECK(rewards > 0, "a fitted part reaches the unique part rewards");
    printf("shop transactions: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
