/* Headless tests of the real save result state, resource and file writers. */
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include "career.h"
#include "garage.h"
#include "../src/save_notice.c"

static void acknowledge(void) {
    SDL_Event e = {0}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
    save_notice_event(&e, NULL); save_notice_update(0.2f);
    assert(!save_notice_active());
}
int main(int argc, char **argv) {
    assert(argc == 3);
    assert(load_locale(argv[1], "OPENUG2"));
    assert(notice.success[0] && notice.failure[0] && notice.proceed[0]);
    assert(strstr(notice.failure, "OPENUG2") && !strstr(notice.failure, "%1"));
    save_notice_report(1, 1); assert(!save_notice_active());
    save_notice_report(1, 0); assert(save_notice_active());
    assert(notice.dialog.spec.message == notice.success);
    save_notice_report(0, 1); assert(notice.dialog.spec.message == notice.failure);
    save_notice_report(1, 0); assert(notice.dialog.spec.message == notice.failure);
    { SDL_Event e = {0}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
      save_notice_event(&e, NULL); assert(notice.dialog.closing);
      save_notice_report(0, 1); assert(!notice.dialog.closing); }
    acknowledge();
    save_notice_report(0, 1); assert(save_notice_active()); acknowledge();

    char status[256]; UgAssets a; memset(&a, 0, sizeof a); a.main_face = -1;
    assert(ug_assets_open_ingame(&a, argv[1], NULL, status, sizeof status));
    save_notice_report(1, 0);
    GvDialog view; assert(gv_dialog_open(&view, &a, &notice.dialog));
    gv_dialog_sync(&view, &notice.dialog, 0);
    assert(view.bound && view.scr.loaded);
    assert(!strcmp(view.scr.scene.nodes[view.msg].text_override, notice.success));
    assert(!strcmp(view.scr.scene.nodes[view.lbl3].text_override, notice.proceed));
    UgCanvas canvas; UgCtx ui; UgSkin skin;
    ug_cv_init(&canvas); ug_ctx_init(&ui); assert(ug_skin_resolve(&skin, &a));
    assert(ug_assets_main_face(&a)); ug_text_set_face(ug_assets_main_face(&a)); ug_kit_set_skin(&skin);
    assert(gv_screen_draw(&view.scr, &ui, &canvas));
    assert(ug_cv_visual_status(&canvas) == UG_VIS_OK && canvas.n > 0);
    ug_cv_free(&canvas); ug_text_set_face(NULL); ug_kit_set_skin(NULL);
    gv_dialog_close(&view); ug_assets_close(&a); acknowledge();

    char dir[512], path[512];
    assert(snprintf(dir, sizeof dir, "%s/save-notice-test", argv[2]) < (int)sizeof dir);
    assert(!mkdir(dir, 0700) || access(dir, F_OK) == 0);
    assert(snprintf(path, sizeof path, "%s/career.sav", dir) < (int)sizeof path);
    Career career; career_new(&career);
    int ok = career_save(&career, path); save_notice_report(ok, 1); assert(ok && !save_notice_active());
    assert(chmod(dir, 0500) == 0);
    ok = career_save(&career, path); save_notice_report(ok, 1); assert(!ok && save_notice_active()); acknowledge();
    assert(chmod(dir, 0700) == 0);
    struct rlimit old, limit; assert(!getrlimit(RLIMIT_FSIZE, &old)); limit = old; limit.rlim_cur = 16;
    assert(signal(SIGXFSZ, SIG_IGN) != SIG_ERR); assert(!setrlimit(RLIMIT_FSIZE, &limit));
    Garage garage; garage_new(&garage);
    ok = garage_save(&garage, path); save_notice_report(ok, 1); assert(!ok && save_notice_active());
    assert(!setrlimit(RLIMIT_FSIZE, &old)); acknowledge();
    unlink(path); rmdir(dir);
    puts("save notice: success, read-only directory, write limit and authored dialog passed");
    return 0;
}
