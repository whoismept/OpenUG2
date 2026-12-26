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
static int audible(const int16_t *samples, int n) {
    for (int i = 0; i < n; i++) if (samples[i]) return 1;
    return 0;
}
int main(int argc,char **argv) {
    char root[512],path[600]; assert(argc==2);
    snprintf(root,sizeof root,"%s/sfx-audio-fixture",argv[1]);
    fixture(root,path,sizeof path);
    assert(SDL_Init(SDL_INIT_AUDIO)==0);
    audio_menu_start(0,root); audio_menu_stop();
    StProfile profile; memset(&profile, 0, sizeof profile);
    profile.audio.master = profile.audio.sfx = profile.audio.engine = profile.audio.tire = 1;
    audio_apply_profile(0, &profile);
    for (int i = 0; i < 100; i++) {
        float eng = i * .00031f, road = i * -.00014f, skid = i * .00027f;
        float hit = i * .00019f, scrape = i * -.00023f;
        assert(driving_mix(eng, road, skid, hit, scrape) == eng + road + skid + hit*.8f + scrape);
    }
    const int first_sample[] = {4513, 4921, 4920, 6974};
    for(int i=0;i<4;i++) {
        SDL_AudioDeviceID device=audio_init(); assert(device);
        audio_menu_start(device,"missing-sfx-install");
        audio_pause(device,1);
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PAUSED);
        audio_pause(device,0);
        audio_menu_start(device,root);
        audio_apply_profile(device, &profile);
        /* Inspect the real callback while SDL is paused; the engine is muted. */
        audio_pause(device,1);
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PLAYING);
        SDL_PauseAudioDevice(device,1);
        int16_t out[128] = {0};
        g_engine.target_rpm = 3000;
        g_engine.current_rpm = 1000;
        float rpm = g_engine.current_rpm;
        gui_nav_notify(i);
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        assert(out[0] == first_sample[i] && g_engine.current_rpm == rpm);
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PAUSED);
        SDL_PauseAudioDevice(device,0);
        assert(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PLAYING);
        SDL_PauseAudioDevice(device,1);
        profile.audio.master = 0;
        audio_apply_profile(device, &profile);
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        for (int k=0;k<128;k++) assert(out[k] == 0);
        audio_pause(device,0);
        audio_cb(NULL,(Uint8 *)out,sizeof out);
        assert(g_engine.current_rpm != rpm);
        profile.audio.master = 1;
        audio_apply_profile(device, &profile);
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
    /* Gain application before a menu bank is opened survives opening and reopening it. */
    SDL_AudioDeviceID device = audio_init(); assert(device);
    SDL_PauseAudioDevice(device, 1);
    profile.audio.master = 0;
    audio_apply_profile(device, &profile);
    audio_menu_start(device, root);
    audio_pause(device, 1);
    int16_t out[128] = {0};
    gui_nav_notify(GUI_NAV_ACCEPT); audio_cb(NULL, (Uint8 *)out, sizeof out);
    assert(!audible(out, 128));
    audio_menu_stop(); audio_menu_start(device, root);
    gui_nav_notify(GUI_NAV_ACCEPT); audio_cb(NULL, (Uint8 *)out, sizeof out);
    assert(!audible(out, 128));
    audio_menu_stop();

    /* Exercise the real driving mixer with one existing sound path at a time. */
    profile.audio.master = 1;
    profile.audio.sfx = profile.audio.tire = profile.audio.engine = 0;
    audio_apply_profile(device, &profile);
    engine_paused = 0;
    g_engine.master_volume = .5f; g_engine.target_rpm = 3000;
    g_road_vol = .5f; g_skid = .5f; g_hit = 1;
    audio_cb(NULL, (Uint8 *)out, sizeof out); assert(!audible(out, 128));
    profile.audio.engine = 1; audio_apply_profile(device, &profile);
    audio_cb(NULL, (Uint8 *)out, sizeof out); assert(audible(out, 128));
    profile.audio.engine = 0; profile.audio.tire = 1; audio_apply_profile(device, &profile);
    audio_cb(NULL, (Uint8 *)out, sizeof out); assert(audible(out, 128));
    profile.audio.tire = 0; profile.audio.sfx = 1; g_hit = 1;
    audio_apply_profile(device, &profile);
    audio_cb(NULL, (Uint8 *)out, sizeof out); assert(audible(out, 128));
    profile.audio.sfx = 0; audio_apply_profile(device, &profile);
    audio_cb(NULL, (Uint8 *)out, sizeof out); assert(!audible(out, 128));
    SDL_CloseAudioDevice(device);
    SDL_Quit(); assert(remove(path)==0);
    puts("sfx_audio_test: PASS (dummy callback, missing bank, lock, gain and four device lifetimes)");
    return 0;
}
