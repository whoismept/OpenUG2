/* challenge.h: reading the career's timed drives and messages, when they open, and their texts.
 * With a game folder it also checks the shipped tables: every drive has its star and its destination in the city. */
#include <stdio.h>
#include "nfsu2.h"
#include "challenge.h"
static int checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
static unsigned char buf[4096]; static long n;
static void u32(uint32_t v) { for (int k = 0; k < 4; k++) buf[n++] = (unsigned char)(v >> 8 * k); }
static void u16(unsigned v) { buf[n++] = (unsigned char)v; buf[n++] = (unsigned char)(v >> 8); }
static void chunk(uint32_t tag, uint32_t size) { u32(tag); u32(size); }
static void build(void) {
    static const char pool[] = "STAGE_2_SHOW_1\0START_A\0STAGE_2_VISUAL_1\0START_B\0SMS_A\0SMS_WINS\0BROKEN\0";
    n = 0; memset(buf, 0, sizeof buf);
    long head = n; chunk(0x80034A10u, 0);
    chunk(0x34A1Du, sizeof pool); memcpy(buf + n, pool, sizeof pool); n += sizeof pool;
    chunk(0x34A12u, 160); long s = n; memcpy(buf + n, "CC_BODYSHOP_1", 13); n = s + 160;
    chunk(0x34A16u, 64); s = n; memcpy(buf + n, "PICTURE", 7); n = s + 32; u32(shop_hash("PICTURE")); buf[n++] = 1; buf[n++] = 2; u16(500); u32(77); u32(shop_hash("TRIGGER_PHOTO")); n = s + 64;
    chunk(0x34A17u, 60);
    u16(48); buf[n++] = 13; buf[n++] = 3; u32(0); u32(0); u32(0); u32(0x770AF86Eu);
    u16(54); buf[n++] = 12; buf[n++] = 5; u32(0); u16(2); u16(2); u32(0); u32(0x770AF86Eu);
    u16(0); buf[n++] = 14; buf[n++] = 3; u32(0); u32(0); u32(0); u32(0);
    chunk(0x34A18u, 160); s = n; buf[n] = 2; buf[n + 2] = 100; n = s + 80; buf[n] = 5; buf[n + 2] = 0x90; buf[n + 3] = 1; n = s + 160;
    chunk(0x34A1Bu, 72);
    u16(0); u16(15); u16(2); buf[n++] = 0; buf[n++] = 4; u32(1); u32(shop_hash("PICTURE")); u32(120); buf[n++] = 4; buf[n++] = 255; buf[n++] = 255; buf[n++] = 255;
    u16(23); u16(40); u16(2); buf[n++] = 2; buf[n++] = 4; u32(shop_hash("SMS_A")); u32(shop_hash("CC_BODYSHOP_1")); u32(60); buf[n++] = 1; buf[n++] = 11; buf[n++] = 255; buf[n++] = 255;
    u16(23); u16(40); u16(2); buf[n++] = 2; buf[n++] = 4; u32(0); u32(12345); u32(60); buf[n++] = 1; buf[n++] = 11; buf[n++] = 255; buf[n++] = 255;   /* no such place */
    long end = n; n = head + 4; u32((uint32_t)(end - head - 8)); n = end;
}
static int yes(uint32_t h, void *c) { (void)c; return h == shop_hash("SMS_A"); }
int main(int argc, char **argv) {
    static ChallengeData d; build();
    CHECK(challenge_read(buf, n, &d) && d.n == 2, "two drives with a place, %d read", d.n);
    CHECK(!strcmp(d.c[0].name, "STAGE_2_SHOW_1") && d.c[0].pay == 500 && d.c[0].title == 77 && d.c[0].place == shop_hash("TRIGGER_PHOTO"), "the showcase's record");
    CHECK(d.c[0].start == shop_hash("START_A") && d.c[0].seconds == 120 && d.c[0].reward[0] == -1, "its star and time");
    CHECK(d.c[1].by_outruns && d.c[1].reward[0] == 11 && d.c[1].place == shop_hash("TRIGGER_CC_BODYSHOP_1"), "the hood waits at the body shop");
    CHECK(d.outrun_bank[2] == 100 && d.outrun_bank[5] == 400 && d.nsms == 3, "outrun bank and messages");
    for (long cut = 0; cut < n; cut += 7) { static ChallengeData t; challenge_read(buf, cut, &t); }   /* a cut file reads nothing past its end */
    ShopProgress g; memset(&g, 0, sizeof g); g.stage = 1; int out[8] = { 0 };
    g.wins[2][SHOP_RACE_REGULAR] = 9; CHECK(!challenge_open(&d.c[0], &g, out), "not before its stage");
    g.stage = 2; g.wins[2][SHOP_RACE_REGULAR] = 3; CHECK(!challenge_open(&d.c[0], &g, out), "three wins are too few");
    g.wins[2][SHOP_RACE_URL] = 1; CHECK(challenge_open(&d.c[0], &g, out), "every kind of race counts");
    CHECK(!challenge_open(&d.c[1], &g, out), "wins are not outruns"); out[2] = 4; CHECK(challenge_open(&d.c[1], &g, out), "four outruns");
    out[2] = 0; out[3] = 9; g.stage = 3; CHECK(!challenge_open(&d.c[1], &g, out), "outruns of a later stage do not count for this one");
    CHECK(message_due(&d.sms[0], &g, yes, NULL, 0, 0, 0) && !message_due(&d.sms[0], &g, NULL, NULL, 0, 0, 0), "a drive's message comes with it");
    CHECK(message_due(&d.sms[1], &g, yes, NULL, 0, 0, 0), "two wins in stage 2"); g.wins[2][SHOP_RACE_REGULAR] = 1; CHECK(!message_due(&d.sms[1], &g, yes, NULL, 0, 0, 0), "one is not enough");
    CHECK(!message_due(&d.sms[2], &g, yes, NULL, 999, 9, 9), "DVD covers are left out");
    char t[64]; challenge_time(45, t, sizeof t); CHECK(!strcmp(t, "45 seconds"), "%s", t); challenge_time(60, t, sizeof t); CHECK(!strcmp(t, "1 minute"), "%s", t);
    challenge_time(105, t, sizeof t); CHECK(!strcmp(t, "1:45 minutes"), "%s", t); challenge_time(120, t, sizeof t); CHECK(!strcmp(t, "2 minutes"), "%s", t);
    challenge_fill("You've got %s, %d%% sure", "2 minutes", t, sizeof t); CHECK(!strcmp(t, "You've got 2 minutes, %d%% sure"), "%s", t);
    challenge_fill("%s", "%n%n%s", t, sizeof t); CHECK(!strcmp(t, "%n%n%s"), "a word is not a format"); challenge_fill("no slot", "x", t, 5); CHECK(!strcmp(t, "no s"), "cut to fit: %s", t);
    {   /* a cover's two printed layers, by the magazine's title key */
        unsigned char m[8 + 112] = { 0 }; uint32_t v[2] = { 0x30231u, 112 }; memcpy(m, v, 8);
        for (int k = 0; k < 28; k++) { uint32_t x = 1000u + (uint32_t)k; memcpy(m + 8 + 4 * k, &x, 4); }
        CHECK(challenge_cover(m, sizeof m, 1000, 0) == 1006 && challenge_cover(m, sizeof m, 1000, 1) == 1007, "a street cover's layers");
        CHECK(challenge_cover(m, sizeof m, 5, 0) == 0 && challenge_cover(m, 20, 1000, 0) == 0 && challenge_cover(NULL, 0, 1000, 0) == 0, "no such magazine, a cut file, no file");
        v[0] = 0x30230u; memcpy(m, v, 4); CHECK(challenge_cover(m, sizeof m, 1000, 0) == 1011, "a front end cover's layer");
    }
    if (argc > 1 && argv[1][0]) {
        char path[1024]; long len = 0, nplace = 0; int fps = 0;
        snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", argv[1]); unsigned char *glob = n2_read_file(path, &len);
        snprintf(path, sizeof path, "%s/TRACKS/ROUTESL4RA/PathsFreeRoam.bin", argv[1]); unsigned char *city = n2_read_file(path, &nplace);
        CHECK(challenge_read(glob, len, &d) && d.n == 28 && d.nsms > 150, "the shipped career: %d drives, %d messages", d.n, d.nsms);
        for (int i = 0; i < d.n; i++) {
            float a[3] = { 0 }, b[3] = { 0 }, road[2]; const Challenge *c = &d.c[i];
            int ok = shop_event_place(city, nplace, c->start, a, road) && challenge_place(c, city, nplace, b, road);
            CHECK(ok, "%s: no star or no destination in the city", c->name);
            float kmh = hypotf(b[0] - a[0], b[1] - a[1]) / (float)c->seconds * 3.6f; fps++;
            CHECK(ok && kmh > 10 && kmh < 200, "%s: %.0f km/h as the crow flies", c->name, kmh);
        }
        for (int i = 0; i < d.n; i++) if (d.c[i].type == CHALLENGE_SHOWCASE) {
            uint32_t art = 0;
            for (int k = 0; k < 2 && !art; k++) {
                long nt = 0; snprintf(path, sizeof path, "%s/FRONTEND/MAGAZINES_%s.BIN", argv[1], k ? "FRONTEND" : "SHOWCASE");
                unsigned char *t2 = n2_read_file(path, &nt); art = challenge_cover(t2, nt, d.c[i].title, 0); free(t2);
            }
            CHECK(art, "%s: no cover picture", d.c[i].name);
        }
        printf("challenge_test: %d shipped drives checked\n", fps); free(glob); free(city);
    }
    printf("challenge_test: %d checks, %d failed -> %s\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed != 0;
}
