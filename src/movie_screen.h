/* Fullscreen playback; missing or unsupported movies return NULL.
 * Call ms_step/ms_draw on the main thread; ms_close detaches the audio sink. */
#ifndef MOVIE_SCREEN_H
#define MOVIE_SCREEN_H

#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MovieScreen MovieScreen;
/* Services input state before the movie consumes each event. */
typedef void (*MsEventHandler)(void *user, const SDL_Event *event);
void ms_set_event_handler(MsEventHandler handler, void *user);

MovieScreen *ms_open(const char *dataroot, const char *name);
void ms_close(MovieScreen *ms);
/* Owns and closes ms, including NULL. Returns 0 on window close, otherwise 1. */
int ms_play(MovieScreen *ms, SDL_AudioDeviceID device);
const char *ms_name(const MovieScreen *ms);

int ms_audio(MovieScreen *ms, SDL_AudioDeviceID adev);

int ms_step(MovieScreen *ms);

void ms_draw(MovieScreen *ms);

void ms_skip(MovieScreen *ms);

int ms_finished(const MovieScreen *ms);

int ms_pump_event(MovieScreen *ms, const SDL_Event *e);

long ms_frames_shown(const MovieScreen *ms);

#ifdef __cplusplus
}
#endif
#endif
