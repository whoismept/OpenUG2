#include "career_movie.h"
#include "movie_screen.h"

const char *career_movie_stage(const ShopCareerEvent *event, int before, int after) {
    return event && after > before && event->stage == before && event->win_movie[0]
        ? event->win_movie : "";
}

int career_movie_take(Career *career, const char *name) {
    char key[CAREER_KEY] = "MOVIE/";
    size_t n = name ? strlen(name) : 0;
    if (!career || !n || n >= 24) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)name[i];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '_')) return 0;
        key[6 + i] = (char)toupper(ch);
    }
    key[6 + n] = 0;
    if (career_owns(career, key)) return 0;
    return career_grant(career, key);
}

int career_movie_play(Career *career, const char *root, const char *name,
                      SDL_AudioDeviceID device, const char *save_path) {
    char localized[32];
    MovieScreen *movie;
    if (!career_movie_take(career, name)) return 1;
    if (save_path && !career_save(career, save_path))
        fprintf(stderr, "Career: could not save movie progress\n");
    /* Project choice: English first, then the unlocalized district reel. */
    snprintf(localized, sizeof localized, "%s_en", name);
    movie = ms_open(root, localized);
    if (!movie) movie = ms_open(root, name);
    return ms_play(movie, device);
}
