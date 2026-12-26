/* Exercise the actual shop and camera save callers without starting the game. */
#define main openug2_game_main
#include "../src/main.c"
#undef main
#include <assert.h>
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>

static void dismiss_notice(void) {
    SDL_Event e = {0}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
    save_notice_event(&e, NULL); save_notice_update(.2f); assert(!save_notice_active());
}
int main(int argc, char **argv) {
    assert(argc == 2);
    char dir[512]; assert(snprintf(dir, sizeof dir, "%s/save-host-test", argv[1]) < (int)sizeof dir);
    assert(!mkdir(dir, 0700) || access(dir, F_OK) == 0);
    assert(snprintf(g_garage_file, sizeof g_garage_file, "%s/garage.sav", dir) < (int)sizeof g_garage_file);
    garage_new(&g_garage); g_garage_on = 1; snprintf(g_dbg.car_name, sizeof g_dbg.car_name, "TESTCAR");
    ShopItem item = {0}; item.action = SHOP_DO_PAINT; item.a = 1;
    shop_remember(&item); assert(!save_notice_active());
    g_customizing = 1; g_custom_on = 0; g_custom_file[0] = 0; garage_new(&g_custom);
    shop_remember(&item); assert(!save_notice_active());
    assert(snprintf(g_custom_file, sizeof g_custom_file, "%s/custom.sav", dir) < (int)sizeof g_custom_file);
    shop_remember(&item); assert(save_notice_active()); dismiss_notice();
    g_customizing = 0;
    assert(!chmod(dir, 0500)); shop_remember(&item); assert(save_notice_active()); dismiss_notice();
    assert(!chmod(dir, 0700));
    struct rlimit old, limit; assert(!getrlimit(RLIMIT_FSIZE, &old)); limit = old; limit.rlim_cur = 16;
    assert(signal(SIGXFSZ, SIG_IGN) != SIG_ERR); assert(!setrlimit(RLIMIT_FSIZE, &limit));
    shop_remember(&item); assert(save_notice_active()); assert(!setrlimit(RLIMIT_FSIZE, &old)); dismiss_notice();
    GameCam cam = {0}; gamecam_save(&cam); assert(!save_notice_active());   /* a camera choice never stops the drive */
    unlink(g_garage_file); rmdir(dir);
    puts("save notice: actual shop and camera callers passed");
    return 0;
}
