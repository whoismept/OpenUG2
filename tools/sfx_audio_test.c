/* Exercise callback lifetime and locking with SDL's dummy device. */
#include "../src/audio.c"
#include "gui_nav.h"
#include "options_menu.h"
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
        audio_gps_connected();
        memset(out,0,sizeof out); audio_cb(NULL,(Uint8 *)out,sizeof out);
        assert(out[0]>0 && sfx_fe_event_voice(menu_sounds,SFX_FE_GPS_CONNECTED)==17);
        g_vol_master = 0;
        audio_gps_connected();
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
    /* Drive the actual Audio page, apply the profile as the host does, and
     * hear the resulting navigation event through the paused callback. */
    StProfile profile; st_profile_defaults(&profile, 1);
    StGraphics gfx; st_gfx_defaults(&gfx);
    StGfxCaps caps; st_gfx_caps_full(&caps, 5);
    StRegStore store; assert(st_reg_open_memory(&store) == ST_OK);
    OmConfig cfg; om_config_default(&cfg, OM_CTX_INGAME); cfg.profile = &profile;
    OptionsMenu menu; om_open_hub(&menu, &cfg, &gfx, &caps, &store);
    om_input(&menu, OM_IN_ACCEPT); om_update(&menu, 1.0f);
    assert(om_screen(&menu) == OM_SCREEN_AUDIO);
    SDL_AudioDeviceID device = audio_init(); assert(device);
    audio_menu_start(device, root); audio_pause(device, 1); SDL_PauseAudioDevice(device, 1);
    int16_t out[128];
    om_input(&menu, OM_IN_LEFT);
    audio_profile_volumes(profile.audio.master, profile.audio.engine, profile.audio.tire, profile.audio.sfx);
    audio_cb(NULL, (Uint8 *)out, sizeof out);
    assert(out[0] > 4200 && out[0] < 4400);
    om_input(&menu, OM_IN_DOWN); om_input(&menu, OM_IN_LEFT);
    audio_profile_volumes(profile.audio.master, profile.audio.engine, profile.audio.tire, profile.audio.sfx);
    gui_nav_notify(GUI_NAV_ACCEPT); audio_cb(NULL, (Uint8 *)out, sizeof out);
    assert(out[0] > 4350 && out[0] < 4500);
    for (int j = 0; j < 19; j++) om_input(&menu, OM_IN_LEFT);
    audio_profile_volumes(profile.audio.master, profile.audio.engine, profile.audio.tire, profile.audio.sfx);
    audio_cb(NULL, (Uint8 *)out, sizeof out);
    for (int j = 0; j < 128; j++) assert(out[j] == 0);
    om_input(&menu, OM_IN_UP);
    for (int j = 0; j < 19; j++) om_input(&menu, OM_IN_LEFT);
    om_input(&menu, OM_IN_DOWN);
    for (int j = 0; j < 20; j++) om_input(&menu, OM_IN_RIGHT);
    audio_profile_volumes(profile.audio.master, profile.audio.engine, profile.audio.tire, profile.audio.sfx);
    audio_cb(NULL, (Uint8 *)out, sizeof out);
    for (int j = 0; j < 128; j++) assert(out[j] == 0);
    audio_menu_stop(); SDL_CloseAudioDevice(device); st_reg_close(&store);
    SDL_Quit(); assert(remove(path)==0);
    puts("sfx_audio_test: PASS (dummy callback, missing bank, lock, gain and four device lifetimes)");
    return 0;
}
