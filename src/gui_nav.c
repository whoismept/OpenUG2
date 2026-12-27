#include "gui_nav.h"
static void (*nav_hook)(void *, int);
static void *nav_user;
void gui_nav_set_hook(void (*fn)(void *, int), void *user) {
    nav_hook = fn;
    nav_user = user;
}
void gui_nav_notify(int event) {
    if (nav_hook) nav_hook(nav_user, event);
}
