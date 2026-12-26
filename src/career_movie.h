#ifndef OPENUG2_CAREER_MOVIE_H
#define OPENUG2_CAREER_MOVIE_H
#include "career.h"
#include "shop.h"
#include <SDL.h>

/* Project choice: Scene01 opens a newly selected career. Stage transitions use
 * only the finishing event's movie string; absent names have no substitute. */
#define CAREER_OPENING_MOVIE "Scene01"
const char *career_movie_stage(const ShopCareerEvent *event, int before, int after);
/* Consume before attempting playback. Missing files and skips count as seen.
 * Existing saves and the ownership format stay unchanged. */
int career_movie_take(Career *career, const char *name);
/* Returns 0 only on window close. NULL save_path means a volatile career. */
int career_movie_play(Career *career, const char *root, const char *name,
                      SDL_AudioDeviceID device, const char *save_path);
#endif
