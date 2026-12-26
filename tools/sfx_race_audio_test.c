/* Exercise collision replacement and lifetime in the actual callback. */
#ifndef AUDIO_IMPLEMENTATION
#define AUDIO_IMPLEMENTATION "../src/audio.c"
#endif
#include AUDIO_IMPLEMENTATION
#include <errno.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p,0700)
#endif
#include "sfx_test_bank.h"
#ifdef SFX_TEST_BASELINE
/* The pre-change host has no race bus. Keep its actual callback unchanged. */
static void audio_race_start(SDL_AudioDeviceID device, const char *root) {
    (void)device; (void)root;
}
static void audio_race_stop(void) {}
#endif

int main(int argc, char **argv) {
    char root[512], path[600]; assert(argc == 2);
    snprintf(root, sizeof root, "%s/sfx-race-audio-fixture", argv[1]);
    collision_fixture(root, path, sizeof path);
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    audio_race_start(0, root); audio_race_stop();
    for (int pass = 0; pass < 3; pass++) {
        SDL_AudioDeviceID device = audio_init(); assert(device);
        SDL_PauseAudioDevice(device, 1);
        audio_race_start(device, root);
#ifndef SFX_TEST_BASELINE
        if (pass == 0) {
            /* The fixture has clips but no event bundle. A quiet contact must
             * not consume the later fallback, and a new session starts fresh. */
            AudioContact contact={.key=123,.kind=4,.momentum=.01f,.fallback=0};
            g_hit=0; audio_contacts(device,&contact,1,0,1.0f/60);
            assert(g_hit==0);
            contact.momentum=10; contact.fallback=.3f;
            audio_contacts(device,&contact,1,0,1.0f/60);
            assert(g_hit==.3f);
            g_hit=0; audio_contacts(device,&contact,1,0,1.0f/60);
            assert(g_hit==0);
            audio_race_stop(); audio_race_start(device,root);
            audio_contacts(device,&contact,1,0,1.0f/60);
            assert(g_hit==.3f);
            g_hit=0;
        }
#endif
        int16_t out[4096];
        g_engine.master_volume = g_road_vol = g_skid = g_scrape = 0;
        /* Master and effects scale newly started and already playing hits. */
        g_vol_master = .5f; g_vol_sfx = .5f; g_hit = .45f;
        audio_cb(NULL, (Uint8 *)out, 128 * (int)sizeof *out);
        assert(out[0] == 819);
        g_vol_sfx = 1.0f;
        audio_cb(NULL, (Uint8 *)out, 128 * (int)sizeof *out);
        assert(out[0] == 1638);
        g_vol_master = 0.0f;
        audio_cb(NULL, (Uint8 *)out, 128 * (int)sizeof *out);
        assert(out[0] == 0);
        g_vol_master = g_vol_sfx = 1.0f;
        g_hit = .45f;
        audio_cb(NULL, (Uint8 *)out, sizeof out);
        /* First fixture clip is constant +8192; host policy gain is .4. */
        assert(out[0] == 3277);
        for (int i = 1; i < 128; i++) assert(out[i] == out[0]);
        for (int i = 2048; i < 4096; i++) assert(out[i] == 0);
        assert(g_hit == 0);
        audio_cb(NULL, (Uint8 *)out, sizeof out);
        for (int i = 0; i < 4096; i++) assert(out[i] == 0);
        /* Menu pause freezes driving playback while menu events still work. */
        char menu_path[600]; fixture(root, menu_path, sizeof menu_path);
        audio_menu_start(device, root);
        SDL_PauseAudioDevice(device, 1);
        audio_pause(device, 1); g_hit = .45f;
        audio_cb(NULL, (Uint8 *)out, sizeof out);
        for (int i = 0; i < 4096; i++) assert(out[i] == 0);
        gui_nav_notify(GUI_NAV_ACCEPT);
        audio_cb(NULL, (Uint8 *)out, sizeof out);
        assert(out[0] == 4921);
        audio_pause(device, 0);
        audio_cb(NULL, (Uint8 *)out, sizeof out);
        assert(out[2048] == 0); /* menu and collision clips both finished */
        audio_menu_stop(); assert(remove(menu_path) == 0);
        audio_race_stop(); audio_race_stop();
        /* Missing bank preserves the existing procedural thud. */
        audio_race_start(device, "missing-sfx-install");
        g_hit = .45f; audio_cb(NULL, (Uint8 *)out, sizeof out);
        int nonzero = 0;
        for (int i = 0; i < 4096; i++) nonzero |= out[i] != 0;
        assert(nonzero);
        g_hit = 0;
        for (int i = 0; i < 10; i++) audio_cb(NULL, (Uint8 *)out, sizeof out);
        audio_race_stop(); SDL_CloseAudioDevice(device);
    }
    SDL_Quit(); assert(remove(path) == 0);
    puts("sfx_race_audio_test: PASS (replacement, fallback, pause, menu and device lifetimes)");
    return 0;
}
