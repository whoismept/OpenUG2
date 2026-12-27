/* Included by the audio host; all publication is serialized with its callback. */
#ifndef OPENUG2_CAR_SOUNDS_HOST_H
#define OPENUG2_CAR_SOUNDS_HOST_H
#include "car_sounds.h"
#include "car_sounds_control.h"
static CarSounds *car_audio;
static SDL_AudioDeviceID car_audio_device;
static int car_audio_active;

static void car_audio_clear(void)
{
    car_audio_active=0;
    car_sounds_reset(car_audio);
}
static void car_audio_start(SDL_AudioDeviceID device,const char *root)
{
    if (!device || car_audio_device) return;
    CarSounds *sounds=car_sounds_create(root,44100);
    SDL_LockAudioDevice(device);
    car_audio=sounds;car_audio_device=device;car_audio_active=0;
    SDL_UnlockAudioDevice(device);
}
static void car_audio_stop(void)
{
    if (!car_audio_device) return;
    SDL_AudioDeviceID device=car_audio_device;
    SDL_LockAudioDevice(device);
    CarSounds *sounds=car_audio;
    car_audio=NULL;car_audio_device=0;car_audio_active=0;
    SDL_UnlockAudioDevice(device);
    car_sounds_destroy(sounds);
}
void audio_car_sounds_input(SDL_AudioDeviceID device,int active,int blocked)
{
    if (!device || device!=car_audio_device) return;
    SDL_LockAudioDevice(device);
    if (blocked) car_audio_clear();
    else car_audio_active=active!=0;
    SDL_UnlockAudioDevice(device);
}
static void car_audio_pause(SDL_AudioDeviceID device,int paused)
{
    if (paused) audio_car_sounds_input(device,0,1);
}
static void car_audio_render(int16_t *out,int frames,float volume)
{
    /* Upstream grants legacy nitrous without fitted upgrade levels: stock bank.
     * PROVENANCE[CAR-SOUND-01] */
    car_sounds_render(car_audio,car_audio_active,0,volume,out,frames);
}
#endif
