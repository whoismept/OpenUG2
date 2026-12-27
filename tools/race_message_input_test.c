/* Exercise the actual race-message state machine and pointer routing without a GL context. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
#include "../src/shop_ui.c"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include <assert.h>

static UgFngObject objects[4];
static void open_test(ShopUi *u, int map) {
    memset(u, 0, sizeof *u);
    memset(objects, 0, sizeof objects);
    u->race = 1; u->race_map = map; u->want = u->shown = SU_ENGAGE;
    u->scr.loaded = 1; u->scr.scene.n = 4;
    u->scr.scene.nodes = calloc(4, sizeof *u->scr.scene.nodes);
    assert(u->scr.scene.nodes);
    for (int i = 0; i < 4; i++) {
        UgNode *n = &u->scr.scene.nodes[i]; n->obj = &objects[i]; n->parent = -1;
        if (i < 2) objects[i].name_hash = race_map_button(map, i);
        else {
            objects[i].type = UG_OBJ_IMAGE; n->parent = i - 2;
            n->we = (float)(i-2) * 100; n->wf = 100; n->wa = n->wd = 1;
            n->props.w[UG_P_SIZE] = 40; n->props.w[UG_P_SIZE+1] = 20;
        }
    }
}
int main(int argc, char **argv) {
    ShopUi u;
    open_test(&u, 1);
    shop_ui_key(&u, SHOP_UI_RIGHT); assert(u.engage_focus == 1);
    shop_ui_key(&u, SHOP_UI_LEFT); shop_ui_key(&u, SHOP_UI_ACCEPT);
    assert(!shop_ui_is_open(&u) && shop_ui_take_race(&u));
    open_test(&u, 1);
    shop_ui_pointer(&u, 420, 340, 1);
    assert(!shop_ui_is_open(&u) && !shop_ui_take_race(&u));
    open_test(&u, 0);
    shop_ui_pointer(&u, 320, 340, 0); assert(u.engage_focus == 0);
    shop_ui_pointer(&u, 320, 340, 1);
    assert(!shop_ui_is_open(&u) && shop_ui_take_race(&u));
    open_test(&u, 0);
    shop_ui_key(&u, SHOP_UI_BACK); assert(!shop_ui_is_open(&u) && !shop_ui_take_race(&u));
    if (argc > 1) {
        char status[256]; ShopUi actual = {0};
        assert(ug_assets_open_ingame(&actual.assets, argv[1], argc > 2 ? argv[2] : "English", status, sizeof status));
        actual.assets_open = actual.compatible = 1;
        ShopCareerEvent event = {0}; event.ntrack=1; event.track[0]=4102; event.mode=1;
        shop_ui_open_race_call(&actual,"From: Bob","Subject: Race","Race message",&event,200,0);
        int expect_map = argc < 4 || strcmp(argv[3], "fallback");
        assert(actual.race_map == expect_map && actual.scr.loaded &&
               !strcmp(actual.scr.name, expect_map ? "UI_EngageRaceDialog.fng" : "UI_EngageEventDialog.fng"));
        if (expect_map && (argc <= 2 || !strcmp(argv[2], "English"))) assert(!strcmp(actual.race_distance,"2.635 km"));
        shop_ui_key(&actual, SHOP_UI_BACK);
        event.track[0]=32767;
        shop_ui_open_race_call(&actual,"From: Bob","Subject: Race","Race message",&event,200,0);
        assert(!actual.race_map && actual.scr.loaded && !strcmp(actual.scr.name,"UI_EngageEventDialog.fng"));
        shop_ui_key(&actual, SHOP_UI_BACK);
        ug_assets_close(&actual.assets);
        puts("race_message_input_test: installed assets PASS");
    }
    puts("race_message_input_test: PASS"); return 0;
}
