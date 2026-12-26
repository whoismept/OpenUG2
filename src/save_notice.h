#ifndef OPENUG2_SAVE_NOTICE_H
#define OPENUG2_SAVE_NOTICE_H
#include <SDL.h>
void save_notice_report(int ok, int automatic);
int save_notice_active(void);
int save_notice_init(const char *dataroot, const char *profile);
void save_notice_event(const SDL_Event *event, SDL_Window *window);
void save_notice_update(float seconds);
void save_notice_draw(int width, int height);
void save_notice_destroy(void);
#endif
