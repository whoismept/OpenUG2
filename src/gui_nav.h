/* Optional interaction observer. UI state and input remain owned by each menu.
 * Calls and hook lifetime belong to the game thread. No audio dependency. */
#ifndef OPENUG2_GUI_NAV_H
#define OPENUG2_GUI_NAV_H
enum { GUI_NAV_MOVE, GUI_NAV_ACCEPT, GUI_NAV_BACK, GUI_NAV_REFUSED };
void gui_nav_set_hook(void (*fn)(void *, int), void *user);
void gui_nav_notify(int event);
#endif
