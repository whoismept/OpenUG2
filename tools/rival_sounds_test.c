/* rival-sounds-test: the other cars' engines and nitrous in the driving mix, with the player's own files. No device. */
#include <assert.h>
#include "../src/audio.c"
void music_player_render(struct MusicPlayer *p, int16_t *o, int n) { (void)p; (void)o; (void)n; }   /* no music here */
static int16_t out[44100];
static double level(float seconds) {   /* RMS of the mix over this long */
    double sum = 0; long n = 0;
    for (float t = 0; t < seconds; t += .01f) {
        driving_audio_cb(NULL, (Uint8 *)out, 441 * 2);
        for (int i = 0; i < 441; i++) { sum += (double)out[i] * out[i]; n++; }
    }
    return sqrt(sum / n);
}
static void hear(float metres, int nitrous) {
    AudioRival r = { .rpm = 5000, .load = 1, .gain = engine_voice_gain(metres) * .5f, .pitch = 1, .nitrous = nitrous };
    rival_voice[0].now = r;
}
int main(int argc, char **argv) {
    if (argc < 2) { puts("SKIP: no game data"); return 0; }
    assert(gin_open(argv[1], "240SX", &rival_voice[0].gin) == 2 && !gin_open(argv[1], "NOSUCHCAR", &rival_voice[1].gin));
    assert(audio_load_ginsu_sweeps(argv[1], "SUPRA") == 2);
    g_engine.master_volume = 0; g_road_vol = g_skid = 0; g_engine.target_rpm = 5000; g_engine.load = 1;
    double silent = level(1); assert(silent < 2);
    hear(3, 0); level(.5f); double close = level(1);
    hear(12, 0); level(.5f); double mid = level(1);
    hear(40, 0); level(.5f); double distant = level(1);
    hear(120, 0); level(1); double gone = level(1);
    g_engine.master_volume = .5f; double own = level(1); g_engine.master_volume = 0; level(.2f);
    printf("  rms: own %.0f, rival at 3 m %.0f, 12 m %.0f, 40 m %.0f, 120 m %.0f\n", own, close, mid, distant, gone);
    assert(close > .3 * own && close < 1.6 * own && mid < .6 * close && distant < .3 * close && distant > gone && gone < 2);
    rival_nitro = car_sounds_create(argv[1], 44100); assert(rival_nitro);
    hear(3, 1); level(.6f); double burning = level(1); hear(3, 0); level(3); double after = level(1);
    printf("  with nitrous %.0f, after it %.0f\n", burning, after); assert(burning > 1.02 * after && fabs(after - close) < .15 * close);
    int peak = 0, jump = 0; hear(3, 1); for (int t = 0; t < 300; t++) { rival_voice[0].now.rpm = 2000 + t * 15; driving_audio_cb(NULL, (Uint8 *)out, 882);
        for (int i = 1; i < 441; i++) { peak = abs(out[i]) > peak ? abs(out[i]) : peak; int d = abs(out[i] - out[i-1]); jump = d > jump ? d : jump; } }
    printf("  revving up: peak %d, largest step %d\n", peak, jump); assert(peak < 32000 && jump < 16000);
    Ginsu20State before = g_engine.gin; audio_player_car(0, argv[1], "CELICA");
    assert(g_engine.gin.has_gin_data && g_engine.gin.accel_sweep.samples != before.accel_sweep.samples); level(.2f);
    audio_player_car(0, argv[1], "NOSUCHCAR"); assert(!g_engine.gin.has_gin_data); level(.2f);
    rival_sounds_stop(0); assert(!rival_nitro && !rival_voice[0].gin.has_gin_data); level(.1f);
    puts("rival-sounds-test: ok"); return 0;
}
