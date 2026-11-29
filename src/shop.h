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

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { SHOP_BODY, SHOP_SPECIALTIES, SHOP_GRAPHICS, SHOP_PERFORMANCE, SHOP_CARLOT, SHOP_GARAGE, SHOP_KINDS };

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
       SHOP_DO_VINYL, SHOP_DO_RIMPAINT, SHOP_DO_ENGINE, SHOP_DO_GEARBOX, SHOP_DO_CAR, SHOP_DO_SPECIAL };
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

#define SHOP_MAX_CATS 16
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
} ShopItem;
typedef struct { char title[40]; int first, count; char icon[24]; } ShopCategory;

typedef struct {
    int open, site, kind;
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
    c->icon[0] = 0;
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

#endif
