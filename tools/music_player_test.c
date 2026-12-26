#include "music_player.h"
#include "music.h"
#include "audio.h"
#include <SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct MusicStream { unsigned position; int base; };
static int reads, empty, only_song = -1;
int music_open(MusicFile *m, const char *root) { m->nsongs = ST_TRAX_COUNT; return strcmp(root, "missing") != 0; }
void music_close(MusicFile *m) { (void)m; }
int music_song_stream(const MusicFile *m, int song) { (void)m; return song; }
MusicStream *music_stream_open(MusicFile *m, int index, int *rate, int *channels)
{
    (void)m;
    if (index < 0 || (only_song >= 0 && index != only_song)) return NULL;
    *rate = 32000; *channels = 2;
    MusicStream *s = calloc(1, sizeof *s);
    if (s) s->base = (index % 8 + 1) * 1000;
    return s;
}
int music_stream_read(MusicStream *s, int16_t *out, int frames)
{
    reads++;
    if (empty) return 0;
    for (int i = 0; i < frames; i++) {
        int16_t v = (int16_t)(s->base + (s->position++ % 8000));
        out[2*i] = out[2*i+1] = v;
    }
    return frames;
}
void music_stream_close(MusicStream *s) { free(s); }
static void render(MusicPlayer *p, int16_t *out, int n)
{
    int before = reads;
    music_player_render(p, out, n);
    assert(reads == before); /* callback never decodes */
}
typedef struct MixThread { MusicPlayer *player; SDL_atomic_t stop, calls; } MixThread;
static int mix_thread(void *arg)
{
    MixThread *t = arg;
    int16_t out[257];
    while (!SDL_AtomicGet(&t->stop)) {
        memset(out, 0, sizeof out);
        music_player_render(t->player, out, 257);
        for (int i = 0; i < 257; i++) assert(out[i] >= 0 && out[i] <= 16000);
        SDL_AtomicAdd(&t->calls, 1);
    }
    return 0;
}
int main(void)
{
    audio_selftest();
    assert(!music_player_create("missing", 44100));
    assert(!music_player_create("", 0));
    assert(!music_player_create("", 192001));
    assert(music_mode_for(1) == MUSIC_FRONT && music_mode_for(0) == MUSIC_WORLD);
    StProfile profile = {0};
    profile.audio.master = 1; profile.audio.menu_music = .5f; profile.audio.game_music = 1;
    profile.trax[0] = (StTraxEntry){5, 1}; profile.trax[1] = (StTraxEntry){3, 2};
    MusicPlayer *p = music_player_create("", 44100); assert(p);
    assert(music_player_serial(p) == 0);
    music_player_configure(p, &profile); assert(music_player_song(p) == 5);
    unsigned serial = music_player_serial(p); assert(serial == 1);
    music_player_configure(p, &profile); assert(music_player_serial(p) == serial);
    int16_t samples[1024] = {0};
    render(p, samples, 1); music_player_pump(p); render(p, samples, 32);
    assert(samples[31] > 3000 && samples[31] < 3100);
    int before = reads;
    music_player_pause(p, 1); music_player_configure(p, &profile); music_player_pump(p);
    int16_t frozen[32] = {0}; render(p, frozen, 32);
    assert(!frozen[31] && reads == before);
    music_player_pause(p, 0); render(p, frozen, 32);
    assert(frozen[0] >= samples[31] && frozen[0] <= samples[31] + 1);
    music_player_mode(p, MUSIC_WORLD); assert(music_player_song(p) == 3);
    assert(music_player_serial(p) == ++serial);
    memset(samples, 0, sizeof samples); render(p, samples, 1); music_player_pump(p); render(p, samples, 32);
    assert(samples[31] > 4000 && samples[31] < 4100);
    music_player_pause(p, 1); music_player_play(p, 7); assert(music_player_song(p) == 3);
    music_player_pause(p, 0); music_player_play(p, 7); assert(music_player_song(p) == 7);
    assert(music_player_serial(p) == ++serial);
    memset(samples, 0, sizeof samples); render(p, samples, 1); music_player_pump(p); render(p, samples, 32);
    assert(samples[31] > 8000 && samples[31] < 8100);
    for (int i = 0; i < 64; i++) render(p, samples, 1024);
    empty = 1; music_player_pump(p); empty = 0;
    assert(music_player_song(p) == 3); /* end of preview returns to world playlist */
    serial = music_player_serial(p);
    music_player_play(p, -1); music_player_play(p, ST_TRAX_COUNT);
    assert(music_player_song(p) == 3 && music_player_serial(p) == serial);
    only_song = 3; music_player_play(p, 7); only_song = -1;
    assert(music_player_song(p) == 3 && music_player_serial(p) == ++serial);
    profile.audio.master = 0; music_player_configure(p, &profile);
    memset(samples, 0, sizeof samples); render(p, samples, 32); assert(!samples[31]);
    profile.audio.master = 1; music_player_configure(p, &profile);
    for (int i = 0; i < 1024; i++) samples[i] = 32767;
    render(p, samples, 1024); assert(samples[31] == 32767);
    /* Profile storage can disappear immediately after configuration. */
    music_player_configure(p, NULL);
    assert(music_player_song(p) == -1);
    memset(samples, 0, sizeof samples); render(p, samples, 1024);
    before = reads; music_player_pump(p); render(p, samples, 1024);
    assert(reads == before && !samples[1023]);
    music_player_configure(p, &profile); render(p, samples, 1);
    /* Drain/refill enough to wrap both ring indices repeatedly. */
    for (int i = 0; i < 800; i++) { music_player_pump(p); memset(samples, 0, sizeof samples); render(p, samples, 1024); assert(samples[1023] > 0); }
    for (int i = 0; i < ST_TRAX_COUNT; i++) profile.trax[i].mode = 0;
    music_player_configure(p, &profile); assert(music_player_song(p) == -1);
    render(p, samples, 1); before = reads; music_player_pump(p); assert(reads == before);
    profile.trax[0].mode = 3; empty = 1; music_player_configure(p, &profile); render(p, samples, 1);
    before = reads; serial = music_player_serial(p); music_player_pump(p); assert(reads - before == 64);
    assert(music_player_serial(p) == serial + 64);
    empty = 0;
    MixThread t = { .player = p };
    SDL_Thread *thread = SDL_CreateThread(mix_thread, "music-test", &t); assert(thread);
    for (int i = 0; i < 2000; i++) {
        music_player_update(p, &profile, (i / 100) % 2, i % 9 == 0);
        if (i % 20 == 0) SDL_Delay(1);
    }
    SDL_AtomicSet(&t.stop, 1); SDL_WaitThread(thread, NULL);
    assert(SDL_AtomicGet(&t.calls) > 0);
    music_player_destroy(p);
    /* Missing songs must not strand a random playlist on startup. */
    only_song = 26;
    profile.audio.trax_order = 1;
    for (int i = 0; i < ST_TRAX_COUNT; i++) profile.trax[i] = (StTraxEntry){(unsigned)i, 3};
    for (int i = 0; i < 50; i++) {
        p = music_player_create("", 44100); assert(p);
        music_player_update(p, &profile, 1, 0);
        assert(music_player_song(p) == only_song);
        music_player_destroy(p);
    }
    only_song = -1;
    music_player_render(NULL, samples, 1024); music_player_destroy(NULL);
    /* Run the real mixer on a silent device; detach before freeing its player. */
    assert(!SDL_setenv("SDL_AUDIODRIVER", "dummy", 1));
    assert(!SDL_Init(SDL_INIT_AUDIO));
    SDL_AudioDeviceID device = audio_init(); assert(device);
    p = music_player_create("", 44100); assert(p);
    audio_set_music(device, p);
    for (int i = 0; i < 50; i++) {
        music_player_update(p, &profile, (i / 10) % 2, i % 5 == 0);
        SDL_Delay(2);
    }
    audio_set_music(device, NULL);
    music_player_destroy(p);
    SDL_Delay(30);
    SDL_CloseAudioDevice(device); SDL_Quit();
    puts("music player: PASS"); return 0;
}
