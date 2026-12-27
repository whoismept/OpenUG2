/* career_check.c -- optional check against locally installed game data: win every race the career offers,
 * from a new one to the end. Every race needs its place in the city and a start line in some region, every
 * stage has to end, and no race may be left over. No game file is a fixture. */
#include "nfsu2.h"
#include "shop.h"
#include "career.h"
#include "challenge.h"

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
    static ChallengeData more;
    if (!challenge_read(global, len, &more) || more.nsponsor != 20) { printf("career_check: %d sponsors read, not 20 -> FAIL\n", more.nsponsor); return 1; }
    int failed = 0;
    for (int choice = 0; choice < 5; choice++) {   /* signing with the first sponsor of every stage, the second ... */
    career_new(&career);
    int wins = 0, stage = 0, bad = 0;
    ShopProgress g; memset(&g, 0, sizeof g);
    for (;;) {
        shop_progress(&c, won, &career, &g);
        if (g.stage != stage) {
            stage = g.stage;
            if (!choice) printf("stage %d after %d races\n", stage, wins);
            for (int i = 0, k = 0; i < more.nsponsor; i++) if (more.sponsor[i].stage == stage && k++ == choice) {
                g.signed_on[stage] = shop_sponsor_events(&c, stage, more.sponsor[i].mode, g.sponsor_ev[stage]);
                if (!g.signed_on[stage]) { printf("%s asks for races stage %d does not have\n", more.sponsor[i].name, stage); bad++; }
            }
        }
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
        if (c.ev[i].stage && c.ev[i].mode != 3 && (c.ev[i].kind != SHOP_RACE_SPONSOR || i == g.sponsor_ev[c.ev[i].stage][0] || i == g.sponsor_ev[c.ev[i].stage][1] || i == g.sponsor_ev[c.ev[i].stage][2]) && !won(c.ev[i].hash, &career)) { printf("%s was never offered\n", c.ev[i].name); left++; }
    int last = c.last[5] == 0 || won(c.last[5], &career);
    printf("career_check: sponsors %d: %d races won, stage %d%s, %d never offered, %d without a place or line -> %s\n",
           choice + 1, wins, stage, last ? " finished" : "", left, bad, stage == 5 && last && !left && !bad ? "PASS" : "FAIL");
    failed |= !(stage == 5 && last && !left && !bad);
    }
    return failed;
}
