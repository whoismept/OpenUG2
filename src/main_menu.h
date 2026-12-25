/* main_menu.h -- the front end: the retail authored packages evaluated through ugui, as the shops
 * (shop_ui.c) and the pause menu do, never a native substitute.
 *
 * Flow, as the packages are named and wired in the original:
 *   UG_LS_Splash.fng       the title picture, "Press Enter Key"                      Enter -> main menu
 *   UI_Main.fng            Main Menu carousel (MAIN_ICON_*): Career, Quick Race, Online, Online LAN,
 *                          Customize, Profile Manager, Options                       Career -> career
 *   UI_StartCareer.fng     Career carousel: Resume Career (with a saved career), Start New Career,
 *                          Load Career
 *   UI_OptionsMain.fng     Options: the option screens are the pause menu's (pause_menu.h), opened by the
 *                          host on MM_OPEN_OPTIONS; here MM_OPTIONS only keeps the PC button bar under
 *                          them, until main_menu_options_done
 * Escape goes back one screen; on the main menu it asks the quit confirmation. Starting a new career
 * over a saved one asks "Overwrite Existing Save Game?" first (GenericDialog_SMALL, Yes / No). The PC
 * button bar (UI_PC_Help_Bar) sits under the menu screens: Back, Continue, Quit Game.
 *
 * Entries the engine has no mode for yet stay in the carousel at the authored disabled alpha and
 * cannot be chosen. If a package, its art or its font is missing nothing is drawn and input keeps
 * working. */
#ifndef OPENUG2_MAIN_MENU_H
#define OPENUG2_MAIN_MENU_H

typedef struct MainMenu MainMenu;
enum { MM_LEFT, MM_RIGHT, MM_UP, MM_DOWN, MM_ACCEPT, MM_BACK };
typedef enum { MM_SPLASH, MM_MAIN, MM_CAREER, MM_OPTIONS } MmScreen;
typedef enum { MM_NONE = 0, MM_RESUME_CAREER, MM_NEW_CAREER, MM_QUIT, MM_OPEN_OPTIONS, MM_OPTIONS_BACK } MmAction;

MainMenu *main_menu_create(const char *dataroot);   /* needs a current GL context */
void main_menu_destroy(MainMenu *m);
int  main_menu_available(const MainMenu *m);        /* its packages, art and font loaded */
/* Opens on `first`. `saved_career`: a career is saved, so the career screen offers Resume Career and
 * a new career asks before it overwrites the save. */
void main_menu_open(MainMenu *m, MmScreen first, int saved_career);
int  main_menu_is_open(const MainMenu *m);
int  main_menu_screen(const MainMenu *m);           /* the screen shown, -1 when closed */
void main_menu_close(MainMenu *m);
void main_menu_key(MainMenu *m, int key);
/* Pointer in top-left virtual units (640 x 480): hover lights a PC bar button, a click presses it.
 * Returns 1 when the menu used the click (under the option screens the rest is theirs). */
int  main_menu_pointer(MainMenu *m, float x, float y, int click);
int  main_menu_dialog_open(const MainMenu *m);      /* a confirmation is up and owns the input */
void main_menu_options_done(MainMenu *m);           /* the option screens have closed: the main menu again */
/* Advances the screens; returns what the player chose. The menu has closed for every action except the
 * two of the option screens: MM_OPEN_OPTIONS (open them) and MM_OPTIONS_BACK (the bar's Back: one back). */
MmAction main_menu_update(MainMenu *m, float seconds);
void main_menu_draw(MainMenu *m, int width, int height);
const char *main_menu_status(const MainMenu *m);

#endif
