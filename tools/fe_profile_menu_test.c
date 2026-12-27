/* Exercise the real menu without installed art, a window or a GL context. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "main_menu.h"
#include "rhi.h"
#include "gui_view.h"
RhiResult rhi_cmd_clear_main(const float color[4], float depth) {
    (void)color; (void)depth; assert(!"headless menu attempted drawing"); return RHI_OK;
}
static MmAction tick(MainMenu *m) { return main_menu_update(m, .2f); }
int main(void) {
    char root[] = "build/profile-menu-test-XXXXXX"; assert(mkdtemp(root));
    char file[512]; snprintf(file, sizeof file, "%s/career.sav", root);
    FeProfile p; assert(fep_init(&p, file, 1));
    for (int i = 0; i < 12; i++) { char name[16]; snprintf(name, sizeof name, "Test%02d", i); assert(fep_new(&p, name)); }
    MainMenu *m = main_menu_create(root); assert(m);
    assert(!main_menu_available(m)); main_menu_set_profiles(m, &p);
    main_menu_open(m, MM_MAIN, 0);
#ifdef MM_HAS_FREE_RUN
    main_menu_key(m, MM_RIGHT);
#endif
    main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT);
    assert(main_menu_screen(m) == MM_PROFILE);
    main_menu_key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_PROFILE_NAME);
    main_menu_text(m, "Newx"); main_menu_erase(m); assert(!strcmp(main_menu_profile_name(m), "New"));
    main_menu_text(m, "\xc3\xa9"); assert(!strcmp(main_menu_profile_name(m), "New"));
    main_menu_text(m, "0123456789012345"); assert(!strcmp(main_menu_profile_name(m), "New"));
    main_menu_key(m, MM_TEXT_ACCEPT); assert(tick(m) == MM_PROFILE_CREATE); assert(tick(m) == MM_NONE);
    main_menu_profile_result(m, 1, 0); assert(main_menu_screen(m) == MM_PROFILE);
    main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_PROFILE_PICK);
    for (int i = 0; i < 11; i++) main_menu_key(m, MM_RIGHT);
    main_menu_key(m, MM_ACCEPT); assert(tick(m) == MM_PROFILE_LOAD);
    assert(!strcmp(main_menu_profile_name(m), "Test10")); main_menu_profile_result(m, 1, 1);
    main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT);
    main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT); assert(main_menu_dialog_open(m));
    /* No is selected initially. Closing it must produce no deletion request. */
    main_menu_key(m, MM_ACCEPT); assert(tick(m) == MM_NONE); assert(tick(m) == MM_NONE);
    assert(!main_menu_dialog_open(m));
    main_menu_key(m, MM_ACCEPT); main_menu_key(m, MM_LEFT); main_menu_key(m, MM_ACCEPT);
    assert(tick(m) == MM_NONE); assert(tick(m) == MM_PROFILE_DELETE); assert(tick(m) == MM_NONE);
    assert(!strcmp(main_menu_profile_name(m), "Test00")); main_menu_profile_result(m, 1, 1);
    main_menu_key(m, MM_BACK); assert(main_menu_screen(m) == MM_MAIN);
    /* Load Career reaches the same chooser. */
    main_menu_open(m, MM_CAREER, 1);
    main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT);
    assert(main_menu_screen(m) == MM_PROFILE_PICK);
    main_menu_key(m, MM_BACK); main_menu_key(m, MM_BACK); assert(main_menu_screen(m) == MM_MAIN);
    /* Closing name entry releases text input; a later screen owns no keyboard nodes. */
    main_menu_open(m, MM_MAIN, 0);
#ifdef MM_HAS_FREE_RUN
    main_menu_key(m, MM_RIGHT);
#endif
    main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT);
    main_menu_key(m, MM_ACCEPT); assert(main_menu_screen(m) == MM_PROFILE_NAME);
    main_menu_key(m, MM_BACK); assert(main_menu_screen(m) == MM_PROFILE);
    main_menu_pointer(m, 320, 240, 1);
    /* Existing career actions still return once, and overwrite still defaults to No. */
    /* Car deletion and profile deletion use different confirmation results. */
    MmCar cars[2] = { { .name = "SYNTH_A", .custom = 1 }, { .name = "SYNTH_B" } };
    main_menu_set_quick_race(m, NULL, 0, cars, 2, 0);
    main_menu_open(m, MM_CUST_CAR, 0);
    assert(main_menu_car_filter(m) == MM_CARS_MINE);
    main_menu_key(m, MM_DELETE); assert(main_menu_dialog_open(m));
    main_menu_key(m, MM_ACCEPT); assert(tick(m) == MM_NONE); assert(tick(m) == MM_NONE);
    main_menu_key(m, MM_DELETE); main_menu_key(m, MM_LEFT); main_menu_key(m, MM_ACCEPT);
    assert(tick(m) == MM_NONE && tick(m) == MM_DELETE_CAR && tick(m) == MM_NONE);
    main_menu_set_quick_race(m, NULL, 0, NULL, 0, 0); /* restore the earlier unavailable-car fixture */
    main_menu_set_profiles(m, NULL); main_menu_open(m, MM_CAREER, 1);
    main_menu_key(m, MM_ACCEPT); assert(tick(m) == MM_RESUME_CAREER && tick(m) == MM_NONE);
    main_menu_open(m, MM_CAREER, 1); main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT);
    assert(main_menu_dialog_open(m)); main_menu_key(m, MM_ACCEPT); assert(tick(m) == MM_NONE);
    main_menu_key(m, MM_ACCEPT); main_menu_key(m, MM_LEFT); main_menu_key(m, MM_ACCEPT);
    assert(tick(m) == MM_NONE && tick(m) == MM_NEW_CAREER && tick(m) == MM_NONE);
    main_menu_open(m, MM_MAIN, 0);
#ifdef MM_HAS_FREE_RUN
    main_menu_key(m, MM_RIGHT);
#endif
    main_menu_key(m, MM_RIGHT); main_menu_key(m, MM_ACCEPT); assert(tick(m) == MM_OPEN_OPTIONS);
    main_menu_options_done(m); assert(main_menu_screen(m) == MM_MAIN);
    main_menu_destroy(m);
    const char *data = getenv("OPENUG2_DATA");
    if (data && *data) {
        UgAssets assets; char status[256];
        if (ug_assets_open_ingame(&assets, data, NULL, status, sizeof status) &&
            ug_assets_package(&assets, "UI_ProfileManager.fng") && ug_assets_package(&assets, "UI_VirtualKeyboard.fng")) {
            GvScreen screen; GvCarousel cv; GuiCarousel carousel; gc_init(&carousel, GC_RAIL_HUB);
            assert(gv_screen_load(&screen, &assets, "UI_ProfileManager.fng"));
            assert(gv_carousel_bind(&cv, &screen, &carousel)); gv_screen_free(&screen);
            assert(gv_screen_load(&screen, &assets, "UI_VirtualKeyboard.fng"));
            assert(ug_scene_find_name(&screen.scene, 0x42adb44cu) >= 0);
            assert(ug_scene_find_name(&screen.scene, 0x5dfa6642u) >= 0);
            int keys = 0, done = 0, back = 0;
            for (int i = 0; i < screen.scene.n; i++) {
                const UgFngObject *o = screen.scene.nodes[i].obj;
                if (o->type == UG_OBJ_TEXT && o->parent_guid == 0x1130e && o->text) {
                    keys++; done |= !strcmp(o->text, "DONE"); back |= !strcmp(o->text, "BACK");
                }
            }
            assert(keys > 0 && keys <= 96 && done && back);
            printf("profile assets: PASS (carousel binding, keyboard header/entry, %d keys, Done/Back); profile icon %s\n",
                keys, gv_texture_named(&assets, "MAIN_ICON_PROFILE_MANAG") ? "present" : "absent");
            gv_screen_free(&screen); ug_assets_close(&assets);
        } else { ug_assets_close(&assets); puts("profile assets: SKIP (installed assets unavailable)"); }
    } else puts("profile assets: SKIP (OPENUG2_DATA unset)");
    puts("profile-menu-test: PASS (create, paged chooser, Load Career, delete Yes/No, one-shot requests, missing art)");
    return 0;
}
