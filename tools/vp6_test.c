/* Standalone test tool for the EA movie reader and VP6 decoder.
 *   vp6_test scan <movie.vp6>...          container sanity (packet counts / sizes)
 *   vp6_test hdr <movie.vp6> [n]          per-frame VP6 header summary (first n frames)
 *   vp6_test decode <movie.vp6> [n] [out.yuv]   decode n frames (all if 0), optional raw yuv420p dump
 *   vp6_test cmp <movie.vp6> <ref.yuv> <n> [-v]  PSNR of our decode vs a reference yuv420p dump
 * Never reads or writes game data other than the file named on the command line. */
#include "ea_movie.h"
#include "vp6.h"
#include <math.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int cmd_scan(int argc, char **argv)
{
    int bad = 0, i;

    for (i = 0; i < argc; i++) {
        ea_movie *m = ea_movie_open_file(argv[i]);
        ea_packet p;
        uint32_t key = 0, delta = 0, adata = 0, other = 0;
        uint32_t vmax = 0, vmin = 0xffffffffu;
        uint64_t vbytes = 0, abytes = 0;
        int r;
        const char *base = strrchr(argv[i], '/');

        base = base ? base + 1 : argv[i];
        if (!m) {
            printf("%-20s OPEN FAILED\n", base);
            bad++;
            continue;
        }
        while ((r = ea_movie_next(m, &p)) > 0) {
            switch (p.type) {
            case EA_PKT_VIDEO_KEY:
            case EA_PKT_VIDEO_DELTA:
                if (p.type == EA_PKT_VIDEO_KEY)
                    key++;
                else
                    delta++;
                vbytes += p.size;
                if (p.size > vmax)
                    vmax = p.size;
                if (p.size < vmin)
                    vmin = p.size;
                break;
            case EA_PKT_AUDIO_DATA:
                adata++;
                abytes += p.size;
                break;
            default:
                other++;
                break;
            }
        }
        {
            int ok = (r == 0) && (key + delta == ea_movie_frame_count(m)) && key >= 1 &&
                     vmax <= ea_movie_max_chunk(m) + 8 && ea_movie_fps(m) > 1.0 &&
                     ea_movie_fps(m) < 121.0;
            printf("%-20s %4dx%-4d %6.3ffps hdr_frames=%-5u key=%-3u delta=%-5u audio=%-5u other=%u "
                   "vmin=%u vmax=%u(max_chunk=%u) vbytes=%llu abytes=%llu %s\n",
                   base, ea_movie_width(m), ea_movie_height(m), ea_movie_fps(m), ea_movie_frame_count(m),
                   key, delta, adata, other, vmin == 0xffffffffu ? 0 : vmin, vmax, ea_movie_max_chunk(m),
                   (unsigned long long)vbytes, (unsigned long long)abytes, ok ? "OK" : "BAD");
            if (!ok)
                bad++;
        }
        ea_movie_close(m);
    }
    printf("scan: %d files, %d bad\n", argc, bad);
    return bad ? 1 : 0;
}

static void dump_yuv(FILE *f, vp6 *d)
{
    int plane, y, w = vp6_width(d), h = vp6_height(d);
    for (plane = 0; plane < 3; plane++) {
        int st, pw = plane ? w / 2 : w, ph = plane ? h / 2 : h;
        const uint8_t *p = vp6_plane(d, plane, &st);
        for (y = 0; y < ph; y++)
            fwrite(p + (size_t)(ph - 1 - y) * st, 1, (size_t)pw, f);
    }
}

static int cmd_decode(int argc, char **argv, int hdr)
{
    ea_movie *m = ea_movie_open_file(argv[0]);
    long n = argc > 1 ? atol(argv[1]) : 0, cnt = 0, bad = 0;
    FILE *out = (!hdr && argc > 2) ? fopen(argv[2], "wb") : NULL;
    vp6 *d;
    ea_packet p;
    clock_t t0, t1;
    int result = 0;

    if (!m) {
        fprintf(stderr, "cannot open %s\n", argv[0]);
        return 1;
    }
    d = vp6_create();
    t0 = clock();
    while ((n <= 0 || cnt < n) && (result = ea_movie_next(m, &p)) > 0) {
        vp6_frame_info fi;
        int r;
        if (p.type != EA_PKT_VIDEO_KEY && p.type != EA_PKT_VIDEO_DELTA)
            continue;
        r = vp6_decode(d, p.data, p.size);
        vp6_get_info(d, &fi);
        if (r) {
            bad++;
            fprintf(stderr, "frame %ld: decode error %d\n", cnt, r);
        }
        if (hdr)
            printf("%ld %c q=%d ms=%d huff=%d ver=%d prof=%d rg=%d lf=%d auto=%d bic=%d mb=%dx%d intra=%d inter=%d 4mv=%d gold=%d size=%u\n",
                   cnt, fi.key ? 'K' : 'P', fi.q, fi.multistream, fi.use_huffman, fi.version, fi.profile,
                   fi.refresh_golden, fi.loop_filter, fi.auto_select, fi.bicubic, fi.mb_w, fi.mb_h, fi.mb_intra,
                   fi.mb_inter, fi.mb_4mv, fi.mb_golden, p.size);
        if (out && !r)
            dump_yuv(out, d);
        cnt++;
    }
    if (result < 0 || (n <= 0 && cnt != ea_movie_frame_count(m))) bad++;
    t1 = clock();
    {
        double sec = (double)(t1 - t0) / CLOCKS_PER_SEC;
        if (!hdr)
            printf("%s: %ld frames, %ld errors, %.2fs, %.1f fps\n", argv[0], cnt, bad, sec, sec > 0 ? (double)cnt / sec : 0.0);
    }
    if (out)
        fclose(out);
    vp6_destroy(d);
    ea_movie_close(m);
    return bad ? 1 : 0;
}

static double psnr_of(double sse, double n)
{
    if (sse <= 0)
        return 99.0;
    return 10.0 * log10(255.0 * 255.0 * n / sse);
}

static int cmd_cmp(int argc, char **argv)
{
    ea_movie *m = ea_movie_open_file(argv[0]);
    FILE *ref = fopen(argv[1], "rb");
    long n = atol(argv[2]), cnt = 0;
    int verbose = 0, i, bad = 0, result = 0;
    double sumY = 0, sumA = 0, minY = 999;
    vp6 *d;
    ea_packet p;
    uint8_t *rb;
    size_t fsz;

    for (i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "-v"))
            verbose = 1;
    }
    if (!m || !ref) {
        fprintf(stderr, "cannot open inputs\n");
        return 1;
    }
    fsz = (size_t)ea_movie_width(m) * ea_movie_height(m) * 3 / 2;
    rb = (uint8_t *)malloc(fsz);
    d = vp6_create();
    if (!d || !rb) { free(rb); vp6_destroy(d); ea_movie_close(m); fclose(ref); return 1; }
    while (cnt < n && (result = ea_movie_next(m, &p)) > 0) {
        int plane, y, w, h, r;
        double sseY = 0, sseA = 0, nY, nA;
        size_t off = 0;
        if (p.type != EA_PKT_VIDEO_KEY && p.type != EA_PKT_VIDEO_DELTA)
            continue;
        r = vp6_decode(d, p.data, p.size);
        if (r < 0 || vp6_width(d) != ea_movie_width(m) || vp6_height(d) != ea_movie_height(m)) { bad = 1; break; }
        if (fread(rb, 1, fsz, ref) != fsz) { bad = 1; break; }
        w = vp6_width(d);
        h = vp6_height(d);
        for (plane = 0; plane < 3; plane++) {
            int st, pw = plane ? w / 2 : w, ph = plane ? h / 2 : h;
            const uint8_t *q = vp6_plane(d, plane, &st);
            for (y = 0; y < ph; y++) {
                int x;
                for (x = 0; x < pw; x++) {
                    double e = (double)q[(size_t)(ph - 1 - y) * st + x] - (double)rb[off + (size_t)y * pw + x];
                    sseA += e * e;
                    if (plane == 0)
                        sseY += e * e;
                }
            }
            off += (size_t)pw * ph;
        }
        nY = (double)w * h;
        nA = nY * 1.5;
        {
            double py = psnr_of(sseY, nY), pa = psnr_of(sseA, nA);
            if (verbose)
                printf("frame %ld %c err=%d Y=%.2f all=%.2f\n", cnt, p.type == EA_PKT_VIDEO_KEY ? 'K' : 'P', r, py, pa);
            if (pa < 60.0) bad++;
            sumY += py;
            sumA += pa;
            if (py < minY)
                minY = py;
        }
        cnt++;
    }
    printf("cmp %s: %ld frames, avg Y %.2f dB, avg all %.2f dB, min Y %.2f dB\n", argv[0], cnt,
           cnt ? sumY / (double)cnt : 0.0, cnt ? sumA / (double)cnt : 0.0, minY);
    free(rb);
    vp6_destroy(d);
    ea_movie_close(m);
    fclose(ref);
    return bad || result < 0 || cnt != n;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "scan"))
        return cmd_scan(argc - 2, argv + 2);
    if (argc >= 3 && !strcmp(argv[1], "hdr"))
        return cmd_decode(argc - 2, argv + 2, 1);
    if (argc >= 3 && !strcmp(argv[1], "decode"))
        return cmd_decode(argc - 2, argv + 2, 0);
    if (argc >= 5 && !strcmp(argv[1], "cmp"))
        return cmd_cmp(argc - 2, argv + 2);
    fprintf(stderr, "usage: %s scan <movie.vp6>...\n", argv[0]);
    return 2;
}
