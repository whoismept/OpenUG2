/* career_check.c -- optional check against locally installed game data: win every race the career offers,
 * from a new one to the end. Every race needs its place in the city and a start line in some region, every
 * stage has to end, and no race may be left over. No game file is a fixture. */
#include "nfsu2.h"
#include "shop.h"
#include "career.h"

static int won(uint32_t hash, void *ctx) {
    char key[24]; snprintf(key, sizeof key, "CEV/%08x", hash);
    return career_owns((const Career *)ctx, key);
}

int main(int argc, char **argv) {
    static const char *const region[] = { "L4RA", "L4RB", "L4RC", "L4RD", "L4RF", "L4RG", "L4RH", "L4RR" };
    static ShopCareer c; static Career career;
    const char *data = argc > 1 ? argv[1] : "..";
    char path[1024]; long len = 0, places_len = 0, marks_len[8]; unsigned char *marks[8];
    snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", data);
    unsigned char *global = n2_read_file(path, &len);
    if (!global || !shop_career_read(global, len, &c)) { fprintf(stderr, "career_check: no career in %s\n", path); return 2; }
    snprintf(path, sizeof path, "%s/TRACKS/ROUTESL4RA/PathsFreeRoam.bin", data);
    unsigned char *places = n2_read_file(path, &places_len);
    for (int r = 0; r < 8; r++) {
        snprintf(path, sizeof path, "%s/TRACKS/ROUTES%s/TrackPosMarkersAll.bin", data, region[r]);
        marks[r] = n2_read_file(path, &marks_len[r]);
    }
    career_new(&career);
    int wins = 0, stage = 0, bad = 0;
    for (;;) {
        ShopProgress g; memset(&g, 0, sizeof g);
        shop_progress(&c, won, &career, &g);
        if (g.stage != stage) { stage = g.stage; printf("stage %d after %d races\n", stage, wins); }
        int offer[64];
        if (!shop_career_offers(&c, &g, won, &career, offer, 64)) break;
        const ShopCareerEvent *x = &c.ev[offer[0]];
        float at[3], road[2];
        if (!shop_event_place(places, places_len, x->place, at, road)) { printf("%s has no place in the city\n", x->name); bad++; }
        for (int t = 0; t < x->ntrack; t++) {
            int found = 0;
            for (int r = 0; r < 8 && !found; r++) found = marks[r] && shop_start_line(marks[r], marks_len[r], x->track[t], x->backward[t], at);
            if (!found) { printf("%s: track %d has no start line %s\n", x->name, x->track[t], x->backward[t] ? "backward" : "forward"); bad++; }
        }
        char key[24]; snprintf(key, sizeof key, "CEV/%08x", x->hash);
        if (!career_grant(&career, key)) { printf("the win of %s does not fit a career file\n", x->name); return 1; }
        wins++;
    }
    int left = 0;
    for (int i = 0; i < c.nev; i++)
        if (c.ev[i].stage && c.ev[i].mode != 3 && !won(c.ev[i].hash, &career)) { printf("%s was never offered\n", c.ev[i].name); left++; }
    int last = c.last[5] == 0 || won(c.last[5], &career);
    printf("career_check: %d races won, stage %d%s, %d never offered, %d without a place or line -> %s\n",
           wins, stage, last ? " finished" : "", left, bad, stage == 5 && last && !left && !bad ? "PASS" : "FAIL");
    return !(stage == 5 && last && !left && !bad);
}
