#include "music_player.h"
#include "music.h"
#include "music_trax.h"
#include <SDL.h>
#include <math.h>
#include <stdlib.h>

#define RING (1u << 17)
#define INDEX_MASK (2u * RING - 1)
struct MusicPlayer {
    MusicFile file;
    MusicStream *stream;
    MusicTrax trax;
    MusicMode mode;
    int song, rate, out_rate, channels;
    unsigned serial;
    float gain[2], previous, current;
    double phase;
    int16_t ring[RING];
    SDL_atomic_t wr, rd, flush, flushed, paused, volume;
};

static float volume(float v) { return isfinite(v) ? fminf(1, fmaxf(0, v)) : 0; }

MusicPlayer *music_player_create(const char *root, int rate)
{
    if (rate < 8000 || rate > 192000) return NULL;
    MusicPlayer *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    if (!music_open(&p->file, root) || !p->file.nsongs) {
        music_close(&p->file); free(p); return NULL;
    }
    p->out_rate = rate;
    p->song = -1;
    return p;
}
void music_player_destroy(MusicPlayer *p)
{
    if (!p) return;
    music_stream_close(p->stream); music_close(&p->file); free(p);
}
static void next_song(MusicPlayer *p)
{
    music_stream_close(p->stream); p->stream = NULL; p->song = -1;
    MusicTrax candidates = p->trax;
    for (int i = 0; p->trax.initialized && i < ST_TRAX_COUNT; i++) {
        int song = music_trax_next(&candidates, p->mode == MUSIC_WORLD);
        if (song < 0) break;
        p->stream = music_stream_open(&p->file, music_song_stream(&p->file, song), &p->rate, &p->channels);
        if (p->stream) { p->song = song; p->serial++; break; }
        /* Retry each enabled song once, including with random selection. */
        for (int j = 0; j < ST_TRAX_COUNT; j++)
            if (candidates.entries[j].track == (unsigned)song) candidates.entries[j].mode = 0;
    }
    p->trax.cursor[p->mode] = candidates.cursor[p->mode];
    p->trax.rng = candidates.rng;
    p->phase = 0; p->previous = p->current = 0;
}
static void flush(MusicPlayer *p)
{
    /* Acknowledge each request; a callback cannot erase a newer transition. */
    SDL_AtomicSet(&p->flush, (SDL_AtomicGet(&p->flush) + 1) & INDEX_MASK);
}
void music_player_configure(MusicPlayer *p, const StProfile *profile)
{
    if (!p) return;
    if (!profile) {
        SDL_AtomicSet(&p->volume, 0);
        p->gain[0] = p->gain[1] = 0;
        if (p->trax.initialized) {
            p->trax.initialized = 0;
            music_stream_close(p->stream); p->stream = NULL; p->song = -1;
            flush(p);
        }
        return;
    }
    p->gain[0] = volume(profile->audio.master) * volume(profile->audio.menu_music);
    p->gain[1] = volume(profile->audio.master) * volume(profile->audio.game_music);
    SDL_AtomicSet(&p->volume, (int)(p->gain[p->mode] * 32768));
    if (music_trax_configure(&p->trax, profile)) {
        flush(p); next_song(p);
    }
}
void music_player_mode(MusicPlayer *p, MusicMode mode)
{
    if (!p || (mode != MUSIC_FRONT && mode != MUSIC_WORLD) || mode == p->mode) return;
    p->mode = mode;
    SDL_AtomicSet(&p->volume, (int)(p->gain[mode] * 32768));
    flush(p); next_song(p);
}
void music_player_play(MusicPlayer *p, int song)
{
    if (!p || song < 0 || song >= ST_TRAX_COUNT || SDL_AtomicGet(&p->paused)) return;
    flush(p);
    music_stream_close(p->stream); p->stream = NULL; p->song = -1;
    p->stream = music_stream_open(&p->file, music_song_stream(&p->file, song), &p->rate, &p->channels);
    if (p->stream) { p->song = song; p->serial++; p->phase = 0; p->previous = p->current = 0; }
    else next_song(p);
}
void music_player_pause(MusicPlayer *p, int paused) { if (p) SDL_AtomicSet(&p->paused, !!paused); }
int music_player_song(const MusicPlayer *p) { return p ? p->song : -1; }
unsigned music_player_serial(const MusicPlayer *p) { return p ? p->serial : 0; }

void music_player_pump(MusicPlayer *p)
{
    if (!p || SDL_AtomicGet(&p->paused) || SDL_AtomicGet(&p->flush) != SDL_AtomicGet(&p->flushed)) return;
    int16_t buf[2 * 1152];
    /* Bounded even when every selected stream is empty or damaged. */
    for (int packets = 0; p->stream && packets < 64; packets++) {
        unsigned wr = (unsigned)SDL_AtomicGet(&p->wr), rd = (unsigned)SDL_AtomicGet(&p->rd);
        unsigned used = (wr - rd) & INDEX_MASK;
        if (used >= (unsigned)p->out_rate || RING - 1 - used < 8192) break;
        int got = music_stream_read(p->stream, buf, 1152);
        if (got <= 0) { next_song(p); continue; }
        double step = (double)p->rate / p->out_rate;
        for (int i = 0; i < got; i++) {
            p->previous = p->current;
            p->current = p->channels == 2 ? .5f * (buf[2*i] + buf[2*i+1]) : buf[i];
            while (p->phase < 1) {
                p->ring[wr % RING] = (int16_t)(p->previous + (p->current - p->previous) * p->phase);
                wr = (wr + 1) & INDEX_MASK; p->phase += step;
            }
            p->phase -= 1;
        }
        SDL_AtomicSet(&p->wr, (int)wr);
    }
}
void music_player_update(MusicPlayer *p, const StProfile *profile, int menu_open, int paused)
{
    music_player_mode(p, music_mode_for(menu_open));
    music_player_configure(p, profile);
    music_player_pause(p, paused);
    music_player_pump(p);
}

void music_player_render(MusicPlayer *p, int16_t *out, int frames)
{
    if (!p) return;
    int request = SDL_AtomicGet(&p->flush);
    unsigned wr = (unsigned)SDL_AtomicGet(&p->wr);
    if (request != SDL_AtomicGet(&p->flushed)) {
        SDL_AtomicSet(&p->rd, (int)wr);
        SDL_AtomicSet(&p->flushed, request);
        return;
    }
    unsigned rd = (unsigned)SDL_AtomicGet(&p->rd);
    if (SDL_AtomicGet(&p->paused)) return;
    float gain = SDL_AtomicGet(&p->volume) / 32768.0f;
    for (int i = 0; i < frames && rd != wr; i++) {
        int v = out[i] + (int)(p->ring[rd % RING] * gain);
        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        rd = (rd + 1) & INDEX_MASK;
    }
    SDL_AtomicSet(&p->rd, (int)rd);
}
