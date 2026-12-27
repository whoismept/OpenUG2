/* Player-car sound input; the same local car owns the upstream engine. */
#ifndef OPENUG2_CAR_SOUNDS_CONTROL_H
#define OPENUG2_CAR_SOUNDS_CONTROL_H
#include "audio.h"
void audio_car_sounds_input(SDL_AudioDeviceID device, int active, int blocked);
#endif
