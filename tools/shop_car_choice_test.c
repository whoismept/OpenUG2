#include <assert.h>
#include "shop.h"
int main(void) {
    assert(shop_car_on_close(1, 1, 2, 3, -1) == 2);
    assert(shop_car_on_close(1, 0, 1, 3, -1) == 1);
    assert(shop_car_on_close(1, 1, 2, 2, 3) == 2);
    assert(shop_car_on_close(1, 1, 2, 2, -1) == -1);
    /* An owned car can already be the live preview when accepted. */
    assert(!shop_choice_already_fitted(SHOP_DO_CAR, 1));
    assert(!shop_choice_already_fitted(SHOP_DO_CAR, 0));
    assert(shop_choice_already_fitted(SHOP_DO_PAINT, 1));
    assert(!shop_choice_already_fitted(SHOP_DO_PAINT, 0));
    return 0;
}
