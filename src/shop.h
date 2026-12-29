/* shop.h -- free-roam shops: where they are, their icons and their menus.
 *
 * Header-only, GL-free and data-free: tools/shop_test.c drives it directly.
 * Shop sites come from the authored shop marker effects in the STREAM bundle:
 * chunk 0x35020 places XEE_Event_<KIND>_IconA / RingA / SmokeA / SmokeB, each a
 * 4x4 transform followed by its name. The effect definitions (chunk 0x35021 of
 * the region bundle) name the textures: SHOP_ICON_* for the icon, XE_RINGWAVEA
 * for the ground ring and SFX_SMOKE_A_CS for the smoke, and carry each part's
 * particle rate, lifetime, speed and colour/size keys (ShopFxDef, SHOP-05). Entry
 * radius and prices are OpenUG2 choices, listed in docs/PROVENANCE.md as SHOP-01..04. */
#ifndef OPENUG2_SHOP_H
#define OPENUG2_SHOP_H

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { SHOP_BODY, SHOP_SPECIALTIES, SHOP_GRAPHICS, SHOP_PERFORMANCE, SHOP_CARLOT, SHOP_GARAGE, SHOP_KINDS };

/* Career discovery type for a host shop kind. */
static int shop_retail_type(int kind) {
    static const int type[SHOP_KINDS] = { 2, 5, 1, 3, 4, 0 };
    return kind>=0 && kind<SHOP_KINDS ? type[kind] : -1;
}

/* The car to load when the lot or the safe house closes: the last one bought or selected, else the one the
 * player came in. -1 when it is already there. Looking at a car does not choose it. */
static inline int shop_car_on_close(int entry, int chosen, int committed, int current, int pending) {
    int target = chosen ? committed : entry;
    return target >= 0 && (target != current || (pending >= 0 && pending != target)) ? target : -1;
}

typedef struct { const char *token, *label, *icon; float rgb[3]; } ShopKindInfo;
static const ShopKindInfo shop_kinds[SHOP_KINDS] = {
    { "BODY",        "BODY SHOP",        "SHOP_ICON_BODY",        { 0.35f, 0.90f, 0.45f } },
    { "SPECIALTIES", "CAR SPECIALTIES",  "SHOP_ICON_INTERIORS",   { 1.00f, 0.85f, 0.30f } },
    { "GRAPHICS",    "GRAPHICS SHOP",    "SHOP_ICON_GRAPHIC",     { 1.00f, 0.35f, 0.35f } },
    { "PERFORMANCE", "PERFORMANCE SHOP", "SHOP_ICON_PERFORMANCE", { 0.40f, 0.65f, 1.00f } },
    { "CARLOT",      "CAR LOT",          "SHOP_ICON_CAR_LOT",     { 0.30f, 0.90f, 0.90f } },
    { "GARAGE",      "SAFE HOUSE",       "SHOP_ICON_CRIB",        { 0.80f, 0.55f, 1.00f } },
};

/* Marker-effect token of each kind in XEE_Event_<TOKEN>_<PART>_NN. */
static const char *const shop_effect_tokens[SHOP_KINDS] = {
    "BODYSHOP", "SPECIALTIES", "GRAPHICS", "PERFORMANCE", "CARLOT", "GARAGE" };
enum { SHOP_FX_ICON, SHOP_FX_RING, SHOP_FX_SMOKEA, SHOP_FX_SMOKEB, SHOP_FX_PARTS };

#define SHOP_MAX_SITES 64
#define SHOP_MERGE_M 25.0f   /* PROVENANCE[SHOP-01]: beam meshes of one door lie within this */
#define SHOP_ICON_M 75.0f    /* doors of one shop: one map icon for all within this */
#define SHOP_ENTER_M 14.0f   /* PROVENANCE[SHOP-01]: stop this close to the beam to enter */

/* Same convention as the archive's texture and material keys. */
static uint32_t shop_hash(const char *s) {
    uint32_t h = 0xFFFFFFFFu;
    for (; s && *s; s++) h = h * 33u + (unsigned char)*s;
    return h;
}

/* Kind and part of an XEE_Event_<TOKEN>_<IconA|RingA|SmokeA|SmokeB>_NN name; -1 otherwise. */
static int shop_effect_of(const char *name, int *part) {
    static const char prefix[] = "XEE_Event_";
    static const char *const parts[SHOP_FX_PARTS] = { "IconA", "RingA", "SmokeA", "SmokeB" };
    if (!name || strncmp(name, prefix, sizeof prefix - 1)) return -1;
    const char *rest = name + sizeof prefix - 1;
    for (int k = 0; k < SHOP_KINDS; k++) {
        size_t t = strlen(shop_effect_tokens[k]);
        if (strncmp(rest, shop_effect_tokens[k], t) || rest[t] != '_') continue;
        for (int p = 0; p < SHOP_FX_PARTS; p++) {
            size_t pl = strlen(parts[p]);
            if (!strncmp(rest + t + 1, parts[p], pl) && rest[t + 1 + pl] == '_') { if (part) *part = p; return k; }
        }
    }
    return -1;
}

/* Kind of an XO_SHOPBEAM_<KIND>... mesh name, case-insensitive; -1 otherwise. */
static int shop_kind_of(const char *name) {
    static const char prefix[] = "XO_SHOPBEAM_";
    char up[64]; size_t n = 0;
    for (; name && name[n] && n < sizeof up - 1; n++)
        up[n] = (char)(name[n] >= 'a' && name[n] <= 'z' ? name[n] - 32 : name[n]);
    up[n] = 0;
    if (strncmp(up, prefix, sizeof prefix - 1)) return -1;
    const char *rest = up + sizeof prefix - 1;
    for (int k = 0; k < SHOP_KINDS; k++) {
        size_t t = strlen(shop_kinds[k].token);
        if (!strncmp(rest, shop_kinds[k].token, t) && (rest[t] == 0 || rest[t] == '_')) return k;
    }
    return -1;
}

/* One site per shop: its marker effect. pos is the ground ring (the place you
 * stop in); fx[] holds each part's position and have[] says which were found.
 * out is the effect's facing (row 0 of its transform, horizontal). beams and
 * icon serve the older beam-based sites the tests still build. */
typedef struct {
    int kind; float pos[3]; int beams, icon; float out[2];
    float fx[SHOP_FX_PARTS][3]; int have[SHOP_FX_PARTS];
    float axis[SHOP_FX_PARTS][3];    /* each part's local z: the way its particles leave */
} ShopSite;

/* Add one beam centre. Beams of the same kind within SHOP_MERGE_M merge into
 * one site at their mean position. Returns the new site count. */
static int shop_site_add(ShopSite *s, int n, int cap, int kind, const float p[3]) {
    if (!s || kind < 0 || kind >= SHOP_KINDS || !p ||
        !isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2])) return n;
    for (int i = 0; i < n; i++)
        if (s[i].kind == kind && hypotf(s[i].pos[0] - p[0], s[i].pos[1] - p[1]) < SHOP_MERGE_M) {
            float w = (float)s[i].beams;
            for (int a = 0; a < 3; a++) s[i].pos[a] = (s[i].pos[a] * w + p[a]) / (w + 1.0f);
            s[i].beams++;
            return n;
        }
    if (n >= cap) return n;
    memset(&s[n], 0, sizeof s[n]);
    s[n].kind = kind; s[n].beams = 1; s[n].icon = 1;
    for (int i = 0; i < n; i++)
        if (s[i].kind == kind && hypotf(s[i].pos[0] - p[0], s[i].pos[1] - p[1]) < SHOP_ICON_M) s[n].icon = 0;
    for (int a = 0; a < 3; a++) s[n].pos[a] = p[a];
    return n + 1;
}

static float shop_rd_f32(const unsigned char *p) { float f; memcpy(&f, p, 4); return f; }
static uint32_t shop_rd_u32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* Adds every shop marker part placed in chunk 0x35020 records of `d` to the
 * sites: parts of one kind within 20 m of a site's ring belong to it. Containers
 * (high bit set) are walked. Returns the new site count. */
static int shop_sites_from_effects(const unsigned char *d, long len, ShopSite *s, int n, int cap) {
    long p = 0;
    while (d && p + 8 <= len) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long b = p + 8, e = b + (long)size;
        if (e > len || e < b) break;
        if (tag & 0x80000000u) n = shop_sites_from_effects(d + b, (long)size, s, n, cap);
        else if (tag == 0x35020u) {
            for (long o = b + 80; o + 10 < e; o++) {
                if (d[o] != 'X' || memcmp(d + o, "XEE_Event_", 10)) continue;
                char name[48]; int k = 0;
                while (k < 47 && o + k < e && d[o + k] > 32 && d[o + k] < 127) { name[k] = (char)d[o + k]; k++; }
                name[k] = 0;
                int part, kind = shop_effect_of(name, &part);
                if (kind < 0) continue;
                const unsigned char *m = d + o - 80;   /* rows 0..2 then the position, w = 1 */
                float pos[3] = { shop_rd_f32(m + 48), shop_rd_f32(m + 52), shop_rd_f32(m + 56) };
                if (fabsf(shop_rd_f32(m + 60) - 1.0f) > 1e-3f || !isfinite(pos[0]) || !isfinite(pos[1]) || !isfinite(pos[2]))
                    continue;
                int at = -1;
                for (int i = 0; i < n; i++) {
                    const float *ref = s[i].have[SHOP_FX_RING] ? s[i].fx[SHOP_FX_RING] : s[i].pos;
                    if (s[i].kind == kind && hypotf(ref[0] - pos[0], ref[1] - pos[1]) < 20.0f) { at = i; break; }
                }
                if (at < 0) {
                    if (n >= cap) continue;
                    at = n++;
                    memset(&s[at], 0, sizeof s[at]);
                    s[at].kind = kind; s[at].icon = 1;
                    memcpy(s[at].pos, pos, sizeof pos);
                    float ox = shop_rd_f32(m), oy = shop_rd_f32(m + 4), ol = hypotf(ox, oy);
                    if (ol > 1e-3f) { s[at].out[0] = ox / ol; s[at].out[1] = oy / ol; }
                }
                memcpy(s[at].fx[part], pos, sizeof pos);
                s[at].have[part] = 1;
                float ax[3] = { shop_rd_f32(m + 32), shop_rd_f32(m + 36), shop_rd_f32(m + 40) };
                float al = sqrtf(ax[0]*ax[0] + ax[1]*ax[1] + ax[2]*ax[2]);
                for (int a = 0; a < 3; a++) s[at].axis[part][a] = al > 1e-3f && isfinite(al) ? ax[a] / al : (a == 2);
                if (part == SHOP_FX_RING) memcpy(s[at].pos, pos, sizeof pos);
                s[at].beams++;
                o += k;
            }
        }
        p = e;
    }
    return n;
}

/* Particle definition of one marker part, from the region bundle's chunk 0x35021: after
 * alignment padding (0x11 bytes) a 16-byte header whose last word is the record count, then
 * 0x220-byte records, each naming itself at +0x180 and its texture at +0x1c0. The fields read
 * here are the ones that line up across all 37 L4RA records (PROVENANCE SHOP-05): +0x34 rate
 * (particles a second), +0x3c lifetime (s), +0x44 speed along the placement's z axis (m/s),
 * +0x48 spread, +0x84 vertical acceleration, four RGBA keys (0..255) at +0xa0 and four size
 * keys (m) at +0xe0, taken as evenly spaced over the lifetime. */
typedef struct {
    int have;
    float rate, life, speed, spread, accel;
    float rgba[4][4], size[4];
} ShopFxDef;
#define SHOP_FXDEF_BYTES 0x220

static void shop_fx_def_read(const unsigned char *r, ShopFxDef *f) {
    memset(f, 0, sizeof *f);
    f->rate = shop_rd_f32(r + 0x34); f->life = shop_rd_f32(r + 0x3c);
    f->speed = shop_rd_f32(r + 0x44); f->spread = shop_rd_f32(r + 0x48);
    f->accel = shop_rd_f32(r + 0x84);
    for (int k = 0; k < 4; k++) {
        for (int c = 0; c < 4; c++) f->rgba[k][c] = shop_rd_f32(r + 0xa0 + 16 * k + 4 * c) / 255.0f;
        f->size[k] = shop_rd_f32(r + 0xe0 + 4 * k);
    }
    int ok = isfinite(f->rate) && f->rate > 0 && f->rate <= 100 && isfinite(f->life) && f->life > 0 && f->life <= 30 &&
             isfinite(f->speed) && fabsf(f->speed) <= 100 && isfinite(f->spread) && fabsf(f->spread) <= 10 &&
             isfinite(f->accel) && fabsf(f->accel) <= 50;
    for (int k = 0; k < 4 && ok; k++) {
        if (!isfinite(f->size[k]) || f->size[k] < 0 || f->size[k] > 100) ok = 0;
        for (int c = 0; c < 4; c++) if (!isfinite(f->rgba[k][c]) || f->rgba[k][c] < 0 || f->rgba[k][c] > 1.01f) ok = 0;
    }
    f->have = ok;
}

/* Fills def[kind][part] from every 0x35021 chunk (containers walked); returns the number of
 * marker definitions read. Entries never seen keep have = 0. */
static int shop_fx_defs_from_bundle(const unsigned char *d, long len, ShopFxDef def[SHOP_KINDS][SHOP_FX_PARTS]) {
    long p = 0; int got = 0;
    while (d && p + 8 <= len) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long b = p + 8, e = b + (long)size;
        if (e > len || e < b) break;
        if (tag & 0x80000000u) got += shop_fx_defs_from_bundle(d + b, (long)size, def);
        else if (tag == 0x35021u) {
            long h = b;
            while (h < e && h - b < 16 && d[h] == 0x11) h++;
            if (h + 16 <= e) {
                uint32_t count = shop_rd_u32(d + h + 12);
                long r0 = h + 16;
                if (count && (long)count <= (e - r0) / SHOP_FXDEF_BYTES)
                    for (uint32_t i = 0; i < count; i++) {
                        const unsigned char *r = d + r0 + (long)i * SHOP_FXDEF_BYTES;
                        char name[64]; int k = 0;
                        while (k < 63 && r[0x180 + k] > 32 && r[0x180 + k] < 127) { name[k] = (char)r[0x180 + k]; k++; }
                        name[k] = 0;
                        int part, kind = shop_effect_of(name, &part);
                        if (kind < 0 || def[kind][part].have) continue;
                        shop_fx_def_read(r, &def[kind][part]);
                        got += def[kind][part].have;
                    }
            }
        }
        p = e;
    }
    return got;
}

/* Value of four evenly spaced keys at phase u in [0,1]. */
static float shop_fx_key(const float k[4], float u) {
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    float x = u * 3.0f; int i = (int)x; if (i > 2) i = 2;
    return k[i] + (k[i + 1] - k[i]) * (x - (float)i);
}

/* Nearest site within radius (horizontal, and within 8 m vertically so a road
 * on an overpass does not open the shop under it); -1 when none. */
static int shop_site_near(const ShopSite *s, int n, const float p[3], float radius) {
    int best = -1; float bd = radius;
    for (int i = 0; s && p && i < n; i++) {
        float d = hypotf(s[i].pos[0] - p[0], s[i].pos[1] - p[1]);
        if (d <= bd && fabsf(s[i].pos[2] - p[2]) < 8.0f) { bd = d; best = i; }
    }
    return best;
}

/* ---- menu ------------------------------------------------------------------ */

/* What buying an item does; main.c applies it. */
enum { SHOP_DO_NONE, SHOP_DO_KIT, SHOP_DO_PART, SHOP_DO_RIM, SHOP_DO_NEON, SHOP_DO_PAINT,
       SHOP_DO_VINYL, SHOP_DO_RIMPAINT, SHOP_DO_ENGINE, SHOP_DO_GEARBOX, SHOP_DO_CAR, SHOP_DO_SPECIAL,
       SHOP_DO_VINYLCOL,     /* a: which of the vinyl's colours, b: the catalogue colour */
       SHOP_DO_SPONSOR,      /* a: the career sponsor; part_name the terms' and races' texts, part_price signing, per URL win, purse */
       SHOP_DO_PERFORMANCE, SHOP_DO_DYNO };

/* An owned car can be on show without being the chosen one, so accepting it always counts. */
static inline int shop_choice_already_fitted(int action, int fitted) {
    return action != SHOP_DO_CAR && fitted;
}

/* Car Specialties beyond trunk audio and neon: item.a is the SPEC_* slot, item.b its option (0 stock). */
enum { SPEC_HEADLIGHT, SPEC_HYDRAULICS, SPEC_DOORS, SPEC_PURGE, SPEC_TINT, SPEC_COUNT };

/* PROVENANCE[SHOP-02]: prices are guesses sized against the race payouts. */
static int shop_price(int action, int level) {
    switch (action) {
    case SHOP_DO_KIT:      return 1500;
    case SHOP_DO_PART:     return 600;
    case SHOP_DO_RIM:      return 800;
    case SHOP_DO_NEON:     return 300;
    case SHOP_DO_PAINT:    return 200;
    case SHOP_DO_VINYL:    return 500;
    case SHOP_DO_RIMPAINT: return 150;
    case SHOP_DO_ENGINE:   return 1000 * level;
    case SHOP_DO_GEARBOX:  return 800 * level;
    case SHOP_DO_CAR:      return 6000;
    case SHOP_DO_SPECIAL:  return 400 + 300 * level;   /* level: the slot's price step (guessed, SHOP-02) */
    default:               return 0;
    }
}

#define SHOP_MAX_CATS 48   /* the graphics shop: finishes, rims, 28 kinds of vinyl and their colours */
static void shop_set_icon(char dst[24], const char *name) { snprintf(dst, 24, "%s", name ? name : ""); }
#define SHOP_MAX_ITEMS 2048   /* a car's vinyl catalogue alone can list several hundred */
typedef struct {
    char label[40];
    char key[48];     /* career ownership key; empty = free and not recorded */
    int action, a, b; /* action arguments, e.g. part slot and value */
    int price;
    float rgb[3];
    char icon[24];    /* stored texture name of its carousel icon; empty = the category's */
    float stat[3];    /* cars: acceleration, top speed, handling, 0..1 across the lot */
    int has_stat;
    int locked;                        /* the career has not unlocked it yet (SHOP-03) */
    int unique;                        /* never sold: the price group of the reward it is (CAR-08), 0 for the rest */
    char why[48];                      /* what unlocks it */
    int nparts;                        /* performance packages: the retail parts it installs */
    uint32_t part_name[4];             /* their language keys */
    int part_price[4];
} ShopItem;
typedef struct { char title[40]; int first, count; char icon[24]; int cam; } ShopCategory;   /* cam: its preview camera row (shop_cam.h), -1 the whole car */

typedef struct {
    int open, site, kind;
    int free;            /* the front end's Customize: nothing is sold, so no prices */
    int wait_for_car;    /* keep the lot screen until the outgoing car is ready */
    int first_car;       /* car lot of the career's opening: a free first car, and no leaving without one */
    int ncat, nitem;
    ShopCategory cat[SHOP_MAX_CATS];
    ShopItem item[SHOP_MAX_ITEMS];
    int depth;           /* 0: category list, 1: items of cat_sel */
    int cat_sel, item_sel;
    char message[64];
} ShopMenu;

static void shop_menu_begin(ShopMenu *m, int site, int kind) {
    memset(m, 0, sizeof *m);
    m->open = 1; m->site = site; m->kind = kind;
}

static int shop_menu_category(ShopMenu *m, const char *title) {
    if (m->ncat >= SHOP_MAX_CATS) return 0;
    ShopCategory *c = &m->cat[m->ncat++];
    snprintf(c->title, sizeof c->title, "%s", title ? title : "");
    c->icon[0] = 0; c->cam = -1;
    c->first = m->nitem; c->count = 0;
    return 1;
}

/* Stock items pass price 0. */
static ShopItem *shop_menu_item(ShopMenu *m, const char *label, const char *key,
                                int action, int a, int b, int price) {
    if (m->ncat == 0 || m->nitem >= SHOP_MAX_ITEMS) return NULL;
    ShopItem *it = &m->item[m->nitem++];
    memset(it, 0, sizeof *it);
    snprintf(it->label, sizeof it->label, "%s", label ? label : "");
    snprintf(it->key, sizeof it->key, "%s", key ? key : "");
    it->action = action; it->a = a; it->b = b; it->price = price;
    m->cat[m->ncat - 1].count++;
    return it;
}

enum { SHOP_IN_UP, SHOP_IN_DOWN, SHOP_IN_CONFIRM, SHOP_IN_BACK };
/* Returns the item index chosen by a confirm, -1 otherwise. Back from the
 * category list closes the menu. Empty categories cannot be opened. */
static int shop_menu_input(ShopMenu *m, int in) {
    if (!m || !m->open) return -1;
    int count = m->depth ? m->cat[m->cat_sel].count : m->ncat;
    int *sel = m->depth ? &m->item_sel : &m->cat_sel;
    switch (in) {
    case SHOP_IN_UP:   if (count) *sel = (*sel + count - 1) % count; break;
    case SHOP_IN_DOWN: if (count) *sel = (*sel + 1) % count; break;
    case SHOP_IN_BACK:
        if (m->depth) m->depth = 0; else m->open = 0;
        m->message[0] = 0;
        break;
    case SHOP_IN_CONFIRM:
        if (!m->depth) {
            if (m->ncat && m->cat[m->cat_sel].count) { m->depth = 1; m->item_sel = 0; m->message[0] = 0; }
        } else if (count) return m->cat[m->cat_sel].first + m->item_sel;
        break;
    }
    return -1;
}

/* ---- the career price tables (PROVENANCE SHOP-02) ------------------------------------------- *
 * GLOBALB holds them twice (two career containers, identical); the first of each is read.
 * 0x34A15: 380-byte blocks, one per performance category and level: u32 category, u32 level (1..3),
 *          u32 part count (0..4), then four 92-byte part slots: u32 id, u32 language key, i32 price.
 * 0x34A1C: 40-byte groups: u32 group id, then three 12-byte levels: i16 rating, i16 price,
 *          u8 unlock kind, u8 level, 2 pad, u32 unlock parameter. A price of -1 means none is set.
 * The part catalogue (0x80034602): 14-byte records in 0x34604 (u8 part type at +4, level in the top
 *          three bits of +5, car at +7, u16 name index at +8) naming entries of the 0x34606 pool
 *          (index x 4). */
enum { SHOP_PERF_WEIGHT, SHOP_PERF_TRANSMISSION, SHOP_PERF_NITROUS, SHOP_PERF_ENGINE, SHOP_PERF_TURBO,
       SHOP_PERF_SUSPENSION, SHOP_PERF_BRAKES, SHOP_PERF_ECU, SHOP_PERF_TIRES, SHOP_PERF_AERO, SHOP_PERF_CATS };
#define SHOP_PRICE_GROUPS 128
typedef struct { int id; uint32_t name; int price; float share[4]; } ShopPerfPart;
typedef struct { int rating, price, kind, level; uint32_t param; } ShopUnlockLevel;
typedef struct {
    int have_perf, have_groups;
    int nperf[SHOP_PERF_CATS][4];                 /* [category][level 1..3] */
    ShopPerfPart perf[SHOP_PERF_CATS][4][4];
    int have_group[SHOP_PRICE_GROUPS];
    ShopUnlockLevel group[SHOP_PRICE_GROUPS][3];  /* [group id][level 1..3 - 1] */
} ShopPriceBook;

static int shop_rd_i32(const unsigned char *p) { return (int)shop_rd_u32(p); }
static int shop_rd_i16(const unsigned char *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }

static void shop_price_book_walk(const unsigned char *d, long len, ShopPriceBook *b) {
    long p = 0;
    while (d && p + 8 <= len) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long s = p + 8, e = s + (long)size;
        if (e > len || e < s) break;
        if (tag & 0x80000000u) shop_price_book_walk(d + s, (long)size, b);
        else if (tag == 0x34A15u && !b->have_perf && size && size % 380 == 0) {
            int ok = 1; ShopPriceBook t; memset(&t, 0, sizeof t);
            for (long o = s; o < e && ok; o += 380) {
                uint32_t cat = shop_rd_u32(d + o), lv = shop_rd_u32(d + o + 4), n = shop_rd_u32(d + o + 8);
                if (cat >= SHOP_PERF_CATS || lv < 1 || lv > 3 || n > 4) { ok = 0; break; }
                t.nperf[cat][lv] = (int)n;
                for (uint32_t k = 0; k < n; k++) {
                    const unsigned char *r = d + o + 12 + 92 * k;
                    t.perf[cat][lv][k].id = (int)shop_rd_u32(r);
                    t.perf[cat][lv][k].name = shop_rd_u32(r + 4);
                    t.perf[cat][lv][k].price = shop_rd_i32(r + 8);
                    for (int a = 0; a < 4; a++) t.perf[cat][lv][k].share[a] = shop_rd_f32(r + 48 + 4 * a);
                    if (t.perf[cat][lv][k].price < -1 || t.perf[cat][lv][k].price > 1000000) ok = 0;
                }
            }
            if (ok) { memcpy(b->nperf, t.nperf, sizeof t.nperf); memcpy(b->perf, t.perf, sizeof t.perf); b->have_perf = 1; }
        } else if (tag == 0x34A1Cu && !b->have_groups && size && size % 40 == 0) {
            for (long o = s; o < e; o += 40) {
                uint32_t id = shop_rd_u32(d + o);
                if (id >= SHOP_PRICE_GROUPS) continue;
                for (int k = 0; k < 3; k++) {
                    const unsigned char *r = d + o + 4 + 12 * k;
                    b->group[id][k] = (ShopUnlockLevel){ shop_rd_i16(r), shop_rd_i16(r + 2), r[4], r[5], shop_rd_u32(r + 8) };
                }
                b->have_group[id] = 1;
            }
            b->have_groups = 1;
        }
        p = e;
    }
}
static int shop_price_book(const unsigned char *d, long len, ShopPriceBook *b) {
    memset(b, 0, sizeof *b);
    shop_price_book_walk(d, len, b);
    return b->have_perf + b->have_groups;
}
/* A group's price at level 1..3, or -1 when the table has none. */
static int shop_group_price(const ShopPriceBook *b, int group, int level) {
    if (!b || group < 0 || group >= SHOP_PRICE_GROUPS || !b->have_group[group] || level < 1 || level > 3) return -1;
    return b->group[group][level - 1].price;
}
/* Sum of a performance category's parts at one level, or -1. */
static int shop_perf_price(const ShopPriceBook *b, int cat, int level) {
    if (!b || !b->have_perf || cat < 0 || cat >= SHOP_PERF_CATS || level < 1 || level > 3 || !b->nperf[cat][level]) return -1;
    int sum = 0;
    for (int k = 0; k < b->nperf[cat][level]; k++) sum += b->perf[cat][level][k].price > 0 ? b->perf[cat][level][k].price : 0;
    return sum;
}

/* The part catalogue of GLOBALB (0x80034602). Rows (0x34604) of 14 bytes: u32 name hash, u8 type +4, level in the
 * top three bits of +5, u16 name offset / 4 +8 into the pool (0x34606), u16 +10 index of its attributes in 0x3460C
 * (0xffff none): there a count and that many u16 indices of (key hash, value) pairs in 0x34605. */
typedef struct { const unsigned char *pool, *rec, *pair, *list; long npool, nrec, npair, nlist; } ShopCatalog;
static int shop_catalog_open(const unsigned char *d, long len, ShopCatalog *c) {
    memset(c, 0, sizeof *c);
    for (long p = 0; d && p + 8 <= len;) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long s = p + 8, e = s + (long)size;
        if (e > len || e < s) break;
        if (tag == 0x80034602u) {
            for (long q = s; q + 8 <= e;) {
                uint32_t t2 = shop_rd_u32(d + q), z2 = shop_rd_u32(d + q + 4);
                if (q + 8 + (long)z2 > e) break;
                if (t2 == 0x34606u) { c->pool = d + q + 8; c->npool = z2; }
                if (t2 == 0x34604u) { c->rec = d + q + 8; c->nrec = z2; }
                if (t2 == 0x34605u) { c->pair = d + q + 8; c->npair = z2; }
                if (t2 == 0x3460Cu) { c->list = d + q + 8; c->nlist = z2; }
                q += 8 + (long)z2;
            }
            break;
        }
        p = e;
    }
    return c->pool && c->rec;
}
static const char *shop_catalog_name(const ShopCatalog *c, long row) {
    long o = (long)(c->rec[row + 8] | c->rec[row + 9] << 8) * 4;
    return o < c->npool && memchr(c->pool + o, 0, (size_t)(c->npool - o)) ? (const char *)c->pool + o : NULL;
}
static int shop_catalog_attribute_hash(const ShopCatalog *c, long row, uint32_t want, uint32_t *value) {
    long at = (long)(c->rec[row + 10] | c->rec[row + 11] << 8);
    if (at == 0xffff || !c->pair || !c->list || 2 * at + 2 > c->nlist) return 0;
    int n = c->list[2 * at] | c->list[2 * at + 1] << 8;
    for (int k = 1; k <= n && 2 * (at + k) + 2 <= c->nlist; k++) {
        long p = 8L * (c->list[2 * (at + k)] | c->list[2 * (at + k) + 1] << 8);
        if (p + 8 <= c->npair && shop_rd_u32(c->pair + p) == want) { *value = shop_rd_u32(c->pair + p + 4); return 1; }
    }
    return 0;
}
static int shop_catalog_attribute(const ShopCatalog *c, long row, const char *key, uint32_t *value) {
    return shop_catalog_attribute_hash(c, row, shop_hash(key), value);
}
static int shop_catalog_level(const unsigned char *d, long len, int type, const char *name) {
    ShopCatalog c;
    if (!shop_catalog_open(d, len, &c) || !name) return -1;
    for (long r = 0; r + 14 <= c.nrec; r += 14) {
        const char *s = c.rec[r + 4] == type ? shop_catalog_name(&c, r) : NULL; size_t k = 0;
        while (s && s[k] && name[k] && toupper((unsigned char)s[k]) == toupper((unsigned char)name[k])) k++;
        if (s && !s[k] && !name[k]) return c.rec[r + 5] >> 5;
    }
    return -1;
}
/* The level of the part with this name hash: 1 to 3 as sold, 4 a unique one, 0 the stock part; -1 when it is not listed. */
static int shop_catalog_part_level(const unsigned char *d, long len, uint32_t hash) {
    ShopCatalog c;
    if (!shop_catalog_open(d, len, &c)) return -1;
    for (long r = 0; r + 14 <= c.nrec; r += 14) if (shop_rd_u32(c.rec + r) == hash) return c.rec[r + 5] >> 5;
    return -1;
}
/* A colour of the catalogue. Paints are type 48 with the finish as their brand attribute: GLOSS (60, level 1),
 * METAL (60, level 2), PEARL (30, level 3), RIM (10 + 20 + 30 of levels 1 to 3), CALIPER, HOSE, MUFFLER; neon is
 * type 54. RGB as stored, 0..255. `material` is the light material the paint is drawn with (src/light_material.h), 0 for
 * none: the attribute's own name is not known, its value is the name hash of one of those records (REN-MAT). */
#define SHOP_ATTR_MATERIAL 0x6ba02c05u
enum { SHOP_CAT_PAINT = 48, SHOP_CAT_VINYLCOLOUR = 49, SHOP_CAT_VINYL = 50, SHOP_CAT_NEON = 54 };
typedef struct { uint32_t hash; char name[24]; int level; unsigned char rgb[3]; uint32_t material; } ShopColour;
static int shop_catalog_colour(const ShopCatalog *c, long row, ShopColour *out) {
    uint32_t v[3]; const char *name = shop_catalog_name(c, row);
    if (!shop_catalog_attribute(c, row, "RED", &v[0]) || !shop_catalog_attribute(c, row, "GREEN", &v[1]) ||
        !shop_catalog_attribute(c, row, "BLUE", &v[2]) || v[0] > 255 || v[1] > 255 || v[2] > 255) return 0;
    out->hash = shop_rd_u32(c->rec + row); out->level = c->rec[row + 5] >> 5;
    size_t n = 0; for (; name && name[n] && n + 1 < sizeof out->name; n++) out->name[n] = name[n];
    out->name[n] = 0; out->material = 0;
    shop_catalog_attribute_hash(c, row, SHOP_ATTR_MATERIAL, &out->material);
    for (int k = 0; k < 3; k++) out->rgb[k] = (unsigned char)v[k];
    return 1;
}
/* The colours of one type and, with `brand`, one finish, in the order of the catalogue. Returns how many. */
static int shop_catalog_colours(const unsigned char *d, long len, int type, const char *brand, ShopColour *out, int cap) {
    ShopCatalog c; int n = 0;
    if (!shop_catalog_open(d, len, &c)) return 0;
    for (long r = 0; r + 14 <= c.nrec && n < cap; r += 14) {
        uint32_t b = 0;
        if (c.rec[r + 4] != type || (brand && (!shop_catalog_attribute(&c, r, "BRAND_NAME", &b) || b != shop_hash(brand)))) continue;
        n += shop_catalog_colour(&c, r, &out[n]);
    }
    return n;
}
/* A vinyl design (type 50). The low five bits of +5 are its kind, 0 Tear .. 28; `remap` is how many colours the
 * player picks for it (0: it has its own). `hash` is that of its texture's name without the car (TEAR_163A). */
#define SHOP_VINYL_KINDS 28
typedef struct { uint32_t hash; char name[28]; int kind, level, remap; } ShopVinyl;
static int shop_catalog_vinyls(const unsigned char *d, long len, ShopVinyl *out, int cap) {
    ShopCatalog c; int n = 0;
    if (!shop_catalog_open(d, len, &c)) return 0;
    for (long r = 0; r + 14 <= c.nrec && n < cap; r += 14) {
        uint32_t on = 0, colours = 0;
        if (c.rec[r + 4] != SHOP_CAT_VINYL) continue;
        ShopVinyl *v = &out[n++]; const char *name = shop_catalog_name(&c, r); size_t k = 0;
        shop_catalog_attribute(&c, r, "REMAP", &on); shop_catalog_attribute(&c, r, "NUMREMAPCOLOURS", &colours);
        v->hash = shop_rd_u32(c.rec + r); v->kind = c.rec[r + 5] & 31; v->level = c.rec[r + 5] >> 5;
        v->remap = on && colours <= 3 ? (int)colours : 0;
        for (; name && name[k] && k + 1 < sizeof v->name; k++) v->name[k] = (unsigned char)name[k] < 127 && (unsigned char)name[k] >= 32 ? name[k] : ' ';
        v->name[k] = 0;
    }
    return n;
}
/* The pixels of a design with `remap` colours are weights: red for the first colour, green for the second, blue for
 * the third, each times the alpha; black stays black. */
static void shop_vinyl_colour(unsigned char *rgb, const unsigned char *alpha, long n, const float colour[3][3]) {
    for (long i = 0; i < n; i++) {
        unsigned char *p = rgb + 3 * i; float sum[3] = { 0, 0, 0 };
        for (int c = 0; c < 3 && alpha[i]; c++)
            for (int k = 0; k < 3; k++) sum[k] += (float)p[c] / (float)alpha[i] * colour[c][k];
        for (int k = 0; k < 3; k++) p[k] = (unsigned char)(sum[k] >= 1 ? 255 : 255 * sum[k] + .5f);
    }
}
/* The colour with this name hash, as presets and car records refer to paints. */
static int shop_catalog_find_colour(const unsigned char *d, long len, uint32_t hash, ShopColour *out) {
    ShopCatalog c;
    if (!hash || !shop_catalog_open(d, len, &c)) return 0;
    for (long r = 0; r + 14 <= c.nrec; r += 14)
        if (shop_rd_u32(c.rec + r) == hash && (c.rec[r + 4] == SHOP_CAT_PAINT || c.rec[r + 4] == SHOP_CAT_VINYLCOLOUR)) return shop_catalog_colour(&c, r, out);
    return 0;
}

/* ---- career progress and part unlocks (PROVENANCE SHOP-03) ---------------------------------- *
 * The first 0x80034A10 container (the main career; the second is shorter and has no shops):
 * 0x34A11 events, 136 bytes: u16 name offset into the 0x34A1D pool at +0, u32 name hash at +8,
 *         up to four u16 track ids (the Paths<id> numbers) at +24/+28/+32/+36, u8 stage at +55;
 *         the kind is in the name (_URL_, _SPON_; the rest are ordinary races); its opening condition
 *         kind at +12 and parameter bytes at +16..+19: 0 a named earlier event won (u32 hash, 0 none),
 *         1 its stage reached, 2 a sponsor choice (not decoded: taken as 1), 3 a number of ordinary
 *         wins (+16 stage, +18 u16 count), 4 ordinary + sponsor + URL wins (+16 stage, +17/+18/+19).
 * 0x34A18 stages, 80 bytes: u8 stage at +0, the hash of its last event at +40 (0 none).
 * 0x34A17 messages, 20 bytes: name offset at +0, condition kind at +2 (12 ordinary wins, 10 URL wins),
 *         u16 count at +8, u16 stage at +10; SMS_LOC_TEXT_* open the city's regions.
 * 0x34A12 shops, 160 bytes: name at +0 (its hash is what unlocks name), u8 type at +80
 *         (0 safe house, 1 graphics, 2 body, 3 performance, 4 car lot, 5 specialties, 6 uniques),
 *         u8 stage at +157.
 * Unlock kinds of a 0x34A1C level: 0 none, 1 a named shop found, 2/3/4 a number of ordinary / URL /
 * sponsor wins in a stage (the parameter's low u16 is the count, its third byte the stage),
 * 6 unlocked from the start. */
#define SHOP_CAREER_EVENTS 256
#define SHOP_CAREER_SHOPS 32
#define SHOP_CAREER_CARS 64
enum { SHOP_RACE_REGULAR, SHOP_RACE_URL, SHOP_RACE_SPONSOR, SHOP_RACE_KINDS };
typedef struct {
    uint32_t hash; int stage, kind, ntrack; int track[4]; char name[32]; int cond; unsigned char param[4];
    char win_movie[24]; /* string-pool offset at +4; empty when absent */
    int mode;            /* +15: 0 circuit (URL and SUV too), 1 sprint, 2 street X, 3 GPS, 4 drag, 5 drift */
    int hidden, suv;     /* +127 not on the map; +13 an SUV race */
    int backward[4], laps[4];   /* each stage's direction (low bit of +26) and lap field (+27) */
    uint32_t place;             /* +40: name of its trigger in the city's PathsFreeRoam.bin */
    int prize;                  /* +48: what the first win pays */
} ShopCareerEvent;
static const char *career_mode_icon(const ShopCareerEvent *x) {
    if (x->mode == 0) return x->kind == SHOP_RACE_URL ? "MODE_ICON_U_RACING_LEAGUE" : x->suv ? "MODE_ICON_SUV" : "MODE_ICON_CIRCUIT";
    static const char *const icon[6] = { "MODE_ICON_CIRCUIT", "MODE_ICON_SPRINT", "MODE_ICON_STREET_CROSS", NULL, "MODE_ICON_DRAG", "MODE_ICON_DRIFT" };
    return x->mode > 0 && x->mode < 6 ? icon[x->mode] : NULL;
}
typedef struct { uint32_t hash; int type, stage; uint32_t place, zone; } ShopWorldShop;   /* place: its trigger in the city, TRIGGER_<name> */
/* Optional 0x34A1F: car hash followed by two event-reference columns. */
typedef struct { uint32_t car, event[2]; } ShopCarUnlock;
typedef struct {
    int nev, nshop, ncar;
    ShopCarUnlock car[SHOP_CAREER_CARS];
    ShopCareerEvent ev[SHOP_CAREER_EVENTS];
    ShopWorldShop shop[SHOP_CAREER_SHOPS];
    uint32_t last[8];                 /* each stage's last event (0 none) */
    int cap[8][5];                    /* 0x34A18 +48..+52: races shown at once per stage: circuit, drag, street X, drift, sprint */
    int region_kind[8], region_count[8];   /* a stage with no last event ends on its region message: wins of a kind */
} ShopCareer;
/* What the player has done: per stage and race kind the events won, the stage reached, and for
   each shop type the highest stage at which one was entered (-1 never). */
typedef struct {
    int wins[8][SHOP_RACE_KINDS]; int stage; int found[8];
    uint32_t shops;                       /* the career's shops entered, a bit each */
    int signed_on[8], sponsor_ev[8][3];   /* a sponsor signed in that stage, and the three events it asks for */
} ShopProgress;

static int shop_career_read(const unsigned char *d, long len, ShopCareer *c) {
    memset(c, 0, sizeof *c);
    for (long p = 0; d && p + 8 <= len;) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long s = p + 8, e = s + (long)size;
        if (e > len || e < s) break;
        if (tag == 0x80034A10u) {
            const unsigned char *pool = NULL, *ev = NULL, *sh = NULL, *st = NULL, *sms = NULL, *cars = NULL; long ncars = 0, npool = 0, nev = 0, nsh = 0, nst = 0, nsms = 0;
            for (long q = s; q + 8 <= e;) {
                uint32_t t2 = shop_rd_u32(d + q), z2 = shop_rd_u32(d + q + 4);
                if (q + 8 + (long)z2 > e) break;
                if (t2 == 0x34A1Du) { pool = d + q + 8; npool = z2; }
                if (t2 == 0x34A11u) { ev = d + q + 8; nev = z2; }
                if (t2 == 0x34A12u) { sh = d + q + 8; nsh = z2; }
                if (t2 == 0x34A18u) { st = d + q + 8; nst = z2; }
                if (t2 == 0x34A17u) { sms = d + q + 8; nsms = z2; }
                if (t2 == 0x34A1Fu) { cars = d + q + 8; ncars = z2; }
                q += 8 + (long)z2;
            }
            if (!pool || !ev || !sh || nev % 136 || nsh % 160) { p = e; continue; }   /* not the main career */
            for (long r = 0; r + 136 <= nev && c->nev < SHOP_CAREER_EVENTS; r += 136) {
                const unsigned char *b = ev + r;
                ShopCareerEvent *x = &c->ev[c->nev];
                memset(x, 0, sizeof *x);   /* a row that was not kept leaves nothing behind */
                long o = b[0] | b[1] << 8; size_t k = 0;
                while (o + (long)k < npool && pool[o + k] && k + 1 < sizeof x->name) { x->name[k] = (char)pool[o + k]; k++; }
                x->name[k] = 0;
                long movie = b[4] | b[5] << 8;
                size_t mn = 0;
                while (movie + (long)mn < npool && pool[movie + mn] && mn + 1 < sizeof x->win_movie) {
                    unsigned char ch = pool[movie + mn];
                    if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                          (ch >= '0' && ch <= '9') || ch == '_')) break;
                    x->win_movie[mn++] = (char)ch;
                }
                if (movie + (long)mn >= npool || pool[movie + mn]) mn = 0;
                x->win_movie[mn] = 0;
                x->hash = shop_rd_u32(b + 8); x->place = shop_rd_u32(b + 40); x->prize = shop_rd_i32(b + 48); if (x->prize < 0 || x->prize > 100000) x->prize = 0; x->stage = b[55]; x->cond = b[12]; memcpy(x->param, b + 16, 4);
                x->kind = strstr(x->name, "_URL_") ? SHOP_RACE_URL : strstr(x->name, "_SPON_") ? SHOP_RACE_SPONSOR : SHOP_RACE_REGULAR;
                int nst = b[126] >= 1 && b[126] <= 4 ? b[126] : 4;
                for (int t = 0; t < nst; t++) {
                    int id = b[24 + 4*t] | b[25 + 4*t] << 8;
                    if (!id) continue;
                    x->backward[x->ntrack] = b[26 + 4*t] & 1; x->laps[x->ntrack] = b[27 + 4*t]; x->track[x->ntrack++] = id;
                }
                x->mode = b[15]; x->hidden = b[127] != 0; x->suv = b[13] != 0;
                if (x->stage <= 7 && x->ntrack) c->nev++;
            }
            for (long r = 0; r + 160 <= nsh && c->nshop < SHOP_CAREER_SHOPS; r += 160) {
                const unsigned char *b = sh + r;
                if (!memchr(b, 0, 80)) continue;
                char at[96]; snprintf(at, sizeof at, "TRIGGER_%.79s", (const char *)b);
                c->shop[c->nshop++] = (ShopWorldShop){ shop_hash((const char *)b), b[80], b[157], shop_hash(at), shop_rd_u32(b + 60) };
            }
            for (long r = 0; st && r + 80 <= nst; r += 80)
                if (st[r] < 8) { c->last[st[r]] = shop_rd_u32(st + r + 40); for (int k = 0; k < 5; k++) c->cap[st[r]][k] = st[r + 48 + k]; }
            for (long r = 0; sms && r + 20 <= nsms; r += 20) {
                const unsigned char *b = sms + r; long o = b[0] | b[1] << 8;
                if (o + 13 > npool || memcmp(pool + o, "SMS_LOC_TEXT_", 13) || (b[2] != 12 && b[2] != 10)) continue;
                int stage = b[10] | b[11] << 8;
                if (stage >= 0 && stage < 8) { c->region_kind[stage] = b[2] == 10 ? SHOP_RACE_URL : SHOP_RACE_REGULAR; c->region_count[stage] = b[8] | b[9] << 8; }
            }
            /* An absent, partial or oversized optional table preserves the old catalogue. */
            if (cars && ncars % 12 == 0 && ncars / 12 <= SHOP_CAREER_CARS)
                for (long r = 0; r < ncars; r += 12) {
                    ShopCarUnlock *u = &c->car[c->ncar++];
                    u->car = shop_rd_u32(cars + r);
                    u->event[0] = shop_rd_u32(cars + r + 4);
                    u->event[1] = shop_rd_u32(cars + r + 8);
                }
            return c->nev > 0;
        }
        p = e;
    }
    return 0;
}

/* The events a sponsor asks for: for each of its three modes the first sponsor race of the stage in that mode not
   taken yet. Returns 1 when all three were found. */
static int shop_sponsor_events(const ShopCareer *c, int stage, const int mode[3], int out[3]) {
    int found = 0;
    for (int k = 0; k < 3; k++) {
        out[k] = -1;
        for (int i = 0; i < c->nev && out[k] < 0; i++) {
            const ShopCareerEvent *x = &c->ev[i];
            if (x->stage != stage || x->kind != SHOP_RACE_SPONSOR || x->mode != mode[k]) continue;
            int taken = 0; for (int j = 0; j < k; j++) taken |= out[j] == i;
            if (!taken) { out[k] = i; found++; }
        }
    }
    return found == 3;
}
/* Application policy: either reference column can open a car; zero means no
 * prerequisite. Cars absent from the optional table keep their old availability.
 * A prerequisite must be offerable by the current forward-only race system;
 * otherwise keep the old availability. Ownership and the first-car choice
 * are handled by the existing menu caller. */
static int shop_car_unlocked(const ShopCareer *c, uint32_t car,
                             int (*won)(uint32_t, void *), void *ctx) {
    for (int i = 0; c && i < c->ncar; i++) {
        const ShopCarUnlock *u = &c->car[i];
        if (u->car != car) continue;
        if (!u->event[0] || !u->event[1] ||
            (won && (won(u->event[0], ctx) || won(u->event[1], ctx)))) return 1;
        for (int j = 0; j < c->nev; j++) {
            const ShopCareerEvent *x = &c->ev[j];
            if ((x->hash == u->event[0] || x->hash == u->event[1]) && x->ntrack &&
                !x->backward[0] && x->mode >= 0 && x->mode <= 5 && x->mode != 3) return 0;
        }
        return 1;   /* no supported prerequisite can be offered */
    }
    return 1;
}

/* Has an event opened? Stage 0 (the opening GPS errands, not in OpenUG2) counts as done. */
static int shop_event_open(const ShopCareer *c, const ShopCareerEvent *x, const ShopProgress *g, int (*won)(uint32_t, void *), void *ctx) {
    if (x->stage > g->stage) return 0;
    if (x->kind == SHOP_RACE_SPONSOR && x->stage < 8) {   /* only the three races one's own sponsor asks for (CAR-12) */
        const int *ev = g->sponsor_ev[x->stage]; int i = (int)(x - c->ev);
        return g->signed_on[x->stage] && (i == ev[0] || i == ev[1] || i == ev[2]);
    }
    const unsigned char *p = x->param;
    switch (x->cond) {
    case 0: {
        uint32_t prev = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        if (!prev) return 1;
        for (int i = 0; i < c->nev; i++) if (c->ev[i].hash == prev && c->ev[i].stage == 0) return 1;
        return won && won(prev, ctx);
    }
    case 3: return p[0] < 8 && g->wins[p[0]][SHOP_RACE_REGULAR] >= (p[2] | p[3] << 8);
    case 4: return p[0] < 8 && g->wins[p[0]][SHOP_RACE_REGULAR] >= p[1] && g->wins[p[0]][SHOP_RACE_SPONSOR] >= p[2] &&
                   g->wins[p[0]][SHOP_RACE_URL] >= p[3];
    default: return 1;   /* 1 the stage reached (checked above), 2 a sponsor choice not decoded */
    }
}

/* The career event a won race on `track` counts for: an open, not yet won one of the player's stage,
   else the highest earlier one. -1 when none fits. */
static int shop_career_event_for(const ShopCareer *c, const ShopProgress *g, int track, int (*won)(uint32_t, void *), void *ctx) {
    int best = -1;
    for (int i = 0; c && g && i < c->nev; i++) {
        const ShopCareerEvent *x = &c->ev[i];
        if (!x->stage || (won && won(x->hash, ctx)) || !shop_event_open(c, x, g, won, ctx)) continue;
        int uses = 0; for (int t = 0; t < x->ntrack; t++) uses |= x->track[t] == track;
        if (uses && (best < 0 || x->stage > c->ev[best].stage)) best = i;
    }
    return best;
}

/* Progress from the won events. The player starts in stage 1 and passes a stage by winning its last
   event, or, for a stage without one, by its region message's count of wins (stage 1: five ordinary
   wins). */
static void shop_progress(const ShopCareer *c, int (*won)(uint32_t, void *), void *ctx, ShopProgress *g) {
    ShopProgress was = *g;   /* the shops found and the sponsors signed are the caller's */
    memset(g, 0, sizeof *g); memcpy(g->found, was.found, sizeof was.found); g->shops = was.shops;
    memcpy(g->signed_on, was.signed_on, sizeof was.signed_on); memcpy(g->sponsor_ev, was.sponsor_ev, sizeof was.sponsor_ev);
    for (int i = 0; c && i < c->nev; i++)
        if (won && won(c->ev[i].hash, ctx)) g->wins[c->ev[i].stage & 7][c->ev[i].kind]++;
    g->stage = 1;
    while (c && g->stage < 5) {
        int s = g->stage, pass;
        if (c->last[s]) pass = won && won(c->last[s], ctx);
        else pass = c->region_count[s] > 0 && g->wins[s][c->region_kind[s]] >= c->region_count[s];
        if (!pass) break;
        g->stage++;
    }
}

/* Is a level unlocked? 1 yes, 0 no (and `why` says what is missing). */
static int shop_unlocked(const ShopUnlockLevel *u, const ShopCareer *c, const ShopProgress *g, char *why, size_t cap) {
    if (why && cap) why[0] = 0;
    if (!u || u->kind == 0 || u->kind == 6) return 1;
    if (u->kind >= 2 && u->kind <= 4) {
        int need = (int)(u->param & 0xFFFF), stage = (int)(u->param >> 16 & 0xFF), k = u->kind - 2;
        if (stage < 8 && g->wins[stage][k] >= need) return 1;
        static const char *const what[3] = { "races", "URL races", "sponsor races" };
        if (why) snprintf(why, cap, "Win %d %s in stage %d", need, what[k], stage);
        return 0;
    }
    if (u->kind == 1) {
        for (int i = 0; c && i < c->nshop; i++) {
            if (c->shop[i].hash != u->param) continue;
            int t = c->shop[i].type & 7;
            if (g->found[t] >= c->shop[i].stage || ((g->shops >> i & 1u) && c->shop[i].stage <= g->stage)) return 1;
            if (why) snprintf(why, cap, "Find this shop in stage %d", c->shop[i].stage);
            return 0;
        }
        return 1;   /* an unknown shop locks nothing */
    }
    return 1;
}

/* ---- career races in free roam (PROVENANCE SHOP-11) --------------------------------------- */
/* The cap column of an event mode: circuit, drag, street X, drift, sprint; -1 for GPS errands. */
static int shop_mode_cap_column(int mode) {
    static const int col[6] = { 0, 4, 2, -1, 1, 3 };
    return mode >= 0 && mode < 6 ? col[mode] : -1;
}
/* The career races offered now: open, not yet won, not GPS errands, one at a place, at most the stage's
   cap per mode (taken in table order, earlier stages first). Writes event indices; returns how many. */
static int shop_career_offers(const ShopCareer *c, const ShopProgress *g, int (*won)(uint32_t, void *), void *ctx,
                              int *out, int cap_out) {
    int n = 0, used[5] = {0};
    for (int s = 1; c && g && s <= g->stage; s++)
        for (int i = 0; i < c->nev && n < cap_out; i++) {
            const ShopCareerEvent *x = &c->ev[i];
            int col = shop_mode_cap_column(x->mode);
            if (x->stage != s || col < 0 || !x->ntrack) continue;
            if ((won && won(x->hash, ctx)) || !shop_event_open(c, x, g, won, ctx)) continue;
            int limit = c->cap[g->stage][col] > 0 ? c->cap[g->stage][col] : 1;
            if (used[col] >= limit) continue;
            int taken = 0; for (int k = 0; k < n; k++) taken |= x->place && c->ev[out[k]].place == x->place;
            if (taken) continue;   /* half the places serve two or more events in turn */
            used[col]++; out[n++] = i;
        }
    return n;
}
/* Where a career event waits in the city: a trigger of TRACKS/ROUTES<region>/PathsFreeRoam.bin (container
   0x80034147, chunk 0x3414A, 0x11 filler; records of +66 u16 bytes: type +0, centre +4/+8/+20, name +48, a
   whole-metre point on the road beside it +52..+60, corner count +64, corners from +68). Type 13 is a race's,
   14 a shop's: the shops' own markers stand on the centres of theirs. Returns 1, the centre and the road point. */
static int shop_trigger_place(const unsigned char *d, long len, uint32_t type, uint32_t name, float xyz[3], float road[2]) {
    for (long p = 0; d && name && p + 8 <= len;) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long s = p + 8, e = s + (long)size;
        if (e > len || e < s) break;
        if (tag == 0x80034147u) { p = s; continue; }
        if (tag == 0x3414Au) {
            long r = s;
            while (r < e && d[r] == 0x11) r++;
            for (long step; r + 68 <= e; r += step) {
                step = d[r + 66] | d[r + 67] << 8;
                if (step < 68 || r + step > e) break;
                if (shop_rd_u32(d + r) != type || shop_rd_u32(d + r + 48) != name) continue;
                xyz[0] = shop_rd_f32(d + r + 4); xyz[1] = shop_rd_f32(d + r + 8); xyz[2] = shop_rd_f32(d + r + 20);
                road[0] = (float)(int32_t)shop_rd_u32(d + r + 52); road[1] = (float)(int32_t)shop_rd_u32(d + r + 56);
                return isfinite(xyz[0]) && isfinite(xyz[1]) && isfinite(xyz[2]);
            }
        }
        p = e;
    }
    return 0;
}
static int shop_event_place(const unsigned char *d, long len, uint32_t name, float xyz[3], float road[2]) {
    return shop_trigger_place(d, len, 13, name, xyz, road);
}
/* Start line of a track from a TRACKS/ROUTES<region>/TrackPosMarkersAll.bin buffer: chunk 0x34146,
   0x11 filler, 48-byte markers (name hash +8, xyz +16/+20/+24, track +36); ForwardStartLine or
   BackwardStartLine. Returns 1 and the position. */
static int shop_start_line(const unsigned char *d, long len, int track, int backward, float xyz[3]) {
    const uint32_t want = shop_hash(backward ? "BackwardStartLine" : "ForwardStartLine");
    for (long p = 0; d && p + 8 <= len;) {
        uint32_t tag = shop_rd_u32(d + p), size = shop_rd_u32(d + p + 4);
        long s = p + 8, e = s + (long)size;
        if (e > len || e < s) break;
        if (tag == 0x34146u) {
            long r = s;
            while (r < e && d[r] == 0x11) r++;
            for (; r + 48 <= e; r += 48)
                if (shop_rd_u32(d + r + 8) == want && (int)shop_rd_u32(d + r + 36) == track) {
                    for (int a = 0; a < 3; a++) xyz[a] = shop_rd_f32(d + r + 16 + 4 * a);
                    return isfinite(xyz[0]) && isfinite(xyz[1]) && isfinite(xyz[2]);
                }
        }
        p = e;
    }
    return 0;
}

#endif
