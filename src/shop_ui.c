/* shop_ui.c -- see shop_ui.h. Built on the same view code as the pause menu (gui_view.c): a screen is a
 * loaded package, its icon carousel is bound by the authored object names and the state machine
 * (gui_carousel.c) is written into it; the authored scripts animate. */
#include "shop_ui.h"
#include "touch_controls.h"
#include "gui_view.h"
#include "gui_carousel.h"
#include "gui_dialog.h"
#include "race_message_map.h"
#include "ugui/ugui_gl.h"
#include "ugui/ugui_assets.h"
#include "ugui/ugui_scene.h"
#include "ugui/ugui_ui.h"
#include "gui_nav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fe_dyno_chart.h"
#include <strings.h>

/* Authored object names (case-insensitive name hashes) of the shop packages. */
#define H_HEADER_NAME 0x42ADB44Cu    /* Header_text */
#define N_PART_NAME   0xD28B9316u    /* PART_NAME, UI_Rims_Browser */
#define N_PRICE       0x0380B632u    /* PRICE */
#define N_CASH        0xEB3A688Au    /* "$999999999" in the cash box */
#define N_PLAYER      0xEB406FECu    /* "PLAYER NAME" beside it */
#define N_TOTAL       0x2F5E7DA3u    /* "00000" Total Cost value */
#define N_HELP        0x00169268u    /* "Help" and its button token: no help screen here */
#define N_HELP_KEY    0xA314F2BAu
#define N_PART_PANEL  0x4A1316E9u    /* UI_Rims_Browser: group of the part name / price box */
#define S_FADE_IN     0x5B0D9106u    /* its FadeIn script (Init leaves it hidden) */
#define N_ENG_TYPE    0x02EDBDE5u    /* UI_EngageShopDialog: "Shop Type" */
#define N_ENG_MSG     0x04A04E7Cu    /* "Message content goes here." */
#define N_ENG_LEFT    0x949F4947u    /* button groups: Enter Shop (left), Resume (right) */
#define N_ENG_RIGHT   0x949F4948u
#define N_ENG_LBL_L   0xD72F002Au    /* "Enter Shop" */
#define N_ENG_LBL_R   0x63857DE0u    /* "Resume Race" */
#define N_ENG_YES     0xB8A7C6CEu    /* "Yes" (button3), unused */
/* UI_EngageEventDialog: the race offer, same buttons */
#define N_EV_HEADER   0x42ADB44Cu    /* "Incoming Mobile Message" */
#define N_EV_FROM     0xFECED617u    /* "From: Simon" */
#define N_EV_SUBJECT  0x2C167533u    /* "Subject: Event type" */
#define N_EV_MSG      0xDE075B62u    /* "Message content goes here." */
#define K_ACCEPT      0x4F876B6Fu    /* "Accept" */
#define K_DECLINE     0x2C119933u    /* "Decline" */

/* UI_EngageMessageDialog: a text message; its lines 2 to 10 are for the original's own line breaking */
#define N_MSG_BODY    0xDE075B61u
static const uint32_t msg_more[9] = { 0xDE075B62u, 0xDE075B63u, 0xDE075B64u, 0xDE075B65u, 0xDE075B66u, 0xDE075B67u, 0xDE075B68u, 0xDE075B69u, 0x9EF2C7B1u };
/* UI_SMS_Mailbox: ten rows, their backings, and the count under the header */
#define MAIL_ROWS 10
#define MAIL_TEXT 48         /* the longest shipped message breaks into fewer */
#define N_MAIL_COUNT  0x980822B3u
static const uint32_t mail_row[MAIL_ROWS] = { 0x0C6E4198u, 0x0C6E4199u, 0x0C6E419Au, 0x0C6E419Bu, 0x0C6E419Cu, 0x0C6E419Du, 0x0C6E419Eu, 0x0C6E419Fu, 0x0C6E41A0u, 0x9A3674C8u };
static const uint32_t mail_back[MAIL_ROWS] = { 0x949F4946u, 0x949F4947u, 0x949F4948u, 0x949F4949u, 0x949F494Au, 0x949F494Bu, 0x949F494Cu, 0x949F494Du, 0x949F494Eu, 0x28887236u };

/* Language keys. */
#define K_ENTER_SHOP  0x054B17DCu    /* "Enter Shop" */
#define K_ASK_SHOP    0x15D6B438u    /* "Would you like to enter the Shop?" */
#define K_ASK_LOT     0x201E4AA2u    /* "Would you like to enter the Car Lot?" */
#define K_PURCHASED   0x1E6178FEu    /* "Purchased" */
#define K_BACK        0x001335F0u    /* "Back" */
#define K_LOCKED      0xC9F7F7E5u    /* "LOCKED" */
#define N_LOCK_ICON   0xA2F11B13u    /* U2_OL_LockIcon over the chosen slot, in every item package */
#define K_CONTINUE    0x9F1B2C7Au    /* "Continue" */
#define K_QUIT_GAME   0x1C101778u    /* "Quit Game" */
/* UI_PC_Help_Bar.fng, the PC button bar under every shop screen: the cash box on the left and a 3 x 2
   grid of buttons (ICON_n + its text). The shops use three: Back (top middle), Continue (top right),
   Quit Game (bottom right). */
#define HB_PACKAGE    "UI_PC_Help_Bar.fng"
#define HB_CASH       0xEB3A688Au
#define HB_PLAYER     0xEB406FECu
static const uint32_t hb_icon[6] = { 0x62376D18u, 0x62376D19u, 0x62376D1Au, 0x62376D1Bu, 0x62376D1Cu, 0x62376D1Du };  /* ICON_1..6 */
static const uint32_t hb_text[6] = { 0xB8A7C6CCu, 0xB8A7C6CDu, 0xB8A7C6CEu, 0xB8A7C6CFu, 0xB8A7C6D0u, 0xB8A7C6D1u };  /* their labels */
static const uint32_t hb_glow[6] = { 0xE0AE8220u, 0xA444D16Eu, 0xA444D16Fu, 0xA444D171u, 0xA444D170u, 0xA444D172u };  /* mouse-over glows */
static const uint32_t k_shop_name[SHOP_KINDS] = {
    0x0B9253E9u, 0x1CBFA047u, 0x373DAD1Au, 0x35B4E6B3u, 0x4DC0A646u, 0
};

typedef enum { SU_CLOSED = 0, SU_ENGAGE, SU_CATEGORY, SU_ITEMS, SU_DYNO } SuScreen;

struct ShopUi {
    FeDynoCurve dyno;
    char dyno_car[64];
    int dyno_level;
    UgAssets assets;
    UgSkin skin;
    UgGL *gl;
    UgCanvas canvas;
    UgCtx ui;
    int assets_open, compatible;
    float ui_ms;
    ShopMenu *menu;
    SuScreen want, shown;
    int cat;                      /* category whose items are browsed */
    int engage_focus;             /* 0 Enter Shop, 1 Resume */
    GvScreen scr;
    GvScreen bar;                 /* UI_PC_Help_Bar under the shop screens; optional */
    int bar_hover;                /* button under the pointer (0..2) or -1 */
    int race;                     /* the engage dialog offers a race, not a shop */
    int cover, cover_packs;       /* library texture + 1 of a magazine cover on show; its packs have been read */
    int race_map, race_map_tex;
    int offer, offer_finger, offer_button, offer_spoiled, offer_count;
    struct { int64_t device, id; } offer_contacts[TC_MAX_TOUCHES];
    float offer_x, offer_y, offer_vx, offer_vy;
    const char *race_map_kind;
    char race_distance[128], race_purse[32];
    int race_accepted, race_note;   /* race_note: nothing to decline */
    char race_from[64], race_subject[96], race_msg[900];
    const ShopMail *mail; int mail_n, mail_at, mail_read, mail_direct, mail_opened, mail_lit;   /* the text messages */
    char mail_text[MAIL_TEXT][80]; int mail_lines, mail_top, mail_shown;
    char mail_line[MAIL_ROWS][112], mail_count[48];
    int lock_shown;               /* the lock over the chosen slot: 1 shown, 0 hidden, -1 unknown */
    GuiDialog quit;               /* Quit Game: the in-game quit confirmation (GD_QUIT) */
    GvDialog quit_v; int quit_loaded, quit_failed, quit_dimmed, quit_chosen;
    int visual;
    GvCarousel cv;
    GuiCarousel car;
    int off, total;               /* window of up to GC_MAX entries over `total` */
    int lot;                      /* car lot: the car shown; paint: the swatch */
    int lot_hl;                   /* swatch running Highlight */
    char swatch_name_text[48];
    int lot_stats;                /* the stat bar group, or -1 */
    float lot_base[3][3];         /* each bar's left edge and height in world units, once sampled */
    unsigned move_serial; int move_dir;
    int pick;                     /* chosen item, delivered by update */
    char price_only[16];
    char cash[32], price[48], total_text[32], notice[64], header[48];
    char sponsor_line[40][40], sponsor_text[2][128], sponsor_sum[3][16]; int sponsor_top;
    char caption[GC_MAX][72];     /* screens without a price field: label and price in the caption */
    char pc_name[4][64], pc_price[4][16];   /* a performance package's contents */
    char status[256];
};

/* Item browsers: rims and the car lot keep UI_Rims_Browser, body work and every other part list
   UI_GenericParts_Browser (its slots are a pool, see gv_carousel_bind_pool). */
static const char *specialty_screen(const ShopUi *u);
static int generic_browser(const ShopUi *u) {
    if (!u->menu || u->cat < 0 || u->cat >= u->menu->ncat) return 0;
    const ShopCategory *c = &u->menu->cat[u->cat];
    const ShopItem *first = c->count ? &u->menu->item[c->first] : NULL;
    return first && first->action != SHOP_DO_SPONSOR && first->action != SHOP_DO_RIM && first->action != SHOP_DO_CAR &&
           first->action != SHOP_DO_ENGINE && first->action != SHOP_DO_GEARBOX && !specialty_screen(u);
}
#define N_LOT_LOGO    0xB05DD708u    /* UI_CareerCarLot: 256x64 car logo box */
#define N_LOT_BADGE   0x3E01AD1Du    /* 128x64 box beside it */
#define N_LOT_TEXT    0xEE61D7D3u    /* "DEFAULT STRING" line */
#define G_LOT_STATS   0x000E1D21u    /* stat bars group: no stats are modelled */
#define N_PAINT_PANEL 0xDB285767u    /* UI_Paint: swatch panel group (FadeIn) */
#define N_PAINT_TOTAL 0x9FF84A88u    /* its Total Cost box (FadeIn) */
#define N_PAINT_HL    0x9BA6D658u    /* U2_Paint_HighLight frame */
#define N_PAINT_NAME  0xEF653AFFu    /* "Capa Del Polvo": the colour's name */
#define N_PAINT_CASH  0x0013C45Eu    /* CASH: the colour's price */
#define S_HIGHLIGHT   0x249DB7B7u
#define S_UNHIGHLIGHT 0x7AB5521Au
#define N_POOL_SLOT   0x87257585u    /* UI_GenericParts_Browser carousel slots (41, same name) */
#define N_POOL_MASTER 0xEF8BB088u
#define N_POOL_TITLE  0x6C9E933Eu    /* Category_Title */

static int sponsors(const ShopUi *u) { return u->menu && u->menu->nitem && u->menu->item[0].action == SHOP_DO_SPONSOR; }
#define N_SPONSOR_NAME 0xF13F76B4u    /* UI_RewardsSponsor: the sponsor's name, its logo's box and the five OPTION_n icons */
#define N_SPONSOR_BOX  0xDF422345u
static const uint32_t sponsor_option[5] = { 0x4B4E3888u, 0x4B4E3889u, 0x4B4E388Au, 0x4B4E388Bu, 0x4B4E388Cu };
static int car_lot(const ShopUi *u) { return u->menu && u->menu->kind == SHOP_CARLOT; }
/* Car Specialties: neon colours in the custom neon screen, trunk audio in the ICE shop screen. */
static const char *specialty_screen(const ShopUi *u) {
    if (!u->menu || u->cat < 0 || u->cat >= u->menu->ncat || !u->menu->cat[u->cat].count) return NULL;
    const ShopItem *it = &u->menu->item[u->menu->cat[u->cat].first];
    if (it->action == SHOP_DO_NEON) return "UI_CustomNeonMain.fng";
    if (it->action == SHOP_DO_PART && it->a == 7 /* N2_PART_AUDIO */) return "UI_ICEMAIN.fng";
    return NULL;
}
/* Engine and transmission levels use the performance package screen. */
static int perf_packages(const ShopUi *u) {
    if (!u->menu || u->cat < 0 || u->cat >= u->menu->ncat || !u->menu->cat[u->cat].count) return 0;
    int a = u->menu->item[u->menu->cat[u->cat].first].action;
    return a == SHOP_DO_ENGINE || a == SHOP_DO_GEARBOX;
}
/* Colour lists (paint, rim paint, neon colours) use the paint shop's swatch grid. */
static int swatches(const ShopUi *u) {
    if (!u->menu || u->cat < 0 || u->cat >= u->menu->ncat || !u->menu->cat[u->cat].count) return 0;
    int a = u->menu->item[u->menu->cat[u->cat].first].action;
    return (a == SHOP_DO_PAINT || a == SHOP_DO_RIMPAINT || a == SHOP_DO_VINYLCOL) && u->menu->cat[u->cat].count <= 60;
}
static uint32_t swatch_name(int k) {          /* PAINT_SWATCH_<k>, k = 1..60 */
    char b[24]; snprintf(b, sizeof b, "PAINT_SWATCH_%d", k);
    uint32_t h = 0xFFFFFFFFu; for (const char *s = b; *s; s++) h = h * 33u + (unsigned char)*s; return h;
}

static const char *package_for(const ShopUi *u, SuScreen s) {
    if (s == SU_ENGAGE && u->cover) return "UI_ShowCase_Magazine.fng";
    if (s == SU_ENGAGE && u->mail) return u->mail_read ? "UI_EngageMessageDialog.fng" : "UI_SMS_Mailbox.fng";
    if (s == SU_DYNO) return "UI_PerformanceDyno_Chart.fng";
    if (s == SU_ENGAGE) return u->race ? (u->race_map ? "UI_EngageRaceDialog.fng" : "UI_EngageEventDialog.fng") : "UI_EngageShopDialog.fng";
    if (s == SU_ITEMS && sponsors(u)) return "UI_RewardsSponsor.fng";
    if (s == SU_ITEMS && car_lot(u)) return "UI_CareerCarLot.fng";
    if (s == SU_ITEMS && swatches(u)) return "UI_Paint.fng";
    if (s == SU_ITEMS && perf_packages(u)) return "UI_ChoosePerformancePackage.fng";
    if (s == SU_ITEMS && specialty_screen(u)) return specialty_screen(u);
    if (s == SU_ITEMS) return generic_browser(u) ? "UI_GenericParts_Browser.fng" : "UI_Rims_Browser.fng";
    switch (u->menu ? u->menu->kind : SHOP_BODY) {
    case SHOP_GRAPHICS:   /* its own carousel has art for a handful of entries; the kinds of vinyl take the longer one */
        return u->menu->ncat > 4 ? "UI_ChooseCustomizeCategory.fng" : "UI_ChoosePaintCategory.fng";
    case SHOP_PERFORMANCE: return "UI_ChoosePerformanceCategory.fng";
    case SHOP_GARAGE: return "UI_CareerCrib.fng";
    default: return "UI_ChooseCustomizeCategory.fng";
    }
}

static int entry_count(const ShopUi *u, SuScreen s) {
    if (!u->menu) return 0;
    return s == SU_CATEGORY ? u->menu->ncat : s == SU_ITEMS ? u->menu->cat[u->cat].count : 0;
}

/* Screens that keep the bottom strip for themselves: the car lot's stat bars and price line, and any
   screen showing its Total Cost box there. */
static int uses_bottom_strip(const ShopUi *u) {
    if (u->shown == SU_ITEMS && car_lot(u)) return 1;
    static const uint32_t own[2] = { N_TOTAL, N_PAINT_TOTAL };
    for (int k = 0; k < 2; k++) {
        int n = ug_scene_find_name(&u->scr.scene, own[k]);
        if (n >= 0 && u->scr.scene.nodes[n].visible && u->scr.scene.nodes[n].wcolor.a >= 8) return 1;
    }
    return 0;
}
static void drop_bar(ShopUi *u) { if (u->bar.loaded) gv_screen_free(&u->bar); }
static void load_bar(ShopUi *u) {
    if (u->bar.loaded || !u->assets_open || !u->compatible) return;
    if (!gv_screen_load(&u->bar, &u->assets, HB_PACKAGE)) { drop_bar(u); return; }
    static const uint32_t keys[3] = { K_QUIT_GAME, K_CONTINUE, K_BACK };
    static const char *const fallback[3] = { "Quit Game", "Continue", "Back" };
    for (int i = 0; i < 6; i++) {
        if (i < 3) gv_set_text(&u->bar, hb_text[i], gv_text(&u->assets, keys[i], fallback[i]));
        else { gv_set_hidden(&u->bar, hb_icon[i], 1); gv_set_hidden(&u->bar, hb_text[i], 1); }
        gv_set_hidden(&u->bar, hb_glow[i], 1);
    }
    gv_set_hidden(&u->bar, HB_PLAYER, 1);
    u->bar_hover = -1;
    /* these are the PC button labels, not console hints: the bottom-strip text rule must not hide them */
    u->bar.scene.hide_hint_text = 0;
    int cash = ug_scene_find_name(&u->bar.scene, HB_CASH);
    if (cash >= 0) ug_scene_start_script(&u->bar.scene, cash, 0xBCC00F05u);   /* Fade_In */
}
/* The bar's button under a top-left virtual point (640 x 480), from the buttons' own placement: 0 Quit
   Game, 1 Continue, 2 Back; -1 none. */
static int bar_button_at(const ShopUi *u, float x, float y) {
    if (!shop_bar_visible(u->bar.loaded, shop_ui_inside(u),
                          u->scr.loaded && uses_bottom_strip(u))) return -1;
    for (int i = 0; i < 3; i++) {
        int n = ug_scene_find_name(&u->bar.scene, hb_icon[i]);
        if (n < 0 || !u->bar.scene.nodes[n].visible) continue;
        float cx = u->bar.scene.nodes[n].we + 320.0f, cy = u->bar.scene.nodes[n].wf + 240.0f;
        if (fabsf(x - cx) <= 72.0f && fabsf(y - cy) <= 12.0f) return i;
    }
    return -1;
}
static void bar_glow(ShopUi *u, int hover) {
    if (hover == u->bar_hover) return;
    u->bar_hover = hover;
    for (int i = 0; i < 3 && u->bar.loaded; i++) gv_set_hidden(&u->bar, hb_glow[i], i != hover);
}
static void drop_quit(ShopUi *u) {
    if (u->quit_loaded) gv_dialog_close(&u->quit_v);
    u->quit_loaded = 0;
    if (u->quit_dimmed) { if (u->scr.loaded) gv_screen_dim(&u->scr, 0); u->quit_dimmed = 0; }
}
static void open_quit(ShopUi *u) {
    GdContext ctx = { 1, 0, 0, 0 };      /* career */
    GdSpec spec; gd_spec(&spec, GD_QUIT, &ctx);
    gd_open(&u->quit, &spec);
    u->quit_failed = 0;
}
static void open_need_car(ShopUi *u) {   /* the opening's car lot is not left without a car */
    GdSpec spec; gd_spec(&spec, GD_NOTICE, NULL);
    spec.message_key = 0x272EBEBAu;
    spec.message = "Rachel needs her car back. You have to select a new car before you leave.";
    gd_open(&u->quit, &spec);
    u->quit_failed = 0;
}
static void drop_screen(ShopUi *u) {
    shop_ui_offer_touch_cancel(u);
    if (u->scr.loaded) gv_screen_free(&u->scr);
    u->visual = 0;
    u->shown = SU_CLOSED;
}

static void set_window(ShopUi *u, int focus) {
    int n = u->total < GC_MAX ? u->total : GC_MAX;
    u->off = focus - n / 2;
    if (u->off > u->total - n) u->off = u->total - n;
    if (u->off < 0) u->off = 0;
    gc_set_entries(&u->car, n, NULL);
    gc_snap_to(&u->car, focus - u->off);
}

static uint32_t text_key(const char *name) { uint32_t h = 0xFFFFFFFFu; for (; *name; name++) h = h * 33u + (unsigned char)*name; return h; }
static void mail_unread(ShopUi *u, int but) {   /* "%d unread messages", without the one being read */
    int unread = 0; for (int i = 0; i < u->mail_n; i++) unread += u->mail[i].unread && i != but;
    const char *count = gv_text(&u->assets, text_key("SMS_MSG_NUM_UNREAD"), "%d unread messages"), *at = strstr(count, "%d");
    snprintf(u->mail_count, sizeof u->mail_count, "%.*s%d%s", at ? (int)(at - count) : 0, count, unread, at ? at + 2 : "");
    gv_set_text(&u->scr, N_MAIL_COUNT, u->mail_count);
    int line = ug_scene_find_name(&u->scr.scene, N_MAIL_COUNT);
    if (line >= 0) ug_scene_start_script(&u->scr.scene, line, S_HIGHLIGHT);
}
static void mail_lines(ShopUi *u) {   /* the ten rows around the chosen message */
    int top = u->mail_at - MAIL_ROWS / 2;
    if (top > u->mail_n - MAIL_ROWS) top = u->mail_n - MAIL_ROWS;
    if (top < 0) top = 0;
    for (int k = 0; k < MAIL_ROWS; k++) {
        int i = top + k, on = i < u->mail_n, chosen = i == u->mail_at;
        gv_set_hidden(&u->scr, mail_row[k], !on); gv_set_hidden(&u->scr, mail_back[k], !on);
        if (!on) continue;
        snprintf(u->mail_line[k], sizeof u->mail_line[k], "%s%s", u->mail[i].unread ? "* " : "", u->mail[i].subject);
        gv_set_text(&u->scr, mail_row[k], u->mail_line[k]);
        int row = ug_scene_find_name(&u->scr.scene, mail_row[k]), back = ug_scene_find_name(&u->scr.scene, mail_back[k]);
        if (row >= 0) ug_scene_start_script(&u->scr.scene, row, chosen ? S_HIGHLIGHT : S_UNHIGHLIGHT);
        if (back >= 0) ug_scene_start_script(&u->scr.scene, back, chosen ? S_HIGHLIGHT : S_UNHIGHLIGHT);
    }
    mail_unread(u, -1);
    u->mail_lit = u->mail_at;
}
/* Break a language text ('^' ends a line) into lines of at most `width` characters. Returns how many. */
static int break_lines(const char *t, int width, char *out, size_t row, int rows) {
    int n = 0;
    while (*t && n < rows) {
        int len = 0, cut = 0;
        while (t[len] && t[len] != '^' && len < width) { if (t[len] == ' ') cut = len; len++; }
        if (t[len] && t[len] != '^' && t[len] != ' ' && cut) len = cut;
        snprintf(out + row * (size_t)n++, row, "%.*s", len, t);
        t += len; if (*t == '^' || *t == ' ') t++;
    }
    return n;
}
/* The part of a message in view: ten lines, moved by Up and Down. */
static void mail_page(ShopUi *u) {
    int last = u->mail_lines > 10 ? u->mail_lines - 10 : 0;
    if (u->mail_top > last) u->mail_top = last;
    for (int k = 0; k < 10; k++) {
        uint32_t line = k ? msg_more[k - 1] : N_MSG_BODY; int l = u->mail_top + k;
        gv_set_hidden(&u->scr, line, l >= u->mail_lines || !u->mail_text[l][0]);
        if (l < u->mail_lines) gv_set_text(&u->scr, line, u->mail_text[l]);
    }
    u->mail_shown = u->mail_top;
}
static void load_mail(ShopUi *u) {
    if (!u->mail_read) {
        gv_set_text(&u->scr, N_EV_HEADER, gv_text(&u->assets, text_key("SMS_HEADER_RECEIVED"), "Received Mobile Messages"));
        mail_lines(u);
        return;
    }
    const ShopMail *m = &u->mail[u->mail_at];
    snprintf(u->race_from, sizeof u->race_from, "%s", m->from);
    snprintf(u->race_subject, sizeof u->race_subject, "%s", m->subject);
    gv_set_text(&u->scr, N_EV_HEADER, gv_text(&u->assets, text_key("SMS_HEADER"), "Incoming Mobile Message"));
    gv_set_text(&u->scr, N_EV_FROM, u->race_from);
    gv_set_text(&u->scr, N_EV_SUBJECT, u->race_subject);
    u->mail_lines = break_lines(m->body, 64, u->mail_text[0], sizeof u->mail_text[0], MAIL_TEXT); u->mail_top = 0;
    mail_page(u);
    mail_unread(u, u->mail_at);
    u->mail_opened = u->mail_at;
}
static void load_screen(ShopUi *u, SuScreen s, int focus) {
    drop_screen(u);
    u->lock_shown = -1;
    u->shown = s;
    if (!u->assets_open || !u->compatible) return;
    const char *name = package_for(u, s);
    int ok = (s != SU_DYNO || ug_assets_load_tuning(&u->assets)) &&
             gv_screen_load(&u->scr, &u->assets, name);
    if (s == SU_ENGAGE && u->race && u->race_map && (!ok || !race_map_bind(&u->scr, &u->assets, u->race_map_tex, u->race_map_kind, u->race_distance, u->race_purse, u->race_msg))) {
        if (u->scr.loaded) gv_screen_free(&u->scr);
        u->race_map = 0;
        ok = gv_screen_load(&u->scr, &u->assets, "UI_EngageEventDialog.fng");
    }
    if (ok && s == SU_DYNO) {
        fe_dyno_chart_bind(&u->scr);
    } else if (ok && s == SU_ITEMS && swatches(u)) {             /* the swatch grid: one colour per PAINT_SWATCH_k */
        gc_init(&u->car, GC_RAIL_PAUSE);
        ok = gv_carousel_bind(&u->cv, &u->scr, &u->car);
        if (ok) {
            u->total = 1; gc_set_entries(&u->car, 1, NULL); gc_snap_to(&u->car, 0); u->off = 0;
            const ShopCategory *c = &u->menu->cat[u->cat];
            u->lot = 0; u->lot_hl = -1;
            for (int k = 1; k <= 60; k++) {
                int n = ug_scene_find_name(&u->scr.scene, swatch_name(k));
                if (n < 0) continue;
                if (k > c->count) { u->scr.scene.nodes[n].app_hidden = 1; continue; }
                const ShopItem *it = &u->menu->item[c->first + k - 1];
                float rgb[4] = { 255*it->rgb[0], 255*it->rgb[1], 255*it->rgb[2], 255 };
                ug_scene_app_write(&u->scr.scene, n, UG_P_COLOR, 4, rgb);
            }
            int panel = ug_scene_find_name(&u->scr.scene, N_PAINT_PANEL), total = ug_scene_find_name(&u->scr.scene, N_PAINT_TOTAL);
            int hl = ug_scene_find_name(&u->scr.scene, N_PAINT_HL);
            if (panel >= 0) ug_scene_start_script(&u->scr.scene, panel, S_FADE_IN);
            if (total >= 0) ug_scene_start_script(&u->scr.scene, total, S_FADE_IN);
            if (hl >= 0) ug_scene_start_script(&u->scr.scene, hl, S_FADE_IN);
            gv_set_text(&u->scr, N_PAINT_NAME, u->notice);
            gv_set_text(&u->scr, N_PAINT_CASH, u->price);
        }
    } else if (ok && s == SU_ITEMS && sponsors(u)) {            /* one contract at a time */
        u->total = entry_count(u, s); u->lot = focus < u->total ? focus : 0; u->sponsor_top = 0;
        for (int k = 1; k < 5; k++) gv_set_hidden(&u->scr, sponsor_option[k], 1);
        int logo = ug_scene_find_name(&u->scr.scene, sponsor_option[0]);
        if (logo >= 0) ug_scene_start_script(&u->scr.scene, logo, S_FADE_IN);
        static const uint32_t bar[5] = { 0x5BA12CE1u, 0xF985DFDEu, 0u, 0u, 0u };   /* the terms' scroll bar; its arrows stay */
        for (int k = 0; bar[k]; k++) gv_set_hidden(&u->scr, bar[k], 1);
    } else if (ok && s == SU_ITEMS && car_lot(u)) {             /* one car at a time between the two arrows */
        u->total = entry_count(u, s);
        u->lot = focus < u->total ? focus : 0;
        int stats = ug_scene_find_guid(&u->scr.scene, G_LOT_STATS);
        if (stats >= 0) { u->scr.scene.nodes[stats].app_hidden = 0; ug_scene_start_script(&u->scr.scene, stats, S_FADE_IN); }
        u->lot_stats = stats;
        memset(u->lot_base, 0, sizeof u->lot_base);
        gv_set_hidden(&u->scr, N_LOT_BADGE, 1);
        gv_set_hidden(&u->scr, 0x687FDA31u, 1);              /* empty icon backing and its highlight */
        gv_set_hidden(&u->scr, 0xDF422345u, 1);
        gv_set_text(&u->scr, N_LOT_TEXT, u->price);
        int line = ug_scene_find_name(&u->scr.scene, N_LOT_TEXT);
        if (line >= 0) ug_scene_start_script(&u->scr.scene, line, 0x001CA7C0u);   /* its Show script */
    } else if (ok && s != SU_ENGAGE) {
        gc_init(&u->car, GC_RAIL_PAUSE);
        gc_enable_fade(&u->car, 1);
        ok = s == SU_ITEMS && perf_packages(u)
           ? gv_carousel_bind_title(&u->cv, &u->scr, &u->car, 0x0666176Bu)   /* "Performance Individual Parts" caption */
           : s == SU_ITEMS && generic_browser(u)
           ? gv_carousel_bind_pool(&u->cv, &u->scr, &u->car, N_POOL_MASTER, N_POOL_TITLE, N_POOL_SLOT)
           : gv_carousel_bind(&u->cv, &u->scr, &u->car);
        if (ok) {
            u->total = entry_count(u, s); set_window(u, focus);
            /* slots past the entries keep their authored art, which some packages ship without
               (UI_ChoosePerformancePackage names UI_Icon_Map.tga): park them hidden */
            int used = u->total < GC_MAX ? u->total : GC_MAX;
            for (int k = used; k < u->cv.nslots; k++) u->scr.scene.nodes[u->cv.slot[k]].app_hidden = 1;
        }
    }
    if (ok) {
        gv_set_hidden(&u->scr, N_HELP, 1);
        gv_set_hidden(&u->scr, N_HELP_KEY, 1);
        gv_set_text(&u->scr, N_PLAYER, "");
        gv_set_text(&u->scr, N_CASH, u->cash);
        gv_set_text(&u->scr, N_TOTAL, u->total_text);
        gv_set_text(&u->scr, N_PRICE, u->price);
    }
    if (ok && u->menu && u->menu->free) {                 /* nothing is sold: no cost box */
        int cost = ug_scene_find_name(&u->scr.scene, N_PAINT_TOTAL);
        if (cost >= 0) u->scr.scene.nodes[cost].app_hidden = 1;
        gv_set_hidden(&u->scr, 0x89CA4FDBu, 1);           /* "Total Cost:" of the performance packages */
    }
    if (ok && s == SU_ITEMS && perf_packages(u)) {
        static const uint32_t groups[2] = { 0x000E0F41u, 0x000E1240u };   /* package contents, stat bars */
        for (int g = 0; g < 2; g++) {
            int n = ug_scene_find_guid(&u->scr.scene, groups[g]);
            if (n >= 0) { u->scr.scene.nodes[n].app_hidden = 0; ug_scene_start_script(&u->scr.scene, n, S_FADE_IN); }
        }
        /* one contents line: the package itself. The retail contents are not decoded. */
        static const uint32_t extra[] = { 0xFB717AA8u, 0xFB717AA9u, 0xFB717AAAu, 0x2AF3187Au, 0x2AF3187Bu, 0x2AF3187Cu,
                                          0x8C69E4B7u, 0x8C69E4B8u, 0x8C69E4B9u, 0x06E0C9A8u, 0xBE8693E1u,
                                          0xCD99BD38u, 0x89B0A803u, 0x0C6FB2C5u };   /* + discount; gain bars */
        for (size_t k = 0; k < sizeof extra / sizeof *extra; k++) gv_set_hidden(&u->scr, extra[k], 1);
        gv_set_text(&u->scr, 0xFB717AA7u, u->swatch_name_text);
        gv_set_text(&u->scr, 0x2AF31879u, u->price);
        memset(u->lot_base, 0, sizeof u->lot_base);
    }
    if (ok && s == SU_ITEMS) {
        int panel = ug_scene_find_name(&u->scr.scene, N_PART_PANEL);
        if (panel >= 0) ug_scene_start_script(&u->scr.scene, panel, S_FADE_IN);
    }
    if (ok && s == SU_ENGAGE && u->cover) {
        int page = ug_scene_find_name(&u->scr.scene, 0xB6638240u);
        if (page >= 0) { u->scr.scene.nodes[page].tex_override = u->cover; u->scr.scene.nodes[page].app_hidden = 0; ug_scene_start_script(&u->scr.scene, page, S_FADE_IN); }
        gv_set_hidden(&u->scr, 0x824FA72Fu, 1);                              /* the wide masthead of another layout */
        gv_set_hidden(&u->scr, 0x5B9D88B9u, 1); gv_set_hidden(&u->scr, 0x53E7F1A2u, 1);   /* console Accept / Cancel */
        u->scr.scene.hide_hint_text = 0;                                     /* the PC button's label is no console hint */
        gv_set_text(&u->scr, 0xB8A7C6CCu, gv_text(&u->assets, K_CONTINUE, "Continue"));
    } else if (ok && s == SU_ENGAGE && u->mail) load_mail(u);
    else if (ok && s == SU_ENGAGE && u->race) {
        if (u->race_from[0]) gv_set_text(&u->scr, N_EV_FROM, u->race_from); else gv_set_hidden(&u->scr, N_EV_FROM, 1);
        gv_set_text(&u->scr, N_EV_SUBJECT, u->race_subject);
        gv_set_text(&u->scr, N_EV_MSG, u->race_msg);
        gv_set_text(&u->scr, N_ENG_LBL_L, gv_text(&u->assets, K_ACCEPT, "Accept"));
        gv_set_text(&u->scr, N_ENG_LBL_R, gv_text(&u->assets, K_DECLINE, "Decline"));
        if (u->race_note) {
            gv_set_hidden(&u->scr, N_ENG_LBL_R, 1); gv_set_hidden(&u->scr, N_ENG_RIGHT, 1);
            gv_set_text(&u->scr, N_ENG_LBL_L, gv_text(&u->assets, K_CONTINUE, "Continue"));
        }
        gv_set_hidden(&u->scr, N_ENG_YES, 1);
        u->engage_focus = 0;
    } else if (ok && s == SU_ENGAGE) {
        const ShopKindInfo *k = &shop_kinds[u->menu->kind];
        gv_set_text(&u->scr, N_ENG_TYPE, k_shop_name[u->menu->kind] ? gv_text(&u->assets, k_shop_name[u->menu->kind], k->label) : k->label);
        gv_set_text(&u->scr, N_ENG_MSG, u->menu->kind == SHOP_CARLOT ? gv_text(&u->assets, K_ASK_LOT, "Would you like to enter the Car Lot?")
                                                                     : gv_text(&u->assets, K_ASK_SHOP, "Would you like to enter the Shop?"));
        gv_set_text(&u->scr, N_ENG_LBL_L, gv_text(&u->assets, K_ENTER_SHOP, "Enter Shop"));
        gv_set_hidden(&u->scr, N_ENG_YES, 1);
        u->engage_focus = 0;
    }
    u->visual = ok;
    if (!ok) {
        snprintf(u->status, sizeof u->status, "%s", u->scr.status);
        fprintf(stderr, "shop: %s; screen not drawn (no native fallback)\n", u->status);
        if (u->scr.loaded) gv_screen_free(&u->scr);
    }
}

ShopUi *shop_ui_create(const char *dataroot) {
    ShopUi *u = calloc(1, sizeof *u);
    if (!u) return NULL;
    ug_cv_init(&u->canvas);
    ug_ctx_init(&u->ui);
    u->assets.main_face = -1;
    u->pick = -1; u->mail_opened = -1;
    u->assets_open = ug_assets_open_ingame(&u->assets, dataroot, NULL, u->status, sizeof u->status);
    if (u->assets_open) {
        ug_skin_resolve(&u->skin, &u->assets);
        const UgFace *face = ug_assets_main_face(&u->assets);
        u->compatible = face && face->tex > 0;
        if (u->compatible) {
            u->gl = ug_gl_create();
            if (u->gl) ug_gl_set_texlib(u->gl, &u->assets.tex);
        } else snprintf(u->status, sizeof u->status, "the frontend font is unavailable");
    }
    if (!u->compatible || !u->gl) fprintf(stderr, "shop: authored screens unavailable (%s)\n", u->status);
    return u;
}

void shop_ui_dyno_car(ShopUi *u, const char *name, const float torque[9],
                      const float gains[4][9], float idle, float maximum, int power_level) {
    if (!u) return;
    int level = power_level < 0 ? 0 : power_level > 3 ? 3 : power_level;
    fe_dyno_curve(&u->dyno, torque, level && gains ? gains[level] : NULL, idle, maximum);
    snprintf(u->dyno_car, sizeof u->dyno_car, "%s", name ? name : "");
    u->dyno_level = level;
}

void shop_ui_destroy(ShopUi *u) {
    if (!u) return;
    drop_quit(u);
    drop_screen(u);
    drop_bar(u);
    ug_gl_destroy(u->gl);
    ug_cv_free(&u->canvas);
    ug_assets_close(&u->assets);
    free(u);
}

void shop_ui_open_race(ShopUi *u, const char *subject, uint32_t name_key, const char *name, const char *suffix) {
    if (!u) return;
    u->offer = 0;
    u->menu = NULL; u->race_map = 0; u->race = 1; u->race_accepted = 0; u->race_note = 0; u->race_from[0] = 0; u->mail = NULL; u->cover = 0;
    snprintf(u->race_subject, sizeof u->race_subject, "%s", subject ? subject : "");
    snprintf(u->race_msg, sizeof u->race_msg, "%s%s", name_key ? gv_text(&u->assets, name_key, name ? name : "") : name ? name : "",
             suffix ? suffix : "");
    u->want = SU_ENGAGE; u->pick = -1; u->notice[0] = 0; u->ui_ms = 0;
    load_screen(u, SU_ENGAGE, 0);
}
void shop_ui_open_call(ShopUi *u, const char *from, const char *subject, const char *text) {
    if (!u) return;
    shop_ui_open_race(u, subject, 0, text, NULL);
    snprintf(u->race_from, sizeof u->race_from, "%s", from ? from : "");
    load_screen(u, SU_ENGAGE, 0);
}
void shop_ui_open_race_call(ShopUi *u, const char *from, const char *subject, const char *text,
                            const ShopCareerEvent *event, int purse, int imperial) {
    if (!u) return;
    shop_ui_open_call(u, from, subject, text);
    u->offer = 1;
    if (!event || event->ntrack < 1 || purse < 0 || !u->assets_open || !u->compatible) return;
    RaceMapData data;
    if (!race_map_prepare(&u->assets, event->track[0], event->kind == SHOP_RACE_URL ? 0 : event->mode,
                          purse, imperial, &data)) return;
    u->race_map_tex = data.tex; u->race_map_kind = data.kind;
    snprintf(u->race_distance, sizeof u->race_distance, "%s", data.distance);
    snprintf(u->race_purse, sizeof u->race_purse, "%s", data.purse);
    u->race_map = 1;
    load_screen(u, SU_ENGAGE, 0);
}
void shop_ui_open_note(ShopUi *u, const char *from, const char *subject, const char *text) {
    if (!u) return;
    shop_ui_open_call(u, from, subject, text);
    u->race_note = 1;
    load_screen(u, SU_ENGAGE, 0);
}
void shop_ui_open_mail(ShopUi *u, const ShopMail *mail, int n, int read) {
    if (!u || !mail || n < 1) return;
    u->menu = NULL; u->race_map = 0; u->race = 0; u->race_accepted = 0; u->cover = 0;
    u->mail = mail; u->mail_n = n; u->mail_opened = -1; u->mail_lit = -1;
    u->mail_direct = u->mail_read = read >= 0 && read < n; u->mail_at = u->mail_read ? read : 0;
    u->want = SU_ENGAGE; u->pick = -1; u->notice[0] = 0; u->ui_ms = 0;
    load_screen(u, SU_ENGAGE, 0);
}
int shop_ui_open_cover(ShopUi *u, uint32_t texture) {
    if (!u || !texture || !u->assets_open || !u->compatible) return 0;
    if (!u->cover_packs) {
        u->cover_packs = 1;
        ug_assets_add_textures(&u->assets, "FRONTEND/MAGAZINES_STREAMING_LOW.bin");
        ug_assets_add_textures(&u->assets, "FRONTEND/MAGAZINES_STREAMING_HIGH.bin");
    }
    int t = ug_texlib_find(&u->assets.tex, texture);
    if (t < 0 || !ug_texlib_pixels(&u->assets.tex, t)) return 0;
    u->menu = NULL; u->race_map = 0; u->race = 1; u->race_accepted = 0; u->race_note = 1; u->race_from[0] = 0; u->mail = NULL; u->cover = t + 1;
    u->want = SU_ENGAGE; u->pick = -1; u->notice[0] = 0; u->ui_ms = 0;
    load_screen(u, SU_ENGAGE, 0);
    if (!u->visual) { shop_ui_close(u); return 0; }
    return 1;
}
int shop_ui_cover_open(const ShopUi *u) { return u && u->want == SU_ENGAGE && u->cover; }
int shop_ui_take_read(ShopUi *u) { int i = u ? u->mail_opened : -1; if (u) u->mail_opened = -1; return i; }
const char *shop_ui_text(const ShopUi *u, uint32_t key, const char *fallback) { return u && u->assets_open ? gv_text(&u->assets, key, fallback) : fallback; }
int shop_ui_take_race(ShopUi *u) { int a = u && u->race_accepted; if (u) u->race_accepted = 0; return a; }
void shop_ui_open(ShopUi *u, ShopMenu *menu) {
    if (!u || !menu) return;
    u->race_map = 0; u->race = 0; u->mail = NULL; u->cover = 0;
    u->menu = menu;
    u->want = SU_ENGAGE;
    u->cat = 0;
    u->pick = -1;
    u->notice[0] = 0;
    u->ui_ms = 0;
    load_screen(u, SU_ENGAGE, 0);
}
int shop_ui_is_open(const ShopUi *u) { return u && u->want != SU_CLOSED; }
int shop_ui_inside(const ShopUi *u) { return u && u->want != SU_CLOSED && u->want != SU_ENGAGE; }
int shop_ui_focus_item(const ShopUi *u) {
    if (!u || !u->menu || u->shown != SU_ITEMS || u->cat < 0 || u->cat >= u->menu->ncat) return -1;
    int f = u->menu->kind == SHOP_CARLOT ? u->lot : u->off + u->car.cur;
    return f >= 0 && f < u->menu->cat[u->cat].count ? u->menu->cat[u->cat].first + f : -1;
}
int shop_ui_open_cat(const ShopUi *u) {
    if (!u || !u->menu || u->shown != SU_ITEMS) return -1;
    return u->cat >= 0 && u->cat < u->menu->ncat ? u->cat : -1;
}
void shop_ui_close(ShopUi *u) {
    if (!u) return;
    drop_quit(u);
    u->quit.open = 0;
    drop_screen(u);
    drop_bar(u);
    u->want = SU_CLOSED;
    if (u->menu) u->menu->open = 0;
    u->menu = NULL; u->mail = NULL; u->cover = 0;
}
int shop_ui_offer_touch_active(const ShopUi *u) {
    return u && u->offer && u->want == SU_ENGAGE && u->shown == SU_ENGAGE &&
           u->race && !u->cover && !u->mail && !u->quit.open;
}
void shop_ui_offer_touch_cancel(ShopUi *u) {
    if (u) u->offer_finger = u->offer_count = 0;
}
static int offer_button_at(const ShopUi *u, float x, float y) {
    UgRect bounds;
    if (!u->visual || !u->scr.loaded) return -1;
    for (int i = 0; i < 2; i++)
        if (race_map_button_bounds_impl(&u->scr.scene, u->race_map, i, &bounds, 1) &&
            ug_rect_hit(bounds, x - 320, y - 240)) return i;
    return -1;
}
static void shop_ui_offer_touch_check(ShopUi *u) {
    if (u && u->offer_finger && u->offer_button >= 0 &&
        offer_button_at(u, u->offer_vx, u->offer_vy) != u->offer_button) u->offer_spoiled = 1;
}
void shop_ui_offer_touch(ShopUi *u, const SDL_TouchFingerEvent *e, float x, float y, float vx, float vy) {
    if (!shop_ui_offer_touch_active(u) || !isfinite(x) || !isfinite(y)) { shop_ui_offer_touch_cancel(u); return; }
    Uint32 type = e->type;
    if (u->offer_count < 0) { /* drain an over-capacity gesture without interpreting it */
        if (type == SDL_FINGERUP) u->offer_count++;
        else if (type == SDL_FINGERDOWN) u->offer_count--;
        return;
    }
    int at = -1;
    for (int i = 0; i < u->offer_count; i++)
        if (u->offer_contacts[i].device == e->touchId && u->offer_contacts[i].id == e->fingerId) { at = i; break; }
    if (type == SDL_FINGERDOWN) {
        if (at >= 0) return;
        if (u->offer_count == TC_MAX_TOUCHES) { u->offer_count = -(TC_MAX_TOUCHES + 1); u->offer_finger = 0; return; }
        u->offer_contacts[u->offer_count].device = e->touchId;
        u->offer_contacts[u->offer_count++].id = e->fingerId;
        if (u->offer_count > 1) { u->offer_finger = 0; return; }
        u->offer_finger = 1; u->offer_x = x; u->offer_y = y;
        u->offer_vx = vx; u->offer_vy = vy;
        u->offer_button = offer_button_at(u, vx, vy); u->offer_spoiled = 0;
        return;
    }
    if (at < 0) return;
    if (type == SDL_FINGERUP) u->offer_contacts[at] = u->offer_contacts[--u->offer_count];
    if (!u->offer_finger) return;
    shop_ui_offer_touch_check(u);
    float dx = x - u->offer_x, dy = y - u->offer_y;
    if (fabsf(dx) >= 44 || fabsf(dy) >= 44) u->offer_spoiled = 1;
    if (type != SDL_FINGERUP) return;
    int button = u->offer_button, spoiled = u->offer_spoiled;
    u->offer_finger = 0;
    if (fabsf(dx) >= 44 || fabsf(dy) >= 44) {
        shop_ui_key(u, fabsf(dx) >= fabsf(dy) ? (dx > 0 ? SHOP_UI_RIGHT : SHOP_UI_LEFT) :
                    (dy > 0 ? SHOP_UI_DOWN : SHOP_UI_UP));
    } else if (!spoiled && button >= 0 && button == offer_button_at(u, vx, vy)) {
        u->engage_focus = button;
        shop_ui_key(u, SHOP_UI_ACCEPT);
    }
}
/* Pointer, in top-left virtual units (640 x 480): a click on the bar's buttons, or on the quit
   confirmation's buttons while it is up. */
void shop_ui_pointer(ShopUi *u, float x, float y, int click) {
    if (!shop_ui_is_open(u)) return;
    if (u->quit.open) { if (click) gd_pointer_click(&u->quit, x - 320.0f, y - 240.0f); return; }
    if (u->shown == SU_ENGAGE && u->race && !u->cover && !u->mail && u->scr.loaded) {
        UgRect bounds;
        for (int i = 0; i < (u->race_note ? 1 : 2); i++) {
            if (race_map_button_bounds(&u->scr.scene, u->race_map, i, &bounds) && ug_rect_hit(bounds, x - 320, y - 240)) {
                u->engage_focus = i;
                if (click) shop_ui_key(u, SHOP_UI_ACCEPT);
                return;
            }
        }
        return;
    }
    int b = bar_button_at(u, x, y);
    if (u->bar.loaded) bar_glow(u, b);
    if (!click || b < 0) return;
    if (b == 0) open_quit(u);
    else shop_ui_key(u, b == 1 ? SHOP_UI_ACCEPT : SHOP_UI_BACK);
}
int shop_ui_take_quit(ShopUi *u) { int q = u && u->quit_chosen; if (u) u->quit_chosen = 0; return q; }
void shop_ui_notice(ShopUi *u, const char *text) { if (u) snprintf(u->notice, sizeof u->notice, "%s", text ? text : ""); }
const char *shop_ui_status(const ShopUi *u) { return u ? u->status : "shop screens unavailable"; }

/* The car lot and one-category shops skip the category carousel. */
static SuScreen first_screen(const ShopUi *u) {
    if (u->menu->kind == SHOP_CARLOT || u->menu->ncat <= 1) return SU_ITEMS;
    return SU_CATEGORY;
}

static int focused(const ShopUi *u) { return (car_lot(u) || swatches(u) || sponsors(u)) && u->shown == SU_ITEMS ? u->lot : u->off + u->car.cur; }

void shop_ui_key(ShopUi *u, int key) {
    if (!shop_ui_is_open(u)) return;
    if (u->quit.open) {   /* the quit confirmation owns the keys while it is up */
        static const GdInput map[6] = { GD_IN_LEFT, GD_IN_RIGHT, GD_IN_UP, GD_IN_DOWN, GD_IN_ACCEPT, GD_IN_BACK };
        if (key >= 0 && key < 6) gd_input(&u->quit, map[key]);
        return;
    }
    if (u->want == SU_ENGAGE && u->mail) {
        if (u->mail_read) {
            if (key == SHOP_UI_DOWN) u->mail_top++;   /* held to the end by mail_page */
            else if (key == SHOP_UI_UP && u->mail_top > 0) u->mail_top--;
            if (key != SHOP_UI_ACCEPT && key != SHOP_UI_BACK) return;
            if (u->mail_direct) { shop_ui_close(u); return; }
            u->mail_read = 0; load_screen(u, SU_ENGAGE, 0);
        } else if (key == SHOP_UI_UP || key == SHOP_UI_DOWN) {
            int to = u->mail_at + (key == SHOP_UI_DOWN ? 1 : -1);
            if (to >= 0 && to < u->mail_n) u->mail_at = to;
        } else if (key == SHOP_UI_ACCEPT) { u->mail_read = 1; load_screen(u, SU_ENGAGE, 0); }
        else if (key == SHOP_UI_BACK) shop_ui_close(u);
        return;
    }
    if (u->want == SU_ENGAGE && u->race) {   /* Accept starts the race, Decline or Back closes */
        if (key == SHOP_UI_LEFT || key == SHOP_UI_RIGHT) u->engage_focus = key == SHOP_UI_RIGHT && !u->race_note;
        else if (key == SHOP_UI_BACK || (key == SHOP_UI_ACCEPT && (u->engage_focus || u->race_note))) { shop_ui_close(u); u->race = 0; }
        else if (key == SHOP_UI_ACCEPT) { shop_ui_close(u); u->race = 0; u->race_accepted = 1; }
        return;
    }
    if (u->want == SU_ENGAGE) {
        if (key == SHOP_UI_LEFT || key == SHOP_UI_RIGHT) u->engage_focus = key == SHOP_UI_RIGHT;
        else if (key == SHOP_UI_BACK || (key == SHOP_UI_ACCEPT && u->engage_focus)) shop_ui_close(u);
        else if (key == SHOP_UI_ACCEPT) { u->cat = 0; u->want = first_screen(u); load_screen(u, u->want, 0); }
        return;
    }
    if (u->want == SU_DYNO) {
        if (key == SHOP_UI_BACK) { u->want = SU_CATEGORY; load_screen(u, SU_CATEGORY, u->cat); }
        return;
    }
    if (key == SHOP_UI_LEFT || key == SHOP_UI_RIGHT) {
        int dir = key == SHOP_UI_RIGHT ? 1 : -1;
        u->notice[0] = 0;
        if ((car_lot(u) || sponsors(u)) && u->shown == SU_ITEMS) {
            if (u->lot + dir >= 0 && u->lot + dir < u->total) { u->lot += dir; u->sponsor_top = 0; gui_nav_notify(GUI_NAV_MOVE); }
            return;
        }
        if (swatches(u) && u->shown == SU_ITEMS) {
            int n = u->menu->cat[u->cat].count;
            if (u->lot + dir >= 0 && u->lot + dir < n) { u->lot += dir; gui_nav_notify(GUI_NAV_MOVE); }
            return;
        }
        if (!gc_step(&u->car, dir)) {                       /* at the window edge: slide the window */
            int f = focused(u) + dir;
            if (f >= 0 && f < u->total) { set_window(u, f); gui_nav_notify(GUI_NAV_MOVE); }
            else return;
        }
        u->move_serial++; u->move_dir = dir;
        return;
    }
    if ((key == SHOP_UI_UP || key == SHOP_UI_DOWN) && sponsors(u) && u->shown == SU_ITEMS) {
        u->sponsor_top += key == SHOP_UI_DOWN ? 1 : u->sponsor_top > 0 ? -1 : 0;   /* held to the end by the update */
        return;
    }
    if ((key == SHOP_UI_UP || key == SHOP_UI_DOWN) && swatches(u) && u->shown == SU_ITEMS) {
        int n = u->menu->cat[u->cat].count, to = u->lot + (key == SHOP_UI_DOWN ? 20 : -20);
        if (to >= 0 && to < n) { u->lot = to; u->notice[0] = 0; gui_nav_notify(GUI_NAV_MOVE); }
        return;
    }
    if (key == SHOP_UI_BACK) {
        gui_nav_notify(u->menu->first_car ? GUI_NAV_REFUSED : GUI_NAV_BACK);
        u->notice[0] = 0;
        if (u->menu->first_car) { open_need_car(u); return; }
        if (u->want == SU_ITEMS && first_screen(u) == SU_CATEGORY) { u->want = SU_CATEGORY; load_screen(u, SU_CATEGORY, u->cat); }
        else shop_ui_close(u);
        return;
    }
    if (key == SHOP_UI_ACCEPT) {
        gui_nav_notify(GUI_NAV_ACCEPT);
        if (u->want == SU_CATEGORY) {
            int c = focused(u);
            if (c < 0 || c >= u->menu->ncat || !u->menu->cat[c].count) return;
            u->cat = c;
            if (u->menu->item[u->menu->cat[c].first].action == SHOP_DO_DYNO) {
                u->want = SU_DYNO; load_screen(u, SU_DYNO, 0); return;
            }
            u->want = SU_ITEMS;
            /* open on the fitted item when there is one */
            load_screen(u, SU_ITEMS, 0);
        } else if (u->want == SU_ITEMS) {
            int i = focused(u);
            if (i >= 0 && i < u->menu->cat[u->cat].count) u->pick = u->menu->cat[u->cat].first + i;
        }
    }
}

/* "$price", or nothing where nothing is sold. */
static const char *price_text(const ShopUi *u, char *out, size_t cap, int price) {
    if (u->menu && u->menu->free) out[0] = 0; else snprintf(out, cap, "$%d", price);
    return out;
}
static int item_texture(const ShopUi *u, const ShopItem *it, const ShopCategory *c) {
    int t = it && it->icon[0] ? gv_texture_named(&u->assets, it->icon) : 0;
    if (!t && c && c->icon[0]) t = gv_texture_named(&u->assets, c->icon);
    if (!t) t = gv_texture_named(&u->assets, "VISUAL_PART_BODY");
    return t;
}

int shop_ui_update(ShopUi *u, float seconds, int64_t bank,
                   int (*owned)(const ShopItem *), int (*fitted)(const ShopItem *)) {
    if (!shop_ui_is_open(u)) return -1;
    float ms = seconds > 0 ? seconds * 1000.0f : 0.0f;
    u->ui_ms += ms;
    u->ui.time_ms = u->ui_ms;
    if (u->menu && u->menu->free) u->cash[0] = 0; else snprintf(u->cash, sizeof u->cash, "$%lld", (long long)bank);
    int pick = u->pick; u->pick = -1;
    if (!u->visual || !u->scr.loaded) return pick;
    gv_screen_update(&u->scr, ms);
    if (u->want != SU_ENGAGE && u->want != SU_CLOSED) load_bar(u);
    if (u->bar.loaded) {
        gv_screen_update(&u->bar, ms);
        gv_set_hidden(&u->bar, hb_icon[1], u->shown == SU_DYNO);
        gv_set_hidden(&u->bar, hb_text[1], u->shown == SU_DYNO);
        if (u->shown == SU_DYNO) gv_set_hidden(&u->bar, hb_glow[1], 1);
        gv_set_text(&u->bar, HB_CASH, u->cash[0] == '$' ? u->cash + 1 : u->cash);   /* the bar shows the bare amount */
    }
    /* Quit Game: the confirmation runs over the shop, which it dims; OK ends the game */
    gd_update(&u->quit, seconds);
    if (u->quit.open) {
        if (!u->quit_loaded && !u->quit_failed) {
            if (u->assets_open && u->compatible && gv_dialog_open(&u->quit_v, &u->assets, &u->quit)) u->quit_loaded = 1;
            else { u->quit_failed = 1; fprintf(stderr, "shop: quit dialog unavailable: %s\n", u->quit_v.scr.status); }
        }
        if (u->quit_loaded) gv_dialog_sync(&u->quit_v, &u->quit, ms);
        if (!u->quit_dimmed && u->scr.loaded) { gv_screen_dim(&u->scr, 1); u->quit_dimmed = 1; }
    } else if (u->quit_loaded || u->quit_dimmed) drop_quit(u);
    GdResult qr = gd_poll(&u->quit);
    if (qr == GD_RES_FIRST && u->quit.spec.kind == GD_QUIT) u->quit_chosen = 1;
    if (u->shown == SU_ENGAGE && u->mail) {
        if (!u->mail_read && u->mail_lit != u->mail_at) mail_lines(u);
        if (u->mail_read && u->mail_shown != u->mail_top) mail_page(u);
        ug_scene_relayout(&u->scr.scene);
        return pick;
    }
    if (u->shown == SU_ENGAGE && u->cover) { ug_scene_relayout(&u->scr.scene); return pick; }
    if (u->shown == SU_ENGAGE) {
        int l = ug_scene_find_name(&u->scr.scene, race_map_button(u->race && u->race_map, 0)), r = ug_scene_find_name(&u->scr.scene, race_map_button(u->race && u->race_map, 1));
        int want = u->engage_focus ? r : l;
        if (want >= 0 && u->scr.scene.focus != want) ug_scene_set_focus(&u->scr.scene, want);
        int ll = ug_scene_find_name(&u->scr.scene, N_ENG_LBL_L), lr = ug_scene_find_name(&u->scr.scene, N_ENG_LBL_R);
        if (ll >= 0) ug_scene_app_set_alpha(&u->scr.scene, ll, u->engage_focus ? 110.0f : 255.0f);
        if (lr >= 0) ug_scene_app_set_alpha(&u->scr.scene, lr, u->engage_focus ? 255.0f : 110.0f);
        ug_scene_relayout(&u->scr.scene);
        shop_ui_offer_touch_check(u);
        return pick;
    }
    if (u->shown == SU_ITEMS && swatches(u)) {
        const ShopCategory *c = &u->menu->cat[u->cat];
        const ShopItem *it = &u->menu->item[c->first + u->lot];
        if (fitted && fitted(it)) snprintf(u->price, sizeof u->price, "Installed");
        else if (owned && owned(it)) snprintf(u->price, sizeof u->price, "%s", gv_text(&u->assets, K_PURCHASED, "Purchased"));
        else if (it->locked) snprintf(u->price, sizeof u->price, "%s", gv_text(&u->assets, K_LOCKED, "LOCKED"));
        else price_text(u, u->price, sizeof u->price, it->price);
        snprintf(u->swatch_name_text, sizeof u->swatch_name_text, "%s", u->notice[0] ? u->notice : it->label);
        gv_set_text(&u->scr, N_PAINT_NAME, u->swatch_name_text);
        snprintf(u->total_text, sizeof u->total_text, "%s", price_text(u, u->price_only, sizeof u->price_only, it->price) + (u->price_only[0] == '$'));
        int sw = ug_scene_find_name(&u->scr.scene, swatch_name(u->lot + 1));
        if (sw >= 0 && u->lot_hl != u->lot) {               /* the swatches' own Highlight / UnHighlight */
            if (u->lot_hl >= 0) { int old = ug_scene_find_name(&u->scr.scene, swatch_name(u->lot_hl + 1)); if (old >= 0) ug_scene_start_script(&u->scr.scene, old, S_UNHIGHLIGHT); }
            ug_scene_start_script(&u->scr.scene, sw, S_HIGHLIGHT);
            u->lot_hl = u->lot;
        }
        int hl = ug_scene_find_name(&u->scr.scene, N_PAINT_HL);
        if (hl >= 0 && sw >= 0) ug_scene_app_set_world_pos(&u->scr.scene, hl, u->scr.scene.nodes[sw].we, u->scr.scene.nodes[sw].wf);
        GvEntry e[1] = { { item_texture(u, NULL, c), c->title } };
        gv_carousel_apply(&u->cv, &u->car, e, 1, gv_text(&u->assets, k_shop_name[u->menu->kind], shop_kinds[u->menu->kind].label), u->move_serial, u->move_dir);
        return pick;
    }
    if (u->shown == SU_ITEMS && car_lot(u)) {
        const ShopCategory *c = &u->menu->cat[u->cat];
        const ShopItem *it = &u->menu->item[c->first + u->lot];
        const char *state = fitted && fitted(it) ? "Current car" : owned && owned(it) ? gv_text(&u->assets, K_PURCHASED, "Purchased") : NULL;
        if (u->notice[0]) snprintf(u->price, sizeof u->price, "%s", u->notice);
        else if (state) snprintf(u->price, sizeof u->price, "%s - %s", it->label, state);
        else if (u->menu->first_car) snprintf(u->price, sizeof u->price, "%s", it->label);   /* the first car costs nothing */
        else snprintf(u->price, sizeof u->price, "%s - $%d", it->label, it->price);
        /* ACCELERATION, TOP SPEED, HANDLING: fill and tab of each bar from the car's drivetrain record */
        if (u->lot_stats >= 0) u->scr.scene.nodes[u->lot_stats].app_hidden = !it->has_stat;
        if (it->has_stat) gv_stat_bars(&u->scr, u->lot_base, it->stat);
        int logo = ug_scene_find_name(&u->scr.scene, N_LOT_LOGO);
        if (logo >= 0) u->scr.scene.nodes[logo].tex_override = item_texture(u, it, c);
        int la = ug_scene_find_name(&u->scr.scene, 0x42AA46BCu), ra = ug_scene_find_name(&u->scr.scene, 0x42AA46BDu);
        if (la >= 0) u->scr.scene.nodes[la].app_hidden = u->lot == 0;
        if (ra >= 0) u->scr.scene.nodes[ra].app_hidden = u->lot >= u->total - 1;
        gv_set_text(&u->scr, H_HEADER_NAME, c->title);
        ug_scene_relayout(&u->scr.scene);
        int line = ug_scene_find_name(&u->scr.scene, N_LOT_TEXT);   /* its Show script stops at a faint alpha */
        if (line >= 0) { float white[4] = { 255, 255, 255, 255 }; ug_scene_app_write(&u->scr.scene, line, UG_P_COLOR, 4, white); }
        return pick;
    }
    if (u->shown == SU_DYNO) return pick;
    if (u->shown == SU_ITEMS && sponsors(u)) {   /* 1 the terms, 2 the bonuses, 3 the races asked for */
        const ShopItem *it = &u->menu->item[u->menu->cat[u->cat].first + focused(u)];
        static const uint32_t line[10] = { 0xFCC58DDAu, 0xFCC58DDBu, 0xFCC58DDCu, 0xFCC58DDDu, 0xFCC58DDEu, 0xFCC58DDFu, 0xFCC58DE0u, 0xFCC58DE1u, 0xFCC58DE2u, 0x9577494Au };
        static const uint32_t sum[3] = { 0xF25B6BBAu, 0x7D8E1791u, 0x195D8D22u };   /* signing bonus, each URL win, race purse */
        /* the terms, broken into the package's own ten lines; Up and Down move through them */
        int nl = break_lines(gv_text(&u->assets, it->part_name[0], ""), 33, u->sponsor_line[0], sizeof u->sponsor_line[0], 40);
        if (u->sponsor_top > nl - 10) u->sponsor_top = nl > 10 ? nl - 10 : 0;
        for (int k = 0; k < 10; k++) {
            int l = u->sponsor_top + k;
            gv_set_hidden(&u->scr, line[k], l >= nl || !u->sponsor_line[l][0]);
            if (l < nl) gv_set_text(&u->scr, line[k], u->sponsor_line[l]);
        }
        gv_set_hidden(&u->scr, 0x3760818Du, u->sponsor_top == 0); gv_set_hidden(&u->scr, 0x3760818Eu, u->sponsor_top + 10 >= nl);
        const char *races = gv_text(&u->assets, it->part_name[1], ""); while (*races == '^') races++;
        snprintf(u->sponsor_text[1], sizeof u->sponsor_text[1], "%s", races);
        gv_set_text(&u->scr, 0xF13CEF3Fu, u->sponsor_text[1]);
        for (int k = 0; k < 3; k++) { snprintf(u->sponsor_sum[k], sizeof u->sponsor_sum[k], "$%d", it->part_price[k]); gv_set_text(&u->scr, sum[k], u->sponsor_sum[k]); }
        gv_set_text(&u->scr, N_SPONSOR_NAME, it->label);
        gv_set_text(&u->scr, H_HEADER_NAME, u->menu->cat[u->cat].title);
        int logo = ug_scene_find_name(&u->scr.scene, sponsor_option[0]), box = ug_scene_find_name(&u->scr.scene, N_SPONSOR_BOX);
        if (logo >= 0 && box >= 0) {
            u->scr.scene.nodes[logo].tex_override = item_texture(u, it, NULL);
            ug_scene_app_set_world_pos(&u->scr.scene, logo, u->scr.scene.nodes[box].we, u->scr.scene.nodes[box].wf);
        }
        int la = ug_scene_find_name(&u->scr.scene, 0x444969FDu), ra = ug_scene_find_name(&u->scr.scene, 0x444969FEu);
        if (la >= 0) u->scr.scene.nodes[la].app_hidden = u->lot == 0;
        if (ra >= 0) u->scr.scene.nodes[ra].app_hidden = u->lot >= u->total - 1;
        ug_scene_relayout(&u->scr.scene);
        return pick;
    }
    gc_update(&u->car, seconds);
    GvEntry e[GC_MAX];
    int n = u->total - u->off < GC_MAX ? u->total - u->off : GC_MAX;
    const char *header = shop_kinds[u->menu->kind].label;
    if (k_shop_name[u->menu->kind]) header = gv_text(&u->assets, k_shop_name[u->menu->kind], header);
    if (u->shown == SU_CATEGORY) {
        for (int i = 0; i < n; i++) {
            const ShopCategory *c = &u->menu->cat[u->off + i];
            e[i].tex = item_texture(u, NULL, c);
            e[i].label = c->title;
        }
        u->price[0] = 0; u->total_text[0] = 0;
    } else {
        const ShopCategory *c = &u->menu->cat[u->cat];
        for (int i = 0; i < n; i++) {
            const ShopItem *it = &u->menu->item[c->first + u->off + i];
            e[i].tex = item_texture(u, it, c);
            e[i].label = it->label;
            if (specialty_screen(u)) {   /* UI_CustomNeonMain / UI_ICEMAIN have no PRICE object */
                const char *state = fitted && fitted(it) ? "Installed" : owned && owned(it) ? gv_text(&u->assets, K_PURCHASED, "Purchased")
                                  : it->locked ? gv_text(&u->assets, K_LOCKED, "LOCKED") : NULL;
                if (u->notice[0] && u->off + i == focused(u)) snprintf(u->caption[i], sizeof u->caption[i], "%s", u->notice);
                else if (state) snprintf(u->caption[i], sizeof u->caption[i], "%s - %s", it->label, state);
                else if (u->menu->free) snprintf(u->caption[i], sizeof u->caption[i], "%s", it->label);
                else snprintf(u->caption[i], sizeof u->caption[i], "%s - $%d", it->label, it->price);
                e[i].label = u->caption[i];
            }
        }
        snprintf(u->header, sizeof u->header, "%s", c->title);
        header = u->header;
        const ShopItem *it = &u->menu->item[c->first + focused(u)];
        if (fitted && fitted(it)) snprintf(u->price, sizeof u->price, "Installed");
        else if (owned && owned(it)) snprintf(u->price, sizeof u->price, "%s", gv_text(&u->assets, K_PURCHASED, "Purchased"));
        else if (it->locked) snprintf(u->price, sizeof u->price, "%s", gv_text(&u->assets, K_LOCKED, "LOCKED"));
        else price_text(u, u->price, sizeof u->price, it->price);
        snprintf(u->total_text, sizeof u->total_text, "%s", price_text(u, u->price_only, sizeof u->price_only, it->price) + (u->price_only[0] == '$'));
        gv_set_text(&u->scr, N_PART_NAME, u->notice[0] ? u->notice : it->label);
    }
    gv_carousel_apply(&u->cv, &u->car, e, n, header, u->move_serial, u->move_dir);
    if ((u->shown == SU_ITEMS && u->cat >= 0 && u->cat < u->menu->ncat) || u->shown == SU_CATEGORY) {
        /* the lock over a locked choice's own icon; on a category screen, over a category none of whose
           items for sale is open yet (only packages that carry the lock object show it) */
        int locked = 0;
        if (u->shown == SU_ITEMS) {
            int f = focused(u); const ShopCategory *lc = &u->menu->cat[u->cat];
            locked = f >= 0 && f < lc->count && u->menu->item[lc->first + f].locked && !(owned && owned(&u->menu->item[lc->first + f]));
        } else {
            int f = u->off + u->car.cur;
            if (f >= 0 && f < u->menu->ncat) {
                const ShopCategory *lc = &u->menu->cat[f]; int sale = 0, shut = 0;
                for (int k = 0; k < lc->count; k++) {
                    const ShopItem *x = &u->menu->item[lc->first + k];
                    if (!x->key[0] || x->price <= 0 || (owned && owned(x))) continue;
                    sale++; shut += x->locked;
                }
                locked = sale > 0 && shut == sale;
            }
        }
        if (locked != u->lock_shown) {   /* the object's own Show / Hide scripts */
            for (int i = 0; i < u->scr.scene.n; i++)
                if (u->scr.scene.nodes[i].obj->name_hash == N_LOCK_ICON) ug_scene_start_script(&u->scr.scene, i, locked ? 0x001CA7C0u : 0x0016A259u);
            u->lock_shown = locked;
        }
    }
    if (u->shown == SU_ITEMS && perf_packages(u)) {   /* contents line, total and the car's stat bars */
        const ShopCategory *c = &u->menu->cat[u->cat];
        const ShopItem *it = &u->menu->item[c->first + focused(u)];
        snprintf(u->swatch_name_text, sizeof u->swatch_name_text, "%s %s", c->title, it->label);
        /* Package Contents: the retail parts of this level, each with its price, and the total */
        static const uint32_t line[4] = { 0xFB717AA7u, 0xFB717AA8u, 0xFB717AA9u, 0xFB717AAAu };
        static const uint32_t cost[4] = { 0x2AF31879u, 0x2AF3187Au, 0x2AF3187Bu, 0x2AF3187Cu };
        if (it->nparts > 0) {
            for (int k = 0; k < 4; k++) {
                int on = k < it->nparts;
                gv_set_hidden(&u->scr, line[k], !on); gv_set_hidden(&u->scr, cost[k], !on);
                if (!on) continue;
                snprintf(u->pc_name[k], sizeof u->pc_name[k], "%s", gv_text(&u->assets, it->part_name[k], "Performance Part"));
                price_text(u, u->pc_price[k], sizeof u->pc_price[k], it->part_price[k]);
                gv_set_text(&u->scr, line[k], u->pc_name[k]); gv_set_text(&u->scr, cost[k], u->pc_price[k]);
            }
        } else {   /* stock: no parts */
            for (int k = 1; k < 4; k++) { gv_set_hidden(&u->scr, line[k], 1); gv_set_hidden(&u->scr, cost[k], 1); }
            gv_set_hidden(&u->scr, line[0], 0); gv_set_hidden(&u->scr, cost[0], 0);
            gv_set_text(&u->scr, line[0], u->swatch_name_text); gv_set_text(&u->scr, cost[0], u->price);
        }   /* the discount line (0x06E0C9A8, 0xBE8693E1) stays hidden: no package discount is applied */
        static const uint32_t fill[3] = { 0x30CF3780u, 0x164274CBu, 0x4FF66E8Du }, tabs[3] = { 0xDB1CE262u, 0xD14C1FCDu, 0x1B13DA4Fu };
        for (int k = 0; it->has_stat && k < 3; k++) {
            int f = ug_scene_find_name(&u->scr.scene, fill[k]), tb = ug_scene_find_name(&u->scr.scene, tabs[k]);
            if (f < 0) continue;
            UgNode *fn = &u->scr.scene.nodes[f];
            if (!u->lot_base[k][2]) {
                u->lot_base[k][0] = fn->we - fn->obj->size[0] * .5f; u->lot_base[k][1] = fn->wf; u->lot_base[k][2] = 1; }
            float w = fmaxf(4.0f, 180.0f * it->stat[k]);
            ug_scene_app_set_size(&u->scr.scene, f, w, fn->obj->size[1]);
            ug_scene_app_set_world_pos(&u->scr.scene, f, u->lot_base[k][0] + w * .5f, u->lot_base[k][1]);
            if (tb >= 0) ug_scene_app_set_world_pos(&u->scr.scene, tb, u->lot_base[k][0] + w, u->scr.scene.nodes[tb].wf);
        }
        int bars = ug_scene_find_guid(&u->scr.scene, 0x000E1240u);
        if (bars >= 0) u->scr.scene.nodes[bars].app_hidden = !it->has_stat;
        ug_scene_relayout(&u->scr.scene);
    }
    if (u->shown == SU_ITEMS && !perf_packages(u)) {   /* the browsers' vertical column: one dot per item, the chosen one in its backing */
        int box = ug_scene_find_name(&u->scr.scene, 0xD82B4A08u);   /* U2_mini_icon_backing at the column's centre */
        int up = ug_scene_find_name(&u->scr.scene, 0x640F0F22u), dn = ug_scene_find_name(&u->scr.scene, 0x640F0F23u);
        int count = u->menu->cat[u->cat].count, f = focused(u);
        if (box >= 0 && up >= 0 && dn >= 0) {
            float cx = u->scr.scene.nodes[box].we, cy = u->scr.scene.nodes[box].wf;
            float top = u->scr.scene.nodes[up].wf + 16.0f, bottom = u->scr.scene.nodes[dn].wf - 16.0f;
            int dot = 0;
            for (int i = 0; i < u->scr.scene.n; i++) {
                if (!u->scr.scene.nodes[i].obj || u->scr.scene.nodes[i].obj->name_hash != 0x0937E8F1u) continue;   /* the dot pool */
                int item = f + (dot % 2 ? (dot + 1) / 2 : -(dot / 2));   /* 0, -1, +1, -2, +2 ... around the chosen item */
                float y = cy + (float)(item - f) * 18.0f;
                int show = dot > 0 && item >= 0 && item < count && y >= top && y <= bottom;
                u->scr.scene.nodes[i].app_hidden = !show;
                if (show) ug_scene_app_set_world_pos(&u->scr.scene, i, cx, y);
                dot++;
            }
            u->scr.scene.nodes[up].app_hidden = f <= 0;
            u->scr.scene.nodes[dn].app_hidden = f >= count - 1;
            ug_scene_relayout(&u->scr.scene);
        }
    }
    return pick;
}

void shop_ui_draw(ShopUi *u, int width, int height) {
    if (!shop_ui_is_open(u) || !u->gl || !u->visual || !u->scr.loaded || width <= 0 || height <= 0) return;
    const UgFace *face = ug_text_face();
    const UgSkin *old = ug_kit_skin();
    UgSkin saved;
    if (old) saved = *old;
    ug_text_set_face(ug_assets_main_face(&u->assets));
    ug_kit_set_skin(&u->skin);
    ug_cv_clear(&u->canvas);
    /* the bar first, under the screen; a bar that cannot draw is dropped, the screen stays */
    /* ... except over a screen that fills the bottom strip itself (the car lot's price line and stat
       bars, the paint category's Total Cost) */
    int strip = u->scr.loaded && uses_bottom_strip(u);
    if (shop_bar_visible(u->bar.loaded, shop_ui_inside(u), strip) && !gv_screen_draw(&u->bar, &u->ui, &u->canvas)) {
        fprintf(stderr, "shop: help bar: %s\n", u->bar.status);
        drop_bar(u);
        ug_cv_clear(&u->canvas);
    }
    int drew = gv_screen_draw(&u->scr, &u->ui, &u->canvas);
    if (!drew && u->race_map && u->shown == SU_ENGAGE) {
        int focus = u->engage_focus;
        u->race_map = 0;
        load_screen(u, SU_ENGAGE, 0);
        u->engage_focus = focus;
        ug_cv_clear(&u->canvas);
        drew = u->visual && gv_screen_draw(&u->scr, &u->ui, &u->canvas);
    }
    if (drew && u->shown == SU_DYNO) {
        ug_cv_push(&u->canvas);
        if (u->quit.open) ug_cv_mul_alpha(&u->canvas, .3f);
        fe_dyno_chart_draw(&u->dyno, u->dyno_car, u->dyno_level, &u->canvas);
        ug_cv_pop(&u->canvas);
    }
    if (drew && u->quit_loaded && u->quit.open && !gv_screen_draw(&u->quit_v.scr, &u->ui, &u->canvas)) {
        fprintf(stderr, "shop: quit dialog: %s\n", u->quit_v.scr.status);
        drop_quit(u); u->quit_failed = 1;
    }
    if (!drew) {
        snprintf(u->status, sizeof u->status, "%s", u->scr.status);
        fprintf(stderr, "shop: %s\n", u->status);
        u->visual = 0;
    } else if (ug_cv_visual_status(&u->canvas) == UG_VIS_OK) ug_gl_render_overlay(u->gl, &u->canvas, width, height);
    ug_text_set_face(face);
    ug_kit_set_skin(old ? &saved : NULL);
}
