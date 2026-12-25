#include <assert.h>
#include "shop_ui.h"
int main(void) {
    assert(shop_bar_visible(1, 1, 0));
    assert(!shop_bar_visible(1, 1, 1));
    assert(!shop_bar_visible(0, 1, 0));
    assert(!shop_bar_visible(1, 0, 0));
    return 0;
}
