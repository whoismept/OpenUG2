/* See sfx_game.h. Sample scheduling and levels are choices of this module. */
#include "sfx_game.h"
#include "sfx_play.h"
#include <stdio.h>
#include <stdlib.h>

#define SFG_BANK_IMPACT "SOUND/IG_GLOBAL/MB_Stich_Collision.abk"
#define SFG_MAX_IMPACTS 128

struct SfxGame {
    SfxPlayer *mix;
    SfxClip impact[SFG_MAX_IMPACTS];
    int count, next;
};

SfxGame *sfg_create(const char *dataroot, uint32_t out_rate)
{
    char path[1024];
    SfxBank bank = {0};
    if (!dataroot || !out_rate) return NULL;
    int len = snprintf(path, sizeof path, "%s/%s", dataroot, SFG_BANK_IMPACT);
    if (len < 0 || len >= (int)sizeof path) return NULL;
    if (!sfx_bank_open_file(&bank, path)) return NULL;
    SfxGame *g = (SfxGame *)calloc(1, sizeof *g);
    if (!g) { sfx_bank_close(&bank); return NULL; }
    for (int i = 0; i < bank.count && g->count < SFG_MAX_IMPACTS; i++)
        if (sfx_clip_from_bank(&g->impact[g->count], &bank, i)) g->count++;
    sfx_bank_close(&bank);  /* clips own their PCM; callback never needs the bank */
    if (g->count) g->mix = sfx_player_create(out_rate);
    if (!g->mix) { sfg_destroy(g); return NULL; }
    return g;
}

void sfg_destroy(SfxGame *g)
{
    if (!g) return;
    sfx_player_destroy(g->mix);  /* voices borrow the clips */
    for (int i = 0; i < g->count; i++) sfx_clip_free(&g->impact[i]);
    free(g);
}

unsigned sfg_groups(const SfxGame *g) { return g ? SFG_HAS_IMPACT : 0; }
int sfg_clip_count(const SfxGame *g) { return g ? g->count : 0; }

static float clamp01(float x)
{
    return !(x > 0) ? 0 : x > 1 ? 1 : x;
}

void sfg_render(SfxGame *g, const SfgInput *in, int16_t *out, int n)
{
    if (!g || !in || !out || n <= 0) return;
    float master = clamp01(in->master);
    if (!master) { sfx_stop_all(g->mix); return; }
    if (in->hit > 0) {
        /* Cycle through decodable clips without inventing material or severity
         * assignments. Preserve recorded pitch; cap peak gain at .4. */
        sfx_play(g->mix, &g->impact[g->next],
                 .4f * clamp01(in->hit / .45f), 1.0f, 0);
        g->next = (g->next + 1) % g->count;
    }
    sfx_mix_s16_gain(g->mix, out, n, master);
}
