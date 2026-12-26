#include "boot_sequence.h"
#include "movie_screen.h"
#include "rhi.h"

int boot_sequence_play(const char *dataroot, SDL_AudioDeviceID device) {
    static const char *const movies[] = {"ealogo_en", "THX_logo", "PSA_en", "FMVOpening"};
    unsigned i;
    for (i = 0; i < sizeof movies / sizeof movies[0]; i++) {
        MovieScreen *movie = ms_open(dataroot, movies[i]);
        if (!movie) continue;
        ms_audio(movie, device);
        while (!ms_finished(movie)) {
            SDL_Event event;
            RhiFrameInfo frame;
            RhiResult result;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_QUIT ||
                    (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE)) {
                    ms_close(movie);
                    return 0;
                }
                ms_pump_event(movie, &event);
            }
            if (!ms_step(movie)) break;
            result = rhi_frame_begin(&frame);
            if (result == RHI_ERR_SKIP_FRAME) { SDL_Delay(10); continue; }
            if (result != RHI_OK) break;
            ms_draw(movie);
            rhi_frame_end();
            SDL_Delay(1);
        }
        ms_close(movie);
    }
    return 1;
}
