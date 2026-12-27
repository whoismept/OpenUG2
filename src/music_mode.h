#ifndef MUSIC_MODE_H
#define MUSIC_MODE_H
/* Host policy: menus use the front list; pause/loading retain the stream. */
typedef enum { MUSIC_FRONT, MUSIC_WORLD } MusicMode;
static inline MusicMode music_mode_for(int menu_open) { return menu_open ? MUSIC_FRONT : MUSIC_WORLD; }
/* Pause holds music except on Trax; loading always holds it. The notice uses the same clock. */
static inline int music_held(int paused, int trax_open, int loading) {
    return (paused && !trax_open) || loading;
}
#endif
