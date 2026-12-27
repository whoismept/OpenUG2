#ifndef MUSIC_CHYRON_H
#define MUSIC_CHYRON_H
#include "ugui/ugui_scene.h"
#define CHYRON_SONGS 27
#define CHYRON_TEXT 256
typedef struct ChyronSong { char text[3][CHYRON_TEXT]; } ChyronSong;
typedef struct {
    ChyronSong songs[CHYRON_SONGS];
    char display[3][CHYRON_TEXT * 2];
    UgFngPackage package[2]; UgScene scene[2];
    int nodes[2][3], handler[2], loaded[2];
    unsigned serial; int seen, song, mode, state, delay_pending;
    float elapsed;
} MusicChyron;
/* Select the authored panel by the longest byte length. */
int chyron_length_class(const char *title, const char *artist, const char *album);
int chyron_parse_songs(ChyronSong *songs, const unsigned char *data, size_t size);
int chyron_load_songs(ChyronSong songs[CHYRON_SONGS], const char *root);
int chyron_init(MusicChyron *c, const UgAssets *assets, const char *root);
void chyron_free(MusicChyron *c);
void chyron_update(MusicChyron *c, int song, unsigned serial, int frontend, float seconds);
void chyron_draw(MusicChyron *c, UgCtx *ctx, UgCanvas *canvas);
#endif
