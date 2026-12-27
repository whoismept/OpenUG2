/* World tip collection and locator parsing. */
#include "career.h"
#include "challenge.h"
#include "shop_ui.h"
#include "../build/scratch/tip_flags.inc"
#include "world_tips.h"

static ChallengeData g_chal;
static ShopMail g_mail[CAREER_MESSAGES]; static uint32_t g_mail_hash[CAREER_MESSAGES]; static int g_mail_n;
static char g_mail_from[CAREER_MESSAGES][64], g_mail_subject[CAREER_MESSAGES][96], g_mail_body[CAREER_MESSAGES][900];
static void career_mail_text(const ShopUi *ui, const CareerMessage *m, char *from, size_t nf, char *subject, size_t ns, char *body, size_t nb) {
    (void)ui; snprintf(from, nf, "sender"); snprintf(subject, ns, "%s", m->name); snprintf(body, nb, "body");
}
#include "../build/scratch/tip_mailbox.inc"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static void put32(unsigned char *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8 * i));
}
static void putf(unsigned char *p, float f) {
    uint32_t u; memcpy(&u, &f, sizeof u); put32(p, u);
}
static int child(unsigned char *d, int p, uint32_t tag, int size) {
    put32(d + p, tag); put32(d + p + 4, (uint32_t)size); return p + 8;
}
static void tip(ChallengeData *d, int i, uint32_t locator, uint32_t message, int64_t reward) {
    CareerMessage *m = &d->sms[i];
    memset(m, 0, sizeof *m);
    m->sms_class = 9; m->kind = 15; m->after = locator; m->hash = message; m->reward = reward;
    if (d->nsms <= i) d->nsms = i + 1;
}
static void square(WorldTipZone *z, uint32_t hash, float x, float r) {
    memset(z, 0, sizeof *z); z->hash = hash; z->cx = x;
    z->poly[0][0] = x-r; z->poly[0][1] = -r;
    z->poly[1][0] = x+r; z->poly[1][1] = -r;
    z->poly[2][0] = x+r; z->poly[2][1] = r;
    z->poly[3][0] = x-r; z->poly[3][1] = r;
}
static int g_unread;
static void cam_mkdir_parents(const char *path) { (void)path; }
static void collect_frame(Career *c, const WorldTips *w, float x, float y, int roam, int g_run,
                          int career_writable, const char *career_file) {
    Career career = *c; WorldTips tips = *w;
    int career_on = 1, pause_frame = 0, quick_ev = 0, g_chal_read = 1;
    float carpos[3] = {x, y, 0};
#include "../build/scratch/tip_collect.inc"
    *c = career;
}
int main(void) {
    ChallengeData data = {0}; WorldTips parsed = {0};
    tip(&data, 0, 0x1234, 0x5678, 65538);
    unsigned char career_blob[512] = {0}; int cp = 8, row;
    cp = child(career_blob, cp, 0x34a11, 136); career_blob[cp + 24] = 1; career_blob[cp + 55] = 1; cp += 136;
    cp = child(career_blob, cp, 0x34a12, 160); cp += 160;
    const char name[] = "SMS_TIP_TEST";
    cp = child(career_blob, cp, 0x34a1d, sizeof name); memcpy(career_blob + cp, name, sizeof name); cp += sizeof name;
    cp = child(career_blob, cp, 0x34a1b, 24); cp += 24;
    cp = child(career_blob, cp, 0x34a17, 20); row = cp;
    career_blob[row + 2] = 15; career_blob[row + 5] = 9; put32(career_blob + row + 8, 0x1234);
    put32(career_blob + row + 12, 0xffffffffu); cp += 20;
    put32(career_blob, 0x80034a10u); put32(career_blob + 4, (uint32_t)(cp - 8));
    ChallengeData from_file = {0};
    challenge_read(career_blob, cp, &from_file);
    assert(from_file.nsms == 1 && from_file.sms[0].reward == -1 && world_tip_sms(&from_file, 0x1234) == 0);
    put32(career_blob + row + 12, 65538);
    challenge_read(career_blob, cp, &from_file); assert(from_file.sms[0].reward == 65538);

    unsigned char chunk[8 + 68] = {0};
    put32(chunk, 0x3414a); put32(chunk + 4, 68);
    putf(chunk + 8, 2); putf(chunk + 12, 12);
    putf(chunk + 16, 18); putf(chunk + 20, 28);
    put32(chunk + 24, 0x1234); chunk[40] = 4; chunk[42] = 100;
    const float p[8] = {2,12,18,12,18,28,2,28};
    for (int i = 0; i < 8; i++) putf(chunk + 44 + i*4, p[i]);
    assert(world_tips_parse(&parsed, &data, chunk, sizeof chunk) == 1);
    assert(parsed.zone[0].hash == 0x1234 && parsed.zone[0].cx == 10 && parsed.zone[0].cy == 20);
    assert(data.sms[0].reward == 65538);

    WorldTips w = {0}; Career c, loaded;
    tip(&data, 1, 0x2345, 0x6789, -1);
    w.nzone = 2;
    /* A nearer non-overlapping zone must not hide a second zone containing the car. */
    square(&w.zone[0], 0x1234, 4, .1f);
    square(&w.zone[1], 0x2345, 15, 10);
    career_new(&c); c.money = 7;
    const float pos[3] = {5,0,0};
    assert(world_tip_nearest(&w, &data, &c, pos) == 0);
    assert(world_tip_collect(&w, &data, &c, 5, 0) == 1 && c.money == 6);
    assert(world_tip_collect(&w, &data, &c, 5, 0) == -1 && c.money == 6);
    assert(career_flag(&c, "SMS", 0x6789));
    g_chal = data;
    Career attempt; career_new(&attempt); attempt.money = 7; g_unread = 0;
    collect_frame(&attempt, &w, 5, 0, 0, -1, 1, "build/scratch/world_tips.sav");
    collect_frame(&attempt, &w, 5, 0, 1, 0, 1, "build/scratch/world_tips.sav");
    assert(attempt.money == 7 && attempt.nowned == 0 && g_unread == 0);
    collect_frame(&attempt, &w, 5, 0, 1, -1, 0, "build/scratch/world_tips.sav");
    assert(attempt.money == 7 && attempt.nowned == 0 && world_tip_nearest(&w, &g_chal, &attempt, pos) == 0);
    collect_frame(&attempt, &w, 5, 0, 1, -1, 1, "build/scratch/no-such-dir/tips.sav");
    assert(attempt.money == 7 && attempt.nowned == 0 && g_unread == 0);
    collect_frame(&attempt, &w, 5, 0, 1, -1, 1, "build/scratch/world_tips.sav");
    assert(attempt.money == 6 && career_flag(&attempt, "SMS", 0x6789) && g_unread == 1);
    remove("build/scratch/world_tips.sav");
    career_mail_build(NULL, &c);
    assert(g_mail_n == 1 && g_mail_hash[0] == 0x6789 && g_mail[0].unread);
    assert(career_unread(&c) == 1);
    ShopProgress progress = {0};
    assert(!message_due(&data.sms[1], &progress, NULL, NULL, 99999, 99, 99));
    assert(world_tip_collect(&w, &data, &c, 5, 0) == -1);
    career_mail_build(NULL, &c); assert(g_mail_n == 1 && g_mail[0].unread);
    assert(career_save(&c, "build/scratch/world_tips.sav"));
    assert(career_load(&loaded, "build/scratch/world_tips.sav") == 1 && loaded.money == 6);
    assert(career_flag(&loaded, "SMS", 0x6789));
    career_mail_build(NULL, &loaded); assert(g_mail_n == 1 && g_mail[0].unread);
    assert(career_flag_set(&loaded, "READ", 0x6789));
    assert(career_save(&loaded, "build/scratch/world_tips.sav"));
    assert(career_load(&loaded, "build/scratch/world_tips.sav") == 1 && career_flag(&loaded, "READ", 0x6789));
    remove("build/scratch/world_tips.sav");

    WorldTips tied = {0}; tied.nzone = 2;
    square(&tied.zone[0], 0x1234, 20, 1); square(&tied.zone[1], 0x2345, 20, 1);
    career_new(&c); const float tiepos[3] = {20,0,0};
    assert(world_tip_nearest(&tied, &data, &c, tiepos) == 0);
    assert(career_flag_set(&c, "SMS", 0x5678));
    assert(world_tip_nearest(&tied, &data, &c, tiepos) == 1);

    career_new(&c);   /* a balance never drops below zero */
    assert(world_tip_collect(&w, &data, &c, 5, 0) == -1 && c.money == 0);

    /* Strict range boundary, polygon containment, and message deduplication. */
    WorldTips diamond = {0}; diamond.nzone = 1;
    diamond.zone[0].hash = 0x1234;
    diamond.zone[0].poly[0][0]=0; diamond.zone[0].poly[0][1]=-4;
    diamond.zone[0].poly[1][0]=4; diamond.zone[0].poly[1][1]=0;
    diamond.zone[0].poly[2][0]=0; diamond.zone[0].poly[2][1]=4;
    diamond.zone[0].poly[3][0]=-4; diamond.zone[0].poly[3][1]=0;
    const float edge[3] = {-200,0,0}, near[3] = {-199.99f,0,0};
    career_new(&c);
    assert(world_tip_nearest(&diamond, &data, &c, edge) == -1);
    assert(world_tip_nearest(&diamond, &data, &c, near) == 0);
    assert(world_tip_collect(&diamond, &data, &c, 3, 3) == -1);
    assert(world_tip_collect(&diamond, &data, &c, 0, 0) == 0 && c.money == 65538);
    assert(world_tip_collect(&diamond, &data, &c, 0, 0) == -1 && c.money == 65538);

    /* Overflow and a full ownership table leave the tip available. */
    career_new(&c); c.money = INT64_MAX;
    assert(world_tip_collect(&diamond, &data, &c, 0, 0) == -1);
    assert(!career_flag(&c, "SMS", 0x5678));
    c.money = 0;
    for (int i = 0; i < CAREER_MAX_OWNED; i++) {
        char key[32]; snprintf(key, sizeof key, "FILL/%d", i); assert(career_grant(&c, key));
    }
    assert(world_tip_collect(&diamond, &data, &c, 0, 0) == -1);
    assert(!career_flag(&c, "SMS", 0x5678));
    puts("world tips: parser, distance, quad, reward, deduplication and save checks pass");
    return 0;
}
