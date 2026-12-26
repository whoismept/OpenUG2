#ifndef FE_TRAX_H
#define FE_TRAX_H

#include "gui_view.h"
#include "music_chyron.h"
#include "settings.h"

#define FTX_ROWS 4
typedef struct FeTrax {
    StTraxEntry entry[ST_TRAX_COUNT];
    uint32_t order;
    int focus, top, shown, grabbed;
    StProfile *profile;
    GvScreen *scr;
    int number[FTX_ROWS], artist[FTX_ROWS], title[FTX_ROWS], album[FTX_ROWS], mode[FTX_ROWS];
    int box[FTX_ROWS], left[FTX_ROWS], right[FTX_ROWS];
    int header, header_left, header_right, tab, rail, up, down, grab_caption;
    char number_text[FTX_ROWS][12], title_text[FTX_ROWS][CHYRON_TEXT + 3];
} FeTrax;

/* Edits are staged until Back commits; each grabbed move commits all edits immediately. */
void ftx_open(FeTrax *, StProfile *);

int  ftx_commit(const FeTrax *, StProfile *);
void ftx_move(FeTrax *, int dir);
void ftx_grab(FeTrax *);
void ftx_mode(FeTrax *, int dir);
void ftx_order(FeTrax *);
int  ftx_song(const FeTrax *);

int  ftx_tap(FeTrax *, float x, float y);
int  ftx_bind(FeTrax *, GvScreen *);
void ftx_sync(FeTrax *, const ChyronSong *songs);
#endif
