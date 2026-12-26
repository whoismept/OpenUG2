#ifndef MUSIC_MODE_H
#define MUSIC_MODE_H
/* Host policy: menus use the front list; pause/loading retain the stream. */
typedef enum { MUSIC_FRONT, MUSIC_WORLD } MusicMode;
static inline MusicMode music_mode_for(int menu_open) { return menu_open ? MUSIC_FRONT : MUSIC_WORLD; }
#endif
