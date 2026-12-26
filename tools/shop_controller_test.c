#include <assert.h>
#include "shop_controller.h"
int main(void) {
    assert(shop_controller_button(SDL_CONTROLLER_BUTTON_DPAD_UP) == SHOP_UI_UP);
    assert(shop_controller_button(SDL_CONTROLLER_BUTTON_DPAD_DOWN) == SHOP_UI_DOWN);
    assert(shop_controller_button(SDL_CONTROLLER_BUTTON_DPAD_LEFT) == SHOP_UI_LEFT);
    assert(shop_controller_button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) == SHOP_UI_RIGHT);
    assert(shop_controller_button(SDL_CONTROLLER_BUTTON_A) == SHOP_UI_ACCEPT);
    assert(shop_controller_button(SDL_CONTROLLER_BUTTON_B) == SHOP_UI_BACK);
    assert(shop_controller_button(SDL_CONTROLLER_BUTTON_X) == -1);
    return 0;
}
