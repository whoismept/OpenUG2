/* Audio underruns of the movie ring (src/movie_pcm.h) against a simulated main loop whose video
 * path is slow, in microsecond steps. The callback takes 1024 samples at 44.1 kHz. */
#include "movie_pcm.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* loop_ms: one decode/draw iteration; hitch_ms: one longer stall every second. lead 0 = only the
 * sound of the pictures decoded so far is available, as the old single-cursor player gave. */
static long run(int loop_ms, int hitch_ms, int demux_ahead)
{
    static MoviePcm ring;
    static int16_t chunk[512 * 2], out[1024];
    const long long cb = 1024LL * 1000000 / 44100;
    long long now = 0, next_cb = 0, next_pump = 0, next_hitch = 1000000, taken = 0;
    memset(&ring, 0, sizeof ring);
    while (now < 20000000) {
        if (now >= next_pump) {
            long long ready = demux_ahead ? 1LL << 30 : (now / 40000 + 1) * 1280;   /* 25 fps */
            int room;
            while ((room = mpcm_room(&ring)) > 0 && taken < ready) {
                int n = room < 512 ? room : 512;
                if (n > ready - taken) n = (int)(ready - taken);
                mpcm_push(&ring, chunk, n);
                taken += n;
            }
            long long step = loop_ms * 1000LL;
            if (hitch_ms && now >= next_hitch) { step = hitch_ms * 1000LL; next_hitch += 1000000; }
            next_pump = now + step;
        }
        if (now >= next_cb) { mpcm_fill(&ring, out, 1024, 32000, 44100); next_cb += cb; }
        now = next_cb < next_pump ? next_cb : next_pump;
    }
    return ring.underruns;
}

int main(void)
{
    /* Callback partitioning must not change the resampling phase. */
    static MoviePcm whole, split;
    int16_t input[2048], a[500], b[500];
    for (int i = 0; i < 2048; i++) input[i] = (int16_t)(i * 13 - 12000);
    mpcm_push(&whole, input, 1024); mpcm_push(&split, input, 1024);
    mpcm_fill(&whole, a, 500, 32000, 44100);
    for (int i = 0; i < 500; i++) mpcm_fill(&split, b + i, 1, 32000, 44100);
    assert(!memcmp(a, b, sizeof a));
    assert(whole.tail == split.tail && whole.fraction == split.fraction);
    /* Stream counters must work beyond the Windows 32-bit long range. */
    memset(&whole, 0, sizeof whole);
    whole.head = whole.tail = INT64_C(1) << 32;
    mpcm_push(&whole, input, 1024);
    mpcm_fill(&whole, a, 500, 32000, 44100);
    assert(whole.tail > (INT64_C(1) << 32) && mpcm_room(&whole) > 0);
    static const int cases[][2] = { {16, 0}, {40, 200}, {100, 0}, {200, 400} };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
        long before = run(cases[i][0], cases[i][1], 0), after = run(cases[i][0], cases[i][1], 1);
        printf("movie pcm: loop %d ms hitch %d ms: underruns without look-ahead %ld, with %ld\n",
               cases[i][0], cases[i][1], before, after);
        assert(after == 0);
    }
    assert(run(16, 900, 1) > 0);   /* the counter sees a stall longer than the lead */
    puts("movie pcm: ok");
    return 0;
}
