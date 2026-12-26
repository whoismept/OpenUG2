#include <assert.h>
#include <stdio.h>
#include "shop_ui.h"
static int cursor = SDL_DISABLE;
static int relative;
static int menu_cursor_shown, menu_cursor_before;
static int menu_open, shop_inside;
static int act, g_customizing;            /* Customize: the frame it is chosen, then its shop */
enum { MM_CUSTOMIZE = 1 };
#define main_menu_is_open(menu) menu_open
#define shop_ui_inside(shop) shop_inside
int SDLCALL SDL_ShowCursor(int toggle) {
    int previous = cursor;
    if (toggle != SDL_QUERY) cursor = toggle;
    return previous;
}
int SDLCALL SDL_SetRelativeMouseMode(SDL_bool enabled) {
    relative = enabled;
    return 0;
}
static void frame(int menu, int shop) {
    menu_open = menu; shop_inside = shop;
#include "shop_cursor_frame.inc"
}
static void focus_change(int expected) {
    /* The host drops relative mode on focus loss; focus gain changes no cursor state. */
    SDL_SetRelativeMouseMode(SDL_FALSE);
    frame(menu_open, shop_inside);
    assert(cursor == expected && !relative);
    frame(menu_open, shop_inside);
    assert(cursor == expected);
}
int main(void) {
    for (int initial = SDL_DISABLE; initial <= SDL_ENABLE; initial++) {
        cursor = initial;
        frame(0, 0);                      /* driving */
        focus_change(initial);
        frame(0, 1);                      /* enter shop */
        assert(cursor == SDL_ENABLE);
        focus_change(SDL_ENABLE);
        frame(0, 0);                      /* Back to driving */
        assert(cursor == initial);
        focus_change(initial);
        frame(0, 1);
        frame(1, 0);                      /* shop Quit Game -> Main Menu */
        assert(cursor == SDL_ENABLE);
        focus_change(SDL_ENABLE);
        frame(1, 0);                      /* menu stays visible */
        assert(cursor == SDL_ENABLE);
        frame(0, 1);                      /* main menu -> shop, no driving frame */
        assert(cursor == SDL_ENABLE);
        focus_change(SDL_ENABLE);
        frame(0, 0);
        assert(cursor == initial);
        frame(1, 0);                      /* menu -> driving -> shop */
        assert(cursor == SDL_ENABLE);
        frame(0, 0);
        assert(cursor == initial);
        frame(0, 1);
        assert(cursor == SDL_ENABLE);
        frame(0, 0);
        assert(cursor == initial);
        frame(1, 0);                      /* menu -> Customize shop -> menu, without a gap */
        act = MM_CUSTOMIZE; frame(0, 0); act = 0;
        assert(cursor == SDL_ENABLE);
        g_customizing = 1; frame(0, 1);
        assert(cursor == SDL_ENABLE);
        frame(0, 0);
        assert(cursor == SDL_ENABLE);
        g_customizing = 0; frame(1, 0);
        assert(cursor == SDL_ENABLE);
        frame(0, 0);
        assert(cursor == initial);
    }
    puts("shop cursor: transitions, restoration and focus changes passed");
    return 0;
}
