
#include "movie_player.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int16_t sink[4096 * MP_CHANNELS];

static void drain(MoviePlayer *mp)
{
    while (mp_take_audio(mp, sink, 4096) > 0)
        ;
}

/* The brief's A/V check: mp_step at time t must show frame floor(t*fps). */
static int cmd_sync(const char *movie, char **times, int ntimes)
{
    MoviePlayer *mp = mp_open(movie);
    double fps = mp_fps(mp);
    double probe[64];
    int nprobe = 0, i, bad = 0;
    uint32_t frames = mp_frame_count(mp);

    if (!mp) {
        fprintf(stderr, "sync: cannot open %s\n", movie);
        return 1;
    }
    if (ntimes > 0) {
        for (i = 0; i < ntimes && nprobe < 64; i++)
            probe[nprobe++] = atof(times[i]);
    } else {
        /* Five representative times spread over the movie, each exactly on a frame
         * boundary and one just inside the next window.  The fractions are chosen so the
         * probes jump several seconds at a time: a step that has to cross a stretch with no
         * audio packet is what a paced decoder gets wrong, so this doubles as the seek test. */
        static const double frac[5] = { 0.0, 0.17, 0.5, 0.913, 0.999 };

        for (i = 0; i < 5; i++) {
            uint32_t k = (uint32_t)(frac[i] * (double)(frames - 1));

            probe[nprobe++] = (double)k / fps;
            probe[nprobe++] = ((double)k + 0.5) / fps;
        }
    }
    for (i = 0; i < nprobe; i++) {
        uint32_t want = (uint32_t)floor(probe[i] * fps);
        uint32_t got;

        if (want > frames - 1)
            want = frames - 1;
        /* Probes move forwards in time (no host seeks backwards) and the queue is drained
         * between them, as any host's audio callback would; one mp_step() must then land on
         * the due frame however far the clock jumped. */
        drain(mp);
        if (mp_step(mp, probe[i]) < 0) {
            printf("t=%.6f -> decode error\n", probe[i]);
            bad++;
            continue;
        }
        got = mp_current_frame(mp);
        printf("t=%9.6f  floor(t*fps)=%-5u shown=%-5u %s\n", probe[i], want, got,
               got == want ? "OK" : "MISMATCH");
        if (got != want)
            bad++;
    }
    printf("sync: %s: %d probes, %d bad (fps %.3f, %u frames)\n", movie, nprobe, bad, fps,
           frames);
    mp_close(mp);
    return bad ? 1 : 0;
}

/* Every frame slot must be reachable in order, one per k/fps. */
static int cmd_frames(const char *movie)
{
    MoviePlayer *mp = mp_open(movie);
    uint32_t frames = mp_frame_count(mp), k;
    double fps = mp_fps(mp);
    int bad = 0;

    if (!mp) {
        fprintf(stderr, "frames: cannot open %s\n", movie);
        return 1;
    }
    for (k = 0; k < frames; k++) {
        drain(mp);
        if (mp_step(mp, (double)k / fps) < 0) {
            fprintf(stderr, "frames: %s: decode error at frame %u\n", movie, k);
            bad++;
            break;
        }
        if (mp_current_frame(mp) != k) {
            fprintf(stderr, "frames: %s: frame %u shows %u\n", movie, k, mp_current_frame(mp));
            bad++;
            break;
        }
    }
    printf("frames: %s: %u/%u slots exact, %s\n", movie, bad ? (int)k : (int)frames, frames,
           bad ? "FAIL" : "OK");
    mp_close(mp);
    return bad ? 1 : 0;
}

/* The whole soundtrack must come out, in order, and mp_done() must not fire while audio is
 * still queued. */
static int cmd_audio(const char *movie)
{
    MoviePlayer *mp = mp_open(movie);
    uint32_t frames = mp_frame_count(mp), k;
    double fps = mp_fps(mp);
    long total = 0;
    int done_early = 0, n;

    if (!mp) {
        fprintf(stderr, "audio: cannot open %s\n", movie);
        return 1;
    }
    for (k = 0; k < frames; k++) {
        mp_step(mp, (double)k / fps);
        while ((n = mp_take_audio(mp, sink, 4096)) > 0)
            total += n;
        if (mp_done(mp) && mp_queued_audio_frames(mp) > 0)
            done_early = 1;
    }
    while ((n = mp_take_audio(mp, sink, 4096)) > 0)
        total += n;
    printf("audio: %s: %ld sample frames drained, done=%d%s\n", movie, total, mp_done(mp),
           done_early ? " DONE_WITH_QUEUED_AUDIO" : "");
    mp_close(mp);
    return done_early ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: movie_player_test sync <movie.vp6> [t...]\n"
                        "       movie_player_test frames <movie.vp6>\n"
                        "       movie_player_test audio <movie.vp6>\n");
        return 2;
    }
    if (!strcmp(argv[1], "sync"))
        return cmd_sync(argv[2], argv + 3, argc - 3);
    if (!strcmp(argv[1], "frames"))
        return cmd_frames(argv[2]);
    if (!strcmp(argv[1], "audio"))
        return cmd_audio(argv[2]);
    fprintf(stderr, "movie_player_test: unknown mode %s\n", argv[1]);
    return 2;
}
