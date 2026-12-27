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
    /* The original level is relative to the engine, and this engine is played
     * below full level: the nitrous follows it, so their balance is kept.
     * 11000 is the output scale the engine gets in driving_audio_cb. */
    float engine=fminf(1.f,fmaxf(0.f,g_engine.master_volume))*(11000.f/32767.f);
    /* Scaled after mixing: the original's gain steps must not be made coarser. */
    int16_t part[512];
    for (int at=0;at<frames;) {
        int n=frames-at<512?frames-at:512;
        memset(part,0,(size_t)n*sizeof *part);
        car_sounds_render(car_audio,car_audio_active,0,volume,part,n);
        for (int i=0;i<n;i++) {
            float v=(float)out[at+i]+(float)part[i]*engine;
            out[at+i]=(int16_t)(v>32767.f?32767.f:v<-32768.f?-32768.f:v);
        }
        at+=n;
    }
}
#endif
