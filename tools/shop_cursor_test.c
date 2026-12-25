#include <assert.h>
#include "shop_ui.h"
static int cursor = SDL_DISABLE;
int SDLCALL SDL_ShowCursor(int toggle) {
    int previous = cursor;
    if (toggle != SDL_QUERY) cursor = toggle;
    return previous;
}
int main(void) {
    int shown = 0, before = 0;
    shop_cursor_update(1, &shown, &before);
    assert(shown && cursor == SDL_ENABLE);
    shop_cursor_update(0, &shown, &before);
    assert(!shown && cursor == SDL_DISABLE);
    return 0;
}
