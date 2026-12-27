#ifndef OPENUG2_BOOT_SEQUENCE_H
#define OPENUG2_BOOT_SEQUENCE_H
#include <SDL.h>
/* Play the intro reels once. Returns 0 on window close, 1 to enter the title screen.
 * Call only on interactive menu startup, after renderer and audio initialization. */
int boot_sequence_play(const char *dataroot, SDL_AudioDeviceID device);
#endif
