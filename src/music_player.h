#ifndef MUSIC_PLAYER_H
#define MUSIC_PLAYER_H
#include <stdint.h>
#include "settings.h"
#include "music_mode.h"
typedef struct MusicPlayer MusicPlayer;
/* device_rate must be 8000..192000 Hz. */
MusicPlayer *music_player_create(const char *dataroot, int device_rate);
/* Detach from the audio device before destroying. */
void music_player_destroy(MusicPlayer *p);
void music_player_configure(MusicPlayer *p, const StProfile *profile);
void music_player_mode(MusicPlayer *p, MusicMode mode);
void music_player_pause(MusicPlayer *p, int paused);
void music_player_play(MusicPlayer *p, int song);
/* Main thread only: reads files, decodes and fills the single-producer ring. */
void music_player_pump(MusicPlayer *p);
/* Host frame hook: apply settings, choose the list and preserve paused playback. */
void music_player_update(MusicPlayer *p, const StProfile *profile, int menu_open, int paused);
/* Callback only: bounded mixing, no allocation, file access or blocking locks. */
void music_player_render(MusicPlayer *p, int16_t *out, int frames);
int music_player_song(const MusicPlayer *p);
unsigned music_player_serial(const MusicPlayer *p);
#endif
