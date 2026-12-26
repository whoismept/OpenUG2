#include "boot_sequence.h"
#include "movie_screen.h"

int boot_sequence_play(const char *dataroot, SDL_AudioDeviceID device) {
    static const char *const movies[] = {"ealogo_en", "THX_logo", "PSA_en", "FMVOpening"};
    unsigned i;
    for (i = 0; i < sizeof movies / sizeof movies[0]; i++)
        if (!ms_play(ms_open(dataroot, movies[i]), device)) return 0;
    return 1;
}
