/* engine-voice-test: every car finds a recording of its own, and rivals' engines turn at sensible speeds. */
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include "engine_voice.h"
int main(int argc, char **argv) {
    assert(engine_voice_match("240SX", "GIN_Nissan_240SX.gin", 0) && engine_voice_match("240SX", "GIN_240SX_Decel.gin", 1));
    assert(!engine_voice_match("240SX", "GIN_240SX_Decel.gin", 0) && !engine_voice_match("240SX", "readme_240SX.txt", 0));
    assert(engine_voice_match("impreza" "wrx", "GIN_WRXSTi_Pull_09.gin", 0) && !engine_voice_match("CELICA", "GIN_Nissan_240SX.gin", 0));
    assert(!engine_voice_match("", "GIN_Hummer.gin", 0));
    const float ratio[] = {3.3f, 1.95f, 1.35f, 1, .8f}; int gear = 0; float last = 0, top = 0;
    for (float v = 0; v < 70; v += .1f) {
        int was = gear; float rpm = engine_voice_rpm(ratio, 5, 4, .31f, 900, 6500, v, &gear);
        assert(rpm >= 900 && rpm < 6700 && gear >= was && (gear > was || rpm >= last - .1f)); last = rpm; top = fmaxf(top, rpm);
    }
    assert(gear == 5 && top > 6300);
    for (float v = 70; v > 0; v -= .1f) { int was = gear; engine_voice_rpm(ratio, 5, 4, .31f, 900, 6500, v, &gear); assert(gear <= was); }
    assert(gear == 1 && engine_voice_rpm(ratio, 0, 4, .31f, 900, 6500, 30, &gear) == 900);
    assert(engine_voice_gain(2) == 1 && engine_voice_gain(12) == .5f && engine_voice_gain(90) == 0 && engine_voice_gain(NAN) == 0);
    assert(engine_voice_doppler(30) > 1.05f && engine_voice_doppler(-30) < .95f && engine_voice_doppler(0) == 1);
    if (argc > 1) {
        static const char *const cars[] = { "PEUGOT","FOCUS","COROLLA","240SX","MIATA","CIVIC","PEUGOT106","CORSA","HUMMER","NAVIGATOR","ESCALADE",
            "TIBURON","SENTRA","CELICA","IS300","SUPRA","GOLF","A3","RSX","ECLIPSE","TT","RX8","350Z","G35","3000GT","GTO","MUSTANGGT","SKYLINE",
            "LANCEREVO8","RX7","IMPREZAWRX","NEON" };
        char path[1024]; snprintf(path, sizeof path, "%s/SOUND/ENGINE", argv[1]);
        for (size_t c = 0; c < sizeof cars / sizeof *cars; c++) {
            DIR *d = opendir(path); if (!d) { puts("SKIP: no game data"); return 0; }
            struct dirent *e; char on[256] = "", off[256] = "";
            while ((e = readdir(d))) for (int k = 0; k < 2; k++) if (engine_voice_match(cars[c], e->d_name, k)) {
                char *best = k ? off : on; if (!*best || strlen(e->d_name) < strlen(best)) snprintf(best, 256, "%s", e->d_name);
            }
            closedir(d); printf("  %-11s %-34s %s\n", cars[c], on, off); assert(*on);
        }
    }
    puts("engine-voice-test: ok"); return 0;
}
