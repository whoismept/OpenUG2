/* The other cars' engines and nitrous, by distance. Included by the audio host, which serializes everything here with its
   callback. PROVENANCE[ENG-SOUND-01] */
#ifndef OPENUG2_RIVAL_SOUNDS_HOST_H
#define OPENUG2_RIVAL_SOUNDS_HOST_H
typedef struct { Ginsu20State gin; char car[32]; float rpm, load, gain; AudioRival now; } RivalVoice;
static RivalVoice rival_voice[AUDIO_RIVALS];
static CarSounds *rival_nitro; static float rival_nitro_gain;

/* Game thread. Loads outside the lock, then swaps; an empty name silences the voice. */
void audio_rival_car(SDL_AudioDeviceID device, const char *root, int k, const char *car) {
    if (!device || k < 0 || k >= AUDIO_RIVALS || !car || !strcmp(rival_voice[k].car, car)) return;
    RivalVoice fresh = {0};
    snprintf(fresh.car, sizeof fresh.car, "%s", car);
    if (*car) gin_open(root, car, &fresh.gin);
    CarSounds *nitro = *car && !rival_nitro ? car_sounds_create(root, 44100) : NULL;
    SDL_LockAudioDevice(device);
    Ginsu20State old = rival_voice[k].gin;
    rival_voice[k] = fresh;
    if (nitro) rival_nitro = nitro;
    SDL_UnlockAudioDevice(device);
    gin_close(&old);
}
void audio_rivals_input(SDL_AudioDeviceID device, const AudioRival *cars, int n, int blocked) {
    if (!device) return;
    SDL_LockAudioDevice(device);
    for (int k = 0; k < AUDIO_RIVALS; k++) rival_voice[k].now = !blocked && k < n ? cars[k] : (AudioRival){0};
    if (blocked) { car_sounds_reset(rival_nitro); rival_nitro_gain = 0; for (int k = 0; k < AUDIO_RIVALS; k++) rival_voice[k].gain = 0; }
    SDL_UnlockAudioDevice(device);
}
static void rival_sounds_stop(SDL_AudioDeviceID device) {
    static RivalVoice old[AUDIO_RIVALS];
    if (device) SDL_LockAudioDevice(device);
    memcpy(old, rival_voice, sizeof old); memset(rival_voice, 0, sizeof rival_voice);
    CarSounds *nitro = rival_nitro; rival_nitro = NULL;
    if (device) SDL_UnlockAudioDevice(device);
    for (int k = 0; k < AUDIO_RIVALS; k++) gin_close(&old[k].gin);
    car_sounds_destroy(nitro);
}
/* One sample of all their engines, at the scale of the player's. */
static float rival_engines_sample(void) {
    float sum = 0;
    for (int k = 0; k < AUDIO_RIVALS; k++) {
        RivalVoice *v = &rival_voice[k];
        if (!v->gin.has_gin_data || (v->now.gain <= 0 && v->gain < .0005f)) continue;
        if (v->rpm < 1) v->rpm = v->now.rpm;
        v->rpm += (v->now.rpm - v->rpm) * .0002f;
        v->load += (v->now.load - v->load) * .0005f;
        v->gain += (v->now.gain - v->gain) * .0003f;
        sum += gin_sample(&v->gin, fmaxf(500, v->rpm), v->load, v->now.pitch > 0 ? v->now.pitch : 1) * v->gain;
    }
    return sum;
}
/* The nearest one's nitrous; the player's bus and levels, turned down by distance. */
static void rival_nitro_render(int16_t *out, int frames, float volume) {
    if (!rival_nitro) return;
    float want = 0;
    for (int k = 0; k < AUDIO_RIVALS; k++) if (rival_voice[k].now.nitrous) want = fmaxf(want, rival_voice[k].now.gain);
    if (want <= 0 && !rival_nitro->nos_on && !rival_nitro->nos_fading) { rival_nitro_gain = 0; return; }
    int16_t part[512];
    for (int at = 0; at < frames;) {
        int n = frames - at < 512 ? frames - at : 512;
        memset(part, 0, (size_t)n * sizeof *part);
        car_sounds_render(rival_nitro, want > 0, 0, volume, part, n);
        for (int i = 0; i < n; i++) {
            if (want > 0) rival_nitro_gain += (want - rival_nitro_gain) * .0005f;   /* the release rings out at the last level */
            float v = (float)out[at + i] + (float)part[i] * rival_nitro_gain * (11000.f / 32767.f);
            out[at + i] = (int16_t)(v > 32767.f ? 32767.f : v < -32768.f ? -32768.f : v);
        }
        at += n;
    }
}
#endif
