/* platform_android.c - Android startup hooks (see src/platform_android.h).
 * C99 + SDL + POSIX only, so it also compiles on Linux for the android-host check; there the app's folders come from
 * OPENUG2_ANDROID_FILES. SDL itself holds the game thread while the app is in the background. */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "../src/platform_android.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define AND_PATH_MAX 1024
#define AND_MAX_ARGS 64

/* A few files every installation has; this is no check of the complete installation. */
static const char *const k_required[] = {
    "TRACKS/STREAML4RA.BUN", "GLOBAL/GLOBALB.BUN", "GLOBAL/InGameCommon.bun", "CARS/HUMMER/GEOMETRY.BIN",
};

/* The app's own folder on shared storage: the player copies the game there, no permission needed. */
static const char *files_dir(void) {
#ifdef __ANDROID__
    const char *shared = SDL_AndroidGetExternalStoragePath();
    return shared ? shared : SDL_AndroidGetInternalStoragePath();
#else
    return getenv("OPENUG2_ANDROID_FILES");
#endif
}
/* Private storage for settings, profiles and the career. */
static const char *home_dir(void) {
#ifdef __ANDROID__
    return SDL_AndroidGetInternalStoragePath();
#else
    return getenv("OPENUG2_ANDROID_FILES");
#endif
}
static int root_valid(const char *root) {
    char path[AND_PATH_MAX];
    struct stat st;
    for (size_t i = 0; i < sizeof k_required / sizeof k_required[0]; i++)
        if (snprintf(path, sizeof path, "%s/%s", root, k_required[i]) >= (int)sizeof path ||
            stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    return 1;
}

int n2_android_startup(int *pargc, char ***pargv) {
    static char *args[AND_MAX_ARGS + 4];
    static char root[AND_PATH_MAX], path_opt[] = "--path";

    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");   /* Back is a key for the game, not the way out */
    const char *files = files_dir(), *home = home_dir();
    if (!files || !home || !files[0] || !home[0]) {
        SDL_Log("OpenUG2: the app's folders are not available: %s", SDL_GetError());
        return 1;
    }
    setenv("HOME", home, 1);
#ifdef __ANDROID__
    char log[AND_PATH_MAX];   /* the game reports on stdout, which goes nowhere on Android */
    if (snprintf(log, sizeof log, "%s/openug2.log", files) < (int)sizeof log && freopen(log, "w", stdout)) {
        setvbuf(stdout, NULL, _IOLBF, 0);
        dup2(fileno(stdout), fileno(stderr));
    }
#endif
    for (;;) {
        if (snprintf(root, sizeof root, "%s/NFSU2", files) >= (int)sizeof root) return 1;
        if (!root_valid(root)) snprintf(root, sizeof root, "%s", files);
        if (root_valid(root)) break;
        char text[AND_PATH_MAX + 512];
        snprintf(text, sizeof text,
                 "OpenUG2 needs the game data from your own PC copy of Need for Speed: Underground 2.\n\n"
                 "Take the PC game's install folder (the one containing TRACKS, CARS and GLOBAL), rename it NFSU2 and "
                 "copy it to this folder on the device:\n%s", files);
        SDL_Log("%s", text);
        const SDL_MessageBoxButtonData button[2] = {
            { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit" }, { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Check again" } };
        const SDL_MessageBoxData box = { SDL_MESSAGEBOX_INFORMATION, NULL, "OpenUG2: game data needed", text, 2, button, NULL };
        int pressed = 0;
        if (SDL_ShowMessageBox(&box, &pressed) < 0 || pressed != 1) return 1;
    }
    int n = 0;
    args[n++] = *pargc > 0 ? (*pargv)[0] : path_opt;
    args[n++] = path_opt;
    args[n++] = root;
    for (int i = 1; i < *pargc && n < AND_MAX_ARGS + 3; i++) args[n++] = (*pargv)[i];
    args[n] = NULL;
    *pargc = n; *pargv = args;
    return 0;
}
