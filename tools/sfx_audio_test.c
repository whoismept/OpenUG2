/* Exercise callback lifetime and locking with SDL's dummy device. */
#include "../src/audio.c"
#include "gui_nav.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p,0700)
#endif
#include "sfx_test_bank.h"
int main(int argc,char **argv) {
    char root[512],path[600]; assert(argc==2);
    snprintf(root,sizeof root,"%s/sfx-audio-fixture",argv[1]);
    fixture(root,path,sizeof path);
    assert(SDL_Init(SDL_INIT_AUDIO)==0);
    audio_menu_start(0,root); audio_menu_stop();
    const int first_sample[] = {4513, 4921, 4920, 6974};
    for(int i=0;i<4;i++) {
        SDL_AudioDeviceID device=audio_init(); assert(device);
        audio_menu_start(device,"missing-sfx-install");
        audio_pause(device,1);
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PAUSED);
        audio_pause(device,0);
        audio_menu_start(device,root);
        /* Inspect the real callback while SDL is paused; the engine is muted. */
        audio_pause(device,1);
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PLAYING);
        SDL_PauseAudioDevice(device,1);
        int16_t out[128] = {0};
        g_engine.target_rpm = 3000;
        g_engine.current_rpm = 1000;
        float rpm = g_engine.current_rpm;
        g_vol_master = .5f; g_vol_sfx = .5f;
        gui_nav_notify(i);
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        assert(abs(out[0] - first_sample[i] / 4) <= 1 && g_engine.current_rpm == rpm);
        g_vol_master = 0;
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        for (int k=0;k<128;k++) assert(out[k] == 0);
        g_vol_master = g_vol_sfx = 1;
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PAUSED);
        SDL_PauseAudioDevice(device,0);
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PLAYING);
        SDL_PauseAudioDevice(device,1);
        audio_menu_volume(0);
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        for (int k=0;k<128;k++) assert(out[k] == 0);
        audio_pause(device,0);
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        assert(g_engine.current_rpm != rpm);
        audio_menu_volume(1);
        SDL_PauseAudioDevice(device,0); SDL_Delay(30);
        gui_nav_notify(GUI_NAV_ACCEPT); audio_menu_volume(0.5f);
        SDL_Delay(30); audio_menu_volume(0);
        audio_menu_stop(); audio_menu_stop();
        SDL_PauseAudioDevice(device,1);
        gui_nav_notify(GUI_NAV_BACK);
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        for (int k=0;k<128;k++) assert(out[k] == 0);
        SDL_CloseAudioDevice(device);
    }
    SDL_Quit(); assert(remove(path)==0);
    puts("sfx_audio_test: PASS (dummy callback, missing bank, lock, gain and four device lifetimes)");
    return 0;
}
