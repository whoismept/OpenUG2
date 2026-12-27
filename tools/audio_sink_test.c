/* Include the module to check the callback at the device format without a speaker. */
#include "../src/audio.c"
static void constant_sink(void *user, int16_t *out, int frames) {
    int16_t value = *(int16_t *)user;
    for (int i = 0; i < frames; i++) out[i] = value;
}
int main(void) {
    int16_t value = 1234, out[256];
    AudioSink sink = {constant_sink, &value};
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    SDL_AudioDeviceID device = audio_init(); assert(device);
    SDL_PauseAudioDevice(device, 1);
    audio_attach_sink(device, &sink);
    audio_cb(NULL, (Uint8 *)out, sizeof out);
    for (unsigned i = 0; i < sizeof out / sizeof *out; i++) assert(out[i] == value);
    audio_attach_sink(device, NULL);
    audio_cb(NULL, (Uint8 *)out, sizeof out);
    for (unsigned i = 0; i < sizeof out / sizeof *out; i++) assert(out[i] == 0);
    SDL_CloseAudioDevice(device); SDL_Quit();
    puts("audio sink: callback takeover and synth restoration passed");
    return 0;
}
