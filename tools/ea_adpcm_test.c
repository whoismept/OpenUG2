
#include "ea_adpcm.h"
#include "ea_movie.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Output buffer capacity, in samples per channel (one audio packet + margin). */
#define PCM_CAP 8192

/* Decode one movie, streaming PCM to `out` (may be NULL).  If `ref` is non-NULL each
 * sample is compared against it.  Returns 0 on success (or full match), non-zero on a
 * decode error or any mismatch/length difference.  *samples receives the total produced
 * (all channels summed). */
static int run_decode(const char *movie_path, FILE *out, FILE *ref, long *samples)
{
    ea_movie *m = ea_movie_open_file(movie_path);
    ea_adpcm_state st;
    ea_packet p;
    int16_t pcm[PCM_CAP * 2];
    long total = 0;
    int bad = 0, result;

    if (!m) {
        fprintf(stderr, "ea_adpcm_test: cannot open %s\n", movie_path);
        return 2;
    }

    ea_adpcm_r3_reset(&st, 2); /* NFSU2 movies are stereo 32 kHz */

    while ((result = ea_movie_next(m, &p)) == 1) {
        int n, i;
        if (p.type != EA_PKT_AUDIO_DATA)
            continue;

        n = ea_adpcm_r3_decode(&st, p.data, p.size, pcm, PCM_CAP * 2);
        if (n < 0) {
            fprintf(stderr, "ea_adpcm_test: decode error in %s at chunk offset %zu "
                            "(size %u)\n", movie_path, p.file_offset, p.size);
            bad = 1;
            break;
        }

        if (out) {
            if (fwrite(pcm, sizeof(int16_t), (size_t)n * 2, out) != (size_t)n * 2) {
                fprintf(stderr, "ea_adpcm_test: write error\n");
                bad = 1;
                break;
            }
        }

        if (ref) {
            int16_t refbuf[PCM_CAP * 2];
            size_t got = fread(refbuf, sizeof(int16_t), (size_t)n * 2, ref);
            if (got != (size_t)n * 2) {
                fprintf(stderr, "ea_adpcm_test: %s reference shorter at sample %ld "
                                "(wanted %d, got %zu)\n", movie_path, total, n * 2, got);
                bad = 1;
                break;
            }
            for (i = 0; i < n * 2; i++) {
                if (pcm[i] != refbuf[i]) {
                    fprintf(stderr, "ea_adpcm_test: MISMATCH %s sample %ld: got %d want %d\n",
                            movie_path, total + i, pcm[i], refbuf[i]);
                    bad = 1;
                    goto done;
                }
            }
        }
        total += (long)n * 2;
    }

done:
    if (result < 0) bad = 1;
    /* In cmp mode also require the reference has no trailing samples left. */
    if (ref && !bad) {
        int16_t extra;
        if (fread(&extra, sizeof(int16_t), 1, ref) == 1) {
            fprintf(stderr, "ea_adpcm_test: %s reference longer than our decode "
                            "(ours %ld samples)\n", movie_path, total);
            bad = 1;
        }
    }

    ea_movie_close(m);
    *samples = total;
    return bad;
}

int main(int argc, char **argv)
{
    const char *mode;
    FILE *out = NULL, *ref = NULL;
    int rc;
    long samples = 0;
    clock_t t0, t1;

    if (argc < 3) {
        fprintf(stderr, "usage: ea_adpcm_test decode <movie.vp6> <out.raw>\n"
                        "       ea_adpcm_test cmp <movie.vp6> <ref.raw> [-v]\n");
        return 2;
    }
    mode = argv[1];

    t0 = clock();
    if (strcmp(mode, "decode") == 0) {
        out = argc > 3 ? fopen(argv[3], "wb") : NULL;
        if (argc > 3 && !out) {
            fprintf(stderr, "ea_adpcm_test: cannot write %s\n", argv[3]);
            return 2;
        }
        rc = run_decode(argv[2], out, NULL, &samples);
        if (out) fclose(out);
    } else if (strcmp(mode, "cmp") == 0) {
        if (argc < 4) {
            fprintf(stderr, "usage: ea_adpcm_test cmp <movie.vp6> <ref.raw> [-v]\n");
            return 2;
        }
        ref = fopen(argv[3], "rb");
        if (!ref) {
            fprintf(stderr, "ea_adpcm_test: cannot read %s\n", argv[3]);
            return 2;
        }
        rc = run_decode(argv[2], NULL, ref, &samples);
        fclose(ref);
    } else {
        fprintf(stderr, "ea_adpcm_test: unknown mode '%s'\n", mode);
        return 2;
    }
    t1 = clock();

    if (!rc) {
        double secs = (t1 - t0) / (double)CLOCKS_PER_SEC;
        double rate = secs > 0 ? (samples / 2.0) / secs : 0.0;
        fprintf(stderr, "ea_adpcm_test: %s %s: %ld samples, %.0f samples/s/ch\n",
                mode, argv[2], samples, rate);
    }
    return rc ? 1 : 0;
}
