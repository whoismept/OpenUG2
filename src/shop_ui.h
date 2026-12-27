/* shop_ui.h -- the shop screens: the retail authored packages evaluated through ugui, as the pause
 * menu does (pause_menu.c), never a native substitute.
 *
 * Flow, as the packages are named and wired in the original:
 *   UI_EngageShopDialog.fng                      "Would you like to enter the Shop?"  Enter Shop / Resume
 *   category carousel                            UI_ChooseCustomizeCategory (Body Shop, Car Specialties),
 *                                                UI_ChoosePaintCategory (Graphics), UI_ChoosePerformanceCategory
 *                                                (Performance), UI_CareerCrib (Safe House)
 *   item browser                                 UI_Rims_Browser.fng: icon carousel, PART_NAME and PRICE
 * The car lot and a shop with a single category go straight to the browser. Left/Right move along a
 * carousel, Enter chooses, Escape goes back one screen and leaves from the first.
 *
 * The content (categories, items, prices, ownership) is the ShopMenu of shop.h; this adapter only shows
 * it and reports which item was chosen. If a package, its art or its font is missing nothing is drawn and
 * input keeps working. */
#ifndef OPENUG2_SHOP_UI_H
#define OPENUG2_SHOP_UI_H
#include <stdint.h>
#include <SDL.h>
#include "shop.h"

/* Show the pointer while a shop or front-end screen is up, then put it back as it was.
 * Call once per frame with their combined visibility and one shared saved state. */
static inline void shop_cursor_update(int inside, int *shown, int *before) {
    if (inside != *shown) {
        if (inside) { *before = SDL_ShowCursor(SDL_QUERY); SDL_ShowCursor(SDL_ENABLE); }
        else SDL_ShowCursor(*before);
        *shown = inside;
    }
}

/* The button bar is hidden while a screen fills the bottom strip itself: not drawn, and not clickable. */
static inline int shop_bar_visible(int loaded, int inside, int strip) {
    return loaded && inside && !strip;
}

typedef struct ShopUi ShopUi;
enum { SHOP_UI_LEFT, SHOP_UI_RIGHT, SHOP_UI_UP, SHOP_UI_DOWN, SHOP_UI_ACCEPT, SHOP_UI_BACK };

ShopUi *shop_ui_create(const char *dataroot);      /* needs a current GL context */
void shop_ui_destroy(ShopUi *u);
/* Current car source, copied immediately; NULL torque clears an unavailable car. */
void shop_ui_dyno_car(ShopUi *u, const char *name, const float torque[9],
                      const float gains[4][9], float idle, float maximum, int power_level);
/* Shows the engage dialog for `menu` (borrowed until the shop closes). */
void shop_ui_open(ShopUi *u, ShopMenu *menu);
int  shop_ui_is_open(const ShopUi *u);
int  shop_ui_inside(const ShopUi *u);                /* past the engage dialog: in the shop proper */
int  shop_ui_focus_item(const ShopUi *u);            /* item under the cursor in a browser, else -1 */
int  shop_ui_open_cat(const ShopUi *u);              /* the category whose items are shown, else -1 */
void shop_ui_close(ShopUi *u);
void shop_ui_key(ShopUi *u, int key);
/* Advances the screens. Returns the item index (into menu->item) the player chose, or -1. `bank` is
 * shown in the cash box; owned(item) and fitted(item) decide what the PRICE field says. */
int  shop_ui_update(ShopUi *u, float seconds, int64_t bank,
                    int (*owned)(const ShopItem *), int (*fitted)(const ShopItem *));
void shop_ui_draw(ShopUi *u, int width, int height);
/* Brief line shown in the browser's part-name field (a purchase result), cleared on the next move. */
void shop_ui_notice(ShopUi *u, const char *text);
/* Pointer in top-left virtual units (640 x 480): hover lights a PC bar button, a click presses it (Back,
 * Continue, or Quit Game, which asks the in-game quit confirmation). */
void shop_ui_pointer(ShopUi *u, float x, float y, int click);
/* A race prompt owns its finger gestures until release. Use window points for swipe
 * travel and fitted virtual coordinates for the actual buttons. */
int shop_ui_offer_touch_active(const ShopUi *u);
void shop_ui_offer_touch_cancel(ShopUi *u);
void shop_ui_offer_touch(ShopUi *u, const SDL_TouchFingerEvent *e, float x, float y, float vx, float vy);
/* The race offer: UI_EngageEventDialog with this subject and, as its message, the language text of
 * `name_key` (`name` where the table lacks it) followed by `suffix`; Accept / Decline. */
void shop_ui_open_race(ShopUi *u, const char *subject, uint32_t name_key, const char *name, const char *suffix);
/* A call: the same dialog with a sender line, any text ('^' breaks a line) and Accept / Decline. */
void shop_ui_open_call(ShopUi *u, const char *from, const char *subject, const char *text);
void shop_ui_open_race_call(ShopUi *u, const char *from, const char *subject, const char *text,
                            const ShopCareerEvent *event, int purse, int imperial);
/* The same with only one button, to close it. */
void shop_ui_open_note(ShopUi *u, const char *from, const char *subject, const char *text);
/* A magazine cover over the car as it stands in the street (UI_ShowCase_Magazine): `texture` is the key of the printed
 * layer, from FRONTEND/MAGAZINES_STREAMING_LOW or _HIGH. Enter or Escape closes it. 0 when it cannot be shown. */
int  shop_ui_open_cover(ShopUi *u, uint32_t texture);
int  shop_ui_cover_open(const ShopUi *u);
/* The text messages: UI_SMS_Mailbox (Up/Down, Enter reads, Escape leaves) and UI_EngageMessageDialog (Enter or
 * Escape goes back to the list, or leaves when it was opened on a message). `mail` is borrowed until it closes;
 * `read` is the message to open on, -1 the list. */
typedef struct { const char *from, *subject, *body; int unread; } ShopMail;
void shop_ui_open_mail(ShopUi *u, const ShopMail *mail, int n, int read);
/* The message opened since the last call, or -1. */
int  shop_ui_take_read(ShopUi *u);
/* A language text by key. */
const char *shop_ui_text(const ShopUi *u, uint32_t key, const char *fallback);
/* 1 once the player accepted the offered race (the dialog has closed). */
int  shop_ui_take_race(ShopUi *u);
/* 1 once the player confirmed Quit Game. */
int  shop_ui_take_quit(ShopUi *u);
const char *shop_ui_status(const ShopUi *u);

#endif
