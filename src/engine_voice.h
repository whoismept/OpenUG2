/* Which of the game's engine recordings a car speaks with, and how fast a rival's engine turns. Pure;
   tools/engine_voice_test.c drives it. PROVENANCE[ENG-SOUND-01]. */
#ifndef OPENUG2_ENGINE_VOICE_H
#define OPENUG2_ENGINE_VOICE_H
#include <ctype.h>
#include <math.h>
#include <string.h>

/* The game's own table of cars and recordings is not in its data files. The recordings carry the name of the car they were
   made from; a car's own name in one decides, and here are those that need telling: `on` the throttle and `off` it. */
typedef struct { const char *car, *on, *off; int own; } EngineVoice;   /* own: the same model or its maker's; 0 a relative */
static const EngineVoice engine_voice[] = {
    { "CELICA", "TOYOTA_GTS", "TOYOTA_GTS", 1 },      { "COROLLA", "TRUENO", "TRUENO", 1 },
    { "IMPREZAWRX", "WRXSTI", "WRX_STI", 1 },         { "MUSTANGGT", "MUSTANG_DRAG", "MUSTANG_DRAG", 1 },
    { "RSX", "ACURA_ITR", "ACURA_ITR", 1 },           { "GOLF", "VR6_JETTA_M4", "JETTA_M4", 1 },
    { "CIVIC", "HONDA_PRELUDE", "HONDA_PRELUDE", 1 }, { "NAVIGATOR", "BRONCO", "BRONCO", 1 },
    { "SENTRA", "NISSAN_240SX", "240SX", 1 },         { "A3", "DRAG_GTI", "DRAG_GTI", 1 },
    { "TT", "GTI_PULL", "GTI_01B", 1 },               { "SUPRA", "SKYLINE", "300ZX", 0 },
    { "IS300", "300ZX", "300ZX", 0 },                 { "3000GT", "300ZX", "300ZX", 0 },
    { "LANCEREVO8", "MITSECLIPSE", "ECLIPSE_2000", 1 }, { "GTO", "MUSTANG_NSCR", "NASCAR", 0 },
    { "TIBURON", "PROTEGE_RAMP_V2", "PROTEGE_V2", 0 }, { "NEON", "PROTEGE_RAMP_LEV2", "PROTEGE_LEV2", 0 },
    { "ESCALADE", "CAYENNE", "CAYENNE", 0 },          { "PEUGOT", "SCIROCCO", "SCIROCCO", 0 },
    { "PEUGOT106", "VW_CABRIOLET", "VW_CAB", 0 },     { "CORSA", "SCIROCCO", "SCIROCCO", 0 },
};
/* Whether the recording `file` is this car's, `coast` for the one off the throttle. */
static inline int engine_voice_match(const char *car, const char *file, int coast) {
    char name[256], want[64]; size_t n = strlen(file), c = strlen(car);
    if (n < 5 || n >= sizeof name || !c || c >= sizeof want) return 0;
    for (size_t i = 0; i <= n; i++) name[i] = (char)toupper((unsigned char)file[i]);
    for (size_t i = 0; i <= c; i++) want[i] = (char)toupper((unsigned char)car[i]);
    if (strncmp(name, "GIN_", 4) || strcmp(name + n - 4, ".GIN")) return 0;
    if ((strstr(name, "DCL") || strstr(name, "DECEL")) != (coast != 0)) return 0;
    const char *key = want;
    for (size_t i = 0; i < sizeof engine_voice / sizeof *engine_voice; i++)
        if (!strcmp(engine_voice[i].car, want)) key = coast ? engine_voice[i].off : engine_voice[i].on;
    return strstr(name, key) != NULL;
}

/* A rival's engine speed from its road speed (m/s) and own gears: changes up at the red line, down when the lower gear
   would turn at under three quarters of it. `gear` is kept by the caller, from 1. */
static inline float engine_voice_rpm(const float *ratio, int gears, float final, float radius, float idle, float redline, float speed, int *gear) {
    if (gears < 1 || !(radius > 0) || !(final > 0) || !(redline > idle)) return idle;
    float wheel = fabsf(speed) / (6.2831853f * radius) * 60 * final;
    if (*gear < 1) *gear = 1;
    if (*gear > gears) *gear = gears;
    while (*gear < gears && wheel * ratio[*gear - 1] > redline) ++*gear;
    while (*gear > 1 && wheel * ratio[*gear - 2] < .75f * redline) --*gear;
    return fmaxf(idle, fminf(redline * 1.03f, wheel * ratio[*gear - 1]));
}
/* Loudness by distance, 1 at the player's own bumper; and what the way it comes or goes does to the pitch. Choices. */
#define ENGINE_VOICE_NEAR_M 6.0f
#define ENGINE_VOICE_FAR_M 90.0f
static inline float engine_voice_gain(float metres) {
    if (!(metres < ENGINE_VOICE_FAR_M)) return 0;
    float g = ENGINE_VOICE_NEAR_M / fmaxf(ENGINE_VOICE_NEAR_M, metres), fade = (ENGINE_VOICE_FAR_M - metres) / 30;
    return g * (fade < 1 ? fade : 1);
}
static inline float engine_voice_doppler(float closing) { return 340 / (340 - fmaxf(-60, fminf(60, closing))); }
#endif
