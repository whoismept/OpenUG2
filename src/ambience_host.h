/* The player's turbo, the wind, the rain and passing traffic, from the game's recordings. Included by the audio host, which
   serializes everything here with its callback. PROVENANCE[ENV-SOUND-01] */
#ifndef OPENUG2_AMBIENCE_HOST_H
#define OPENUG2_AMBIENCE_HOST_H
enum { AMB_WIND, AMB_RAIN, AMB_CAR_A, AMB_CAR_B, AMB_LOOPS };
typedef struct {
    SfxPlayer *mix, *turbo_mix;
    SfxBank bank[3], turbo; SfxClip loop[AMB_LOOPS], whistle, valve[3];
    int voice[AMB_LOOPS], whistle_voice, valve_next, has_turbo; char turbo_name[40];
} Ambience;
static Ambience *ambience; static AudioAmbience ambience_now;

static int amb_clip(SfxBank *b, const char *root, const char *file, int index, SfxClip *c) {
    char path[1024];
    if (!b->file) { snprintf(path, sizeof path, "%s/SOUND/%s", root, file); if (!sfx_bank_open_file(b, path)) return 0; }
    return sfx_clip_from_bank(c, b, index);
}
static void ambience_free(Ambience *a) {
    if (!a) return;
    sfx_player_destroy(a->mix); sfx_player_destroy(a->turbo_mix);
    for (int i = 0; i < AMB_LOOPS; i++) sfx_clip_free(&a->loop[i]);
    sfx_clip_free(&a->whistle); for (int i = 0; i < 3; i++) sfx_clip_free(&a->valve[i]);
    for (int i = 0; i < 3; i++) sfx_bank_close(&a->bank[i]);
    sfx_bank_close(&a->turbo); free(a);
}
/* Game thread. `turbo` names the fitted turbo's file in SOUND/TURBO, NULL without one. Cheap when nothing changed. */
void audio_ambience_load(SDL_AudioDeviceID device, const char *root, const char *turbo) {
    if (!device || (ambience && !strcmp(ambience->turbo_name, turbo ? turbo : ""))) return;
    Ambience *a = calloc(1, sizeof *a);
    if (!a) return;
    a->mix = sfx_player_create(44100); a->turbo_mix = sfx_player_create(44100);
    amb_clip(&a->bank[0], root, "IG_GLOBAL/WIND_00_MB.abk", 0, &a->loop[AMB_WIND]);
    amb_clip(&a->bank[1], root, "IG_GLOBAL/FX_Rain_MB.abk", 0, &a->loop[AMB_RAIN]);
    for (int i = 0; i < 2; i++) amb_clip(&a->bank[2], root, "IG_GLOBAL/TRAFFIC_MB.abk", i, &a->loop[AMB_CAR_A + i]);
    snprintf(a->turbo_name, sizeof a->turbo_name, "%s", turbo ? turbo : "");
    if (turbo) {
        char file[64]; snprintf(file, sizeof file, "TURBO/%s", turbo);
        a->has_turbo = amb_clip(&a->turbo, root, file, 0, &a->whistle);
        for (int i = 0; i < 3; i++) a->has_turbo &= amb_clip(&a->turbo, root, file, i + 1, &a->valve[i]);
    }
    SDL_LockAudioDevice(device);
    Ambience *old = ambience; ambience = a->mix && a->turbo_mix ? a : NULL;
    SDL_UnlockAudioDevice(device);
    if (!ambience) ambience_free(a);
    ambience_free(old);
}
void audio_ambience_input(SDL_AudioDeviceID device, const AudioAmbience *now) {
    if (!device) return;
    SDL_LockAudioDevice(device);
    int valve = ambience_now.valve;
    ambience_now = now ? *now : (AudioAmbience){0};
    if (valve) ambience_now.valve = 1;                        /* not heard yet */
    if (!now) { ambience_now.valve = 0; if (ambience) { sfx_stop_all(ambience->mix); sfx_stop_all(ambience->turbo_mix); } }
    SDL_UnlockAudioDevice(device);
}
static void ambience_stop(SDL_AudioDeviceID device) {
    if (device) SDL_LockAudioDevice(device);
    Ambience *old = ambience; ambience = NULL; memset(&ambience_now, 0, sizeof ambience_now);
    if (device) SDL_UnlockAudioDevice(device);
    ambience_free(old);
}
static void amb_loop(SfxPlayer *mix, const SfxClip *c, int *voice, float gain, float pitch) {
    if (!c->pcm) return;
    if (gain > .002f && !sfx_active(mix, *voice)) *voice = sfx_play(mix, c, 0, pitch, 1);
    if (sfx_active(mix, *voice)) { if (gain > .002f) sfx_set(mix, *voice, gain, pitch); else { sfx_stop(mix, *voice); *voice = 0; } }
}
/* Levels are choices, set against the engine: its recordings leave the synthesizer at 11000 of 32767. */
static void ambience_render(int16_t *out, int n, float effects, float engine) {
    Ambience *a = ambience; const AudioAmbience *q = &ambience_now;
    if (!a) return;
    float fast = fminf(1, q->mps / 75), scale = 11000.f / 32767.f;
    amb_loop(a->mix, &a->loop[AMB_WIND], &a->voice[AMB_WIND], .5f * fast * fast, .8f + .4f * fast);
    amb_loop(a->mix, &a->loop[AMB_RAIN], &a->voice[AMB_RAIN], .6f * fminf(1, q->rain), 1);
    for (int i = 0; i < 2; i++) amb_loop(a->mix, &a->loop[AMB_CAR_A + i], &a->voice[AMB_CAR_A + i], .18f * q->car[i].gain, q->car[i].pitch);
    sfx_mix_s16_gain(a->mix, out, n, effects * scale);
    if (a->has_turbo) {
        amb_loop(a->turbo_mix, &a->whistle, &a->whistle_voice, .38f * q->spin * q->spin, .7f + .5f * q->spin);
        if (q->valve) sfx_play(a->turbo_mix, &a->valve[a->valve_next++ % 3], .7f, 1, 0);
        sfx_mix_s16_gain(a->turbo_mix, out, n, engine * scale);
    }
    ambience_now.valve = 0;
}
#endif
