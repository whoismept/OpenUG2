/* challenge.h -- the timed drives of the career and Rachel's text messages, as GLOBALB's career container
 * (0x80034A10) holds them. Header-only and GL-free; tools/challenge_test.c drives it.
 *
 * 0x34A1B, 24 bytes each: name and start trigger (offsets into the 0x34A1D pool) at +0/+2, u16 stage +4,
 *         u8 what is counted +6 (0 races won in that stage, 2 outruns won in it), u8 how many +7, message
 *         name hash +8, destination hash +12 (a showcase, or a shop), i32 seconds +16, u8 type +20
 *         (1 unique visual part, 2 unique performance part, 4 showcase), three i8 price groups +21 (-1 none).
 * 0x34A16, 64 bytes each: name +0, own name hash +32, u8 stage +37, u16 bank reward +38, title language key
 *         +40, place trigger hash +44, u8 +52 (3 magazine, 4 DVD), float stars needed +60 (DVD).
 * 0x34A17, 20 bytes each: name offset +0, condition kind +2, u8 class +3, four parameter bytes +8, sender
 *         language key +16. Tip rows have class 9 at +5 and signed bank reward +12.
 *         The texts are the language entries <name>_SUBJECT and <name>_BODY.
 * 0x34A19, 16 bytes each: a sponsor's name offset +0, u16 bank for each URL win +2, three race modes it asks for
 *         +4 (1 circuit, 2 drift, 3 drag, 4 sprint, 5 street X: they match the SPONSOR_INFO texts), name hash +8,
 *         u16 signing bonus +12, u16 +14 not decoded. A stage's five sponsors: hashes at +8..+24 of its 0x34A18 record.
 * 0x34A18 (stages, 80 bytes): u8 stage +0, i16 +2 read here as the bank an outrun is worth.
 *
 * The run itself, from the game's own texts: a message says there is a star on the map, at the star a call
 * gives the time left, and the destination must be reached before it is over (PROVENANCE CAR-08). */
#ifndef OPENUG2_CHALLENGE_H
#define OPENUG2_CHALLENGE_H
#include <stdio.h>
#include "shop.h"

enum { CHALLENGE_VISUAL = 1, CHALLENGE_PERF = 2, CHALLENGE_SHOWCASE = 4 };
enum { SMS_FIRST_WINS = 1, SMS_AFTER = 2, SMS_SECONDS = 3, SMS_OUTRUN_INTRO = 4, SMS_OUTRUN_WON = 5, SMS_OUTRUN_LOST = 6,
       SMS_SPONSOR = 9, SMS_URL = 10, SMS_WINS = 12, SMS_CHALLENGE = 13 };
#define CHALLENGES 48
#define CAREER_MESSAGES 192
#define CAREER_SPONSORS 32

typedef struct {
    char name[28];
    uint32_t hash, start, sms, dest;
    int stage, by_outruns, count, seconds, type, reward[3];
    uint32_t title, place; int pay;      /* a showcase's magazine; the trigger to reach; a showcase's bank */
} Challenge;
typedef struct { char name[36]; uint32_t hash, from, after; int kind, count, stage, sms_class; int64_t reward; } CareerMessage;
typedef struct { char name[24]; uint32_t hash; int stage, mode[3], per_win, bonus; } CareerSponsor;
typedef struct {
    int n, nsms, nsponsor;
    CareerSponsor sponsor[CAREER_SPONSORS];
    Challenge c[CHALLENGES];
    CareerMessage sms[CAREER_MESSAGES];
    int outrun_bank[8];
} ChallengeData;

static void challenge_name(const unsigned char *pool, long npool, long at, char *out, size_t cap) {
    size_t n = 0;
    while (at >= 0 && at + (long)n < npool && pool[at + n] && n + 1 < cap) { out[n] = (char)pool[at + n]; n++; }
    out[n] = 0;
}
static int challenge_read(const unsigned char *d, long len, ChallengeData *out) {
    memset(out, 0, sizeof *out);
    for (long p = 0; d && p + 8 <= len;) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long s = p + 8, e = s + (long)size;
        if (e > len || e < s) break;
        if (tag == 0x80034A10u) {
            const unsigned char *pool = NULL, *run = NULL, *show = NULL, *sms = NULL, *stage = NULL, *shop = NULL, *spon = NULL;
            long npool = 0, nrun = 0, nshow = 0, nsms = 0, nstage = 0, nshop = 0, nspon = 0;
            for (long q = s; q + 8 <= e;) {
                uint32_t t = shop_rd_u32(d + q); long z = (long)shop_rd_u32(d + q + 4);
                const unsigned char *b = d + q + 8;
                if (z < 0 || q + 8 + z > e) break;
                if (t == 0x34A1Du) { pool = b; npool = z; }
                if (t == 0x34A1Bu) { run = b; nrun = z; }
                if (t == 0x34A12u) { shop = b; nshop = z; }
                if (t == 0x34A16u) { show = b; nshow = z; }
                if (t == 0x34A17u) { sms = b; nsms = z; }
                if (t == 0x34A19u) { spon = b; nspon = z; }
                if (t == 0x34A18u) { stage = b; nstage = z; }
                q += 8 + z;
            }
            if (!pool || !nrun || nrun % 24 || nshow % 64) { p = e; continue; }   /* the demo career has none */
            for (long r = 0; r + 24 <= nrun && out->n < CHALLENGES; r += 24) {
                const unsigned char *b = run + r; Challenge *c = &out->c[out->n]; char start[64];
                memset(c, 0, sizeof *c);
                challenge_name(pool, npool, b[0] | b[1] << 8, c->name, sizeof c->name);
                challenge_name(pool, npool, b[2] | b[3] << 8, start, sizeof start);
                c->hash = shop_hash(c->name); c->start = shop_hash(start);
                c->stage = b[4] | b[5] << 8; c->by_outruns = b[6] == 2; c->count = b[7];
                c->sms = shop_rd_u32(b + 8); c->dest = shop_rd_u32(b + 12); c->seconds = (int)shop_rd_u32(b + 16); c->type = b[20];
                for (int k = 0; k < 3; k++) c->reward[k] = (signed char)b[21 + k];
                for (long q = 0; q + 64 <= nshow; q += 64) if (shop_rd_u32(show + q + 32) == c->dest) {
                    c->pay = show[q + 38] | show[q + 39] << 8; c->title = shop_rd_u32(show + q + 40); c->place = shop_rd_u32(show + q + 44);
                }
                for (long q = 0; q + 160 <= nshop; q += 160) if (memchr(shop + q, 0, 64) && shop_hash((const char *)shop + q) == c->dest) {
                    char at[80]; snprintf(at, sizeof at, "TRIGGER_%s", (const char *)shop + q); c->place = shop_hash(at);
                }
                if (!c->name[0] || c->stage < 1 || c->stage > 7 || c->seconds < 1 || c->seconds > 3600 || !c->place) continue;
                out->n++;
            }
            for (long r = 0; r + 20 <= nsms && out->nsms < CAREER_MESSAGES; r += 20) {
                const unsigned char *b = sms + r; CareerMessage *m = &out->sms[out->nsms];
                challenge_name(pool, npool, b[0] | b[1] << 8, m->name, sizeof m->name);
                m->hash = shop_hash(m->name); m->kind = b[2]; m->from = shop_rd_u32(b + 16); m->after = shop_rd_u32(b + 8);
                m->count = b[8] | b[9] << 8; m->stage = b[10] | b[11] << 8; m->sms_class = b[5];
                uint32_t reward = shop_rd_u32(b + 12);
                m->reward = (reward & 0x80000000u) ? (int64_t)reward - 0x100000000LL : reward;
                if (m->name[0]) out->nsms++;
            }
            for (long r = 0; r + 80 <= nstage; r += 80)
                if (stage[r] < 8) out->outrun_bank[stage[r]] = (short)(stage[r + 2] | stage[r + 3] << 8);
            for (long r = 0; r + 16 <= nspon && out->nsponsor < CAREER_SPONSORS; r += 16) {
                static const int mode[6] = { -1, 0, 5, 4, 1, 2 };   /* theirs to an event's */
                const unsigned char *b = spon + r; CareerSponsor *x = &out->sponsor[out->nsponsor]; int ok = 1;
                challenge_name(pool, npool, b[0] | b[1] << 8, x->name, sizeof x->name);
                x->per_win = b[2] | b[3] << 8; x->hash = shop_rd_u32(b + 8); x->bonus = b[12] | b[13] << 8; x->stage = 0;
                for (int k = 0; k < 3; k++) { ok &= b[4 + k] >= 1 && b[4 + k] <= 5; x->mode[k] = ok ? mode[b[4 + k]] : -1; }
                for (long q = 0; q + 80 <= nstage; q += 80) for (int k = 0; k < 5; k++) if (stage[q] < 8 && shop_rd_u32(stage + q + 8 + 4 * k) == x->hash) x->stage = stage[q];
                if (ok && x->name[0] && x->stage) out->nsponsor++;
            }
            return out->n > 0;
        }
        p = e;
    }
    return 0;
}

/* Has its count been reached? outruns[stage] are the outruns won while the career was in that stage. */
static int challenge_open(const Challenge *c, const ShopProgress *g, const int outruns[8]) {
    if (c->stage > g->stage) return 0;
    if (c->by_outruns) return outruns[c->stage] >= c->count;
    int wins = 0;
    for (int k = 0; k < SHOP_RACE_KINDS; k++) wins += g->wins[c->stage][k];
    return wins >= c->count;
}

/* Is a message due? done(hash) says whether an event was won or a challenge has opened; seconds is the time
   driven in free roam, outruns_won and outruns_lost are over the whole career. */
static int message_due(const CareerMessage *m, const ShopProgress *g, int (*done)(uint32_t, void *), void *ctx,
                       float seconds, int outruns_won, int outruns_lost) {
    switch (m->kind) {
    case SMS_FIRST_WINS: case SMS_AFTER: return done && done(m->after, ctx);
    case SMS_SECONDS: return seconds >= (float)m->count;
    case SMS_OUTRUN_INTRO: return g->stage >= 1 && seconds >= 130.0f;   /* after the four opening ones */
    case SMS_OUTRUN_WON: return outruns_won > 0;
    case SMS_OUTRUN_LOST: return outruns_lost > 0;
    case SMS_WINS: return m->stage >= 1 && m->stage < 8 && g->wins[m->stage][SHOP_RACE_REGULAR] >= m->count;
    case SMS_URL: return m->stage >= 1 && m->stage < 8 && g->wins[m->stage][SHOP_RACE_URL] >= m->count;
    case SMS_SPONSOR: return m->stage >= 1 && m->stage < 8 && g->wins[m->stage][SHOP_RACE_SPONSOR] >= m->count;
    case SMS_CHALLENGE: return done && done(m->hash, ctx);
    default: return 0;   /* other conditions, including tips received by driving through their signs */
    }
}

/* Where a drive goes: a photographer's trigger (type 13) or a shop's (type 14). */
static int challenge_place(const Challenge *c, const unsigned char *city, long len, float xyz[3], float road[2]) {
    return shop_trigger_place(city, len, c->type == CHALLENGE_SHOWCASE ? 13 : 14, c->place, xyz, road);
}
/* The printed layer of a magazine's cover, by its title key: FRONTEND/MAGAZINES_SHOWCASE.BIN (0x30231, rows of 56
 * bytes) names two for each magazine shot in the street, at +24, and MAGAZINES_FRONTEND.BIN (0x30230, rows of 104)
 * two at +44 for those put together in the front end. Returns the texture's key, 0 when the magazine is in neither. */
static uint32_t challenge_cover(const unsigned char *d, long len, uint32_t title, int second) {
    uint32_t tag = d && len > 8 ? shop_rd_u32(d) : 0; long at = tag == 0x30231u ? 24 : tag == 0x30230u ? 44 : 0;
    for (long p = 8; at && title && p + at + 8 <= len; p += 4)
        if (shop_rd_u32(d + p) == title) {
            uint32_t a = shop_rd_u32(d + p + at), b = shop_rd_u32(d + p + at + 4);
            return second && b ? b : a;
        }
    return 0;
}
/* The time left as the call says it. */
static void challenge_time(int seconds, char *out, size_t cap) {
    if (seconds < 60) snprintf(out, cap, "%d seconds", seconds);
    else if (seconds % 60 == 0) snprintf(out, cap, "%d minute%s", seconds / 60, seconds == 60 ? "" : "s");
    else snprintf(out, cap, "%d:%02d minutes", seconds / 60, seconds % 60);
}
/* A language text with one %s; anything else that looks like a format is left as it is written. */
static void challenge_fill(const char *text, const char *word, char *out, size_t cap) {
    const char *at = strstr(text, "%s");
    if (!at) { snprintf(out, cap, "%s", text); return; }
    snprintf(out, cap, "%.*s%s%s", (int)(at - text), text, word, at + 2);
}
#endif
