#ifndef MUSIC_PLAYER_FIXTURE_H
#define MUSIC_PLAYER_FIXTURE_H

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

#endif
