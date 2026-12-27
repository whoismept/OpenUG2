/* platform_android.h - hooks for the Android build (N2_ANDROID). On every other build the macros below compile to
 * nothing. Implementation: android/platform_android.c. */
#ifndef PLATFORM_ANDROID_H
#define PLATFORM_ANDROID_H

#if defined(N2_ANDROID) && !defined(N2_GLES)
#error "N2_ANDROID requires N2_GLES"
#endif

#ifdef N2_ANDROID
#include <SDL.h>   /* also renames main() to SDL_main(), which SDL's activity calls */
int n2_android_startup(int *pargc, char ***pargv);   /* nonzero: exit with failure */
#define N2_ANDROID_STARTUP_OR_FAIL(pa, pv) { if (n2_android_startup((pa), (pv))) return 1; }
#define N2_ANDROID_WINDOW_FLAGS SDL_WINDOW_FULLSCREEN
#else
#define N2_ANDROID_STARTUP_OR_FAIL(pa, pv)
#define N2_ANDROID_WINDOW_FLAGS 0
#endif

#endif
