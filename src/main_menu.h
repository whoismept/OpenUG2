/* main_menu.h -- the front end: the retail authored packages evaluated through ugui, as the shops
 * (shop_ui.c) and the pause menu do, never a native substitute.
 *
 * Flow, as the packages are named and wired in the original:
 *   UG_LS_Splash.fng       the title picture, "Press Enter Key"                      Enter -> main menu
 *   UI_Main.fng            Main Menu carousel (MAIN_ICON_*): Career, Quick Race, Online, Online LAN,
 *                          Customize, Profile Manager, Options                       Career -> career
 *   UI_StartCareer.fng     Career carousel: Resume Career (with a saved career), Start New Career,
 *                          Load Career (profile chooser)
 *   UI_OptionsMain.fng     Options: the option screens are the pause menu's (pause_menu.h), opened by the
 *                          host on MM_OPEN_OPTIONS; here MM_OPTIONS only keeps the PC button bar under
 *                          them, until main_menu_options_done
 *   UI_QRModeSelect.fng    Quick Race: the race mode (MODE_ICON_*), then
 *   UI_QRModeOptions.fng   opponents, difficulty and catch up, then
 *   UI_QRTrackSelect.fng   its tracks, each with its own map (TRACKS/TRACKMAP<id>.BIN), type and length, then
 *   UI_QRTrackOptions.fng  the laps of a circuit and the traffic level, where the track has either, then
 *   UI_QRCarSelect.fng     the car, with its logo and stat bars; Accept starts the race
 *   Customize              the car in UI_QRCarSelect.fng ("Customize Car Select"), then the shop to put it in on
 *                          UI_ChooseCustomizeCategory.fng (SHOP_ICON_*); the host opens that shop's screens on
 *                          MM_CUSTOMIZE and comes back to MM_CUST_SHOP
 * Escape goes back one screen; on the main menu it asks the quit confirmation. Starting a new career
 * over a saved one asks "Overwrite Existing Save Game?" first (GenericDialog_SMALL, Yes / No). The PC
 * button bar (UI_PC_Help_Bar) sits under the menu screens: Back, Continue, Quit Game.
 *
 * Profile Manager uses UI_ProfileManager and UI_VirtualKeyboard for Create, Load and
 * confirmed Delete. Player retains legacy save paths; active profiles and Player cannot
 * be deleted. Load Career shares the profile chooser.
 * Entries the engine has no mode for yet stay in the carousel at the authored disabled alpha and
 * cannot be chosen. If a package, its art or its font is missing nothing is drawn and input keeps
 * working. */
#ifndef OPENUG2_MAIN_MENU_H
#define OPENUG2_MAIN_MENU_H
#include "fe_profile.h"
#define MM_HAS_PROFILES 1

/* A track is listed under its mode if it has a name; the few without one are test tracks. */
static inline int mm_track_eligible(int kind, int mode, const char *name) {
    return kind == mode && name && name[0];
}

typedef struct MainMenu MainMenu;
enum { MM_LEFT, MM_RIGHT, MM_UP, MM_DOWN, MM_ACCEPT, MM_BACK, MM_DELETE, MM_TEXT_ACCEPT };
typedef enum { MM_SPLASH, MM_MAIN, MM_CAREER, MM_OPTIONS, MM_QR_MODE, MM_QR_TRACK, MM_QR_CAR,
               MM_QR_MODE_OPT, MM_QR_TRACK_OPT, MM_CUST_CAR, MM_CUST_SHOP, MM_PROFILE, MM_PROFILE_PICK, MM_PROFILE_NAME } MmScreen;
typedef enum { MM_NONE = 0, MM_RESUME_CAREER, MM_NEW_CAREER, MM_QUIT, MM_OPEN_OPTIONS, MM_OPTIONS_BACK, MM_QUICK_RACE, MM_CUSTOMIZE, MM_DELETE_CAR,
               MM_PROFILE_LOAD, MM_PROFILE_CREATE, MM_PROFILE_DELETE, MM_FREE_RUN } MmAction;

/* What Quick Race offers, lent by the host. kind is race.h's N2_RACE_*. */
typedef struct {
    int id, kind, metres;
    int circuit, traffic;   /* driven in laps; its races have traffic */
    int reverse;            /* can be driven backward */
    char best[2][16];       /* the player's best lap forward and backward, empty when there is none */
} MmTrack;
typedef struct {
    char name[32];
    float stat[3]; int has_stat;   /* acceleration, top speed, handling, 0..1 */
    int career, custom;            /* the career owns it; it has a setup from Customize */
} MmCar;
/* The filters of the car screens, turned with Up and Down. Quick Race has all three; Customize the first two,
 * where Stock Cars are those not customized yet. A filter without cars is passed over. */
enum { MM_CARS_STOCK, MM_CARS_MINE, MM_CARS_CAREER, MM_CAR_FILTERS };

/* Quick Race's settings, each an index into the texts its row shows. */
#define MM_MAX_LAPS 10
#define MM_HAS_FREE_RUN 1
typedef struct {
    int opponents[2];       /* count - 1, of up to 3; [1] of up to 5 in the Underground Racing League */
    int difficulty;         /* easy, medium, hard */
    int catch_up;           /* off, on */
    int local_players;      /* Street X: 0 one player, 1 two players; session only */
    int laps;               /* count - 1, of up to MM_MAX_LAPS */
    int traffic;            /* none, low, medium, high */
    int reverse;            /* forward, reverse; only where the track has it */
    int lap_knockout;       /* Circuit only: off, on; distance follows the field */
} MmRace;

MainMenu *main_menu_create(const char *dataroot);   /* needs a current GL context */
void main_menu_destroy(MainMenu *m);
void main_menu_set_profiles(MainMenu *m, FeProfile *profiles);
const char *main_menu_profile_name(const MainMenu *m);
void main_menu_profile_result(MainMenu *m, int ok, int saved);
void main_menu_text(MainMenu *m, const char *text);
void main_menu_erase(MainMenu *m);
int  main_menu_available(const MainMenu *m);        /* its packages, art and font loaded */
/* Opens on `first`. `saved_career`: a career is saved, so the career screen offers Resume Career and
 * a new career asks before it overwrites the save. */
void main_menu_open(MainMenu *m, MmScreen first, int saved_career);
/* The tracks and cars of Quick Race (borrowed); races need both. `car` is the car the
 * car screen opens on. Call before main_menu_open. */
void main_menu_set_quick_race(MainMenu *m, const MmTrack *tracks, int ntracks, const MmCar *cars, int ncars, int car);
void main_menu_set_race(MainMenu *m, MmRace *race);   /* lent by the host, edited in place; without it the option screens are left out */
int  main_menu_car(const MainMenu *m);              /* the car screens and Customize: the car shown, else -1 */
int  main_menu_quick_car(const MainMenu *m);         /* selected Quick Race car, including outside its screen */
int  main_menu_quick_car_filter(const MainMenu *m);  /* selected Quick Race filter */
int  main_menu_car_filter(const MainMenu *m);       /* MM_CARS_*: how the chosen car is to stand */
void main_menu_cars_changed(MainMenu *m);           /* the host changed career or custom while the menu is open */
int  main_menu_shop(const MainMenu *m);             /* Customize: the shop (shop.h's kind) chosen or in focus, else -1 */
int  main_menu_track(const MainMenu *m);            /* the chosen track's id, 0 before one was chosen */
int  main_menu_is_open(const MainMenu *m);
int  main_menu_screen(const MainMenu *m);           /* the screen shown, -1 when closed */
void main_menu_close(MainMenu *m);
/* Free Run holds the menu open and ignores input until the host acknowledges it. */
void main_menu_free_run_result(MainMenu *m, int success);
void main_menu_key(MainMenu *m, int key);
/* Pointer in top-left virtual units (640 x 480): hover lights a PC bar button; a click presses
 * a button or navigates the carousel. Returns 1 when the menu used the click (under the option
 * screens the rest is theirs). */
int  main_menu_pointer(MainMenu *m, float x, float y, int click);
int  main_menu_dialog_open(const MainMenu *m);      /* a confirmation is up and owns the input */
void main_menu_options_done(MainMenu *m);           /* the option screens have closed: the main menu again */
/* Advances the screens; option, customized-car deletion, profile and Free Run host requests keep the menu open. */
MmAction main_menu_update(MainMenu *m, float seconds);
void main_menu_draw(MainMenu *m, int width, int height);
const char *main_menu_status(const MainMenu *m);

#endif
