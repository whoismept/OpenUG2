#ifndef OPENUG2_SHOP_CONTROLLER_H
#define OPENUG2_SHOP_CONTROLLER_H
#include <SDL.h>
#include "shop_ui.h"

static inline int shop_controller_button(int bt) {
    return bt == SDL_CONTROLLER_BUTTON_DPAD_UP ? SHOP_UI_UP :
           bt == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? SHOP_UI_DOWN :
           bt == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? SHOP_UI_LEFT :
           bt == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? SHOP_UI_RIGHT :
           bt == SDL_CONTROLLER_BUTTON_A ? SHOP_UI_ACCEPT :
           bt == SDL_CONTROLLER_BUTTON_B ? SHOP_UI_BACK : -1;
}
#endif
