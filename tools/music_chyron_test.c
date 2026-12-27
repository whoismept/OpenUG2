#include "music_chyron.h"
#include "music_mode.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t pool(unsigned char *p)
{
    size_t n = 0;
    for (int i = 0; i < CHYRON_SONGS; i++) {
        char text[100];
        if (i != 3) { snprintf(text, sizeof text, "Album %02d", i); memcpy(p+n, text, strlen(text)+1); n += strlen(text)+1; }
        snprintf(text, sizeof text, "Artist %02d", i); memcpy(p+n, text, strlen(text)+1); n += strlen(text)+1;
        snprintf(text, sizeof text, "\"Title %02d\"", i); memcpy(p+n, text, strlen(text)+1); n += strlen(text)+1;
    }
    return n;
}
static void synthetic(void)
{
    MusicChyron clock = {0};
    clock.seen = 1; clock.serial = 1; clock.song = 0; clock.state = 1; clock.delay_pending = 1;
    chyron_update(&clock, 0, 1, 0, music_held(1, 0, 0) ? 0 : .1f);
    assert(clock.elapsed == 0);
    chyron_update(&clock, 0, 1, 0, music_held(1, 1, 0) ? 0 : .1f);
    assert(clock.elapsed > .09f && clock.elapsed < .11f);
    chyron_update(&clock, 0, 1, 0, music_held(1, 1, 1) ? 0 : .1f);
    assert(clock.elapsed > .09f && clock.elapsed < .11f);
    unsigned char data[8192] = {0}; ChyronSong songs[CHYRON_SONGS];
    size_t n = pool(data);
    assert(chyron_parse_songs(songs, data, n));
    assert(!strcmp(songs[0].text[0], "\"Title 26\""));
    assert(!strcmp(songs[26].text[1], "Artist 00"));
    assert(!strcmp(songs[26].text[2], "Album 00"));
    assert(!songs[23].text[2][0]);
    assert(!chyron_parse_songs(songs, data, n-1));
    assert(!chyron_parse_songs(NULL, data, n));
    memset(data+n, 0, 1024); pool(data+n+1024);
    assert(!chyron_parse_songs(songs, data, 2*n+1024));
    assert(!chyron_load_songs(songs, "build/no-music-install"));

    UgFngObject objects[3] = {{0}};
    UgFngPackage p = {.obj=objects, .nobj=3}; UgScene scene;
    assert(ug_scene_init(&scene, &p, NULL));
    ug_scene_update(&scene, 0);
    int first = scene.order[0], last = scene.order[2];
    assert(first != last);
    scene.tie_reverse = 1; ug_scene_update(&scene, 0);
    assert(scene.order[0] == last && scene.order[2] == first);
    ug_scene_free(&scene);
    puts("music chyron synthetic: ok");
}

int main(int argc, char **argv)
{
    synthetic();
    if (argc < 2 || !argv[1][0]) { puts("music chyron installed data: skipped (set MUSIC_DATA)"); return 0; }
    UgAssets a; MusicChyron c; char msg[256];
    assert(ug_assets_open_ingame(&a, argv[1], NULL, msg, sizeof msg));
    assert(chyron_init(&c, &a, argv[1]));
    for (int k = 0; k < 2; k++) {
        UgScene *s = &c.scene[k];
        int textures = 0, fonts = 0;
        for (int i = 0; i < s->n; i++) {
            UgNode *n = &s->nodes[i];
            if (n->obj->type == UG_OBJ_IMAGE || n->obj->type == UG_OBJ_SIMPLEIMAGE) {
                assert(n->tex || n->untextured);
                if (n->tex) assert(ug_texlib_pixels(&a.tex, n->tex - 1));
                textures += !!n->tex;
            }
            if (n->obj->type == UG_OBJ_TEXT) {
                assert(n->face && n->face->tex && !n->face->procedural);
                assert(ug_texlib_pixels(&a.tex, n->face->tex - 1)); fonts++;
            }
        }
        assert(textures && fonts);
        printf("%s panel: %d nodes, %d decoded pictures, %d font nodes\n", k ? "menu" : "driving", s->n, textures, fonts);
    }
    int albums = 0;
    for (int i = 0; i < CHYRON_SONGS; i++) {
        assert(c.songs[i].text[0][0] && c.songs[i].text[1][0]);
        albums += !!c.songs[i].text[2][0];
    }
    printf("%d titles and artists; %d nonempty albums (shared values may be missing)\n", CHYRON_SONGS, albums);
    assert(strstr(c.songs[0].text[0], "Riders on the Storm"));
    assert(strstr(c.songs[0].text[1], "Snoop Dogg"));
    assert(chyron_length_class("12345678901234567", "", "") == 0);
    assert(chyron_length_class("", "123456789012345678", "") == 1);
    assert(chyron_length_class("", "", "123456789012345678901234567890123456") == 2);
    chyron_update(&c, 0, 1, 1, 60); assert(c.state == 1 && c.elapsed <= .101f);
    for (int i = 0; i < 40; i++) chyron_update(&c, 0, 1, 1, .1f);
    assert(c.state == 2);
    for (int i = 0; i < 10; i++) chyron_update(&c, 0, 1, 1, .1f);
    float elapsed = c.elapsed;
    chyron_update(&c, 0, 1, 1, 0); assert(c.elapsed == elapsed);
    UgCanvas cv; UgCtx ctx; ug_cv_init(&cv); ug_ctx_init(&ctx);
    chyron_draw(&c, &ctx, &cv); assert(cv.n > 0 && ug_cv_visual_status(&cv) == UG_VIS_OK);
    chyron_update(&c, 0, 1, 0, 0); assert(c.state == 2 && c.mode == 0 && c.elapsed == elapsed);
    ug_cv_clear(&cv); chyron_draw(&c, &ctx, &cv); assert(cv.n > 0 && ug_cv_visual_status(&cv) == UG_VIS_OK);
    while (c.state == 2) chyron_update(&c, 0, 1, 0, .1f);
    assert(c.state == 3);
    for (int i = 0; i < 5; i++) chyron_update(&c, 0, 1, 0, .1f);
    elapsed = c.elapsed;
    chyron_update(&c, 0, 1, 1, 0); assert(c.state == 3 && c.mode == 1 && c.elapsed == elapsed);
    while (c.state == 3) chyron_update(&c, 0, 1, 1, .1f);
    assert(c.state == 0);
    chyron_update(&c, 0, 2, 0, 0); assert(c.state == 2);
    int accented = -1;
    for (int i = 0; i < CHYRON_SONGS; i++)
        if (strstr(c.songs[i].text[2], "Houses of the Mol")) accented = i;
    assert(accented >= 0);
    chyron_update(&c, accented, 3, 0, 0);
    assert(strstr(c.display[2], "Houses of the Mol\303\251"));
    chyron_update(&c, CHYRON_SONGS, 3, 0, 0); assert(c.state == 0);
    ug_cv_free(&cv); chyron_free(&c);
    int nface = a.nface, main_face = a.main_face;
    a.nface = 0; a.main_face = -1;
    assert(!chyron_init(&c, &a, argv[1])); chyron_free(&c);
    a.nface = nface; a.main_face = main_face;
    int ntex = a.tex.n; a.tex.n = 0;
    assert(!chyron_init(&c, &a, argv[1])); chyron_free(&c);
    a.tex.n = ntex; ug_assets_close(&a);
    puts("music chyron: ok"); return 0;
}
