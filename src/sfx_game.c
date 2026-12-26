/* See sfx_game.h. Sample scheduling and levels are choices of this module. */
#include "sfx_game.h"
#include "sfx_play.h"
#include <stdio.h>
#include <stdlib.h>

#define SFG_BANK_IMPACT "SOUND/IG_GLOBAL/MB_Stich_Collision.abk"
#define SFG_BANK_SKID   "SOUND/SKIDS/SKID_PAV_MB.abk"
#define SFG_BANK_ROAD   "SOUND/IG_GLOBAL/ROADNOISE_00_MB.abk"
#define SFG_BANK_SHIFT  "SOUND/SHIFTING/GEAR_MED_Base.abk"
#define SFG_MAX_IMPACTS 128

struct SfxGame {
    SfxPlayer *effects, *tires;
    SfxClip impact[SFG_MAX_IMPACTS], skid, road, up, down;
    int count, next, have_skid, have_road, have_shift;
    int vskid, vroad, skid_quiet, last_gear;
};

static int open_bank(SfxBank *bank, const char *root, const char *rel)
{
    char path[1024];
    int len = snprintf(path, sizeof path, "%s/%s", root, rel);
    return len >= 0 && len < (int)sizeof path && sfx_bank_open_file(bank, path);
}

SfxGame *sfg_create(const char *dataroot, uint32_t out_rate)
{
    SfxBank bank = {0};
    if (!dataroot || !out_rate) return NULL;
    SfxGame *g = (SfxGame *)calloc(1, sizeof *g);
    if (!g) return NULL;
    if (open_bank(&bank, dataroot, SFG_BANK_IMPACT)) {
        for (int i = 0; i < bank.count && g->count < SFG_MAX_IMPACTS; i++)
            if (sfx_clip_from_bank(&g->impact[g->count], &bank, i)) g->count++;
        sfx_bank_close(&bank);
    }
    /* Clip assignments are inferred from the banks' lengths and loop shapes. */
    if (open_bank(&bank, dataroot, SFG_BANK_SKID)) {
        g->have_skid = sfx_clip_from_bank(&g->skid, &bank, 0);
        sfx_bank_close(&bank);
    }
    if (open_bank(&bank, dataroot, SFG_BANK_ROAD)) {
        g->have_road = sfx_clip_from_bank(&g->road, &bank, 4);
        sfx_bank_close(&bank);
    }
    if (open_bank(&bank, dataroot, SFG_BANK_SHIFT)) {
        g->have_shift = sfx_clip_from_bank(&g->up, &bank, 0) &&
                        sfx_clip_from_bank(&g->down, &bank, 1);
        sfx_bank_close(&bank);
    }
    if (sfg_groups(g)) {
        g->effects = sfx_player_create(out_rate);
        g->tires = sfx_player_create(out_rate);
    }
    if (!g->effects || !g->tires) { sfg_destroy(g); return NULL; }
    return g;
}

void sfg_destroy(SfxGame *g)
{
    if (!g) return;
    sfx_player_destroy(g->effects);  /* voices borrow the clips */
    sfx_player_destroy(g->tires);
    for (int i = 0; i < g->count; i++) sfx_clip_free(&g->impact[i]);
    sfx_clip_free(&g->skid); sfx_clip_free(&g->road);
    sfx_clip_free(&g->up); sfx_clip_free(&g->down);
    free(g);
}

unsigned sfg_groups(const SfxGame *g) {
    return g ? (g->count ? SFG_HAS_IMPACT : 0u) | (g->have_skid ? SFG_HAS_SKID : 0u) |
               (g->have_road ? SFG_HAS_ROAD : 0u) | (g->have_shift ? SFG_HAS_SHIFT : 0u) : 0u;
}
int sfg_clip_count(const SfxGame *g) { return g ? g->count : 0; }

static float clamp01(float x)
{
    return !(x > 0) ? 0 : x > 1 ? 1 : x;
}

void sfg_render(SfxGame *g, const SfgInput *in, int16_t *out, int n)
{
    if (!g || !in || !out || n <= 0) return;
    float master = clamp01(in->master);
    float sfx_volume = clamp01(in->sfx_volume), tire_volume = clamp01(in->tire_volume);
    if (!master) {
        sfx_stop_all(g->effects); sfx_stop_all(g->tires); g->last_gear = in->gear;
        g->vskid = g->vroad = g->skid_quiet = 0; return;
    }
    if (!sfx_volume) sfx_stop_all(g->effects);
    if (sfx_volume && g->count && in->hit > 0) {
        /* Cycle through decodable clips without inventing material or severity
         * assignments. Preserve recorded pitch; cap peak gain at .4. */
        sfx_play(g->effects, &g->impact[g->next],
                 .4f * clamp01(in->hit / .45f), 1.0f, 0);
        g->next = (g->next + 1) % g->count;
    }
    if (g->have_skid) {
        float s = clamp01(in->skid / .35f);
        if (s > .02f) {
            if (!sfx_active(g->tires, g->vskid)) g->vskid = sfx_play(g->tires, &g->skid, 0, 1, 1);
            sfx_set(g->tires, g->vskid, in->skid_gain * .707f * s, .9f + .2f * s);
            g->skid_quiet = 0;
        } else if (sfx_active(g->tires, g->vskid)) {
            if (g->skid_quiet++ == 0) sfx_set(g->tires, g->vskid, 0, 1);
            else { sfx_stop(g->tires, g->vskid); g->vskid = g->skid_quiet = 0; }
        }
    }
    if (g->have_road) {
        float r = clamp01(in->road / .35f);
        if (!sfx_active(g->tires, g->vroad)) g->vroad = sfx_play(g->tires, &g->road, 0, 1, 1);
        sfx_set(g->tires, g->vroad, in->road_gain * .707f * r,
                .75f + .5f * clamp01(in->speed / 78.0f));
    }
    if (sfx_volume && g->have_shift && in->gear > 0 && g->last_gear > 0 && in->gear != g->last_gear)
        sfx_play(g->effects, in->gear > g->last_gear ? &g->up : &g->down,
                 (.45f * 11000.0f / 32768.0f), 1, 0);
    g->last_gear = in->gear;
    sfx_mix_s16_gain(g->tires, out, n, master * tire_volume);
    sfx_mix_s16_gain(g->effects, out, n, master * sfx_volume);
}
