/* Exercise filter and delete navigation without installed assets or a window. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/main_menu.c"

RhiResult rhi_cmd_clear_main(const float color[4], float depth) {
    (void)color; (void)depth; assert(!"unexpected drawing"); return RHI_OK;
}

static int events[32], count;
static void record(void *user, int event) {
    assert(user == events && count < 32);
    events[count++] = event;
}
static void event_is(int expected) {
    assert(count == 1 && events[0] == expected);
    count = 0;
}

int main(void) {
    MmCar cars[4] = { { .name="ONE" }, { .name="TWO", .custom=1 },
                      { .name="THREE" }, { .name="FOUR", .custom=1 } };
    MainMenu m; memset(&m, 0, sizeof m);
    m.open=1; m.shown=MM_CUST_CAR; m.cust=1; m.cars=cars; m.ncars=4;
    m.qcar=0; assert(cars_filter(&m, MM_CARS_STOCK));
    gui_nav_set_hook(record, events);
    main_menu_key(&m, MM_LEFT); assert(count == 0 && main_menu_car(&m) == 0);
    main_menu_key(&m, MM_RIGHT); event_is(GUI_NAV_MOVE);
    assert(main_menu_car(&m) == 2); /* skips the customized car */
    main_menu_key(&m, MM_RIGHT); assert(count == 0 && main_menu_car(&m) == 2);
    main_menu_key(&m, MM_DELETE); event_is(GUI_NAV_REFUSED);
    assert(!main_menu_dialog_open(&m));
    main_menu_key(&m, MM_DOWN); event_is(GUI_NAV_MOVE);
    assert(main_menu_car_filter(&m) == MM_CARS_MINE && main_menu_car(&m) == 1);
    main_menu_key(&m, MM_RIGHT); event_is(GUI_NAV_MOVE);
    assert(main_menu_car(&m) == 3);
    main_menu_key(&m, MM_DELETE); event_is(GUI_NAV_ACCEPT);
    assert(main_menu_dialog_open(&m));
    main_menu_key(&m, MM_BACK); event_is(GUI_NAV_BACK);
    main_menu_update(&m, .2f); assert(!main_menu_dialog_open(&m));
    assert(main_menu_update(&m, 0) == MM_NONE);
    main_menu_key(&m, MM_DELETE); event_is(GUI_NAV_ACCEPT);
    main_menu_key(&m, MM_LEFT); event_is(GUI_NAV_MOVE);
    main_menu_key(&m, MM_ACCEPT); event_is(GUI_NAV_ACCEPT);
    main_menu_update(&m, .2f);
    assert(main_menu_update(&m, 0) == MM_DELETE_CAR);
    /* If only one filter has cars, filter input produces no event. */
    cars[1].custom = cars[3].custom = 0;
    assert(cars_filter(&m, MM_CARS_STOCK));
    main_menu_key(&m, MM_DOWN); assert(count == 0 && main_menu_car_filter(&m) == MM_CARS_STOCK);
    gui_nav_set_hook(NULL, NULL);
    puts("menu filter and delete sound events: PASS");
    return 0;
}
