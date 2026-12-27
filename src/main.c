/* main.c — OpenUG2: an open reimplementation of Need for Speed: Underground 2.
 * Loads the original game data directly (no Wine/box64), assembles a track
 * section, decodes its textures, and drives a textured car with AI opponents
 * around a circuit — SDL2 + OpenGL, portable across x86 and ARM.
 *
 * main.c is the orchestrator: setup, the game loop, input, race flow and HUD.
 * The engine proper lives in the modules it drives:
 *   nfsu2.h    — chunk parser (ground truth — do not "optimize")
 *   render.*   — Renderer: GL objects, shaders, matrices, font, screenshot
 *   physics.*  — car kinematics, wall + car-to-car collision
 *   ai.*       — racing-line opponents, circuit loading
 *   audio.*    — procedural engine/road/skid synth
 *   resource.* — file mapping + track/car/circuit discovery
 *
 * Desktop (x86/ARM, Linux/macOS/Windows): legacy GL 2.1 + GLSL 120.
 * Embedded / mobile (ARM): OpenGL ES 2.0 + GLSL 100 — build with -DN2_GLES
 * (links -lGLESv2). The shaders are written to compile on both.
 */
#include <stdio.h>
#include <string.h>
#include "postrace.h"
#include "postrace_return_policy.h"
#include <ctype.h>
#include <math.h>
#include <assert.h>
#include <time.h>
#include "free_run.h"
#include <limits.h>
#include "host_event_filter.h"
#include <SDL.h>

#include "nfsu2.h"
#include "save_notice.h"
#include "car_mod.h"
#include "render.h"
#include "speed_blur.h"
#include "rhi.h"
#include "touch_controls.h"
#include "physics.h"
#include "drag_shift_rules.h"
#include "drive_stage1.h"
#include "drive_trace.h"
#include "player_motion.h"
#include "drive_presentation.h"
#include "host_actor_presence.h"
#include "tire_marks.h"
#include "tire_marks_drive.h"
#include "host_career_start.h"
#include "ai.h"
#include "audio.h"
#include "resource.h"
#include "world.h"
#include "world_resident.h"
#include "world_mesh.h"   /* F3 prelight/normal/wireframe debug pipeline */
#include "lap_knockout_host.h"
#include "knockout_actor_presence.h"
#include "knockout_finish_step.h"
#include "hud.h"          /* stage 8: opt-in in-game player HUD (--hud) */
#include "host_hud_frame.h"
#include "hud_race.h"
#include "gps_guide.h"
#include "gps_marker.h"
#include "hud_host.h"     /* GL-free HUD context/preview policy */
#include "host_result_caption.h"
#include "map_bake.h"     /* city minimap detail levels */
#include "drift_finish_policy.h"
#include "graphics_policy.h"
#include "career.h"
#include "shop.h"
#include "shop_ui.h"
#include "shop_controller.h"
#include "main_menu.h"
#include "lap_records.h"
#include "career_host.h"
#include "tournament.h"
#include "challenge.h"
#include "shop_cam.h"
#include "host_finish_policy.h"
#include "host_return_policy.h"
#include "pause_menu_layout.h"
#include "save_import.h"
#include "garage.h"
#include "rear_mirror.h"
#include "camera.h"

#include "sky_morph.h"
/* ---- free-roam shops (shop.h) ---------------------------------------------- */
static int g_shop_want_car = -1;   /* the car lot or safe house asked for this car */
static int g_shop_car_committed = -1;   /* the car to leave with: the one bought or selected last, or the one the player came in */
static int g_shop_car_chosen;      /* the player bought or selected the car shown, this visit */
static const Career *g_shop_career;   /* read by shop_owned while the shop screens are open */
/* What the shops installed, per car (garage.h), and a stored setup waiting for its car to load. */
static Garage g_garage; static int g_garage_on; static char g_garage_file[512];
static int g_profile_changed;
static int g_fit_pending; static GarageFit g_fit_restore;
/* The front end's own setups (Customize), beside the career's: what is fitted there costs nothing and never
   reaches the career's cars. */
static Garage g_custom; static int g_custom_on; static char g_custom_file[512];
static int g_customizing;        /* a shop is open from Customize */
enum { SETUP_CAREER, SETUP_CUSTOM, SETUP_STOCK };
#include "boot_sequence.h"
static int g_fit_setup;          /* what the loaded car wears */
/* A kit or part bought in a shop, waiting for the engine to install it (result 1) or refuse (-1). */
static int g_shop_txn, g_shop_txn_buy, g_shop_txn_result; static ShopItem g_shop_txn_item;
static Career *g_shop_txn_career; static char g_shop_txn_car[32]; static int g_shop_txn_custom;
static void shop_key_text(char *out, size_t cap, const char *s) {   /* career key characters only */
    size_t n = 0;
    for (; s && *s && n + 1 < cap; s++)
        out[n++] = (char)(((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') ||
                           *s == '-' || *s == '.') ? *s : '_');
    out[n] = 0;
}
static ShopItem *shop_colour_item(ShopMenu *m, const char *label, const char *keyfmt, int action,
                                  int a, float r, float g, float b, int price) {
    char key[48] = "";
    if (keyfmt && price) snprintf(key, sizeof key, keyfmt, label);
    ShopItem *it = shop_menu_item(m, label, key, action, a, 0, price);
    if (it) { it->rgb[0] = r; it->rgb[1] = g; it->rgb[2] = b; }
    return it;
}
static unsigned char *load_global_car_data(const char *root, long *len);
/* The career price tables and part catalogue of GLOBALB (PROVENANCE SHOP-02), read once. */
static ShopPriceBook g_prices; static unsigned char *g_gdata; static long g_glen; static int g_prices_tried;
static ShopCareer g_career_data; static int g_career_data_ok; static int g_unlock_all;
static void shop_prices_load(const char *dataroot) {
    if (g_prices_tried) return;
    g_prices_tried = 1;
    g_gdata = load_global_car_data(dataroot, &g_glen);
    int n = g_gdata ? shop_price_book(g_gdata, g_glen, &g_prices) : 0;
    g_career_data_ok = g_gdata && shop_career_read(g_gdata, g_glen, &g_career_data);
    printf("shop: career data %s (%d events, %d shops)\n", g_career_data_ok ? "read" : "unavailable", g_career_data.nev, g_career_data.nshop);
    for (int s = 1; g_career_data_ok && s <= 5; s++) {
        const char *last = NULL;
        for (int i = 0; i < g_career_data.nev; i++) if (g_career_data.ev[i].hash == g_career_data.last[s]) last = g_career_data.ev[i].name;
        if (last) printf("  stage %d ends with %s\n", s, last);
        else printf("  stage %d ends with %d %s wins\n", s, g_career_data.region_count[s], g_career_data.region_kind[s] == SHOP_RACE_URL ? "URL" : "ordinary");
    }
    printf("shop: retail prices %s (performance %s, groups %s)\n", n ? "read" : "unavailable, using OpenUG2's",
           g_prices.have_perf ? "yes" : "no", g_prices.have_groups ? "yes" : "no");
}
static int shop_retail(int price, int fallback) { return price >= 0 ? price : fallback; }
/* A group's level-1 price: the body pieces' own styles are not tied to retail levels yet (SHOP-02). */
static int shop_group_l1(int group, int fallback) { return shop_retail(shop_group_price(&g_prices, group, 1), fallback); }
/* What the part catalogue says of each design of the loaded car; kind -1 for those it does not list, the masks. */
static ShopVinyl g_vinyl_info[4096];
/* The 60 vinyl colours of the catalogue, and a white, black and red from them to begin with. */
static ShopColour g_vinyl_colour[60]; static int g_vinyl_colours;
static void vinyl_colours_reset(void) { g_dbg.vinyl_col[0]=1;g_dbg.vinyl_col[1]=0;g_dbg.vinyl_col[2]=2; }
static void vinyl_colours_load(void) {
    if(!g_vinyl_colours)g_vinyl_colours=shop_catalog_colours(g_gdata,g_glen,SHOP_CAT_VINYLCOLOUR,NULL,g_vinyl_colour,60);
}
/* Catalogue paints over 255 come out too dark: a white Peugeot in the PC game's Car Specialties shop measures 205 on
   its body where ours, in the catalogue's whitest metallic (240), measured 150. 1.37 would match that paint and 1.7
   the whitest gloss (190); which one the frame shows is not known. */
#define PAINT_GAIN 1.5f
/* The paint a car leaves the factory in: the first of the two paint names of its 0x34600 record (+0x84C, +0x850). */
static int car_factory_colour(const char *car, ShopColour *out) {
    long at = g_gdata ? n2_global_car_record(g_gdata, g_glen, car) : -1;
    return at >= 0 && at + 0x854 <= g_glen && shop_catalog_find_colour(g_gdata, g_glen, n2_u32(g_gdata + at + 0x84C), out);
}
/* The stored Cost of a car (its 0x34600 record, +0x87C), or -1. */
#include "fe_worldmap_city.h"
static int shop_car_cost(const char *car) {
    long at = g_gdata ? n2_global_car_record(g_gdata, g_glen, car) : -1;
    if (at < 0 || at + 0x880 > g_glen) return -1;
    int c; memcpy(&c, g_gdata + at + 0x87C, 4);
    return c > 0 && c < 10000000 ? c : -1;
}
/* A car to drive rather than traffic: its 0x34600 record's +0x844 is 0 on the 31 racing cars and 2 on the 15
   traffic ones. Without the table every car counts. */
static int car_is_player(const char *car) {
    long at = g_gdata ? n2_global_car_record(g_gdata, g_glen, car) : -1;
    return at < 0 || at + 0x848 > g_glen || n2_u32(g_gdata + at + 0x844) == 0;
}
/* Career progress (SHOP-03): won career events and found shops are kept as owned keys. */
static int shop_event_won(uint32_t hash, void *ctx) {
    char key[24]; snprintf(key, sizeof key, "CEV/%08x", hash);
    return career_owns((const Career *)ctx, key);
}
static ChallengeData g_chal; static int g_chal_read;   /* the career's sponsors, timed drives and messages */
static ShopProgress shop_progress_of(const Career *career) {
    ShopProgress g; memset(&g, 0, sizeof g);
    for (int t = 0; t < 8; t++) g.found[t] = -1;
    for (int i = 0; career && i < career->nowned; i++) {
        int type, stage;
        unsigned hash;
        if (sscanf(career->owned[i], "SHOP/%8x", &hash) == 1)
            for (int k = 0; k < g_career_data.nshop; k++) if (g_career_data.shop[k].hash == hash) g.shops |= 1u << k;
        if (sscanf(career->owned[i], "SPONSOR/%d/%8x", &stage, &hash) == 2 && stage >= 0 && stage < 8)
            for (int k = 0; k < g_chal.nsponsor; k++) if (g_chal.sponsor[k].hash == hash && g_chal.sponsor[k].stage == stage)
                g.signed_on[stage] = shop_sponsor_events(&g_career_data, stage, g_chal.sponsor[k].mode, g.sponsor_ev[stage]);
        if (sscanf(career->owned[i], "FOUND/%d/%d", &type, &stage) == 2 && type >= 0 && type < 8 && stage > g.found[type]) g.found[type] = stage;
    }
    shop_progress(&g_career_data, shop_event_won, (void *)career, &g);
    return g;
}
static unsigned char *g_place_data; static long g_place_len;   /* the city's PathsFreeRoam.bin: its triggers */
/* Entering a shop finds that one (SHOP-03): SHOP/<name hash>. Without the city's triggers, as in careers saved before
   27 Dec 2026, FOUND/<type>/<stage> counts for every shop of the type up to that stage. */
static int career_find_shop(Career *career, const ShopSite *site) {
    char key[24]; float at[3], road[2];
    for (int i = 0; i < g_career_data.nshop; i++)
        if (shop_trigger_place(g_place_data, g_place_len, 14, g_career_data.shop[i].place, at, road) && hypotf(at[0] - site->pos[0], at[1] - site->pos[1]) < 40.0f) {
            snprintf(key, sizeof key, "SHOP/%08x", g_career_data.shop[i].hash);
            return career_grant(career, key);
        }
    ShopProgress g = shop_progress_of(career);
    snprintf(key, sizeof key, "FOUND/%d/%d", shop_retail_type(site->kind), g.stage);
    return career_grant(career, key);
}
/* Career races offered in free roam (SHOP-11): open, not won, by the stage's caps. */
#define CAREER_OFFERS 64
#define CAREER_ENGAGE_M 6.5f   /* half the authored 8 m square, and 2.5 m for the car's own length */
static int g_offer_n, g_offer_ev[CAREER_OFFERS], g_offer_world[CAREER_OFFERS], g_offer_region[CAREER_OFFERS], g_offer_dirty = 1;
static const char *const career_region[8] = { "L4RA", "L4RB", "L4RC", "L4RD", "L4RF", "L4RG", "L4RH", "L4RR" };
/* A career race in another region's scene (SHOP-11): the event waiting for the switch, and where to
   come back to in the free-roam city afterwards. */
static int g_career_switch_ev = -1, g_career_away, g_career_return_pending;
static int g_career_beside;   /* a race of this city is on: afterwards back beside its marker */
static float g_career_return_pos[3], g_career_return_heading;
static char g_career_home[64];
static float g_offer_pos[CAREER_OFFERS][3], g_offer_road[CAREER_OFFERS][2];   /* the marker, and the road beside it */
static int g_career_race_ev = -1;   /* the career event being raced, or -1 */
static Tournament g_tour;           /* its standings when it runs over several races (URL) */
static char g_tour_notice[64];
static unsigned char *g_marker_data[8]; static long g_marker_len[8]; static int g_markers_loaded;
/* Rachel's messages and the timed drives (challenge.h, CAR-08). Career keys: OUTRUN/<stage>/<won>, OUTLOST/<lost>,
   CHAL/<name hash> a drive done, SMS/<name hash> a message received, READ/<name hash> read. */
static int g_star_n, g_star[CHALLENGES]; static float g_star_pos[CHALLENGES][3];
static int g_star_near = -1, g_star_call = -1;   /* the star within reach; the one whose call is on the screen */
static int g_run = -1, g_run_retry, g_unique_menu = -1, g_cover = -1;   /* the drive on; its failure being asked about; the reward being chosen */
static int g_sponsor_ask = 1, g_sponsor_pick = -1;          /* look for a stage without a sponsor; the one being signed */
static int g_unique_open = -1, g_roam_mail;                 /* the reward to open a menu for; free roam, where messages can be read */
static float g_run_left, g_run_far, g_run_goal[3], g_roam_seconds;   /* seconds left, metres at the start, the place to reach */
#define CHALLENGE_REACH_M 12.0f   /* within the authored square of the place, and the car's own length */
static char g_mail_notice[96]; static Uint32 g_mail_notice_until;
static ShopMail g_mail[CAREER_MESSAGES]; static uint32_t g_mail_hash[CAREER_MESSAGES]; static int g_mail_n;
static char g_mail_from[CAREER_MESSAGES][64], g_mail_subject[CAREER_MESSAGES][96], g_mail_body[CAREER_MESSAGES][1280];
static int career_flag(const Career *c, const char *what, uint32_t hash) { char k[24]; snprintf(k, sizeof k, "%s/%08x", what, hash); return career_owns(c, k); }
static int career_flag_set(Career *c, const char *what, uint32_t hash) { char k[24]; snprintf(k, sizeof k, "%s/%08x", what, hash); return career_grant(c, k); }
#include "world_tips.h"
static int career_outruns(const Career *c, int out[8]) {   /* won, by the stage they were won in; returns the ones lost */
    int stage, n, lost = 0; memset(out, 0, 8 * sizeof *out);
    for (int i = 0; c && i < c->nowned; i++) {
        if (sscanf(c->owned[i], "OUTRUN/%d/%d", &stage, &n) == 2 && stage >= 0 && stage < 8) out[stage] = n;
        else if (sscanf(c->owned[i], "OUTLOST/%d", &n) == 1) lost = n;
    }
    return lost;
}
static void career_offers_update(const char *dataroot, const Career *career, const World *world, const char *track) {
    if (!g_offer_dirty) return;
    if (!g_career_home[0] && track) snprintf(g_career_home, sizeof g_career_home, "%s", track);
    if (track && strcmp(track, g_career_home)) { g_offer_n = g_star_n = 0; return; }   /* offers live in the free-roam city only */
    g_offer_dirty = 0; g_offer_n = 0;
    if (!g_career_data_ok || !career) return;
    if (!g_chal_read) { g_chal_read = 1; if (!challenge_read(g_gdata, g_glen, &g_chal)) printf("Career: no timed drives in the data\n"); }
    if (!g_markers_loaded) {
        g_markers_loaded = 1;
        static const char *const reg[8] = { "L4RA", "L4RB", "L4RC", "L4RD", "L4RF", "L4RG", "L4RH", "L4RR" };
        for (int r = 0; r < 8; r++) { char path[1024]; snprintf(path, sizeof path, "%s/TRACKS/ROUTES%s/TrackPosMarkersAll.bin", dataroot, reg[r]);
            g_marker_data[r] = n2_read_file(path, &g_marker_len[r]); }
        const char *stem = !strncmp(g_career_home, "STREAM", 6) ? g_career_home + 6 : "L4RA";
        char path[1024]; snprintf(path, sizeof path, "%s/TRACKS/ROUTES%s/PathsFreeRoam.bin", dataroot, stem);
        g_place_data = n2_read_file(path, &g_place_len);
    }
    ShopProgress g = shop_progress_of(career);
    int ev[CAREER_OFFERS], n = shop_career_offers(&g_career_data, &g, shop_event_won, (void *)career, ev, CAREER_OFFERS);
    for (int i = 0; i < n; i++) {
        const ShopCareerEvent *x = &g_career_data.ev[ev[i]];
        int wi = -1;
        for (int k = 0; k < world->city.nev; k++) if (world->city.ev[k].id == x->track[0]) { wi = k; break; }
        float pos[3]; int ok = 0, r = 0;
        for (; r < 8 && !ok; r++) ok = g_marker_data[r] && shop_start_line(g_marker_data[r], g_marker_len[r], x->track[0], x->backward[0], pos);
        if (!ok) continue;   /* no start line */
        r--;
        /* the marker stands on the event's own trigger in the city, wherever the race itself is run; a set
           without that trigger has it on the start line, where a track of another region needs city ground above */
        float road[2] = { pos[0], pos[1] };
        if (!shop_event_place(g_place_data, g_place_len, x->place, pos, road) && wi < 0) {
            WGroundHit gh;
            if (world_ground_hit(&world->neighborhood.scene, pos[0], pos[1], pos[2] + 3.0f, &gh) == WSURF_NONE || fabsf(gh.z - pos[2]) > 40.0f) continue;
            pos[2] = gh.z;   /* the city's surface over the venue (the venues lie below it, e.g. the stadium at 6.6 m under 21 m) */
        }
        g_offer_ev[g_offer_n] = ev[i]; g_offer_world[g_offer_n] = wi; g_offer_region[g_offer_n] = r;
        memcpy(g_offer_road[g_offer_n], road, sizeof road);
        memcpy(g_offer_pos[g_offer_n], pos, sizeof pos); g_offer_n++;
    }
    int outruns[8]; career_outruns(career, outruns); g_star_n = 0;
    for (int i = 0; i < g_chal.n; i++) {   /* a star for every drive that has opened and is not done */
        float road[2];
        if (!challenge_open(&g_chal.c[i], &g, outruns) || career_flag(career, "CHAL", g_chal.c[i].hash) ||
            !shop_event_place(g_place_data, g_place_len, g_chal.c[i].start, g_star_pos[g_star_n], road)) continue;
        g_star[g_star_n++] = i;
    }
    printf("Career: stage %d, %d races offered, %d stars\n", g.stage, g_offer_n, g_star_n);
}
static void career_count(Career *c, const char *prefix) {   /* PREFIX/n becomes PREFIX/n+1 */
    char k[CAREER_KEY]; size_t len = strlen(prefix); int n = 0;
    for (int i = 0; i < c->nowned; i++) if (!strncmp(c->owned[i], prefix, len) && c->owned[i][len] == '/') {
        n = atoi(c->owned[i] + len + 1); snprintf(k, sizeof k, "%s", c->owned[i]); career_revoke(c, k); break; }
    snprintf(k, sizeof k, "%.30s/%d", prefix, n + 1); career_grant(c, k);
}
/* An outrun is over: its bank won, or as much of it as there is lost. Returns the change. */
static int career_outrun_result(Career *c, int won) {
    ShopProgress g = shop_progress_of(c); int bank = g_chal_read && g_chal.n ? g_chal.outrun_bank[g.stage] : 100;
    if (bank < 0) bank = 0;
    char k[24]; snprintf(k, sizeof k, "OUTRUN/%d", g.stage);
    career_count(c, won ? k : "OUTLOST");
    if (!won) bank = c->money < bank ? -(int)c->money : -bank;
    c->money += bank;
    g_offer_dirty = 1;
    return bank;
}
static ShopProgress g_sms_progress; static int g_sms_outruns[8], g_unread;   /* as of the last look, once a second */
static int career_sms_done(uint32_t hash, void *ctx) {   /* an event won, a drive opened, or a step of the opening behind us */
    const Career *c = ctx;
    if (shop_event_won(hash, ctx)) return 1;
    for (int i = 0; i < g_chal.n; i++) if (g_chal.c[i].sms == hash) return challenge_open(&g_chal.c[i], &g_sms_progress, g_sms_outruns);
    if (career_on_loan(c)) return 0;
    for (int i = 0; i < g_career_data.nev; i++) if (g_career_data.ev[i].hash == hash) return g_career_data.ev[i].stage == 0;
    return hash == shop_hash("CRIB_1");
}
static int career_unread(const Career *c) {   /* messages not read yet */
    int n = 0; unsigned h;
    for (int i = 0; c && i < c->nowned; i++) if (sscanf(c->owned[i], "SMS/%8x", &h) == 1 && !career_flag(c, "READ", h)) n++;
    return n;
}
/* Take in the messages that are due. Returns how many came. */
static int career_messages_update(Career *c) {
    if (!g_chal_read || !g_chal.n) return 0;
    g_sms_progress = shop_progress_of(c); int lost = career_outruns(c, g_sms_outruns), won = 0, came = 0;
    for (int s = 0; s < 8; s++) won += g_sms_outruns[s];
    for (int i = 0; i < g_chal.nsms; i++) {
        const CareerMessage *m = &g_chal.sms[i];
        if (career_flag(c, "SMS", m->hash)) continue;
        /* the lot calls for Rachel's car while it is borrowed; her garage is not in OpenUG2; the X marks come with a sponsor */
        int due = !strcmp(m->name, "SMS_LOC_GO_TO_CAR_LOT_NOW") ? career_on_loan(c) && g_roam_seconds > 20.0f
                : !strcmp(m->name, "SMS_LOC_GO_TO_GARAGE") ? 0
                : !strcmp(m->name, "SMS_LOC_X_SPONSOR") ? g_sms_progress.signed_on[2] != 0
                : message_due(m, &g_sms_progress, career_sms_done, c, g_roam_seconds, won, lost);
        if (due && career_flag_set(c, "SMS", m->hash)) { came++; printf("Career: message %s\n", m->name); }
    }
    g_unread = career_unread(c);
    return came;
}
static uint32_t text_key_more(uint32_t key, const char *more) { for (; *more; more++) key = key * 33u + (unsigned char)*more; return key; }
static const char *challenge_reward_name(const ShopUi *ui, int group) {
    static const struct { int group; const char *name; } n[] = { {11,"Hoods"}, {12,"Spoilers"}, {13,"Rims"}, {22,"Wide Body Kits"}, {62,"Vinyls"} };
    (void)ui;
    for (int i = 0; i < (int)(sizeof n / sizeof *n); i++) if (n[i].group == group) return n[i].name;
    return "Parts";
}
/* The texts of one message; those of the drives share a few general ones. */
static void career_mail_text(const ShopUi *ui, const CareerMessage *m, char *from, size_t nfrom, char *subject, size_t nsubject, char *body, size_t nbody) {
    const Challenge *c = NULL; char key[64], word[64] = "";
    for (int i = 0; i < g_chal.n; i++) if (g_chal.c[i].sms == m->hash) c = &g_chal.c[i];
    challenge_fill(shop_ui_text(ui, shop_hash("SMS_FROM_HEADER"), "From: %s"), shop_ui_text(ui, m->from, "Rachel"), from, nfrom);
    if (!c) {
        /* only the first of the seventeen car unlocks has a text */
        uint32_t name = !strncmp(m->name, "SMS_CAR_UNLOCK_", 15) ? shop_hash("SMS_CAR_UNLOCK_1") : m->hash;
        challenge_fill(shop_ui_text(ui, shop_hash("SMS_SUBJECT_HEADER"), "Subject: %s"), shop_ui_text(ui, text_key_more(name, "_SUBJECT"), m->name), subject, nsubject);
        snprintf(body, nbody, "%s", shop_ui_text(ui, text_key_more(name, "_BODY"), ""));
        return;
    }
    if (c->type == CHALLENGE_SHOWCASE) {   /* the first of the five is cut short in the language file */
        snprintf(key, sizeof key, "SMS_SHOWCASE_GENERIC_%d", 2 + (int)(c->hash % 4u));
        snprintf(word, sizeof word, "%s", shop_ui_text(ui, text_key_more(c->title, "_TITLE"), "a tuner magazine"));
    } else if (c->type == CHALLENGE_VISUAL) {
        snprintf(key, sizeof key, "SMS_VISUAL_GENERIC_%d", 1 + (int)(c->hash % 5u));
        snprintf(word, sizeof word, "%s", challenge_reward_name(ui, c->reward[0]));
    } else snprintf(key, sizeof key, "SMS_PERF_GENERIC_%d", 1 + (int)(c->hash % 3u));
    char line[96]; uint32_t k = shop_hash(key);
    challenge_fill(shop_ui_text(ui, text_key_more(k, "_SUBJECT"), "%s cover opportunity"), word, line, sizeof line);
    challenge_fill(shop_ui_text(ui, shop_hash("SMS_SUBJECT_HEADER"), "Subject: %s"), line, subject, nsubject);
    challenge_fill(shop_ui_text(ui, text_key_more(k, "_BODY"), "Head to the star on your map."), word, body, nbody);
}
static void career_mail_build(const ShopUi *ui, const Career *c) {   /* the newest first */
    g_mail_n = 0;
    for (int i = c->nowned - 1; i >= 0 && g_mail_n < CAREER_MESSAGES; i--) {
        unsigned h; if (sscanf(c->owned[i], "SMS/%8x", &h) != 1) continue;
        for (int k = 0; k < g_chal.nsms; k++) if (g_chal.sms[k].hash == h) {
            int n = g_mail_n++;
            career_mail_text(ui, &g_chal.sms[k], g_mail_from[n], sizeof g_mail_from[n], g_mail_subject[n], sizeof g_mail_subject[n], g_mail_body[n], sizeof g_mail_body[n]);
            g_mail[n] = (ShopMail){ g_mail_from[n], g_mail_subject[n], g_mail_body[n], !career_flag(c, "READ", h) }; g_mail_hash[n] = h;
            break;
        }
    }
}
/* The call at a star: how long there is to get to the photographer or the shop. */
static void challenge_call(ShopUi *ui, const Challenge *c) {
    char key[64], text[900], left[32], from[64];
    snprintf(key, sizeof key, c->type == CHALLENGE_SHOWCASE ? "ENGAGE_SHOWCASE_GENERIC_%d_BODY" : c->type == CHALLENGE_VISUAL ? "ENGAGE_VISUAL_GENERIC_%d_BODY" : "ENGAGE_PERF_GENERIC_%d_BODY",
             1 + (int)(c->hash % (c->type == CHALLENGE_PERF ? 3u : 5u)));
    challenge_time(c->seconds, left, sizeof left);
    challenge_fill(shop_ui_text(ui, shop_hash(key), "You have %s to get there."), left, text, sizeof text);
    challenge_fill(shop_ui_text(ui, shop_hash("SMS_FROM_HEADER"), "From: %s"), shop_ui_text(ui, shop_hash("RACHEL"), "Rachel"), from, sizeof from);
    shop_ui_open_call(ui, from, shop_ui_text(ui, shop_hash(c->type == CHALLENGE_SHOWCASE ? "WORLD_CHALLENGE_SUBJECT_REWARD_MAGAZINE" : "WORLD_CHALLENGE_SUBJECT_UNIQUE_PARTS"), "Subject: Special Event"), text);
}
static const char *career_mode_name(const ShopCareerEvent *x) {
    static const char *const name[6] = { "Circuit", "Sprint", "Street X", "GPS", "Drag", "Drift" };
    if (x->kind == SHOP_RACE_URL) return "Underground Racing League";
    return x->mode >= 0 && x->mode < 6 ? name[x->mode] : "Race";
}
/* The offer of a race, as its organiser puts it: one of the language file's texts for its kind, picked by the event. */
static void career_race_call(ShopUi *ui, const ShopCareerEvent *x, const char *caption) {
    static const struct { const char *name; int texts, sponsored; } kind[8] = { {"CIRCUIT",18,11}, {"SPRINT",15,10}, {"STREET",14,10}, {"",0,0},
        {"DRAG",12,8}, {"DRIFT",13,11}, {"URL",12,0}, {"SUV",9,0} };
    int k = x->kind == SHOP_RACE_URL ? 6 : x->suv ? 7 : x->mode >= 0 && x->mode < 6 ? x->mode : 0, spon = x->kind == SHOP_RACE_SPONSOR && kind[k].sponsored;
    int texts = spon ? kind[k].sponsored : kind[k].texts;
    char key[48], from[64], line[128], subject[128];
    challenge_fill(shop_ui_text(ui, shop_hash("ENGAGE_FROM_HEADER"), "From: %s"), shop_ui_text(ui, shop_hash("ENGAGE_CIRCUIT_FROM"), "Simon"), from, sizeof from);
    snprintf(key, sizeof key, "TRACK_NAME_%d", x->track[0]);
    snprintf(line, sizeof line, "%s - %s, Stage %d", career_mode_name(x), shop_ui_text(ui, shop_hash(key), caption), x->stage);
    challenge_fill(shop_ui_text(ui, shop_hash("SMS_SUBJECT_HEADER"), "Subject: %s"), line, subject, sizeof subject);
    snprintf(key, sizeof key, "ENGAGE_%s%s_RANDOM_%d", spon ? "SPON_" : "", kind[k].name, texts ? 1 + (int)(x->hash % (uint32_t)texts) : 0);
    shop_ui_open_call(ui, from, subject, shop_ui_text(ui, shop_hash(key), caption));
}
/* Keep only the unique parts of one price group in a shop's menu, free to take. */
static int shop_keep_uniques(ShopMenu *m, int group) {
    static ShopMenu all; all = *m;
    char title[40]; snprintf(title, sizeof title, "Unique %s", challenge_reward_name(NULL, group));
    shop_menu_begin(m, all.site, all.kind);
    int n = 0;
    for (int c = 0; c < all.ncat; c++) for (int i = 0; i < all.cat[c].count; i++) {
        const ShopItem *it = &all.item[all.cat[c].first + i];
        if (it->unique != group) continue;
        if (!n++) { shop_menu_category(m, title); shop_set_icon(m->cat[m->ncat - 1].icon, all.cat[c].icon); m->cat[m->ncat - 1].cam = all.cat[c].cam; }
        ShopItem *to = shop_menu_item(m, it->label, it->key, it->action, it->a, it->b, 0);
        if (to) { *to = *it; to->locked = 0; to->price = 0; to->why[0] = 0; }
    }
    return n;
}
/* Performance runs: the best package of a kind the car does not have yet. The original gives one part of three groups
   (engine, transmission, tyres ...); OpenUG2 models engine and transmission. */
static int shop_keep_perf(ShopMenu *m, const Career *career) {
    static ShopMenu all; all = *m;
    shop_menu_begin(m, all.site, all.kind);
    int n = 0;
    for (int c = 0; c < all.ncat; c++) for (int i = 0; i < all.cat[c].count; i++) {
        const ShopItem *it = &all.item[all.cat[c].first + i];
        if ((it->action != SHOP_DO_ENGINE && it->action != SHOP_DO_GEARBOX) || it->a != 3 || career_owns(career, it->key)) continue;
        shop_menu_category(m, all.cat[c].title); shop_set_icon(m->cat[m->ncat - 1].icon, all.cat[c].icon); m->cat[m->ncat - 1].cam = all.cat[c].cam;
        ShopItem *to = shop_menu_item(m, it->label, it->key, it->action, it->a, it->b, 0);
        if (to) { *to = *it; to->locked = 0; to->price = 0; to->why[0] = 0; n++; }
    }
    return n;
}
/* The part taken from a reward menu is the player's, and the drive is done. */
static void challenge_reward_taken(ShopMenu *menu, const ShopItem *it, Career *career, int writable, const char *file) {
    if (g_unique_menu < 0 || !it->key[0] || career_owns(career, it->key)) return;
    career_grant(career, it->key); career_flag_set(career, "CHAL", g_chal.c[g_unique_menu].hash);
    printf("Career: %s: %s is yours\n", g_chal.c[g_unique_menu].name, it->label);
    g_unique_menu = -1; g_offer_dirty = 1;
    for (int i = 0; i < menu->nitem; i++)   /* one only */
        if (strcmp(menu->item[i].key, it->key)) { menu->item[i].locked = 1; snprintf(menu->item[i].why, sizeof menu->item[i].why, "One unique part each time"); }
    if (writable) { cam_mkdir_parents(file); career_save(career, file); }
}
/* A stage from the second on starts with the choice of a sponsor (CAR-12). The stage waiting for one, or 0. */
static int career_sponsor_due(const Career *c) {
    if (!g_chal.nsponsor) return 0;
    ShopProgress g = shop_progress_of(c);
    return g.stage >= 2 && g.stage < 8 && !g.signed_on[g.stage] && !(g_career_data.last[g.stage] && shop_event_won(g_career_data.last[g.stage], (void *)c)) ? g.stage : 0;
}
static int career_sponsor_menu(ShopMenu *m, const ShopUi *ui, int stage) {
    shop_menu_begin(m, 0, SHOP_PERFORMANCE);
    shop_menu_category(m, shop_ui_text(ui, shop_hash("SPONSORSHIPS_TITLE"), "Sponsorships")); shop_set_icon(m->cat[0].icon, "VISUAL_PART_DECALS");
    int purse = 0; for (int i = 0; i < g_career_data.nev && !purse; i++) if (g_career_data.ev[i].stage == stage && g_career_data.ev[i].kind == SHOP_RACE_SPONSOR) purse = g_career_data.ev[i].prize;
    for (int i = 0; i < g_chal.nsponsor; i++) {
        const CareerSponsor *s = &g_chal.sponsor[i]; char key[64]; int ev[3];
        if (s->stage != stage || !shop_sponsor_events(&g_career_data, stage, s->mode, ev)) continue;
        snprintf(key, sizeof key, "SPONSOR_%s", s->name);
        ShopItem *it = shop_menu_item(m, shop_ui_text(ui, shop_hash(key), s->name), "", SHOP_DO_SPONSOR, i, 0, 0);
        if (!it) continue;
        snprintf(key, sizeof key, "SPONSOR_DETAILS_%s", s->name); it->part_name[0] = shop_hash(key);
        snprintf(key, sizeof key, "SPONSOR_INFO_%s", s->name); it->part_name[1] = shop_hash(key);
        it->part_price[0] = s->bonus; it->part_price[1] = s->per_win; it->part_price[2] = purse;
        char icon[64]; snprintf(icon, sizeof icon, "DECAL_ICON_%s", s->name); snprintf(it->icon, sizeof it->icon, "%.23s", icon);
    }
    return m->nitem;
}
/* What the sponsor signed in an event's stage adds to a won URL race. */
static int career_sponsor_pay(const Career *c, const ShopCareerEvent *x) {
    unsigned hash; int stage;
    for (int i = 0; x->kind == SHOP_RACE_URL && i < c->nowned; i++)
        if (sscanf(c->owned[i], "SPONSOR/%d/%8x", &stage, &hash) == 2 && stage == x->stage)
            for (int k = 0; k < g_chal.nsponsor; k++) if (g_chal.sponsor[k].hash == hash) return g_chal.sponsor[k].per_win;
    return 0;
}
/* Read SMS: the newest unread message, or the mailbox when all are read. */
static void career_mail_open(ShopUi **ui, const char *dataroot, const Career *career) {
    if (!*ui) *ui = shop_ui_create(dataroot);
    career_mail_build(*ui, career);
    int first = -1; for (int i = 0; i < g_mail_n && first < 0; i++) if (g_mail[i].unread) first = i;
    shop_ui_open_mail(*ui, g_mail, g_mail_n, first);
}
/* Lock an item whose retail group level the career has not opened. */
static void shop_lock(ShopItem *it, int group, int level) {
    if (!it || g_unlock_all || !g_shop_career || !g_career_data_ok || !it->key[0] || !it->price) return;
    if (group < 0 || group >= SHOP_PRICE_GROUPS || level < 1 || level > 3 || !g_prices.have_group[group]) return;
    if (career_owns(g_shop_career, it->key)) return;   /* bought before: stays yours */
    ShopProgress g = shop_progress_of(g_shop_career);
    if (!shop_unlocked(&g_prices.group[group][level - 1], &g_career_data, &g, it->why, sizeof it->why)) it->locked = 1;
}
/* The catalogue's level of a body part option (car_config.h's values), by the name the catalogue lists it under; 1 when it does not. */
static int shop_part_level(const char *car, int p, int v) {
    static const char *const part[N2_PART_COUNT] = { "FRONT_BUMPER", "REAR_BUMPER", "SKIRT", "HOOD", "HEADLIGHT", "BRAKELIGHT", "ENGINE", "TRUNK_AUDIO", "", "", "", "BODY" };
    static const char *const library[6] = { "", "SPOILER_STYLE%02d", "SPOILER_STYLE%02d_HATCH", "SPOILER_STYLE%02d_SUV", "EXHAUST_STYLE%02d_LEVEL1", "ROOF_STYLE%02d" };
    char name[64];
    if (v >= 1000 && v < 6000) snprintf(name, sizeof name, library[v / 1000], v % 100);
    else if (v > 0 && p >= 0 && p < N2_PART_COUNT) snprintf(name, sizeof name, p == N2_PART_WIDE ? "%.30s_KITW%02d_%s" : v > 100 ? "%.30s_STYLE%02d_%s" : "%.30s_KIT%02d_%s", car, (v - 1) % 100, part[p]);
    else return 1;
    int level = shop_catalog_part_level(g_gdata, g_glen, shop_hash(name));
    return level < 0 ? 1 : level;
}
/* A unique part (level 4) is never on sale: the career gives it as the reward of a timed drive (CAR-08). */
static int shop_unique_locked(ShopItem *it, int group) {
    if (it) it->unique = group;
    if (!it || g_unlock_all || !g_shop_career || career_owns(g_shop_career, it->key)) return 0;
    it->locked = 1; snprintf(it->why, sizeof it->why, "Unique part: win outruns");
    return 1;
}
static void shop_part_category(ShopMenu *m, int p, const char *car) {
    if (!g_dbg.mod_parts || g_dbg.mod_parts[p].count < 2) return;
    static const char *const icon[N2_PART_COUNT] = {
        "VISUAL_PART_FRONT_BUMPE", "VISUAL_PART_REAR_BUMPER", "VISUAL_PART_SIDE_SKIRT", "VISUAL_PART_HOOD",
        "VISUAL_PART_HEAD_LIGHTS", "VISUAL_PART_TAIL_LIGHTS", "VISUAL_PART_HOOD", "VISUAL_PART_TRUNK_AUDIO",
        "VISUAL_PART_SPOILER", "VISUAL_PART_MUFFLERTIP", "VISUAL_PART_ROOF_SCOOP", "VISUAL_PART_BODY" };
    char title[40]; snprintf(title, sizeof title, "%s", n2_part_labels[p]);
    shop_menu_category(m, title);
    shop_set_icon(m->cat[m->ncat - 1].icon, icon[p]);
    static const int cam[N2_PART_COUNT] = { SCAM_FRONT_BUMPER, SCAM_REAR_BUMPER, SCAM_SKIRT, SCAM_HOOD, SCAM_HEADLIGHT,
        SCAM_BRAKELIGHT, SCAM_ENGINE, SCAM_TRUNK_AUDIO, SCAM_SPOILER, SCAM_EXHAUST, SCAM_ROOF, SCAM_WIDE_BODY };   /* SHOP-12 */
    m->cat[m->ncat - 1].cam = cam[p];
    const N2PartMenu *menu = g_dbg.mod_parts + p;
    for (int i = 0; i < menu->count; i++) {
        int v = menu->options[i].value; char key[48] = "";
        int stock = !v || !strncasecmp(menu->options[i].label, "stock", 5);
        if (!stock) snprintf(key, sizeof key, "%s/PART/%d/%d", car, p, v);
        static const int group[N2_PART_COUNT] = { 18, 17, 16, 11, 15, 14, -1, 30, 12, 21, 20, -1 };   /* retail price groups */
        int level = stock ? 1 : shop_part_level(g_dbg.car_name, p, v); if (level < 1) level = 1;
        ShopItem *it = shop_menu_item(m, menu->options[i].label, key, SHOP_DO_PART, p, v,
                       stock || level == 4 ? 0 : group[p] >= 0 ? shop_retail(shop_group_price(&g_prices, group[p], level), shop_price(SHOP_DO_PART, 0)) : shop_price(SHOP_DO_PART, 0));
        if (level == 4) shop_unique_locked(it, p == N2_PART_WIDE ? 22 : group[p]);
        else shop_lock(it, group[p], level);
    }
}
static unsigned char *load_global_car_data(const char *root, long *len);
#include "career_closures.h"
/* Car Specialties options, named as the car part pool in GLOBALB names them (SHOP-09). */
static const char *const spec_headlight[] = { "Stock", "Xenon", "Bright White", "Bright Xenon", "Bright Red", "Bright Blue",
                                             "Bright Green", "Bright Purple", "Bright Yellow" };
static const float spec_headlight_rgb[][3] = { {1,1,1}, {.82f,.90f,1}, {1.15f,1.15f,1.15f}, {.85f,1.0f,1.25f}, {1.2f,.30f,.25f},
                                               {.35f,.55f,1.25f}, {.35f,1.2f,.45f}, {.85f,.40f,1.2f}, {1.2f,1.05f,.40f} };
static const char *const spec_hydraulics[] = { "No Hydraulics", "Lvl 1 Hydraulics", "Lvl 2 Hydraulics", "Lvl 3 Hydraulics" };
static const char *const spec_doors[] = { "Stock", "Scissor", "Suicide" };
/* purge nozzles: bit 0 left hood, 1 right hood, 2 left wheel, 3 right wheel */
static const struct { const char *name; int type, mask; } spec_purge[] = {
    { "No Purge", 0, 0 }, { "Type 1 All Nozzles", 1, 15 },
    { "Type 2 All Nozzles", 2, 15 }, { "Type 2 Both Hood Nozzles", 2, 3 }, { "Type 2 Both Wheel Nozzles", 2, 12 },
    { "Type 2 Both Left Nozzles", 2, 5 }, { "Type 2 Both Right Nozzles", 2, 10 }, { "Type 2 Upper Left Lower Right", 2, 9 },
    { "Type 2 Upper Right Lower Left", 2, 6 }, { "Type 2 Left Hood Nozzle", 2, 1 }, { "Type 2 Right Hood Nozzle", 2, 2 },
    { "Type 2 Left Wheel Nozzle", 2, 4 }, { "Type 2 Right Wheel Nozzle", 2, 8 },
    { "Type 3 All Nozzles", 3, 15 }, { "Type 3 Both Hood Nozzles", 3, 3 }, { "Type 3 Both Wheel Nozzles", 3, 12 },
    { "Type 3 Both Left Nozzles", 3, 5 }, { "Type 3 Both Right Nozzles", 3, 10 }, { "Type 3 Upper Left Lower Right", 3, 9 },
    { "Type 3 Upper Right Lower Left", 3, 6 }, { "Type 3 Left Hood Nozzle", 3, 1 }, { "Type 3 Right Hood Nozzle", 3, 2 },
    { "Type 3 Left Wheel Nozzle", 3, 4 }, { "Type 3 Right Wheel Nozzle", 3, 8 } };
/* window tints: the pool's names, coloured by the WINDSHIELD_TINT_* material records (0x135200) of the
   same level: LIGHT = L1, MEDIUM = L1_M*, DARK = L2, DARK PEARL = L3 (counts match one to one) */
static const struct { const char *name, *record; float depth; } spec_tint[] = {
    { "Stock Window Tint", NULL, 0 },
    { "Light Black", "L1_BLACK", .35f }, { "Light Green", "L1_GREEN", .35f },
    { "Medium Black", "L1_MBLACK", .55f }, { "Medium Green", "L1_MGREEN", .55f }, { "Medium Blue", "L1_MBLUE", .55f }, { "Medium Red", "L1_MRED", .55f },
    { "Dark Black", "L2_BLACK", .75f }, { "Dark Green", "L2_GREEN", .75f }, { "Dark Blue", "L2_BLUE", .75f }, { "Dark Red", "L2_RED", .75f },
    { "Dark Yellow", "L2_YELLOW", .75f }, { "Dark Aqua", "L2_AQUA", .75f }, { "Dark Coral", "L2_PINK", .75f }, { "Dark Orange", "L2_ORANGE", .75f },
    { "Dark Magenta", "L2_LAVENDER", .75f }, { "Dark Lime", "L2_LIME", .75f }, { "Dark Purple", "L2_GRAPE", .75f }, { "Dark Gold", "L2_GOLD", .75f },
    { "Dark Pearl Black", "L3_BLACK", .9f }, { "Dark Pearl Green", "L3_GREEN", .9f }, { "Dark Pearl Blue", "L3_BLUE", .9f }, { "Dark Pearl Red", "L3_RED", .9f },
    { "Dark Pearl Yellow", "L3_YELLOW", .9f }, { "Dark Pearl Aqua", "L3_AQUA", .9f }, { "Dark Pearl Coral", "L3_PINK", .9f }, { "Dark Pearl Orange", "L3_ORANGE", .9f },
    { "Dark Pearl Magenta", "L3_LAVENDER", .9f }, { "Dark Pearl Lime", "L3_LIME", .9f }, { "Dark Pearl Purple", "L3_GRAPE", .9f }, { "Dark Pearl Gold", "L3_GOLD", .9f } };
#define SPEC_TINTS ((int)(sizeof spec_tint / sizeof *spec_tint))
static float g_tint_rgb[SPEC_TINTS][3]; static int g_tint_ready;
/* The tint colour: floats 1..3 after the record's +0x40 (its diffuse colour), normalised to a peak of 1. */
static void spec_tint_load(const char *dataroot) {
    if (g_tint_ready) return;
    g_tint_ready = 1;
    long len = 0; unsigned char *d = load_global_car_data(dataroot, &len);
    int got = 0;
    for (int i = 1; d && i < SPEC_TINTS; i++) {
        char name[48]; snprintf(name, sizeof name, "WINDSHIELD_TINT_%s", spec_tint[i].record);
        g_tint_rgb[i][0] = g_tint_rgb[i][1] = g_tint_rgb[i][2] = .2f;
        for (long o = 0; o + 0x60 < len; o++) {
            if (d[o] != 'W' || memcmp(d + o, name, strlen(name) + 1)) continue;
            long payload = o - 0x14;
            uint32_t tag; memcpy(&tag, d + payload - 8, 4);
            if (payload < 8 || tag != 0x00135200u) continue;
            float c[3]; memcpy(c, d + payload + 0x44, sizeof c);
            float mx = fmaxf(c[0], fmaxf(c[1], c[2]));
            if (!(mx > 0.01f) || !isfinite(mx)) { mx = 1; c[0] = c[1] = c[2] = .15f; }
            for (int a = 0; a < 3; a++) g_tint_rgb[i][a] = fminf(1.0f, fmaxf(0.0f, c[a] / mx));
            got++; break;
        }
    }
    free(d);
    printf("shop: %d of %d window tint records\n", got, SPEC_TINTS - 1);
}
static const int spec_group[SPEC_COUNT] = { 24, 36, 35, 29, 32 };   /* retail price groups */
static void spec_category(ShopMenu *m, const char *title, const char *icon, int slot, int n, const char *(*name)(int), int (*level)(int)) {
    char car[32], key[48]; shop_key_text(car, sizeof car, g_dbg.car_name);
    shop_menu_category(m, title);
    static const int cam[SPEC_COUNT] = { SCAM_HEADLIGHT_BULB, SCAM_HYDRAULICS, SCAM_DOOR_STYLE, SCAM_NOS_PURGE, SCAM_WINDOW_TINT };
    m->cat[m->ncat - 1].cam = cam[slot];
    shop_set_icon(m->cat[m->ncat - 1].icon, icon);
    for (int i = 0; i < n; i++) {
        snprintf(key, sizeof key, "%s/SPEC/%d/%d", car, slot, i);
        int lv = level(i);   /* the retail level; 0 = comes with the car */
        int price = !i || !lv ? 0 : shop_retail(shop_group_price(&g_prices, spec_group[slot], lv), shop_price(SHOP_DO_SPECIAL, lv));
        ShopItem *it = shop_menu_item(m, name(i), i && lv ? key : "", SHOP_DO_SPECIAL, slot, i, price);
        shop_lock(it, spec_group[slot], lv);
        if (it) shop_set_icon(it->icon, icon);
    }
}
static const char *spec_headlight_name(int i) { return spec_headlight[i]; }
static const char *spec_hydraulics_name(int i) { return spec_hydraulics[i]; }
static const char *spec_doors_name(int i) { return spec_doors[i]; }
static const char *spec_purge_name(int i) { return spec_purge[i].name; }
static const char *spec_tint_name(int i) { return spec_tint[i].name; }
/* levels from the part catalogue by name (types 56 headlight bulbs, 58 hydraulics, 57 doors, 53 tint);
   the purge names here are shortened, so their level follows the nozzle type (Type 1 is level 0) */
static int spec_catalog(int type, const char *name, int fallback) { int l = shop_catalog_level(g_gdata, g_glen, type, name); return l >= 0 && l <= 3 ? l : fallback; }
static int spec_level_one(int i) { return spec_catalog(56, spec_headlight[i], i > 2 ? 3 : 1); }
static int spec_level_index(int i) { return spec_catalog(58, spec_hydraulics[i], i); }
static int spec_level_doors(int i) { return spec_catalog(57, spec_doors[i], 3); }
static int spec_level_purge(int i) { return spec_purge[i].type - 1; }
static int spec_level_tint(int i) { return spec_catalog(53, spec_tint[i].name, spec_tint[i].depth > .8f ? 3 : spec_tint[i].depth > .6f ? 2 : 1); }
/* A performance package lists the retail parts of its category and level. */
static void shop_perf_contents(ShopItem *it, int cat, int level) {
    if (!it || !g_prices.have_perf || level < 1 || level > 3) return;
    it->nparts = g_prices.nperf[cat][level];
    for (int k = 0; k < it->nparts; k++) { it->part_name[k] = g_prices.perf[cat][level][k].name; it->part_price[k] = g_prices.perf[cat][level][k].price; }
}
/* A sponsor's car, promised for the end of its stage and not picked up yet: the stage, or 0 (CAR-12). */
static int career_free_car(const Career *c) {
    int stage; for (int i = 0; c && i < c->nowned; i++) if (sscanf(c->owned[i], "FREECAR/%d", &stage) == 1) return stage;
    return 0;
}
static void shop_build(ShopMenu *m, int site, int kind, const Career *career, int career_on) {
    char car[32]; shop_key_text(car, sizeof car, g_dbg.car_name);
    char key[48], label[40];
    shop_menu_begin(m, site, kind);
    if (kind == SHOP_BODY) {
        if (g_dbg.body_kit_count > 1) {
            shop_menu_category(m, "Body Kits");
            shop_set_icon(m->cat[m->ncat - 1].icon, "VISUAL_PART_BODY");
            m->cat[m->ncat - 1].cam = SCAM_WIDE_BODY;
            for (int i = 0; i < g_dbg.body_kit_count; i++) {
                int id = g_dbg.body_kit_ids[i];
                snprintf(label, sizeof label, id ? "Kit %02d" : "Stock", id);
                snprintf(key, sizeof key, "%s/KIT/%d", car, id);
                int kit = shop_group_price(&g_prices, 18, 1), rear = shop_group_price(&g_prices, 17, 1), skirt = shop_group_price(&g_prices, 16, 1);
                int kitprice = kit >= 0 && rear >= 0 && skirt >= 0 ? kit + rear + skirt : shop_price(SHOP_DO_KIT, 0);   /* bumpers and skirts */
                shop_lock(shop_menu_item(m, label, id ? key : "", SHOP_DO_KIT, id, 0, id ? kitprice : 0), 18, 1);
            }
        }
        for (int p = 0; p < N2_PART_COUNT; p++)
            if (p != N2_PART_AUDIO && p != N2_PART_ENGINE) shop_part_category(m, p, car);
        if (g_dbg.wheel_brands && g_dbg.wheel_brand_n > 0) {
            shop_menu_category(m, "Rims");
            shop_set_icon(m->cat[m->ncat - 1].icon, "VISUAL_PART_RIMS");
            m->cat[m->ncat - 1].cam = SCAM_FRONT_WHEEL;
            for (int b = 0; b < g_dbg.wheel_brand_n && b < 32; b++)
                for (int st = 1; st <= 20; st++) {
                    char brand[24]; shop_key_text(brand, sizeof brand, g_dbg.wheel_brands[b]);
                    snprintf(label, sizeof label, "%s %d", g_dbg.wheel_brands[b], st);
                    snprintf(key, sizeof key, "RIM/%s/%d", brand, st);
                    /* the styles made in this car's size: some are for SUVs only, most for cars only */
                    char row[48]; snprintf(row, sizeof row, "%.20s_STYLE%02d_%s", g_dbg.wheel_brands[b], st, shop_cam_is_suv(g_dbg.car_name) ? "24_32" : "18_25");
                    int level = shop_catalog_part_level(g_gdata, g_glen, shop_hash(row));
                    if (b ? level < 0 && (g_gdata || st > 8) : st > 1) continue;   /* the first is the car's own set */
                    if (!b) { snprintf(label, sizeof label, "Stock"); key[0] = 0; }
                    if (level < 1) level = 1;
                    ShopItem *it = shop_menu_item(m, label, key, SHOP_DO_RIM, b, st, !b || level == 4 ? 0 :
                                                  shop_retail(shop_group_price(&g_prices, 13, level), shop_price(SHOP_DO_RIM, 0)));
                    if (level == 4) shop_unique_locked(it, 13); else shop_lock(it, 13, level);
                    char up[24]; size_t k = 0;
                    for (; brand[k] && k < 5; k++) up[k] = (char)toupper((unsigned char)brand[k]);
                    up[k] = 0;
                    if (it) snprintf(it->icon, sizeof it->icon, "VISUAL_RIMS_BRAND_%s", up);
                }
        }
    } else if (kind == SHOP_SPECIALTIES) {
        shop_part_category(m, N2_PART_AUDIO, car);
        shop_menu_category(m, "Neon");
        shop_set_icon(m->cat[m->ncat - 1].icon, "VISUAL_PART_NEON");
        m->cat[m->ncat - 1].cam = SCAM_NEON;
        shop_colour_item(m, "No Neon", NULL, SHOP_DO_NEON, 0, 0, 0, 0, 0);
        static const struct { const char *n; float c[3]; } neon[] = {   /* without the catalogue */
            {"Blue",{.15f,.45f,1}}, {"Green",{.15f,1,.3f}}, {"Red",{1,.1f,.1f}}, {"Purple",{.6f,.2f,1}},
            {"Pink",{1,.3f,.75f}}, {"White",{.9f,.9f,1}}, {"Yellow",{1,.85f,.15f}}, {"Orange",{1,.45f,.08f}} };
        ShopColour tube[32]; int ntube = shop_catalog_colours(g_gdata, g_glen, SHOP_CAT_NEON, NULL, tube, 32), shown = 0;
        for (int i = 0; i < ntube; i++) {
            const ShopColour *c = &tube[i]; int peak = c->rgb[0] > c->rgb[1] ? c->rgb[0] : c->rgb[1];
            if (c->rgb[2] > peak) peak = c->rgb[2];
            if (!peak || c->level < 1 || c->level > 2) continue;   /* the row "no neon"; level 3 pulses, which ours do not */
            snprintf(label, sizeof label, "%s", c->name);
            for (int k = 1; label[k]; k++) label[k] = (char)tolower((unsigned char)label[k]);
            ShopItem *it = shop_colour_item(m, label, "NEON/%s", SHOP_DO_NEON, ++shown, (float)c->rgb[0] / (float)peak,
                                            (float)c->rgb[1] / (float)peak, (float)c->rgb[2] / (float)peak,
                                            shop_retail(shop_group_price(&g_prices, 25, c->level), shop_price(SHOP_DO_NEON, 0)));
            shop_lock(it, 25, c->level);
            if (it) snprintf(it->icon, sizeof it->icon, "NEON_COLOR%d", shown);
        }
        for (int i = 0; !shown && i < (int)(sizeof neon / sizeof *neon); i++) {
            ShopItem *it = shop_colour_item(m, neon[i].n, "NEON/%s", SHOP_DO_NEON, i + 1, neon[i].c[0], neon[i].c[1], neon[i].c[2],
                                            shop_retail(shop_group_price(&g_prices, 25, 2), shop_price(SHOP_DO_NEON, 0)));
            if (it) snprintf(it->icon, sizeof it->icon, "NEON_COLOR%d", i + 1);
        }
        spec_category(m, "Headlights", "VISUAL_PART_HEAD_LIGHT_", SPEC_HEADLIGHT, 9, spec_headlight_name, spec_level_one);
        spec_category(m, "Hydraulics", "VISUAL_PART_HYDRAULICS", SPEC_HYDRAULICS, 4, spec_hydraulics_name, spec_level_index);
        spec_category(m, "Doors", "VISUAL_PART_SCISSOR_DOO", SPEC_DOORS, 3, spec_doors_name, spec_level_doors);
        spec_category(m, "Nitrous Purge", "VISUAL_PART_NOS_PURGE", SPEC_PURGE, (int)(sizeof spec_purge / sizeof *spec_purge),
                      spec_purge_name, spec_level_purge);
        spec_category(m, "Window Tint", "VISUAL_PART_WINDOW_TINT", SPEC_TINT, SPEC_TINTS, spec_tint_name, spec_level_tint);
    } else if (kind == SHOP_GRAPHICS) {
        /* the retail finishes, 60 + 60 + 30 colours on the 60 swatches of UI_Paint.fng; the car's own factory
           colour is among them and costs nothing */
        static const struct { const char *title, *brand; int group; } finish[3] = {
            { "Gloss", "GLOSS", 37 }, { "Metallic", "METAL", 38 }, { "Pearlescent", "PEARL", 39 } };
        ShopColour colour[60], own; int have_own = car_factory_colour(g_dbg.car_name, &own), painted = 0;
        for (int f = 0; f < 3; f++) {
            int n = shop_catalog_colours(g_gdata, g_glen, SHOP_CAT_PAINT, finish[f].brand, colour, 60);
            if (!n) continue;
            painted += n;
            shop_menu_category(m, finish[f].title);
            shop_set_icon(m->cat[m->ncat - 1].icon, "VISUAL_PART_PAINT");
            m->cat[m->ncat - 1].cam = SCAM_BASE_PAINT;
            for (int i = 0; i < n; i++) {
                int stock = have_own && colour[i].hash == own.hash;
                snprintf(label, sizeof label, stock ? "%s %d (Stock)" : "%s %d", finish[f].title, i + 1);
                snprintf(key, sizeof key, "PAINT/%s", colour[i].name[0] ? colour[i].name : label);
                for (char *q = key; *q; q++) if (*q == ' ') *q = '_';
                int price = stock ? 0 : shop_retail(shop_group_price(&g_prices, finish[f].group, colour[i].level), shop_price(SHOP_DO_PAINT, 0));
                ShopItem *it = shop_menu_item(m, label, stock ? "" : key, SHOP_DO_PAINT, stock ? 0 : i + 1, 0, price);
                if (it) for (int k = 0; k < 3; k++) it->rgb[k] = (float)colour[i].rgb[k] / 255.0f;
                shop_lock(it, finish[f].group, colour[i].level);
            }
        }
        if (!painted) {   /* no catalogue: a few colours of our own */
            shop_menu_category(m, "Paint");
            shop_set_icon(m->cat[m->ncat - 1].icon, "VISUAL_PART_PAINT");
            m->cat[m->ncat - 1].cam = SCAM_BASE_PAINT;
            shop_colour_item(m, "Stock", NULL, SHOP_DO_PAINT, 0, .7f, .7f, .75f, 0);
            static const struct { const char *n; float c[3]; } paint[] = {
                {"Red",{.70f,.05f,.05f}}, {"Blue",{.05f,.10f,.60f}}, {"Black",{.02f,.02f,.03f}},
                {"White",{.85f,.86f,.88f}}, {"Yellow",{.85f,.65f,.05f}}, {"Green",{.05f,.40f,.12f}} };
            for (int i = 0; i < (int)(sizeof paint / sizeof *paint); i++)
                shop_colour_item(m, paint[i].n, "PAINT/%s", SHOP_DO_PAINT, i + 1, paint[i].c[0], paint[i].c[1], paint[i].c[2], shop_price(SHOP_DO_PAINT, 0));
        }
        shop_menu_category(m, "Paint Rims");
        shop_set_icon(m->cat[m->ncat - 1].icon, "PAINT_MOD_PART_RIMS");
        m->cat[m->ncat - 1].cam = SCAM_PAINT_RIM;
        int nrim = shop_catalog_colours(g_gdata, g_glen, SHOP_CAT_PAINT, "RIM", colour, 60);
        if (!nrim) shop_colour_item(m, "Stock", NULL, SHOP_DO_RIMPAINT, 0, .5f, .5f, .5f, 0);
        for (int i = 0; i < nrim; i++) {   /* the first, 128 128 128, leaves a rim as it is */
            snprintf(label, sizeof label, i ? "Rim colour %d" : "Stock", i + 1);
            snprintf(key, sizeof key, "RIMPAINT/%s", colour[i].name);
            for (char *q = key; *q; q++) if (*q == ' ') *q = '_';
            ShopItem *it = shop_menu_item(m, label, i ? key : "", SHOP_DO_RIMPAINT, i, 0,
                                          i ? shop_retail(shop_group_price(&g_prices, 77, colour[i].level), shop_price(SHOP_DO_RIMPAINT, 0)) : 0);
            if (it) for (int k = 0; k < 3; k++) it->rgb[k] = (float)colour[i].rgb[k] / 255.0f;
            shop_lock(it, 77, colour[i].level);
        }
        /* the kinds in the catalogue's order, with the language file's words; the price groups run beside them */
        static const struct { const char *title; int group; const char *icon; } kinds[SHOP_VINYL_KINDS] = {
            {"Tear",41,"TEAR"}, {"Tear Set",42,"TEAR_SET"}, {"Stripes",43,"STRIPES"}, {"Stripes Set",44,"STRIPES_SET"},
            {"Splash",45,"SPLASH"}, {"Splash Set",46,"SPLASH_SET"}, {"Modern",47,"MODERN"}, {"Modern Set",48,"MODERN_SET"},
            {"Flames",49,"FLAMES"}, {"Flames Set",50,"FLAMES_SET"}, {"Lightning",51,"LIGHTNING"},
            {"Lightning Set",52,"LIGHTNING_S"}, {"Racing",53,"RACING"}, {"Racing Set",54,"RACING_SET"}, {"Flag",56,"FLAG"},
            {"Flag Set",57,"FLAG_SET"}, {"Tribal",58,"TRIBAL"}, {"Tribal Set",59,"TRIBAL_SET"}, {"Wild",65,"WILD"},
            {"Wild Set",66,"WILD_SET"}, {"Hoods",67,"HOOD"}, {"Aftermarket",60,"AFTER_MARKE"}, {"Sponsor",61,"MANUFACTURE"},
            {"Body Vinyl",64,"BODY"}, {"Unique",62,"UNIQUE"}, {"Top Layer",55,"TOP_LAYER"}, {"Art Factory",63,"ART_FACTORY"},
            {"Contest",68,"CONTEST"} };
        int kinds_shown = 0;
        for (int k = 0; g_dbg.vinyl_catalog_ready && k < SHOP_VINYL_KINDS; k++) {
            int have = 0; for (int i = 0; i < g_dbg.vinyl_count && !have; i++) have = g_vinyl_info[i].kind == k;
            if (!have) continue;
            kinds_shown++;
            shop_menu_category(m, kinds[k].title);
            snprintf(label, sizeof label, "VINYL_GROUP_%s", kinds[k].icon);
            shop_set_icon(m->cat[m->ncat - 1].icon, label);
            m->cat[m->ncat - 1].cam = SCAM_VINYL_LAYER0;
            shop_menu_item(m, "No Vinyl", "", SHOP_DO_VINYL, 0, 0, 0);
            for (int i = 0; i < g_dbg.vinyl_count; i++) {
                const ShopVinyl *v = &g_vinyl_info[i]; if (v->kind != k) continue;
                snprintf(label, sizeof label, "%s %s", v->name[0] >= '0' && v->name[0] <= '9' ? kinds[k].title : "", v->name);
                snprintf(key, sizeof key, "%s/VINYL/%d", car, i + 1);
                if (v->level == 4) { shop_unique_locked(shop_menu_item(m, label[0] == ' ' ? label + 1 : label, key, SHOP_DO_VINYL, i + 1, 0, 0), kinds[k].group); continue; }
                shop_lock(shop_menu_item(m, label[0] == ' ' ? label + 1 : label, key, SHOP_DO_VINYL, i + 1, 0,
                                         shop_retail(shop_group_price(&g_prices, kinds[k].group, v->level < 3 ? v->level : 3), shop_price(SHOP_DO_VINYL, 0))),
                          kinds[k].group, v->level < 3 ? v->level : 3);
            }
        }
        for (int c = 0; kinds_shown && c < 3 && g_vinyl_colours; c++) {   /* what the design's three weights are painted with */
            snprintf(label, sizeof label, "Vinyl Color %d", c + 1);
            shop_menu_category(m, label);
            shop_set_icon(m->cat[m->ncat - 1].icon, "VINYL_COLOR");
            m->cat[m->ncat - 1].cam = SCAM_VINYL_LAYER0;
            for (int i = 0; i < g_vinyl_colours; i++) {
                snprintf(label, sizeof label, "Color %d", i + 1);
                ShopItem *it = shop_menu_item(m, label, "", SHOP_DO_VINYLCOL, c, i, 0);
                if (it) for (int k = 0; k < 3; k++) it->rgb[k] = (float)g_vinyl_colour[i].rgb[k] / 255.0f;
            }
        }
        if (!kinds_shown) {
            shop_menu_category(m, "Vinyls");
            shop_set_icon(m->cat[m->ncat - 1].icon, "VISUAL_PART_VINYL");
            shop_menu_item(m, g_dbg.vinyl_catalog_ready ? "No vinyls for this car" : "Loading - leave and enter again", "", SHOP_DO_NONE, 0, 0, 0);
        }
    } else if (kind == SHOP_PERFORMANCE) {
        static const char *const level[4] = { "Stock", "Street", "Pro", "Extreme" };
        if (g_dbg.perf_source_available) {
            shop_menu_category(m, "Engine");
            shop_set_icon(m->cat[m->ncat - 1].icon, "PAINT_MOD_PART_ENGINE_A");   /* the shipped engine-block picture */
            for (int l = 0; l < 4; l++) {
                snprintf(key, sizeof key, "%s/ENGINE/%d", car, l);
                ShopItem *it = shop_menu_item(m, level[l], l ? key : "", SHOP_DO_ENGINE, l, 0,
                                              l ? shop_retail(shop_perf_price(&g_prices, SHOP_PERF_ENGINE, l), shop_price(SHOP_DO_ENGINE, l)) : 0);
                shop_perf_contents(it, SHOP_PERF_ENGINE, l); shop_lock(it, 1, l);
            }
            shop_menu_category(m, "Transmission");
            shop_set_icon(m->cat[m->ncat - 1].icon, "PERFORMANCE_TRANSMISSIO");
            for (int l = 0; l < 4; l++) {
                snprintf(key, sizeof key, "%s/GEARBOX/%d", car, l);
                ShopItem *it = shop_menu_item(m, level[l], l ? key : "", SHOP_DO_GEARBOX, l, 0,
                                              l ? shop_retail(shop_perf_price(&g_prices, SHOP_PERF_TRANSMISSION, l), shop_price(SHOP_DO_GEARBOX, l)) : 0);
                shop_perf_contents(it, SHOP_PERF_TRANSMISSION, l); shop_lock(it, 5, l);
            }
        }
    } else if (kind == SHOP_CARLOT || kind == SHOP_GARAGE) {
        shop_menu_category(m, kind == SHOP_CARLOT ? "Car Lot" : "Car Select");
        shop_set_icon(m->cat[m->ncat - 1].icon, kind == SHOP_CARLOT ? "SHOP_ICON_CAR_LOT" : "CRIB_ICON_CAR_SELECT");
        m->first_car = kind == SHOP_CARLOT && career_on && career_on_loan(career);
        int n = m->first_car ? CAREER_STARTERS : g_dbg.car_list ? g_dbg.n_cars : 0;
        for (int q = 0; g_dbg.car_list && q < n; q++) {
            int i = q;
            if (m->first_car) {   /* the opening: the starting cars, in GLOBALB's order */
                for (i = 0; i < g_dbg.n_cars && strcmp(g_dbg.car_list[i], career_starters[q]); i++) {}
                if (i >= g_dbg.n_cars) continue;
            } else if (!car_is_player(g_dbg.car_list[i])) continue;
            char name[32]; shop_key_text(name, sizeof name, g_dbg.car_list[i]);
            snprintf(key, sizeof key, "CAR/%s", name);
            int owned = !career_on || career_owns(career, key) || i == g_dbg.sel_car;
            if (kind == SHOP_GARAGE && !owned) continue;
            ShopItem *it = shop_menu_item(m, g_dbg.car_list[i], key, SHOP_DO_CAR, i, 0,
                                          kind == SHOP_GARAGE || m->first_car || (career_on && career_free_car(career)) ? 0 : shop_retail(shop_car_cost(g_dbg.car_list[i]), shop_price(SHOP_DO_CAR, 0)));
            if (it && kind == SHOP_CARLOT && !m->first_car && !owned && !g_unlock_all && g_career_data_ok &&
                !shop_car_unlocked(&g_career_data, shop_hash(g_dbg.car_list[i]), shop_event_won, (void *)career)) {
                it->locked = 1;
                snprintf(it->why, sizeof it->why, "Win this car's career unlock event");
            }
            if (it) { char up[24]; size_t k = 0;
                for (; g_dbg.car_list[i][k] && k < 8; k++) up[k] = (char)toupper((unsigned char)g_dbg.car_list[i][k]);
                up[k] = 0; snprintf(it->icon, sizeof it->icon, "SECONDARY_LOGO_%s", up); }
        }
        if (kind == SHOP_GARAGE) {
            shop_menu_category(m, "Dyno");
            shop_set_icon(m->cat[m->ncat - 1].icon, "SHOP_ICON_PERFORMANCE");
            shop_menu_item(m, "Dyno", "", SHOP_DO_DYNO, 0, 0, 0);
        }
        if (m->first_car && !m->nitem) m->first_car = 0;   /* none of them installed: an ordinary lot, which can be left */
    }
}
/* Car lot bars from each car's own drivetrain record (drive_stage1.c): acceleration as
   first-gear peak wheel torque over mass, top speed from the rev limit through the top gear,
   handling as the axles' peak grip. Scaled across the cars listed so the bars compare them. */
static unsigned char *load_global_car_data(const char *root, long *len);
static void shop_car_stats(ShopMenu *m, const char *dataroot) {
    static unsigned char *global; static long glen;
    if (!global) global = load_global_car_data(dataroot, &glen);
    if (!global) { fprintf(stderr, "shop: car stats unavailable: no GLOBAL car data\n"); return; }
    /* one value per car in the game, so a bar compares the car with the whole fleet */
    static float raw[256][3]; static int ok[256], cars = -1;
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    int n = g_dbg.car_list ? (g_dbg.n_cars < 256 ? g_dbg.n_cars : 256) : 0;
    for (int i = 0; i < n; i++) {
        if (cars != n) {
            ok[i] = 0;
            DrvCar c;
            if (!stage1_car_read(global, glen, g_dbg.car_list[i], &c) || c.gear_count < 1 || c.mass <= 0 || c.wheel_radius[2] <= 0) continue;
            float peak = 0;
            for (int k = 0; k < DRV_TORQUE_SAMPLES; k++) peak = fmaxf(peak, c.torque[k]);
            float fin = c.rear_share >= .5f ? c.final_rear : c.final_front, r = c.wheel_radius[2];
            float first = fabsf(c.ratio[2]), top = fabsf(c.ratio[c.gear_count + 1]);
            if (fin <= 0 || first <= 0 || top <= 0) continue;
            raw[i][0] = peak * first * fin / r / c.mass;
            raw[i][1] = c.max_rpm * 0.10471976f * r / (top * fin);
            raw[i][2] = 0.5f * (c.mu_peak[0] + c.mu_peak[1]);
            ok[i] = 1;
        }
        if (ok[i]) for (int a = 0; a < 3; a++) { lo[a] = fminf(lo[a], raw[i][a]); hi[a] = fmaxf(hi[a], raw[i][a]); }
    }
    cars = n;
    int set = 0;
    for (int i = 0; i < m->nitem; i++) {
        ShopItem *it = &m->item[i];
        int car = it->action == SHOP_DO_CAR ? it->a
                : (it->action == SHOP_DO_ENGINE || it->action == SHOP_DO_GEARBOX) ? g_dbg.sel_car : -1;
        if (car < 0 || car >= n || !ok[car]) continue;
        for (int a = 0; a < 3; a++)
            it->stat[a] = hi[a] > lo[a] ? 0.25f + 0.75f * (raw[car][a] - lo[a]) / (hi[a] - lo[a]) : 0.75f;
        it->has_stat = 1; set++;
    }
    printf("shop: drivetrain stats for %d items\n", set);
}
static int shop_rgb_is(const float a[3], const float b[3]) {
    return fabsf(a[0]-b[0]) < .002f && fabsf(a[1]-b[1]) < .002f && fabsf(a[2]-b[2]) < .002f;
}
static int shop_owned(const ShopItem *it);
static int shop_item_fitted(const ShopItem *it) {
    switch (it->action) {
    case SHOP_DO_KIT:      return it->a == g_dbg.body_kit_current;
    case SHOP_DO_PART:     return g_dbg.mod_current.parts[it->a] == it->b;
    case SHOP_DO_RIM:      return it->a == g_dbg.wheel_brand && it->b == g_dbg.wheel_style;
    case SHOP_DO_NEON:     return it->a ? g_dbg.neon_on && shop_rgb_is(it->rgb, g_dbg.neon_col) : !g_dbg.neon_on;
    case SHOP_DO_PAINT:    return it->a ? g_dbg.paint_override && shop_rgb_is(it->rgb, g_dbg.paint) : !g_dbg.paint_override;
    case SHOP_DO_VINYL:    return it->a == g_dbg.vinyl_current;
    case SHOP_DO_VINYLCOL: return it->a >= 0 && it->a < 3 && g_dbg.vinyl_col[it->a] == it->b;
    case SHOP_DO_RIMPAINT: return it->a ? g_dbg.rim_paint && shop_rgb_is(it->rgb, g_dbg.rim_color) : !g_dbg.rim_paint;
    case SHOP_DO_ENGINE:   return it->a == g_dbg.perf_power_level;
    case SHOP_DO_GEARBOX:  return it->a == g_dbg.perf_transmission_level;
    case SHOP_DO_CAR:      return it->a == g_dbg.sel_car && shop_owned(it);   /* a previewed car is not yet yours */
    case SHOP_DO_SPECIAL:  return it->a >= 0 && it->a < SPEC_COUNT && g_dbg.spec[it->a] == it->b;
    default:               return 0;
    }
}
#define SHOP_PLATFORM_SHOWROOM SHOP_KINDS   /* the front end's showroom, after the shops */
/* The shop's interior: the retail platform scene the shop screens are shown over
   (FRONTEND/PLATFORMS/<name>.BIN, a solid list plus its texture packs). */
static const char *const shop_platform_file[SHOP_KINDS + 1] = {
    "PartsShop01", "AudioShop01", "PaintShop01", "PerfShop01", "CarLot01", "Crib01", "Showroom" };
typedef struct { int kind; N2Scene scene; GpuMesh *gpu; RhiTexture *tex; unsigned char *mode; int ready; } ShopPlatform;
static void shop_platform_free(ShopPlatform *p) {
    if (p->gpu) free_scene_gpu(p->gpu, p->scene.count);
    for (int i = 0; p->tex && i < p->scene.count; i++) {
        int dup = 0;
        for (int j = 0; j < i; j++) if (p->tex[j].id == p->tex[i].id) dup = 1;
        if (!dup) rhi_texture_destroy(p->tex[i]);
    }
    free(p->tex); free(p->mode);
    if (p->scene.meshes) n2_free_scene(&p->scene);
    memset(p, 0, sizeof *p);
    p->kind = -1;
}
static int shop_platform_load(ShopPlatform *p, const char *dataroot, int kind) {
    if (p->ready && p->kind == kind) return 1;
    shop_platform_free(p);
    char path[1024]; long len = 0;
    snprintf(path, sizeof path, "%s/FRONTEND/PLATFORMS/%s.BIN", dataroot, shop_platform_file[kind]);
    unsigned char *d = n2_read_file(path, &len);
    if (!d) { fprintf(stderr, "shop: %s missing\n", path); return 0; }
    /* every texture key the scene's own packs hold, so each material slice of an
       object resolves its own texture (BACKDROP alone has 13) */
    static uint32_t keys[4096]; int nkeys = 0;
    for (long o = 0; o + 8 <= len;) {
        uint32_t tag, size; memcpy(&tag, d + o, 4); memcpy(&size, d + o + 4, 4);
        if (o + 8 + (long)size > len) break;
        if (tag == 0xB3300000u) {
            N2Tpk tpk = n2_tpk_open(d + o, (long)size + 8);
            nkeys += n2_tpk_keys(d + o, tpk, keys + nkeys, 4096 - nkeys);
            free(tpk.blk);
        }
        o += 8 + (long)size;
    }
    if (n2_load_scene(d, len, &p->scene, keys, nkeys) <= 0) { free(d); return 0; }
    /* An object matrix that scales (only AudioShop01's BACKDROP: 0.462 x 1.091 x 0.940) is not applied:
       its floor, a separate unscaled object, spans exactly the backdrop's own unscaled box, and the
       turntable base and side turntables only fit inside the unscaled room (SHOP-07). The scale is
       taken back out of the vertices the loader placed. */
    for (long o = 8; o + 8 <= len;) {
        uint32_t tag, size; memcpy(&tag, d + o, 4); memcpy(&size, d + o + 4, 4);
        if (o + 8 + (long)size > len) break;
        if (tag == 0x80134010u) {
            float m[16]; char name[64];
            if (n2_obj_matrix(d, o + 8, o + 8 + (long)size, m)) {
                n2_mesh_name(d, o + 8, o + 8 + (long)size, name, sizeof name);
                float s[3];
                for (int r = 0; r < 3; r++) s[r] = sqrtf(m[r*4]*m[r*4] + m[r*4+1]*m[r*4+1] + m[r*4+2]*m[r*4+2]);
                int scaled = 0, told = 0;
                for (int r = 0; r < 3; r++) if (fabsf(s[r] - 1.0f) > 0.02f && s[r] > 1e-3f) scaled = 1;
                for (int i = 0; scaled && i < p->scene.count; i++) {
                    N2Mesh *mm = &p->scene.meshes[i];
                    if (strcmp(mm->sname, name)) continue;
                    for (int v = 0; v < mm->nverts; v++) {
                        float *x = &mm->verts[v*5], q[3] = { x[0] - m[12], x[1] - m[13], x[2] - m[14] };
                        /* row-vector rows scaled by s: divide each row's contribution back out */
                        float r0[3], r1[3], r2[3];
                        for (int a = 0; a < 3; a++) { r0[a] = m[a] / (s[0]*s[0]); r1[a] = m[4+a] / (s[1]*s[1]); r2[a] = m[8+a] / (s[2]*s[2]); }
                        float l[3] = { q[0]*r0[0] + q[1]*r0[1] + q[2]*r0[2], q[0]*r1[0] + q[1]*r1[1] + q[2]*r1[2], q[0]*r2[0] + q[1]*r2[1] + q[2]*r2[2] };
                        /* l is the authored local point; put it back with the rotation alone */
                        for (int a = 0; a < 3; a++) x[a] = (l[0]*m[a]/s[0] + l[1]*m[4+a]/s[1] + l[2]*m[8+a]/s[2]) + m[12+a];
                    }
                    if (!told++) printf("shop: %s keeps its authored size (object scale %.3f %.3f %.3f not applied)\n", name, s[0], s[1], s[2]);
                }
            }
        }
        o += 8 + (long)size;
        if (tag == 0x80134000u) o = o - (long)size;   /* walk into the solid list */
    }
    /* prelight alpha is on the 128 = opaque scale (the disc tops peak at 115). The floor keeps its own
       (110..184): it is a glaze over the room's reflection, drawn mirrored beneath it (SHOP-07). */
    for (int i = 0; i < p->scene.count; i++) {
        N2Mesh *m = &p->scene.meshes[i];
        if (!strncmp(m->sname, "BACKDROP_FLOOR", 14)) continue;
        for (int v = 0; m->vcol && v < m->nverts; v++) { int a = m->vcol[v*4+3] * 2; m->vcol[v*4+3] = (unsigned char)(a > 255 ? 255 : a); }
    }
    p->gpu = upload_scene(&p->scene);
    p->tex = (RhiTexture *)calloc((size_t)p->scene.count, sizeof *p->tex);
    p->mode = (unsigned char *)calloc((size_t)p->scene.count, 1);   /* the texture's authored usage: 0 opaque, 1 cutout, 2 blended */
    int found = 0;
    for (long o = 0; o + 8 <= len && p->tex;) {                  /* every top-level texture pack */
        uint32_t tag, size; memcpy(&tag, d + o, 4); memcpy(&size, d + o + 4, 4);
        if (o + 8 + (long)size > len) break;
        if (tag == 0xB3300000u) {
            N2Tpk tpk = n2_tpk_open(d + o, (long)size + 8);
            for (int i = 0; i < p->scene.count; i++) {
                if (p->tex[i].id) continue;
                for (int j = 0; j < i; j++) if (p->scene.meshes[j].texkey == p->scene.meshes[i].texkey && p->tex[j].id) { p->tex[i] = p->tex[j]; p->mode[i] = p->mode[j]; }
                if (p->tex[i].id) continue;
                N2Tex t = {0};
                if (n2_tpk_decode(d + o, (long)size + 8, tpk, p->scene.meshes[i].texkey, &t)) {
                    /* alpha that never passes 0x80 (the turntable tops: 119..136) is on the 128 = opaque
                       scale; when the colour stays under 0x80 too (AUD_SUBDISK: 126) every channel is at
                       half scale, as SFX_SMOKE_A_CS is. Either is brought to full scale (SHOP-07). */
                    long px = (long)t.w * t.h; int amax = 0, cmax = 0;
                    for (long q = 0; t.alpha && !t.dxt && q < px; q++) if (t.alpha[q] > amax) amax = t.alpha[q];
                    for (long q = 0; t.rgb && !t.dxt && q < px * 3; q++) if (t.rgb[q] > cmax) cmax = t.rgb[q];
                    if (t.alpha && t.rgb && !t.dxt && amax > 0 && amax <= 140 && cmax > 0) {   /* a pure black layer is a shade: its alpha is its darkness */
                        for (long q = 0; q < px; q++) t.alpha[q] = (unsigned char)(t.alpha[q] > 127 ? 255 : t.alpha[q] * 2);
                        int disc_top = !strncmp(p->scene.meshes[i].sname, "DISC", 4) && t.usage == 2;
                        if (cmax <= 130 && !disc_top) for (long q = 0; q < px * 3; q++) t.rgb[q] = (unsigned char)(t.rgb[q] > 127 ? 255 : t.rgb[q] * 2);
                    }
                    p->tex[i] = upload_tex(&t); found++;
                    p->mode[i] = (unsigned char)(t.usage > 2 ? 2 : t.usage);
                    /* A turntable's top (its *_SUBDISK texture) is the platform's own floor: drawn solid,
                       so neither the room's floor nor its reflection shows through it. The pure black shade
                       layer over it stays blended (SHOP-07). */
                    if (!strncmp(p->scene.meshes[i].sname, "DISC", 4) && p->mode[i] == 2 && cmax > 0) p->mode[i] = 3;   /* 3: solid top at the street gain */
                }
                free(t.rgb); free(t.alpha); free(t.dxt);
            }
            free(tpk.blk);
        }
        o += 8 + (long)size;
    }
    free(d);
    p->kind = kind; p->ready = p->gpu != NULL;
    printf("shop: %s interior, %d meshes, %d textures\n", shop_platform_file[kind], p->scene.count, found);
    return p->ready;
}

static int shop_owned(const ShopItem *it) {
    return it->key[0] && (!g_shop_career || career_owns(g_shop_career, it->key));
}
static void shop_remember_car(const ShopItem *it, const char *car, int custom) {
    GarageFit *f = NULL;
    if (custom) f = garage_fit(&g_custom, car);
    else if (g_garage_on) f = garage_fit(&g_garage, car);
    if (!f) { if ((custom ? g_custom_file : g_garage_file)[0]) save_notice_report(0, 1); return; }
    switch (it->action) {
    case SHOP_DO_KIT:      garage_set_kit(f, it->a); break;
    case SHOP_DO_PART:     if (it->a >= 0 && it->a < GARAGE_PARTS) f->parts[it->a] = it->b; break;
    case SHOP_DO_RIM:      f->wheel_brand = it->a; f->wheel_style = it->b; break;
    case SHOP_DO_NEON:     f->neon_on = it->a != 0; memcpy(f->neon, it->rgb, sizeof f->neon); break;
    case SHOP_DO_PAINT:    f->paint_on = it->a != 0; memcpy(f->paint, it->rgb, sizeof f->paint); break;
    case SHOP_DO_VINYL:    f->vinyl = it->a; break;
    case SHOP_DO_VINYLCOL: if (it->a >= 0 && it->a < 3) f->vcol[it->a] = it->b; break;
    case SHOP_DO_RIMPAINT: f->rim_on = it->a != 0; memcpy(f->rim, it->rgb, sizeof f->rim); break;
    case SHOP_DO_ENGINE:   f->engine = it->a; break;
    case SHOP_DO_GEARBOX:  f->gearbox = it->a; break;
    case SHOP_DO_SPECIAL:  if (it->a >= 0 && it->a < SPEC_COUNT) f->spec[it->a] = it->b; break;
    default: return;
    }
    int setup = custom ? SETUP_CUSTOM : SETUP_CAREER;
    if (g_fit_pending && setup == g_fit_setup && !strcmp(g_fit_restore.car, car))
        g_fit_restore = *f;
    if (!strcmp(g_dbg.car_name, car)) {
        if (g_fit_pending && setup != g_fit_setup) g_fit_pending = 0;
        g_fit_setup = setup;
    }
    const char *file = custom ? g_custom_file : g_garage_file;
    if (custom && !g_custom_on) { if (file[0]) save_notice_report(0, 1); return; }   /* kept for this session only */
    cam_mkdir_parents(file);
    int ok = garage_save(custom ? &g_custom : &g_garage, file);
    save_notice_report(ok, 1);
    if (!ok) fprintf(stderr, "Garage: could not write %s\n", file);
}
/* Delete uses the same custom setup file as purchases and reports its write result. */
static void custom_delete(const char *name) {
    if (!garage_remove(&g_custom, name)) return;
    if (!g_custom_file[0]) return;   /* no persistent store in this session */
    int ok = g_custom_on && garage_save(&g_custom, g_custom_file);
    save_notice_report(ok, 1);
    if (!ok) fprintf(stderr, "Garage: could not write %s\n", g_custom_file);
}
static void shop_remember(const ShopItem *it) { shop_remember_car(it, g_dbg.car_name, g_customizing); }
/* Fit a Car Specialties option; the tint carries its colour and depth for the glass pass. */
static void spec_set(int slot, int option) {
    if (slot < 0 || slot >= SPEC_COUNT || option < 0) return;
    g_dbg.spec[slot] = option;
    if (slot == SPEC_TINT) {
        int k = option < SPEC_TINTS ? option : 0;
        g_dbg.tint_dark = spec_tint[k].depth;
        memcpy(g_dbg.tint_rgb, g_tint_rgb[k], sizeof g_dbg.tint_rgb);
    }
}
static void shop_apply(const ShopItem *it) {
    if (!g_shop_txn) shop_remember(it);
    switch (it->action) {
    case SHOP_DO_KIT:      g_dbg.body_kit_request = it->a; break;
    case SHOP_DO_PART:     g_dbg.mod_request_slot = it->a; g_dbg.mod_request_value = it->b; break;
    case SHOP_DO_RIM:      g_dbg.wheel_brand = it->a; g_dbg.wheel_style = it->b; g_dbg.wheel_reload = 1; break;
    case SHOP_DO_NEON:     g_dbg.neon_on = it->a != 0; if (it->a) memcpy(g_dbg.neon_col, it->rgb, sizeof g_dbg.neon_col); break;
    case SHOP_DO_PAINT:    g_dbg.paint_override = it->a != 0; if (it->a) memcpy(g_dbg.paint, it->rgb, sizeof g_dbg.paint); break;
    case SHOP_DO_VINYL:    g_dbg.vinyl_request = it->a; break;
    case SHOP_DO_VINYLCOL: if (it->a >= 0 && it->a < 3) { g_dbg.vinyl_col[it->a] = it->b; g_dbg.vinyl_request = g_dbg.vinyl_current; } break;
    case SHOP_DO_RIMPAINT: g_dbg.rim_paint = it->a != 0; if (it->a) memcpy(g_dbg.rim_color, it->rgb, sizeof g_dbg.rim_color); break;
    case SHOP_DO_ENGINE:   g_dbg.perf_power_level = it->a; break;
    case SHOP_DO_GEARBOX:  g_dbg.perf_transmission_level = it->a; break;
    case SHOP_DO_CAR:      if (it->a != g_dbg.sel_car) g_shop_want_car = it->a; break;
    case SHOP_DO_SPECIAL:  spec_set(it->a, it->b); break;
    default: break;
    }
}
/* Buy (once) and fit. Owned items, stock items and runs without a career are free. */
static void shop_choose(ShopMenu *m, int index, Career *career, int career_on, int writable, const char *file) {
    if (index < 0 || index >= m->nitem) return;
    const ShopItem *it = &m->item[index];
    if (it->action == SHOP_DO_NONE) return;
    if (shop_choice_already_fitted(it->action, shop_item_fitted(it))) {
        snprintf(m->message, sizeof m->message, "Already installed");
        return;
    }
    if (it->locked) { snprintf(m->message, sizeof m->message, "%s", it->why[0] ? it->why : "Locked"); return; }
    int result = CAREER_BUY_OWNED;
    int needs_buy = career_on && it->key[0] && it->price > 0 && !career_owns(career, it->key);
    if (it->action == SHOP_DO_KIT || it->action == SHOP_DO_PART) {
        /* Body work loads on the next frame and can fail: hold the money until it is installed. */
        if (needs_buy && it->price > career->money) { snprintf(m->message, sizeof m->message, "Not enough cash: $%d", it->price); return; }
        g_shop_txn = 1; g_shop_txn_item = *it; g_shop_txn_buy = needs_buy; g_shop_txn_result = 0;
        g_shop_txn_career = career; g_shop_txn_custom = g_customizing;
        snprintf(g_shop_txn_car, sizeof g_shop_txn_car, "%s", g_dbg.car_name);
        snprintf(m->message, sizeof m->message, "Installing...");
    } else if (needs_buy) result = career_buy(career, it->key, it->price);
    if (result == CAREER_BUY_FUNDS) {
        snprintf(m->message, sizeof m->message, "Not enough cash: $%d", it->price);
        return;
    }
    if (result == CAREER_BUY_FAIL) { snprintf(m->message, sizeof m->message, "This part cannot be bought"); return; }
    shop_apply(it);
    if (g_shop_txn) return;   /* a kit or part: charged when the engine has installed it */
    if (result == CAREER_BUY_DONE) {
        snprintf(m->message, sizeof m->message, "Purchased for $%d", it->price);
        if (writable) cam_mkdir_parents(file);
        int ok = writable && career_save(career, file);
        save_notice_report(ok, 1);
        if (!ok) fprintf(stderr, "Career: could not write %s\n", file);
    } else snprintf(m->message, sizeof m->message, "%s", it->action == SHOP_DO_CAR ? "This is your current car" : "Installed");
    printf("SHOP: %s %s (%s)\n", shop_kinds[m->kind].label, it->label,
           result == CAREER_BUY_DONE ? "bought" : "fitted");
    if (it->action == SHOP_DO_CAR) { g_shop_car_chosen = 1; g_shop_car_committed = it->a; }
}
/* Discard a request before its career/garage is replaced or the session ends. */
static void shop_cancel(void) {
    if (g_shop_txn && !g_shop_txn_result) {
        g_dbg.body_kit_request = -1; g_dbg.mod_request_slot = -1;
    }
    g_shop_txn = g_shop_txn_result = 0;
    g_shop_txn_career = NULL; g_shop_txn_car[0] = 0;
}
/* A kit or part request came back from the engine: charge it, save it and say so. Called every frame: the
 * player may have left the shop before the part was on the car. */
static void shop_settle(ShopMenu *m, ShopUi *ui, Career *career, int writable, const char *file) {
    if (!g_shop_txn) return;
    if (career != g_shop_txn_career) { shop_cancel(); return; }
    if (!g_shop_txn_result) return;
    const ShopItem *it = &g_shop_txn_item;
    if (g_shop_txn_result > 0) {
        int result = g_shop_txn_buy ? career_buy(career, it->key, it->price) : CAREER_BUY_OWNED;
        if (result == CAREER_BUY_FAIL || result == CAREER_BUY_FUNDS) {
            snprintf(m->message, sizeof m->message, "This part could not be bought");
            if (shop_ui_is_open(ui)) shop_ui_notice(ui, m->message);
            shop_cancel(); return;
        }
        int bought = result == CAREER_BUY_DONE;
        if (bought) { if (writable) cam_mkdir_parents(file); save_notice_report(writable && career_save(career, file), 1); }
        shop_remember_car(it, g_shop_txn_car, g_shop_txn_custom);
        challenge_reward_taken(m, it, career, writable, file);
        if (bought) snprintf(m->message, sizeof m->message, "Purchased for $%d", it->price);
        else snprintf(m->message, sizeof m->message, "Installed");
        printf("SHOP: %s %s (%s)\n", shop_kinds[m->kind].label, it->label, bought ? "bought" : "fitted");
    } else {
        snprintf(m->message, sizeof m->message, "%.63s", g_dbg.body_kit_status);
        printf("SHOP: %s %s refused: %s\n", shop_kinds[m->kind].label, it->label, g_dbg.body_kit_status);
    }
    if (shop_ui_is_open(ui)) shop_ui_notice(ui, m->message);
    shop_cancel();
}
#include <sys/stat.h>
#include "tex_override.h" /* --tex-overrides DIR: optional HD DDS replacements */
#include "world_capture_policy.h"
#include "world_scenery.h"
#include "ground_motion.h"
#include "debug.h"
#include "camera.h"      /* gameplay camera (docs/CAMERA.md) */
#include "pause_menu.h"
#include "options_menu.h"
#include "settings.h"
#include "controls_sdl.h"
#include "ugui/ugui_gl.h"
#ifdef OPENUG2_MENU
#include "frontend/frontend.h"
#include "frontend/frontend_draw.h"
#endif

/* Shared gameplay tunables; `make debug` adds their ImGui controls. */
DbgState g_dbg = {
    .body_kit_request = -1, .mod_request_slot = -1, .vinyl_request = -1,
    .freecam = 0, .speed = 0.6f,
    .traffic_target=N_AI, .traffic_max=N_TRAFFIC_MAX,
    .heat_local=1, .heat_height=1, .heat_span=300.0f,
    .wall_range=60, .wall_through=1, .wall_height=1,
    .chase_distance = 4.0f, .chase_height = 2.0f, .chase_stiffness = 0.22f,
    .race_maxlaps_want = 2, .race_pace=110, .race_log_auto=1,
    .race_ai_enabled=1, .race_ai_difficulty=1, .race_ai_choice=-1, .race_ai_active=-1,
    /* .wheel (VehicleWheelConfig) is filled per car at load by wheel_config_for()
       -- an explicit table entry or a body-box fallback -- so no default here. */
    .wheel_scale = 1.0f,
    .insp_sel = -1,
    .car_cull = 1, .body_clearcoat = 0.70f, .body_drop = 0.0f,
    .light_halo = 1.0f, .light_gain = 1.0f,
    .flare_range = 200.0f,   /* the original drops lamp flares at 200 m */
    .tail_glow = 0.8f,
    /* underglow is an OWNED customization, not a stock fitting: off until the
       player buys/enables it. The colour/strength tunables stay live. */
    .neon_on = 0, .neon_col = { 0.15f, 0.45f, 1.0f }, .neon_str = 0.85f,
    .rim_paint = 1, .rim_color = { 0.85f, 0.88f, 0.92f },   /* silver by default */
    .tune_accel = 1.0f, .tune_brake = 1.0f, .tune_turn = 1.0f, .tune_top = 220.0f,
    .night_mode = 1,                                          /* game ships at night */
    .low_beam_pitch = 4.0f, .high_beam_pitch = 1.0f,
    .low_beam_range = 35.0f, .high_beam_range = 85.0f,
    .headlight_gain = 1.0f, .headlight_lens_alpha = 0.16f,
    .headlight_shadows = 1,
    .pool_length = 15.0f, .pool_width = 10.0f, .pool_lead = 1.6f, .pool_tint = { 0.84f, 0.92f, 1.0f },
    .pool_strength = 0.55f,
    .ambient = 0.38f, .diffuse = 0.62f, .body_spec = 0.50f,   /* glossy paint (night) */
    .world_prelit = 1, .world_gain = 1.0f,
    .body_env = 1.0f,                                          /* 1.0 = tuned clearcoat reflection */
    .vcolor = 1.0f,   /* full source prelight on world geometry */
    /* f(700m cull range) ~= 0.07 — far batches dissolve into the sky */
    .fog_density = 0.0023f, .fog_r = 0.06f, .fog_g = 0.07f, .fog_b = 0.11f,
    .tex_detail = 16.0f,   /* clamped to the GL maximum once the context exists */
    .vehicle_quality = 1, .paint_shine = 1, .weather_quality = 1, .road_reflections = 0, .room_reflections = 1,
    .car_reflection_rate = 2, .car_reflection_detail = 0, .car_shadow_quality = 1,
    .paint_override = 0, .paint = { 0.68f, 0.09f, 0.08f }, .vinyl_col = { 1, 0, 2 },
    .show_body = 1, .show_glass = 1, .show_lights = 1, .show_tires = 1,
    .show_misc = 1, .show_track = 1,
    .hud_hide_menu = 1,   /* only consulted under DEBUG_UI; see debug.h */
    /* Momentary "switch to this car/track" requests. dbgui_frame() clears them
       to -1 at the top of every panel build, so they MUST start at -1: a zero
       default is a valid list index, and with the panel hidden (M122) nothing
       would ever clear it -- main.c would relaunch the process every frame. */
    .want_car = -1, .want_track = -1,
};

static int capture_frame_png(const char *path, int width, int height) {
    if (!path || width <= 0 || height <= 0) return 0;
    unsigned char *pixels = (unsigned char *)malloc((size_t)width * (size_t)height * 3);
    if (!pixels || !render_read_rgb(width, height, pixels)) {
        free(pixels);
        return 0;
    }
    write_png(path, width, height, pixels);
    free(pixels);
    return 1;
}

/* ---- Per-car wheel stance ------------------------------------------------
 * Primary source is the GLOBALB per-car table (n2_global_wheel_attr): the
 * exact factory axle X and track Y the game itself ships, decoded per car with
 * no hash and no hand-tuned table. Cars with no GLOBAL record (or when GLOBAL is
 * absent) fall back to a one-time seed from their own measured body box. Hub Z
 * stays the exact tyre-mesh measurement either way. The ImGui "Wheel Stance"
 * sliders still edit the active car's live copy. */
#define WHEEL_SEED_FRONTF 0.639f   /* fallback-only: fraction of front body extent */
#define WHEEL_SEED_REARF  0.597f   /* fallback-only: fraction of rear body extent  */
#define WHEEL_SEED_TRACKF 0.760f   /* fallback-only: fraction of half-width -> track */
static VehicleWheelConfig wheel_config_for(const char *name, const N2CarProfile *p,
                                           const unsigned char *gdata, long glen, int *from_global) {
    VehicleWheelConfig c={0};
    N2CarShapeAttr shape;
    int have_shape=n2_global_car_shape(gdata,glen,name,&shape);
    /* ponytail: one mean mount Z for the body; front/rear differ by <=2.3 cm. */
    c.hub_body_z=have_shape?0:p->hub_z;
    for(int k=0;k<4;k++){
        if(have_shape)c.hub_body_z+=.25f*shape.wheel[k].z;
        float r=have_shape&&p->wheel_r>0?shape.wheel[k].radius/p->wheel_r:1;
        float w=have_shape&&p->wheel_w>0?shape.wheel[k].width/p->wheel_w:1;
        c.visual_radius_scale[k]=isfinite(r)&&r>0?r:1;
        c.visual_width_scale[k]=isfinite(w)&&w>0?w:1;
    }
    N2WheelAttr wa;
    if (n2_global_wheel_attr(gdata, glen, name, &wa)) {   /* exact, from GLOBALB car table */
        c.front_axle = wa.front_axle; c.rear_axle = wa.rear_axle;
        c.front_track = wa.front_track; c.rear_track = wa.rear_track;
        c.ride_y = p->hub_z;
        c.outer_valid = have_shape;
        for(int a=0;have_shape && a<2;a++) {
            float outer=shape.wheel[2*a].outer;
            float half=.5f*(a?wa.rear_track:wa.front_track);
            if(outer==0)c.outer_valid=0;
            c.outer_shift[a]=fabsf(outer)-half;
        }
        if (from_global) *from_global = 1;
        return c;
    }
    c.front_axle  = p->body[1] * WHEEL_SEED_FRONTF;   /* fallback: this car's own body box */
    c.rear_axle   = p->body[0] * WHEEL_SEED_REARF;
    c.front_track = c.rear_track = 2.0f * p->body[3] * WHEEL_SEED_TRACKF;
    c.ride_y      = p->hub_z;
    if (from_global) *from_global = 0;
    return c;
}

/* Shared by body rendering/collision and candidate-part clearance checks.
 * ponytail: conservative AABB clearance, not decoded retail suspension tuning.
 * Keep at least 2 cm under the body where the original model permits it, so the
 * default stance sits low like the retail cars instead of riding tall. */
/* Where the body sits on its wheels. The source car table gives each hub's
   height above the body origin (VehicleWheelConfig.hub_body_z: MIATA 0.122,
   RX8 0.188, 240SX 0.080, SKYLINE 0.146 m), and that is what lowers the body.
   Only a car without a table record falls back to this fit from its own model:
   the lowest body vertex over either axle, outboard of 0.55 m, less the tyre
   radius and FENDER_GAP (PROVENANCE VEH-01). */
#define FENDER_GAP 0.035f
static float car_fender_drop(const N2Scene *car, float front_axle, float rear_axle, float wheel_r) {
    float lip = 1e9f;
    const float axle[2] = { front_axle, rear_axle };
    for (int i = 0; car && i < car->count; i++) {
        const N2Mesh *m = &car->meshes[i];
        if (m->cat != N2_CAR_BODY || !m->verts) continue;
        for (int v = 0; v < m->nverts; v++) {
            const float *p = m->verts + v * 5;
            if (fabsf(p[1]) <= 0.55f || p[2] <= 0.0f) continue;
            for (int a = 0; a < 2; a++) if (fabsf(p[0] - axle[a]) < 0.06f && p[2] < lip) lip = p[2];
        }
    }
    if (lip > 5.0f || wheel_r <= 0.05f) return 0.0f;
    float drop = lip - wheel_r - FENDER_GAP;
    return drop < 0.0f ? 0.0f : drop > 0.25f ? 0.25f : drop;
}
static float body_ride_height(float wheel_ride, float body_bottom, float drop) {
    float base=fmaxf(0.05f,wheel_ride);
    float available=fmaxf(0.0f,base+body_bottom-0.02f);
    return fmaxf(0.05f,base-fminf(fmaxf(drop,0.0f),available));
}

/* AI body origin above its contact plane, paired with ai_wheel_matrices. The
 * tyre mesh is modelled at the body origin, but the source mounts the hub
 * hub_body_z above it (as the Stage5 player body does), so the body sits that
 * far below the rest hub instead of riding on it. */
static float ai_body_ride(const N2CarProfile *p,float floor,
                          const VehicleWheelConfig *wheel,float scale) {
    return body_ride_height(p->ride*scale,floor,g_dbg.body_drop+p->fender_drop)+wheel->ride_y-wheel->hub_body_z;
}

/* The retail light records do not carry bulb wattage. Keep the visual response
 * tied to the installed local STYLE/KIT value, with a small bounded step for
 * aftermarket parts instead of inventing per-brand physics. */
static float light_variant_gain(int value) {
    if (value <= 0) return 1.0f;
    int variant = (value - 1) % 100;
    return 1.0f + 0.025f*fminf((float)variant,8.0f);
}

/* Source fit changes mesh columns only; mounts, springs and physics stay intact. */
static void wheel_visual_fit(const VehicleWheelConfig *wheel,int k,float m[16]) {
    float r=wheel->visual_radius_scale[k],w=wheel->visual_width_scale[k];
    if(!isfinite(r)||r<=0)r=1;if(!isfinite(w)||w<=0)w=1;
    for(int i=0;i<3;i++){m[i]*=r;m[4+i]*=w;m[8+i]*=r;}
}

static void wheel_config_mount(VehicleWheelConfig *w,const N2Scene *s,int mesh) {
    int ok=s && mesh>=0 && mesh<s->count && s->meshes[mesh].car_mount==N2_MOUNT_WHEEL;
    w->wheel_face=ok?s->meshes[mesh].wheel_face:.092f;
    w->wheel_brake=ok?s->meshes[mesh].wheel_brake:0;
}
/* Preserve live track edits as an offset from the recorded outer face. */
static float wheel_lateral(const VehicleWheelConfig *w,int axle) {
    float half=.5f*(axle?w->rear_track:w->front_track);
    return w->outer_valid && w->wheel_face>0 ? half+w->outer_shift[axle]-w->wheel_face : half;
}
static void wheel_side_turn(float side,float m[16]) {
    if(side<0)for(int i=0;i<3;i++)m[i]=-m[i];
}

static void ai_wheel_matrices(const VehicleWheelConfig *wheel,float scale,
                              float angle,float steer,const PhysRideState *ride,
                              float out[4][16],float brake[4][16]) {
    float c=cosf(angle),sn=sinf(angle),sc=cosf(steer),ss=sinf(steer);
    float half[2]={wheel_lateral(wheel,0),wheel_lateral(wheel,1)};
    float axle[2]={wheel->front_axle,wheel->rear_axle};
    for(int k=0;k<4;k++) {
        int a=k/2;float side=(k&1)?-1.0f:1.0f,sy=scale*side;
        float wz=wheel->ride_y+(ride?ride->compression[k]:0);
        float M[16]={scale*c,0,-scale*sn,0, 0,sy,0,0,
                     scale*sn,0,scale*c,0,
                     axle[a],half[a]*side,wz,1};
        float B[16]={scale,0,0,0, 0,-sy,0,0, 0,0,scale,0,
                     axle[a],(half[a]+wheel->wheel_brake)*side,wz,1};
        if(k<2) {
            M[0]=scale*c*sc;M[1]=scale*c*ss;
            M[4]=-sy*ss;M[5]=sy*sc;
            M[8]=scale*sn*sc;M[9]=scale*sn*ss;
            B[0]=scale*sc;B[1]=scale*ss;B[4]=sy*ss;B[5]=-sy*sc;
        }
        wheel_side_turn(side,M);
        wheel_visual_fit(wheel,k,M);
        memcpy(out[k],M,sizeof M);memcpy(brake[k],B,sizeof B);
    }
}

/* Read-only contact audit for the four wheels exactly where the renderer puts
 * their hubs. `mat_car` supplies the chassis basis, then wheelT adds axle/track
 * and local hub Z. Subtract the rendered tyre radius along chassis-up and
 * compare that bottom point with the selected world layer at its own XY. */
static void wheel_contact_residuals(const N2Scene *scene, const float pos[3],
                                    float heading, const float up[3],
                                    const VehicleWheelConfig *wc,
                                    float wheel_ride, float wheel_radius,
                                    float out[4], int cat[4]) {
    float f[3]={cosf(heading),sinf(heading),0};
    float fd=f[0]*up[0]+f[1]*up[1]+f[2]*up[2];
    f[0]-=fd*up[0]; f[1]-=fd*up[1]; f[2]-=fd*up[2];
    float fl=sqrtf(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]);
    if (fl<1e-6f) { f[0]=cosf(heading); f[1]=sinf(heading); f[2]=0; fl=1; }
    f[0]/=fl; f[1]/=fl; f[2]/=fl;
    float l[3]={up[1]*f[2]-up[2]*f[1],
                up[2]*f[0]-up[0]*f[2],
                up[0]*f[1]-up[1]*f[0]};
    float ax[4]={wc->front_axle,wc->front_axle,wc->rear_axle,wc->rear_axle};
    float sy[4]={wc->front_track*.5f,-wc->front_track*.5f,
                 wc->rear_track*.5f,-wc->rear_track*.5f};
    for (int i=0;i<4;i++) {
        float hub[3];
        for (int a=0;a<3;a++)
            hub[a]=pos[a]+up[a]*(wheel_ride+wc->ride_y)+f[a]*ax[i]+l[a]*sy[i];
        float bottom[3]={hub[0]-up[0]*wheel_radius,
                         hub[1]-up[1]*wheel_radius,
                         hub[2]-up[2]*wheel_radius};
        WGroundHit h;
        cat[i]=world_ground_hit(scene,bottom[0],bottom[1],pos[2],&h);
        out[i]=cat[i]==WSURF_NONE ? 0.0f : bottom[2]-h.z;
    }
}

/* Switching car or track means a whole new asset load (world batches, car
 * buffers/textures, physics obstacles, AI paths — ~30 pieces of long-lived
 * state with no teardown path), so both the menu's arrow keys and the
 * ImGui car/track combos below trigger the SAME clean re-exec rather than
 * an in-process hot-swap: the OS reclaims everything, so there is nothing
 * to leak or get left dangling, which an untested from-scratch teardown/
 * reload path could easily do quietly. */
/* Load one aftermarket rim style out of a wheel-brand archive and upload it.
 * The archive holds several size/width variants; use all slices of the first
 * complete tier. Replaces the active rim only after a complete load succeeds. */
static int load_rim_style(const unsigned char *wldata, long wllen,
                          const uint32_t *wkeys, int nwkeys, int style,
                          N2Scene *active, GpuMesh **active_gm, int *ngm,
                          const unsigned char *wtdata, long wtlen,
                          RhiTexture *active_tex, int *active_mode, float fitR) {
    if (!wldata || wllen <= 0 || !isfinite(fitR)) return 0;
    N2Scene candidate = {0}, *lib = &candidate;
    GpuMesh *gm = NULL;
    RhiTexture rimtex = {0};
    int rimmode = N2_DRAW_OPAQUE;
    N2Tex rt = {0};
    N2CarConfig wcfg = {.hood_style=style,.wheel_style_id=style};   /* STYLEnn selects the rim */
    int n = n2_load_car(wldata, wllen, lib, wkeys, nwkeys, &wcfg);
    if (n <= 0) goto failed;
    n = n2_rim_select_size(wldata, lib, fitR);
    if (n <= 0) goto failed;
    if (lib->meshes[0].vkind != 2 || lib->meshes[0].vnum != style) goto failed;
    for (int i=0;i<n;i++) n2_prepare_wheel_mesh(&lib->meshes[i]);
    int triangles=0;
    for (int i=0;i<n;i++) triangles+=lib->meshes[i].nidx/3;
    char size_name[64]="";
    if(lib->meshes[0].car_source)n2_car_mesh_name(wldata,lib->meshes[0].car_source,
        lib->meshes[0].car_source+n2_u32(wldata+lib->meshes[0].car_source-4),size_name);
    printf("  rim tier: %u %s, %d slices, %d source triangles per hub\n",
           lib->meshes[0].tierid,size_name,n,triangles);
    for (int i=0;i<n;i++) n2_open_wheel_backing(lib,i);
    /* Fit the selected library size to THIS car's wheel. Scale every rim
       submesh (they share the origin) to the car's stock-wheel radius fitR,
       which is measured from
       the car's N2_CAR_TIRE mesh. */
    if (fitR > 0.0f && lib->count) {
        float bb[6]; n2_mesh_bbox(&lib->meshes[0], bb);
        float rimR = 0.25f * ((bb[1]-bb[0]) + (bb[5]-bb[4]));   /* mean X-Z radius */
        if (!isfinite(rimR) || rimR <= 1e-4f) goto failed;
        float sc = fitR / rimR;
        for (int mi = 0; mi < lib->count; mi++) {
            N2Mesh *mm = &lib->meshes[mi];
            for (int v = 0; v < mm->nverts; v++)
                for (int a = 0; a < 3; a++) mm->verts[v*5+a] *= sc;
            mm->wheel_face *= sc; mm->wheel_brake *= sc;
        }
        printf("  rim fit: rimR %.3f -> car wheel %.3f (x%.2f)\n", rimR, fitR, sc);
    }
    /* Bind the rim's own diffuse out of WHEELS/TEXTURES.BIN. Every submesh of
       a given style carries the SAME key (measured across BBS/ENKEI/VOLK/OZ/
       LEXANI/WORK/ADVAN), so one texture covers the whole rim -- hence a
       single GLuint rather than a per-mesh map like the car body uses. */
    uint32_t tk = lib->count ? lib->meshes[0].texkey : 0;
    long ar=0, ag=0, ab=0, bmn=255, bmx=0;
    if (!tk || !wtdata || !n2_load_car_tex_by_key(wtdata, wtlen, tk, &rt) ||
        !rt.rgb || rt.w <= 0 || rt.h <= 0) goto failed;
    /* Do not commit resources after a failed GPU upload. */
    gm = upload_scene(lib);
    if (!gm) goto failed;
    for (int i = 0; i < n; i++)
        if (!gm[i].vbo.id || !gm[i].nbo.id || !gm[i].ibo.id) goto failed;
    {
        rimtex = upload_tpk_keyed(tk, "WHEELS", &rt);
        rimmode=n2_tex_mode(&rt);
        /* rim sheets are atlases with UVs in [0,1]: clamp so REPEAT wrap +
           mip filtering cannot bleed the opposite border in (same reason as
           the car body atlases above). */
        render_texture_clamp(rimtex);
        long np = (long)rt.w * rt.h;
        for (long p = 0; p < np; p++) { int b = rt.rgb[p*3+2];
            ar += rt.rgb[p*3]; ag += rt.rgb[p*3+1]; ab += b;
            if (b < bmn) bmn = b; if (b > bmx) bmx = b; }
        if (np) { ar/=np; ag/=np; ab/=np; }
    }
    if (!rimtex.id) goto failed;
    free(rt.rgb); free(rt.alpha); free(rt.dxt);
    free_scene_gpu(*active_gm, *ngm);
    n2_free_scene(active);
    if (active_tex->id) rhi_texture_destroy(*active_tex);
    *active = candidate; *active_gm = gm; *ngm = n;
    *active_tex = rimtex; *active_mode = rimmode;
    /* channel telemetry: B min/max spanning 0..255 confirms the decode is NOT
       truncating blue -- the low average is an authentic gold/bronze rim. */
    printf("  rim diffuse: texkey %08x -> %s (%dx%d) avg RGB %ld,%ld,%ld  B[min %ld..max %ld]\n",
           tk, "bound", rt.w, rt.h, ar, ag, ab, bmn, bmx);
    printf("  rim material: draw mode %d\n",rimmode);
    return 1;
failed:
    free(rt.rgb); free(rt.alpha); free(rt.dxt);
    free_scene_gpu(gm, candidate.count);
    if (rimtex.id) rhi_texture_destroy(rimtex);
    n2_free_scene(&candidate);
    fprintf(stderr, "Wheel style %d could not be loaded; keeping current wheels.\n", style);
    return 0;
}

/* A kit candidate owns only its replacement meshes and newly needed textures.
 * Existing paint/vinyl textures stay cached for this car across kit changes. */
typedef struct {
    N2Scene scene;
    GpuMesh *gpu;
    int stock_wheel, ntextures;
    float bb[6], bloom[4][4];
    uint32_t keys[128];
    RhiTexture textures[128];
    char alpha[128], mode[128];
} BodyKitCandidate;

static void body_kit_release(BodyKitCandidate *kit) {
    free_scene_gpu(kit->gpu, kit->scene.count);
    n2_free_scene(&kit->scene);
    for (int i=0;i<kit->ntextures;i++) rhi_texture_destroy(kit->textures[i]);
    memset(kit,0,sizeof *kit);
}

/* Startup and in-process car changes must use the same factory axle table
 * and shared brake textures. The caller owns the decompressed buffer. */
static unsigned char *load_global_car_data(const char *root, long *len) {
    char path[1024]; *len=0;
    snprintf(path,sizeof path,"%s/GLOBAL/GLOBALB.BUN",root);
    unsigned char *data=n2_read_file(path,len);
    if(data)return data;
    snprintf(path,sizeof path,"%s/GLOBAL/GlobalB.lzc",root);
    long bytes=0;unsigned char *packed=n2_read_file(path,&bytes);
    if(packed && bytes>=16 && bytes<=INT_MAX && !memcmp(packed,"JDLZ",4)) {
        uint32_t size=n2_u32(packed+8);
        if(size && size<(1u<<28)) {
            data=(unsigned char *)malloc(size);
            if(data) {
                *len=n2_jdlz(packed,(int)bytes,data,(int)size);
                if(*len<=0){free(data);data=NULL;*len=0;}
            }
        }
    }
    free(packed);return data;
}

#include "exhaust_flame_draw.h"

/* Traffic archives have an empty local pack; their authored skin keys live
 * in the shared CARS pack. Keep prelight provenance when replacing the bytes. */
static unsigned char *load_car_texture_data(const char *path,const char *root,
                                            long *len,int *prelight) {
    unsigned char *data=n2_read_file(path,len);
    *prelight=data && *len==0;
    if (*prelight) {
        char shared[1024];snprintf(shared,sizeof shared,"%s/CARS/TEXTURES.BIN",root);
        long size=0;unsigned char *pack=n2_read_file(shared,&size);
        if(pack && size>0){free(data);data=pack;*len=size;}
        else free(pack);
    }
    return data;
}

#include "world_tip_draw.h"

/* Detached player-car load used by the in-process selector. It owns every
 * allocation until commit, so malformed or incomplete cars leave the active
 * vehicle untouched. */
typedef struct {
    unsigned char *data, *texdata, *globaldata;
    long len, texlen, globallen;
    int prelight;
    N2Tpk globaltpk;
    uint32_t keys[2048]; int nkeys;
    N2Scene scene; GpuMesh *gpu; int nmesh, stock_wheel;
    float bb[6], bloom[4][4];
    N2CarProfile profile; N2CarConfig config;
    VehicleWheelConfig wheel;
    N2PhysicsAttr physics; int has_physics;
    uint32_t tex_keys[128]; RhiTexture textures[128];
    char alpha[128], mode[128]; int ntextures;
    CarShadow shadow;
    float body_floor; /* car_body_floor of scene: immutable after load */
    RhiTexture vinyl; /* an opponent's design, 0 none */
    N2Scene rims; GpuMesh *rim_gpu; int nrim, rim_mode; RhiTexture rim_tex; /* an opponent's bought wheels, 0 the car's own */
} CarSwitchCandidate;

static int car_body_metrics(const N2Scene *car, float bb[6], float bloom[4][4]);

static void car_switch_release(CarSwitchCandidate *candidate) {
    if (!candidate) return;
    free_car_shadow(&candidate->shadow);
    free_scene_gpu(candidate->gpu, candidate->nmesh);
    n2_free_scene(&candidate->scene);
    for (int i = 0; i < candidate->ntextures; i++)
        if (candidate->textures[i].id) rhi_texture_destroy(candidate->textures[i]);
    if (candidate->vinyl.id) rhi_texture_destroy(candidate->vinyl);
    if (candidate->rim_tex.id) rhi_texture_destroy(candidate->rim_tex);
    free_scene_gpu(candidate->rim_gpu, candidate->nrim); n2_free_scene(&candidate->rims);
    free(candidate->data); free(candidate->texdata);
    free(candidate->globaltpk.blk); free(candidate->globaldata);
    memset(candidate, 0, sizeof *candidate);
}

/* The roaming car keeps its original textures when the player switches cars.
 * Shared GL handles survive the first switch; later player-only maps do not. */
static void car_texture_map_clear(RhiTexture *textures, int count,
                                  const RhiTexture *keep, int nkeep) {
    for (int i = 0; i < count; i++) {
        int retained = 0;
        for (int j = 0; j < nkeep; j++)
            if (textures[i].id == keep[j].id) { retained = 1; break; }
        if (textures[i].id && !retained) rhi_texture_destroy(textures[i]);
    }
}

/* Parts to load a car with instead of its stock ones, for a rival's preset; NULL otherwise. */
static const int *g_visual_parts;
static int prepare_car_switch(CarSwitchCandidate *candidate,
                              const char *dataroot, const char *name) {
    memset(candidate, 0, sizeof *candidate);
    char path[1024];
    snprintf(path, sizeof path, "%s/CARS/%s/GEOMETRY.BIN", dataroot, name);
    candidate->data = n2_read_file(path, &candidate->len);
    snprintf(path, sizeof path, "%s/CARS/%s/TEXTURES.BIN", dataroot, name);
    candidate->texdata = load_car_texture_data(path,dataroot,
        &candidate->texlen,&candidate->prelight);
    candidate->nkeys = candidate->texdata
        ? n2_car_tex_keys(candidate->texdata, candidate->texlen,
                          candidate->keys, 2048) : 0;
    candidate->globaldata=load_global_car_data(dataroot,&candidate->globallen);
    candidate->globaltpk=candidate->globaldata
        ? n2_tpk_open(candidate->globaldata,candidate->globallen) : (N2Tpk){0};
    if(candidate->globaldata)
        candidate->nkeys+=n2_tpk_keys(candidate->globaldata,candidate->globaltpk,
                                      candidate->keys+candidate->nkeys,2048-candidate->nkeys);
    candidate->config.body_kit = 0;
    if (g_visual_parts) {
        for (int p = 0; p < N2_PART_SPOILER; p++) candidate->config.parts[p] = g_visual_parts[p];
        candidate->config.parts[N2_PART_WIDE] = g_visual_parts[N2_PART_WIDE];
    }
    n2_car_skin_use(name, candidate->texdata, candidate->texlen);
    if (!candidate->data || candidate->len <= 0 ||
        n2_load_car_colored(candidate->data, candidate->len, &candidate->scene,
                    candidate->keys, candidate->nkeys, &candidate->config,
                    candidate->prelight) <= 0 ||
        n2_mod_add_plate(dataroot,candidate->data,candidate->len,&candidate->scene)<0 ||
        !car_body_metrics(&candidate->scene, candidate->bb, candidate->bloom)) {
        car_switch_release(candidate); return 0;
    }
    for (int p = N2_PART_SPOILER; g_visual_parts && p <= N2_PART_SCOOP; p++)   /* after the measurements: a wing is no part of the body's size */
        if (g_visual_parts[p]) n2_mod_attach(dataroot, candidate->data, candidate->len, p, g_visual_parts[p], &candidate->scene);
    candidate->nmesh = candidate->scene.count;
    candidate->stock_wheel = n2_car_prepare_wheels(&candidate->scene);
    candidate->gpu = upload_scene(&candidate->scene);
    if (!candidate->gpu) {
        car_switch_release(candidate); return 0;
    }
    n2_car_profile(&candidate->scene, name, WHEEL_SEED_FRONTF, WHEEL_SEED_REARF,
                   WHEEL_SEED_TRACKF, n2_car_brake_radius(candidate->data, 0,
                   candidate->len), &candidate->profile);
    int from_global = 0;
    candidate->wheel = wheel_config_for(name, &candidate->profile,
        candidate->globaldata, candidate->globallen, &from_global);
    wheel_config_mount(&candidate->wheel,&candidate->scene,candidate->stock_wheel);
    candidate->profile.fender_drop = candidate->wheel.hub_body_z > 0.001f ? 0.0f   /* ai_body_ride applies hub_body_z */
        : car_fender_drop(&candidate->scene, candidate->wheel.front_axle, candidate->wheel.rear_axle, candidate->profile.wheel_r);
    candidate->has_physics=n2_global_physics_attr(candidate->globaldata,
        candidate->globallen,name,&candidate->physics);
    (void)from_global;
    for (int i = 0; i < candidate->nmesh; i++) {
        uint32_t key = candidate->scene.meshes[i].texkey;
        if (!key) continue;
        int seen = 0;
        for (int j = 0; j < candidate->ntextures; j++)
            if (candidate->tex_keys[j] == key) seen = 1;
        if (seen) continue;
        if (candidate->ntextures >= 128) { car_switch_release(candidate); return 0; }
        N2Tex tex = {0};
        int loaded=candidate->texdata && n2_load_car_tex_by_key(
            candidate->texdata,candidate->texlen,key,&tex);
        if(!loaded && candidate->globaldata)
            loaded=n2_tpk_decode(candidate->globaldata,candidate->globallen,
                                 candidate->globaltpk,key,&tex);
        if (!loaded) {
            free(tex.rgb); free(tex.alpha); free(tex.dxt);
            continue; /* preserve the established flat fallback for missing keys */
        }
        int slot = candidate->ntextures++;
        candidate->tex_keys[slot] = key;
        candidate->textures[slot] = upload_tpk_keyed(key, name, &tex);
        candidate->alpha[slot] = tex.alpha != NULL && tex.dxtfmt != 1;
        candidate->mode[slot] = (char)n2_tex_mode(&tex);
        free(tex.rgb); free(tex.alpha); free(tex.dxt);
        if (!candidate->textures[slot].id) {
            car_switch_release(candidate); return 0;
        }
        render_texture_clamp(candidate->textures[slot]);
    }
    return 1;
}

static float car_body_floor(const N2Scene *car, float fallback);
static void load_traffic_visuals(const char *dataroot, char names[][64], int count,
                                 CarSwitchCandidate *visual, GpuMesh *wheels,
                                 int nvisual, const char *kind) {
    for(int k=0;k<nvisual && count;k++) {
        const char *name=names[k*count/nvisual];
        if(!prepare_car_switch(&visual[k],dataroot,name))continue;
        visual[k].body_floor=car_body_floor(&visual[k].scene,visual[k].bb[2]);
        if(visual[k].stock_wheel<0)
            wheels[k]=make_wheel(visual[k].profile.wheel_r,
                fmaxf(0.04f,0.5f*visual[k].profile.wheel_w));
        printf("%s visual %d: %s (%d meshes)\n",kind,k,name,visual[k].nmesh);
        free(visual[k].data);visual[k].data=NULL;
        free(visual[k].texdata);visual[k].texdata=NULL;
        free(visual[k].globaltpk.blk);visual[k].globaltpk.blk=NULL;
        free(visual[k].globaldata);visual[k].globaldata=NULL;
    }
}

/* Size, stance and engine of an opponent from the model it is drawn with (the player's own without one). */
static void ai_car_from_visual(AiCar *car,const CarSwitchCandidate *v,const VehicleWheelConfig *own,float own_tyre) {
    car->half_length=v->gpu?0.5f*(v->bb[3]-v->bb[0]):2.2f;
    car->half_width=v->gpu?0.5f*(v->bb[4]-v->bb[1]):1.0f;
    car->height=v->gpu?v->bb[5]-v->bb[2]:1.6f;
    car->mass=v->has_physics?v->physics.mass_tonnes:0;
    const VehicleWheelConfig *wc=v->gpu?&v->wheel:own;
    for(int w=0;w<4;w++) {
        car->support.ax[w]=w<2?wc->front_axle:wc->rear_axle;
        car->support.ay[w]=((w&1)?-.5f:.5f)*(w<2?wc->front_track:wc->rear_track);
    }
    float wb=wc->front_axle-wc->rear_axle;
    car->has_powertrain=v->has_physics;
    if(v->has_physics)car->powertrain=v->physics;
    car->tyre_radius=v->profile.wheel_r;
    car->vehicle=v->has_physics
        ? phys_vehicle_from_source(&v->physics,0,0,car->height,wb,wc->front_track,v->profile.wheel_w)
        : phys_vehicle_from_geometry(2*car->half_length,2*car->half_width,
            car->height,wb,wc->front_track,v->gpu?v->profile.wheel_w:own_tyre);
}

/* The roaming racers wear their models' factory colours; names as load_traffic_visuals spreads them. */
static void roam_racer_paint(const char *dataroot,char names[][64],int count) {
    ShopColour own;shop_prices_load(dataroot);
    for(int k=N_AI;k<N_ROAM_VISUALS && count;k++)
        if(car_factory_colour(names[(k-N_AI)*count/(N_ROAM_VISUALS-N_AI)],&own))
            for(int c=0;c<3;c++)g_ai_visual_colour[k][c]=(float)own.rgb[c]/255.0f*PAINT_GAIN;
}

static int car_body_metrics(const N2Scene *car, float bb[6], float bloom[4][4]) {
    for(int a=0;a<3;a++){bb[a]=1e30f;bb[a+3]=-1e30f;}
    for(int i=0;i<car->count;i++) {
        const N2Mesh*m=&car->meshes[i];
        if(!m->verts || !m->idx || m->nverts<=0 || m->nidx<=0 || m->nidx%3)return 0;
        for(int j=0;j<m->nidx;j++)if(m->idx[j]>=m->nverts)return 0;
        for(int v=0;v<m->nverts;v++) {
            const float*p=m->verts+v*5;
            for(int a=0;a<5;a++)if(!isfinite(p[a]))return 0;
            if(m->cat!=N2_CAR_TIRE && m->car_material!=N2_MAT_LICENSEPLATE)for(int a=0;a<3;a++) {
                bb[a]=fminf(bb[a],p[a]);bb[a+3]=fmaxf(bb[a+3],p[a]);
            }
        }
    }
    for(int a=0;a<3;a++)if(bb[a+3]-bb[a]<0.01f)return 0;
    n2_car_light_anchors(car,bloom);
    return 1;
}

/* Lowest point of the body shell alone. The full car AABB also covers the rim
   and brake slices, which reach hub height, so it reports ~0 clearance for every
   car and silently cancels any body lowering. Wheel/brake mounts are excluded
   here; collision keeps using the full AABB. */
/* ---- optional frame profiler (--perf-csv FILE) -----------------------------
 * CPU time is split by sequential marks: each pf_mark(s) charges the time since
 * the previous mark to section s. GPU spans use rhi timers read back
 * PF_GPU_LAG frames later without waiting; nothing waits for the GPU.
 * Every entry point is a no-op unless the CSV is open. */
enum { PF_FRAME_TOP, PF_PLAYER_SIM, PF_AI_FOLLOW, PF_AI_STEP, PF_AI_CONTACT,
       PF_AI_SPAWN, PF_CAMERA, PF_WORLD_DRAW, PF_CAR_SHADOW, PF_PLAYER_DRAW,
       PF_AI_DRAW, PF_MID_DRAW, PF_AI_LAMPS, PF_POST_DRAW, PF_SWAP, PF_N };
static const char *const pf_name[PF_N] = { "top","player_sim","ai_follow","ai_step",
    "ai_contact","ai_spawn","camera","world_draw","car_shadow","player_draw",
    "ai_draw","mid_draw","ai_lamps","post_draw","swap" };
#define PF_GPU_N 3      /* scene before AI cars | AI car meshes | rest to swap */
#define PF_GPU_LAG 4
static FILE *pf_csv; static Uint64 pf_last; static double pf_ms[PF_N];
static int pf_gpu_ok; static RhiTimer pf_q[PF_GPU_LAG][PF_GPU_N]; static int pf_gpu_open=-1;
static void pf_mark(int s) {
    if(!pf_csv)return;
    Uint64 now=SDL_GetPerformanceCounter();
    pf_ms[s]+=(double)(now-pf_last)*1000.0/(double)SDL_GetPerformanceFrequency();
    pf_last=now;
}
static void pf_gpu(long frame,int span) {   /* close the open span, open `span` (-1: none) */
    if(!pf_csv || !pf_gpu_ok)return;
    if(pf_gpu_open>=0)rhi_cmd_timer_end();
    if(span>=0)rhi_cmd_timer_begin(pf_q[frame%PF_GPU_LAG][span]);
    pf_gpu_open=span;
}
static void pf_open(const char *path) {
    pf_csv=fopen(path,"w");
    if(!pf_csv){fprintf(stderr,"--perf-csv: cannot open %s\n",path);return;}
    pf_gpu_ok=rhi_caps()->gpu_timer;
    for(int i=0;i<PF_GPU_LAG*PF_GPU_N && pf_gpu_ok;i++)
        pf_gpu_ok=(pf_q[i/PF_GPU_N][i%PF_GPU_N]=rhi_timer_create()).id!=0;
    printf("perf csv %s: gpu timer %s\n",path,pf_gpu_ok?"on":"unavailable (CPU only)");
    fprintf(pf_csv,"frame,traffic,racers,target,ai_visible,draws,contact_passes,pair_checks,"
                   "pair_hits,world_fixes,wall_candidates,spawn_attempts,spawn_checks");
    for(int s=0;s<PF_N;s++)fprintf(pf_csv,",cpu_%s",pf_name[s]);
    fprintf(pf_csv,",cpu_total,gpu_lag_frame,gpu_scene,gpu_ai_cars,gpu_rest,gpu_total\n");
    pf_last=SDL_GetPerformanceCounter();
}
static void pf_row(long frame,const int counts[13]) {
    if(!pf_csv)return;
    double total=0;
    fprintf(pf_csv,"%ld",frame);
    for(int i=1;i<13;i++)fprintf(pf_csv,",%d",counts[i]);
    for(int s=0;s<PF_N;s++){fprintf(pf_csv,",%.4f",pf_ms[s]);total+=pf_ms[s];pf_ms[s]=0;}
    fprintf(pf_csv,",%.4f",total);
    double g[PF_GPU_N]={0};int have=0;
    if(pf_gpu_ok && frame>=PF_GPU_LAG-1) {   /* oldest ring slot: written PF_GPU_LAG-1 frames ago */
        long old=frame-(PF_GPU_LAG-1);have=1;
        for(int k=0;k<PF_GPU_N;k++) {
            uint64_t ns=0;
            if(!rhi_timer_read(pf_q[old%PF_GPU_LAG][k],&ns)){have=0;break;}
            g[k]=ns/1e6;
        }
        if(have)fprintf(pf_csv,",%ld,%.4f,%.4f,%.4f,%.4f\n",old,g[0],g[1],g[2],g[0]+g[1]+g[2]);
    }
    if(!have)fprintf(pf_csv,",,,,,\n");
}

/* Conservative whole-vehicle visibility: a world-space sphere against the six
 * planes of a column-major view-projection. Returns 0 only when the sphere lies
 * entirely outside one plane, so a car straddling a frustum edge stays drawn. */
static int sphere_in_view(const float m[16], const float c[3], float r) {
    for (int p = 0; p < 6; p++) {
        int axis = p >> 1; float sg = (p & 1) ? -1.0f : 1.0f;
        float a = m[3]+sg*m[axis], b = m[7]+sg*m[4+axis],
              cc = m[11]+sg*m[8+axis], d = m[15]+sg*m[12+axis];
        float len = sqrtf(a*a+b*b+cc*cc);
        if (len > 0 && (a*c[0]+b*c[1]+cc*c[2]+d) < -r*len) return 0;
    }
    return 1;
}
/* Bounding sphere of a car body box (model space) placed at pos/heading. The
 * margin covers wheels outside the body box, suspension lean and ride height. */
static float car_view_sphere(const float bb[6], const float pos[3], float heading,
                             float centre[3]) {
    float cx = .5f*(bb[0]+bb[3]), cy = .5f*(bb[1]+bb[4]), cz = .5f*(bb[2]+bb[5]);
    float co = cosf(heading), sn = sinf(heading);
    centre[0] = pos[0]+co*cx-sn*cy; centre[1] = pos[1]+sn*cx+co*cy; centre[2] = pos[2]+cz;
    float ex = bb[3]-bb[0], ey = bb[4]-bb[1], ez = bb[5]-bb[2];
    return .5f*sqrtf(ex*ex+ey*ey+ez*ez) + 1.0f;
}

static float car_body_floor(const N2Scene *car, float fallback) {
    float lo = 1e30f;
    for (int i = 0; i < car->count; i++) {
        const N2Mesh *m = &car->meshes[i];
        if (m->cat == N2_CAR_TIRE || m->car_mount != N2_MOUNT_BODY) continue;
        for (int v = 0; v < m->nverts; v++)
            if (m->verts[v*5+2] < lo) lo = m->verts[v*5+2];
    }
    return lo < 1e29f ? lo : fallback;
}

static float car_chase_distance(const float bb[6], float requested) {
    /* Honour the requested distance; only a long body's rear can push the
       camera back far enough to keep it outside the mesh. */
    return fmaxf(requested,-bb[0]+0.5f);
}

/* ---- gameplay camera glue (docs/CAMERA.md) -----------------------------------
 * The maths lives in camera.c. This block feeds it the player's tick state,
 * owns the stored option (persisted per player) and the in-car veto probes. */
typedef struct {
    CamState cam, render_before;
    CamSettings settings;
    char settings_path[1024]; int have_path;
    char car_for[64];            /* car whose camera record is loaded */
    float prev_vel[3], prev_z; int have_prev;
    double clock;                /* camera clock, seconds of simulated ticks */
    int event_key;               /* race-event change detector, -1 = never seen */
    int look_back;
} GameCam;

/* Veto probes for the in-car views (SPEC 6.1 conditions 2 and 4). */
typedef struct {
    const N2Scene *scene; const float (*bounds)[4];
    const AiCar *ais; const char *present; int n;
} GameCamProbe;

#define GAMECAM_OTHER_CAR_MARGIN 0.5f   /* SPEC 6.1.2 */
#define GAMECAM_PROBE_LIFT       0.3f   /* docs/CAMERA.md D6: keeps the probe off the road itself */
#define GAMECAM_PROBE_RADIUS     0.05f
#define GAMECAM_MAIN_VIEW_SCALING 1     /* SPEC 7: 1.1 / 1.265 scales (docs/CAMERA.md D9); 0 = plain */
#define GAMECAM_CHASE_CLIP_RADIUS .55f   /* > near plane (0.5 m) so walls are not cut open */
#define GAMECAM_CAR_RANGE        12.0f   /* SPEC 9.2 */
#define GAMECAM_CAR_MARGIN       0.1f
#define GAMECAM_SHAKE            1       /* 0 = off */
#define GAMECAM_SHAKE_VMAX       100.0f  /* SPEC 8 default; per-car value unresolved */
#define GAMECAM_STOPPED_MPS      2.2f    /* SPEC 8 "effectively stopped" */
#define GAMECAM_CAR_SPHERE_PAD   1.0f   /* car_view_sphere() adds this to the half diagonal */

static int gamecam_blocked(void *ctx, const float eye[3], const float lo[3], const float hi[3]) {
    const GameCamProbe *p = (const GameCamProbe *)ctx;
    if (!p) return 0;
    for (int k = 0; k < p->n; k++) {
        if (!p->present[k]) continue;
        const AiCar *c = &p->ais[k];
        float dx = c->pos[0]-eye[0], dy = c->pos[1]-eye[1], dz = c->pos[2]-eye[2];
        float reach = 5.0f + GAMECAM_OTHER_CAR_MARGIN;
        if (dx*dx + dy*dy + dz*dz > reach*reach) continue;
        if (cam_point_near_box(eye, c->pos, c->head, c->half_length, c->half_width,
                               c->height > 0 ? c->height : 1.5f, GAMECAM_OTHER_CAR_MARGIN)) return 1;
    }
    if (p->scene) {
        float a[3] = { lo[0], lo[1], lo[2]+GAMECAM_PROBE_LIFT }, b[3] = { hi[0], hi[1], hi[2] };
        float seg[3] = { b[0], b[1], b[2] };
        if (world_camera_clip(p->scene, p->bounds, a, seg, GAMECAM_PROBE_RADIUS) < 1.0f) return 1;
    }
    return 0;
}

static void gamecam_load_car(GameCam *g, const char *dataroot, const char *car);
static int notice_filter(void *user, const SDL_Event *event, SDL_Window *window, uint32_t pad_edge) {
    (void)user;
    if (!save_notice_active()) return 0;
    if (pad_edge & (1u << CB_ACT_ENTER_RACE)) {
        SDL_Event accept = {0}; accept.type = SDL_KEYDOWN; accept.key.keysym.sym = SDLK_RETURN;
        save_notice_event(&accept, window);
    } else save_notice_event(event, window);
    return 1;
}

typedef struct { int cursor, relative, has_cursor; } NoticeCursor;
static void notice_draw_frame(NoticeCursor *p, double frame_seconds) {
    save_notice_update((float)fmin(frame_seconds, .1));
    if (save_notice_active()) {
        if (!p->has_cursor) {
            p->cursor = SDL_ShowCursor(SDL_QUERY);
            p->relative = SDL_GetRelativeMouseMode();
            p->has_cursor = 1;
        }
        SDL_SetRelativeMouseMode(SDL_FALSE); SDL_ShowCursor(SDL_ENABLE);
        int nw, nh; rhi_drawable_size(&nw, &nh); save_notice_draw(nw, nh);
    } else if (p->has_cursor) {
        SDL_ShowCursor(p->cursor); SDL_SetRelativeMouseMode(p->relative ? SDL_TRUE : SDL_FALSE);
        p->has_cursor = 0;
    }
}

static void gamecam_save(GameCam *g) {
    if (g->have_path && !cam_settings_save(&g->settings, g->settings_path))
        fprintf(stderr, "camera: could not save %s\n", g->settings_path);
}
static void gamecam_apply_option(GameCam *g) {
    cam_set_requested(&g->cam, cam_view_for_option(g->settings.opt[0]));
}
static void gamecam_init(GameCam *g) {
    memset(g, 0, sizeof *g);
    cam_init(&g->cam);
    g->have_path = cam_settings_path(g->settings_path, sizeof g->settings_path);
    cam_settings_load(&g->settings, g->have_path ? g->settings_path : NULL);
    g->event_key = -1;
    gamecam_apply_option(g);
}
/* Load the active car's camera record; falls back to the built-in default. */
static void gamecam_load_car(GameCam *g, const char *dataroot, const char *car) {
    if (!strcmp(g->car_for, car)) return;
    snprintf(g->car_for, sizeof g->car_for, "%s", car);
    CamCarData d; cam_car_data_default(&d);
    long len = 0; unsigned char *glob = load_global_car_data(dataroot, &len);
    if (!glob || !cam_car_data_load(glob, len, car, &d)) {
        cam_car_data_default(&d);
        fprintf(stderr, "camera: no GLOBALB camera record for %s; using built-in defaults\n", car);
    }
    free(glob);
    cam_set_car(&g->cam, &d);
    g->have_prev = 0;
}
static void gamecam_cycle(GameCam *g, int dir, int drift_allowed) {
    g->settings.opt[0] = cam_option_cycle(g->settings.opt[0], dir, drift_allowed);
    gamecam_apply_option(g);
    gamecam_save(g);
    printf("camera: %s\n", cam_option_label(g->settings.opt[0]));
}
/* Event set-up (SPEC 2.3): runs once when a race event starts or changes. */
static void gamecam_event(GameCam *g, int active, int event_index, int drift) {
    int key = active ? event_index + 1 : 0;
    if (key == g->event_key) return;
    g->event_key = key;
    if (!key) return;
    int opt = cam_option_for_event(g->settings.opt[0], drift);
    if (opt != g->settings.opt[0]) {
        g->settings.opt[0] = opt;
        gamecam_apply_option(g);
        gamecam_save(g);
        printf("camera: %s (event set-up)\n", cam_option_label(opt));
    }
}
/* One camera update from a simulation tick (60 Hz). `ride` may be NULL. */
static void gamecam_tick(GameCam *g, const float carpos[3], const float vel[2], float heading,
                         const PhysRideState *ride, float body_ride, int drift,
                         const GameCamProbe *probe, int reset) {
    if (reset) { g->have_prev = 0; cam_request_snap(&g->cam); }
    g->render_before = g->cam;
    const float dt = 1.0f / PHYS_TICKRATE;
    float up[3] = {0, 0, 1};
    if (ride) phys_ride_body_up(ride, heading, up);
    CamInput in; memset(&in, 0, sizeof in);
    cam_car_axes(heading, up, &in.car);
    for (int i = 0; i < 3; i++) in.car.pos[i] = carpos[i] + in.car.up[i]*body_ride;
    float v[3] = { vel[0]*PHYS_TICKRATE, vel[1]*PHYS_TICKRATE,
                   g->have_prev ? (carpos[2]-g->prev_z)*PHYS_TICKRATE : 0.0f };
    for (int i = 0; i < 3; i++) {
        in.vel[i] = v[i];
        /* Planar acceleration only; vertical gains are zero in every tuning row. */
        in.accel[i] = (i < 2 && g->have_prev) ? (v[i]-g->prev_vel[i])*PHYS_TICKRATE : 0.0f;
        g->prev_vel[i] = v[i];
    }
    g->prev_z = carpos[2]; g->have_prev = 1;
    in.speed = sqrtf(v[0]*v[0] + v[1]*v[1]);
    in.wheels_down = 4;
    if (ride) { in.wheels_down = 0; for (int w = 0; w < 4; w++) in.wheels_down += (ride->contact_mask >> w) & 1u; }
    g->clock += dt; in.clock = g->clock;
    in.drift_event = drift;
    in.blocked = probe ? gamecam_blocked : NULL; in.blocked_ctx = (void *)probe;
    cam_tick(&g->cam, &in, dt);
}

static int prepare_body_kit(BodyKitCandidate *kit,
        const unsigned char *data,long len,const uint32_t *keys,int nkeys,
        const N2CarConfig *config,const unsigned char *texdata,long texlen,
        const N2Scene *active,const uint32_t *cached,int ncached,const char *dataroot) {
    memset(kit,0,sizeof *kit);kit->stock_wheel=-1;
    if(!data || len<=0 || ncached<0 || ncached>128)return 0;
    if(n2_load_car_colored(data,len,&kit->scene,keys,nkeys,config,
                           active && active->count && active->meshes[0].vcol)<=0)goto failed;
    if(!n2_mod_assemble(dataroot,data,len,config,&kit->scene))goto failed;
    if(n2_mod_add_plate(dataroot,data,len,&kit->scene)<0)goto failed;
    int selected=config->body_kit==0;
    for(int p=0;p<N2_PART_COUNT;p++)if(config->parts[p])selected=1;
    for(int i=0;i<kit->scene.count;i++) {
        const N2Mesh*m=&kit->scene.meshes[i];
        if(m->vkind==1 && m->vnum==config->body_kit)selected=1;
    }
    if(!selected || !car_body_metrics(&kit->scene,kit->bb,kit->bloom))goto failed;
    /* A kit replaces families; it must not drop unchanged stock attachments. */
    for(int i=0;i<active->count;i++) {
        const N2Mesh*m=&active->meshes[i];
        if(!m->famkey || ((m->vkind==1 || m->vkind==2) && m->vnum!=0))continue;
        if(config->parts[N2_PART_WIDE] && m->car_source) {   /* these are in the wide body */
            char name[64];n2_car_mesh_name(data,m->car_source,m->car_source+n2_u32(data+m->car_source-4),name);
            if(n2_wide_covers(name))continue;
        }
        int found=0;
        for(int j=0;j<kit->scene.count;j++) {
            const N2Mesh *candidate=kit->scene.meshes+j;
            if(candidate->famkey==m->famkey || (m->car_part &&
               config->parts[m->car_part-1] && candidate->car_part==m->car_part))found=1;
        }
        if(!found)goto failed;
    }
    kit->stock_wheel=n2_car_prepare_wheels(&kit->scene);
    kit->gpu=upload_scene(&kit->scene);
    if(!kit->gpu)goto failed;
    for(int i=0;i<kit->scene.count;i++) {
        if(!kit->gpu[i].vbo.id || !kit->gpu[i].nbo.id || !kit->gpu[i].ibo.id)goto failed;
        uint32_t tk=kit->scene.meshes[i].texkey;int seen=!tk;
        for(int j=0;j<ncached;j++)if(cached[j]==tk)seen=1;
        for(int j=0;j<kit->ntextures;j++)if(kit->keys[j]==tk)seen=1;
        if(seen)continue;
        N2Tex t={0};int loaded=texdata && n2_load_car_tex_by_key(texdata,texlen,tk,&t);
        if(!loaded) {   /* the plate, and the carbon fibre of wide bodies */
            long bytes=0;unsigned char *global=load_global_car_data(dataroot,&bytes);
            if(global) {
                N2Tpk tpk=n2_tpk_open(global,bytes);
                loaded=n2_tpk_decode(global,bytes,tpk,tk,&t);
                free(tpk.blk);free(global);
            }
        }
        if(!loaded) {
            free(t.rgb);free(t.alpha);free(t.dxt);
            /* Keep existing untextured stock parts' established fallback. */
            for(int j=0;j<active->count;j++)if(active->meshes[j].texkey==tk)seen=1;
            if(seen)continue;
            goto failed;
        }
        if(!t.rgb || t.w<=0 || t.h<=0 || ncached+kit->ntextures>=128) {
            free(t.rgb);free(t.alpha);free(t.dxt);goto failed;
        }
        int j=kit->ntextures++;
        kit->keys[j]=tk;kit->textures[j]=upload_tpk_keyed(tk,NULL,&t);
        kit->alpha[j]=t.alpha!=NULL && t.dxtfmt!=1;
        kit->mode[j]=(char)n2_tex_mode(&t);
        render_texture_clamp(kit->textures[j]);
        free(t.rgb);free(t.alpha);free(t.dxt);
        if(!kit->textures[j].id)goto failed;
    }
    return 1;
failed:
    body_kit_release(kit);
    return 0;
}

/* ---- --carinfo <CAR>: GL-free vehicle geometry + texture inspection ---- */
static const char *car_cat_name(int c) {
    switch (c) {
        case N2_CAR_BODY: return "BODY";  case N2_CAR_GLASS: return "GLASS";
        case N2_CAR_LIGHT: return "LIGHT"; case N2_CAR_TIRE: return "TIRE";
        case N2_CAR_MISC: return "MISC";  case N2_CAR_BRAKELIGHT: return "BRAKELIGHT";
        case N2_CAR_MECH: return "MECH";  case N2_CAR_INTERIOR: return "INTERIOR";
    default: return "OTHER";
    }
}
static void car_info_walk(const unsigned char *d, long beg, long end,
                          long *nobj, long *cat) {
    long o = beg;
    while (o + 8 <= end) {
        uint32_t m = n2_u32(d + o), s = n2_u32(d + o + 4); long ds = o + 8;
        if (m == 0x80134010u) {
            char nm[48]; n2_mesh_name(d, ds, ds + s, nm, sizeof nm);
            int c = n2_car_category(d, ds, ds + s);
            N2Leaf vtx[64], idx[64]; int nv = 0, ni = 0;
            n2_find_leaves(d, ds, ds + s, 0x00134B01u, vtx, &nv, 64);
            n2_find_leaves(d, ds, ds + s, 0x00134B03u, idx, &ni, 64);
            long verts = 0, tris = 0;
            for (int k = 0; k < nv; k++) {
                int pad = n2_skip_filler(d + vtx[k].off, (int)vtx[k].size);
                int b = (int)vtx[k].size - pad; if (b > 0 && b % 36 == 0) verts += b / 36;
            }
            for (int k = 0; k < ni; k++) {
                const unsigned char *ib = d + idx[k].off; int ip = 0, ib2 = (int)idx[k].size;
                while (ip + 2 <= ib2 && ib[ip] == 0x11 && ib[ip+1] == 0x11) ip += 2;
                tris += (ib2 - ip) / 2 / 3;
            }
            float M[16]; int hasM = n2_obj_matrix(d, ds, ds + s, M);
            /* M111: the material metadata a soft-top rule would have to key on --
               every 0x134012 slot in stored order, and the full 0x134011 name run. */
            uint32_t sl[16]; int nsl = n2_mesh_texslots(d, ds, ds + s, sl, 16);
            char slb[160]; int sp2 = 0; slb[0] = 0;
            for (int k = 0; k < nsl && sp2 < 140; k++)
                sp2 += snprintf(slb + sp2, sizeof slb - sp2, "%08x ", sl[k]);
            printf("  %-34s %-10s verts=%-5ld tris=%-5ld  mat=%d t=(%+.3f %+.3f %+.3f)"
                   "  slots=%d [%s]\n",
                   nm[0] ? nm : "(noname)", car_cat_name(c), verts, tris,
                   hasM, M[12], M[13], M[14], nsl, slb);
            /* Running-gear parts (wheel + brake disc) carry the axle position IF
               they are modelled in place. Print their vertex bbox centre to show
               they are NOT: every one sits at the model origin, so GEOMETRY.BIN
               holds no per-axle wheelbase/track -- see the N2CarProfile audit. */
            if ((strstr(nm, "BRAKE") && !strstr(nm, "LIGHT")) || strstr(nm, "WHEEL")) {
                float b0[3] = {1e30f,1e30f,1e30f}, b1[3] = {-1e30f,-1e30f,-1e30f};
                for (int k = 0; k < nv; k++) {
                    int pad = n2_skip_filler(d + vtx[k].off, (int)vtx[k].size);
                    int nvv = ((int)vtx[k].size - pad) / 36;
                    for (int q = 0; q < nvv; q++) {
                        const unsigned char *vp = d + vtx[k].off + pad + q*36;
                        for (int a = 0; a < 3; a++) { float f; memcpy(&f, vp + a*4, 4);
                            if (f < b0[a]) b0[a] = f; if (f > b1[a]) b1[a] = f; } } }
                printf("      bbox centre (%+.3f %+.3f %+.3f)  <- at origin: no axle offset stored\n",
                       0.5f*(b0[0]+b1[0]), 0.5f*(b0[1]+b1[1]), 0.5f*(b0[2]+b1[2]));
            }
            /* N2_MATDUMP=<name substring>: per-submesh material hash + vertex
               bbox for the matching objects. This is the reproduction for the
               placement evidence behind N2_MAT_INTERIOR (see nfsu2.h) -- off
               unless the variable is set, since a whole car is ~2000 records. */
            if (getenv("N2_MATDUMP") && strstr(nm, getenv("N2_MATDUMP"))) {
                uint32_t ms[32]; int nms = n2_mesh_matslots(d, ds, ds+s, ms, 32);
                N2Sub sb[32]; int nsb = n2_mesh_submeshes(d, ds, ds+s, sb, 32);
                printf("      matslots %d:", nms);
                for (int k=0;k<nms;k++) printf(" [%d]%08x", k, ms[k]);
                printf("\n");
                /* per-submesh vertex bbox: what the material actually covers */
                if (nv == 1 && ni == 1 && nsb > 0) {
                    int vpad = n2_skip_filler(d + vtx[0].off, (int)vtx[0].size);
                    const unsigned char *vb = d + vtx[0].off + vpad;
                    const unsigned char *ib = d + idx[0].off; int ip = 0;
                    while (ip + 2 <= (int)idx[0].size && ib[ip]==0x11 && ib[ip+1]==0x11) ip += 2;
                    for (int k = 0; k < nsb; k++) {
                        float b0[3]={1e30f,1e30f,1e30f}, b1[3]={-1e30f,-1e30f,-1e30f};
                        for (uint32_t q = 0; q < sb[k].count; q++) {
                            uint32_t ii = sb[k].start + q;
                            if (ip + (long)(ii+1)*2 > (long)idx[0].size) break;
                            unsigned vi = ib[ip+ii*2] | (ib[ip+ii*2+1]<<8);
                            for (int a=0;a<3;a++){ float f; memcpy(&f, vb+(size_t)vi*36+a*4, 4);
                                if(f<b0[a])b0[a]=f; if(f>b1[a])b1[a]=f; } }
                        printf("      sub%-2d matid %u -> %08x  %5u idx  "
                               "x[%+.2f %+.2f] y[%+.2f %+.2f] z[%+.2f %+.2f]\n",
                               k, sb[k].matid,
                               sb[k].matid < (uint32_t)nms ? ms[sb[k].matid] : 0u,
                               sb[k].count, b0[0],b1[0], b0[1],b1[1], b0[2],b1[2]);
                    }
                }
            }
            (*nobj)++; if (c >= 0 && c < 24) cat[c]++;
        } else if (m != 0 && (m >> 28) == 8) {
            car_info_walk(d, ds, ds + s, nobj, cat);
        }
        o = ds + s;
    }
}
static int dump_car_info(const char *dataroot, const char *car) {
    char gp[1024], tp[1024];
    snprintf(gp, sizeof gp, "%s/CARS/%s/GEOMETRY.BIN", dataroot, car);
    snprintf(tp, sizeof tp, "%s/CARS/%s/TEXTURES.BIN", dataroot, car);
    long gn = 0; unsigned char *g = n2_read_file(gp, &gn);
    if (!g) { fprintf(stderr, "--carinfo: cannot read %s\n", gp); return 1; }
    long cat[24] = {0}, nobj = 0;
    printf("=== %s (%ld KB) : vehicle parts ===\n", gp, gn >> 10);
    car_info_walk(g, 0, gn, &nobj, cat);
    printf("  %ld part objects.  by category:", nobj);
    for (int i = 10; i <= 17; i++) if (cat[i]) printf(" %s=%ld", car_cat_name(i), cat[i]);
    printf("\n\n");
    {   uint32_t loadkeys[512]; int nloadkeys = 0;
        long tn0 = 0; unsigned char *td0 = n2_read_file(tp, &tn0);
        if (td0) nloadkeys = n2_car_tex_keys(td0, tn0, loadkeys, 512);
        N2Scene loaded; N2CarConfig stock = {0};
        int nloaded = n2_load_car(g, gn, &loaded, loadkeys, nloadkeys, &stock);
        long loaded_cat[24] = {0};
        for (int i = 0; i < nloaded; i++) if (loaded.meshes[i].cat >= 0 && loaded.meshes[i].cat < 24)
            loaded_cat[loaded.meshes[i].cat]++;
        int variants[32]; int nv = n2_car_variant_numbers(g, gn, 1, variants, 32);
        printf("  production KIT00 load: %d meshes", nloaded);
        for (int i = N2_CAR_BODY; i <= N2_CAR_INTERIOR; i++)
            if (loaded_cat[i]) printf(" %s=%ld", car_cat_name(i), loaded_cat[i]);
        printf("; optional kits:");
        for (int i = 0; i < nv; i++) printf(" KIT%02d", variants[i]);
        puts("");
        n2_free_scene(&loaded); free(td0);
    }
    long tn = 0; unsigned char *t = n2_read_file(tp, &tn);
    if (!t) { fprintf(stderr, "--carinfo: cannot read %s\n", tp); free(g); return 0; }
    uint32_t keys[512]; int nk = n2_car_tex_keys(t, tn, keys, 512);
    printf("=== %s (%ld KB) : %d car textures ===\n", tp, tn >> 10, nk);
    for (int i = 0; i < nk; i++) {
        N2Tex tex;
        if (n2_load_car_tex_by_key(t, tn, keys[i], &tex)) {
            printf("  key=0x%08X  %4dx%-4d  %s%s\n", keys[i], tex.w, tex.h,
                   tex.dxtfmt==1?"DXT1":tex.dxtfmt==3?"DXT3":tex.dxtfmt==5?"DXT5":"decoded RGB",
                   tex.alpha?" (alpha)":"");
            free(tex.rgb); free(tex.alpha); free(tex.dxt);
        } else printf("  key=0x%08X  (decode failed)\n", keys[i]);
    }
    free(g); free(t);
    return 0;
}


/* ---- static-capture spawn safety (Milestone 80) ---------------------------
 * Used ONLY by --shot-static / --static-spawn-audit. The interactive, menu and
 * race spawn paths are left exactly as they were: this runs after them and
 * overwrites `spawn` only when a static capture asked for it.
 *
 * Coverage is triangle-exact (barycentric, same test as n2_ground_z_ref). The
 * per-mesh XY bounds are used as a broad-phase reject only -- never as the
 * coverage test -- so an overhanging roof whose AABB spans the road cannot
 * fake a hit or a miss. */
#define SS_CLEAR_M   8.0f    /* required open height above the spawn */
#define SS_LIP_M     0.5f    /* ignore surfaces within this of the road itself */

/* ROAD triangle covering (x,y) whose surface is nearest `refz` -- the deck the
 * candidate actually sits on. Taking the highest instead would measure headroom
 * from an overpass the spawn is not on, which is exactly how the old ALL spawn
 * looked "open" while standing under a terrain deck. 0 if no road covers (x,y). */
static int ss_road_z(const N2Scene *s, const float (*mbb)[4], float x, float y,
                     float refz, float *outz) {
    int found = 0; float best = 0, bestd = 1e30f;
    for (int m = 0; m < s->count; m++) {
        if (s->meshes[m].cat != N2_ROAD) continue;
        if (x < mbb[m][0] || x > mbb[m][2] || y < mbb[m][1] || y > mbb[m][3]) continue;
        const N2Mesh *me = &s->meshes[m];
        for (int t = 0; t + 2 < me->nidx; t += 3) {
            const float *a = me->verts + me->idx[t]*5;
            const float *b = me->verts + me->idx[t+1]*5;
            const float *c = me->verts + me->idx[t+2]*5;
            float d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1]);
            if (d > -1e-9f && d < 1e-9f) continue;
            float u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1])) / d;
            float v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1])) / d;
            float w = 1.0f - u - v;
            if (u < 0.0f || v < 0.0f || w < 0.0f) continue;
            float z = u*a[2] + v*b[2] + w*c[2];
            float dz = z - refz; if (dz < 0) dz = -dz;
            if (!found || dz < bestd) { bestd = dz; best = z; found = 1; }
        }
    }
    if (found) *outz = best;
    return found;
}

/* Local direction of the selected support triangle. This is the same
   longest-XY-edge rule used by the production instance-world spawn picker;
   unlike a heading aimed at a distant seed, it keeps the car aligned with the
   road patch it actually stands on. */
static float ss_surface_heading(const N2Scene *s, const WGroundHit *hit) {
    if (!s || !hit || hit->mesh < 0 || hit->mesh >= s->count) return 0.0f;
    const N2Mesh *m = &s->meshes[hit->mesh];
    int q = hit->tri * 3;
    if (q < 0 || q + 2 >= m->nidx) return 0.0f;
    const float *a=m->verts+m->idx[q]*5;
    const float *b=m->verts+m->idx[q+1]*5;
    const float *c=m->verts+m->idx[q+2]*5;
    float dx=b[0]-a[0], dy=b[1]-a[1], best=dx*dx+dy*dy;
    float ex=c[0]-a[0], ey=c[1]-a[1], e2=ex*ex+ey*ey;
    float fx=c[0]-b[0], fy=c[1]-b[1], f2=fx*fx+fy*fy;
    if (e2 > best && e2 >= f2) { dx=ex; dy=ey; }
    else if (f2 > best && f2 > e2) { dx=fx; dy=fy; }
    return atan2f(dy,dx);
}

/* Lowest ROAD/TERRAIN triangle strictly above `z`; 1e30f when the sky is open. */
static float ss_ceiling_above(const N2Scene *s, const float (*mbb)[4],
                              float x, float y, float z) {
    float best = 1e30f;
    for (int m = 0; m < s->count; m++) {
        int cat = s->meshes[m].cat;
        if (cat != N2_ROAD && cat != N2_TERRAIN) continue;
        if (x < mbb[m][0] || x > mbb[m][2] || y < mbb[m][1] || y > mbb[m][3]) continue;
        const N2Mesh *me = &s->meshes[m];
        for (int t = 0; t + 2 < me->nidx; t += 3) {
            const float *a = me->verts + me->idx[t]*5;
            const float *b = me->verts + me->idx[t+1]*5;
            const float *c = me->verts + me->idx[t+2]*5;
            float d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1]);
            if (d > -1e-9f && d < 1e-9f) continue;
            float u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1])) / d;
            float v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1])) / d;
            float w = 1.0f - u - v;
            if (u < 0.0f || v < 0.0f || w < 0.0f) continue;
            float sz = u*a[2] + v*b[2] + w*c[2];
            if (sz > z + SS_LIP_M && sz < best) best = sz;
        }
    }
    return best;
}

/* Footprint patch test (Milestone 82). A candidate is only a real parking spot
 * if the car's whole footprint stands on road, not just the single vertex: the
 * M81 evidence showed a boundary vertex passing every earlier test while the
 * road ended 30 mm away and the neighbouring ground sat 29 m higher. Probes the
 * centre plus the four body corners, oriented by the heading the static camera
 * will actually use, and requires each to land on a road triangle within a
 * conservative Z band of the candidate. Coverage is the same exact barycentric
 * test as everywhere else; mesh XY bounds stay broad-phase only.
 * Fills probe[5] = {x, y, hit, z} for the audit. */
#define SS_PATCH_DZ 0.75f     /* allowed road-Z spread across the footprint */
static int ss_patch(const N2Scene *s, const float (*mbb)[4], float x, float y,
                    float cz, float head, float hl, float hw, float probe[5][4]) {
    float fx = cosf(head), fy = sinf(head);
    float rx = fy,         ry = -fx;          /* same right vector the car uses */
    const float sl[5][2] = { {0,0}, {+1,+1}, {+1,-1}, {-1,+1}, {-1,-1} };
    int ok = 1;
    for (int i = 0; i < 5; i++) {
        float px = x + fx*hl*sl[i][0] + rx*hw*sl[i][1];
        float py = y + fy*hl*sl[i][0] + ry*hw*sl[i][1];
        float pz = 0;
        int hit = ss_road_z(s, mbb, px, py, cz, &pz);
        float dz = hit ? pz - cz : 0.0f;
        probe[i][0] = px; probe[i][1] = py;
        probe[i][2] = hit ? 1.0f : 0.0f; probe[i][3] = dz;
        if (!hit || dz > SS_PATCH_DZ || dz < -SS_PATCH_DZ) ok = 0;
    }
    return ok;
}

/* Every ROAD/TERRAIN triangle covering (x,y), lowest Z first (Milestone 81).
 * Same barycentric coverage test the ground query uses; mesh XY bounds are a
 * broad-phase reject only. Returns the number of covering triangles. */
typedef struct { float z, n[3]; int cat, mesh, tri; } SSHit;
static int ss_stack(const N2Scene *s, const float (*mbb)[4], float x, float y,
                    SSHit *out, int cap) {
    int n = 0;
    for (int m = 0; m < s->count; m++) {
        int cat = s->meshes[m].cat;
        if (cat != N2_ROAD && cat != N2_TERRAIN) continue;
        if (x < mbb[m][0] || x > mbb[m][2] || y < mbb[m][1] || y > mbb[m][3]) continue;
        const N2Mesh *me = &s->meshes[m];
        for (int t = 0; t + 2 < me->nidx && n < cap; t += 3) {
            const float *a = me->verts + me->idx[t]*5;
            const float *b = me->verts + me->idx[t+1]*5;
            const float *c = me->verts + me->idx[t+2]*5;
            float d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1]);
            if (d > -1e-9f && d < 1e-9f) continue;
            float u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1])) / d;
            float v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1])) / d;
            float w = 1.0f - u - v;
            if (u < 0.0f || v < 0.0f || w < 0.0f) continue;
            float e1[3], e2[3], nr[3];
            for (int j = 0; j < 3; j++) { e1[j] = b[j]-a[j]; e2[j] = c[j]-a[j]; }
            nr[0]=e1[1]*e2[2]-e1[2]*e2[1]; nr[1]=e1[2]*e2[0]-e1[0]*e2[2];
            nr[2]=e1[0]*e2[1]-e1[1]*e2[0];
            float L = sqrtf(nr[0]*nr[0]+nr[1]*nr[1]+nr[2]*nr[2]); if (L < 1e-9f) L = 1;
            out[n].z = u*a[2] + v*b[2] + w*c[2];
            out[n].n[0]=nr[0]/L; out[n].n[1]=nr[1]/L; out[n].n[2]=nr[2]/L;
            out[n].cat = cat; out[n].mesh = m; out[n].tri = t/3;
            n++;
        }
    }
    for (int a = 1; a < n; a++) {          /* insertion sort by Z, few hits */
        SSHit k = out[a]; int b = a-1;
        while (b >= 0 && out[b].z > k.z) { out[b+1] = out[b]; b--; }
        out[b+1] = k;
    }
    return n;
}

/* ---- --race-audit collision attribution (Milestone 94) --------------------
 * Production contacts, keyed by resident generation and source mesh/triangle.
 * Copy source labels before their resident is freed. Observation only;
 * nothing here writes carpos or vel. */
typedef struct {
    int kind;                 /* 0 = building AABB, 1 = road/terrain rail face */
    int mesh, tri;
    unsigned long generation;
    char name[32]; int cat, scen; /* copied before the resident can be freed */
    float bb[6];              /* AABB x0 y0 x1 y1 z0 z1 (buildings) */
    float nz, zlo, zhi, edged;/* rails */
    float cx, cy, cz;         /* car XY/Z at the FIRST hit of this group */
    int   wp; float segd;     /* nearest route waypoint + distance to the line */
    long  first; int count;
} M94Grp;
#define M94_MAXGRP 4096
static M94Grp m94g[M94_MAXGRP]; static int m94n = 0;
static unsigned long m94_generation = 1;
typedef struct { int grp; long f; } M94Ev;
#define M94_MAXEV 256
static M94Ev m94ev[M94_MAXEV]; static int m94nev = 0;
static float m94_prex, m94_prey, m94_prez;   /* car pose before this frame's pushes */
/* Developer overlay master switch (M122). Off at launch in EVERY build, so the
 * game opens on a clean world/car view; `1` shows the ImGui panels (debug builds)
 * and the provisional pixel-font viewport HUD (both builds) together. Nothing is
 * deleted -- while it is off the ImGui frame is not built at all, so ImGui takes
 * no mouse or keyboard and gameplay input is untouched. */
static int g_devui = 0;
static void traffic_heat_contact(const float before[3],const float after[3],int kind) {
    heatmap_contact(&g_dbg.heatmap,before,after,kind);
}
/* M130: the player's authoritative vertical pose. carpos[0..1] stay owned by
   the XY arcade model; carpos[2], the chassis tilt and every wheel's own height
   now come from here. There is exactly one body-pose filter, not two. */
static PhysRideState  g_ride;
static PhysRideSupport g_sup;
static int   g_ride_ready = 0;
static float g_ride_maxdz = 0.0f;   /* largest single-frame body dZ, audit only */
static long  g_ride_air = 0, g_ride_rejhigh = 0, g_ride_rejlow = 0, g_ride_nocover = 0;
static float g_ride_maxlift = 0.0f;   /* largest penetration correction, audit  */
static float g_ride_maxdelta = 0.0f;  /* largest ACCEPTED contact delta, audit  */
static float g_ride_maxover = 0.0f;   /* worst overshoot of the contact window   */
static unsigned g_pose_t0 = 0; static long g_pose_f0 = 0;   /* pose-shot timing */
static float ra_maxwallcorr = 0.0f;   /* largest single wall correction, audit    */
static float g_ride_maximpact = 0.0f;

/* Fill the four wheel footprints for the current pose and ask the world for
   REACHABLE support under each. Returns the number of supported wheels. */
/* Exact squared distance from a point to a triangle in 3D (Ericson, Real-Time
   Collision Detection). M132-R2 needs this because nearest-VERTEX distance
   cannot see a giant backdrop triangle whose corners are kilometres away while
   its interior sweeps through the foreground -- which is precisely the shape a
   panorama sheet has. */
static float pt_tri_d2(const float p[3], const float a[3],
                       const float b[3], const float c[3]) {
    float ab[3], ac[3], ap[3];
    for (int i = 0; i < 3; i++) { ab[i]=b[i]-a[i]; ac[i]=c[i]-a[i]; ap[i]=p[i]-a[i]; }
    float d1 = ab[0]*ap[0]+ab[1]*ap[1]+ab[2]*ap[2];
    float d2 = ac[0]*ap[0]+ac[1]*ap[1]+ac[2]*ap[2];
    float q[3];
    if (d1 <= 0 && d2 <= 0) { for (int i=0;i<3;i++) q[i]=a[i]; goto done; }
    { float bp[3]; for (int i=0;i<3;i++) bp[i]=p[i]-b[i];
      float d3 = ab[0]*bp[0]+ab[1]*bp[1]+ab[2]*bp[2];
      float d4 = ac[0]*bp[0]+ac[1]*bp[1]+ac[2]*bp[2];
      if (d3 >= 0 && d4 <= d3) { for (int i=0;i<3;i++) q[i]=b[i]; goto done; }
      float vc = d1*d4 - d3*d2;
      if (vc <= 0 && d1 >= 0 && d3 <= 0) {
          float v = d1/(d1-d3); for (int i=0;i<3;i++) q[i]=a[i]+v*ab[i]; goto done; }
      float cp[3]; for (int i=0;i<3;i++) cp[i]=p[i]-c[i];
      float d5 = ab[0]*cp[0]+ab[1]*cp[1]+ab[2]*cp[2];
      float d6 = ac[0]*cp[0]+ac[1]*cp[1]+ac[2]*cp[2];
      if (d6 >= 0 && d5 <= d6) { for (int i=0;i<3;i++) q[i]=c[i]; goto done; }
      float vb = d5*d2 - d1*d6;
      if (vb <= 0 && d2 >= 0 && d6 <= 0) {
          float w = d2/(d2-d6); for (int i=0;i<3;i++) q[i]=a[i]+w*ac[i]; goto done; }
      float va = d3*d6 - d5*d4;
      if (va <= 0 && (d4-d3) >= 0 && (d5-d6) >= 0) {
          float w = (d4-d3)/((d4-d3)+(d5-d6));
          for (int i=0;i<3;i++) q[i]=b[i]+w*(c[i]-b[i]); goto done; }
      float den = 1.0f/(va+vb+vc), v = vb*den, w = vc*den;
      for (int i=0;i<3;i++) q[i]=a[i]+ab[i]*v+ac[i]*w; }
done:
    { float dx=p[0]-q[0], dy=p[1]-q[1], dz=p[2]-q[2]; return dx*dx+dy*dy+dz*dz; }
}

static void collision_debug_draw(const RProg *r,RhiBuffer *vbo,const N2Scene *scene,
        const float (*bounds)[4],const int *sources,int nobst,const float centre[3],
        const float player[3],const float mvp[16]) {
    memset(g_dbg.wall_faces,0,sizeof g_dbg.wall_faces);g_dbg.wall_truncated=0;
    if(!g_dbg.wall_show || !scene || !bounds)return;
    static float faces[3][WALL_DEBUG_MAX_FACES*9];
    float range=fmaxf(25,fminf(200,g_dbg.wall_range));int o=0;
    for(int i=0;i<scene->count;i++) {
        /* The obstacle collection is in source mesh order. */
        while(sources && o<nobst && sources[o]<i)o++;
        const N2Mesh *m=scene->meshes+i;
        int ground=m->cat==N2_ROAD || m->cat==N2_TERRAIN;
        if(!ground && (!sources || o>=nobst || sources[o]!=i))continue;
        const float *bb=bounds[i];
        float dx=fmaxf(0,fmaxf(bb[0]-centre[0],centre[0]-bb[2]));
        float dy=fmaxf(0,fmaxf(bb[1]-centre[1],centre[1]-bb[3]));
        if(dx*dx+dy*dy>range*range)continue;
        int kind=m->wall_verts?2:ground?1:0;
        int nidx=m->wall_verts?m->wall_nidx:m->nidx;
        for(int t=0;t<nidx/3;t++) {
            float v[9];
            if(!phys_wall_debug_face(m,t,ground?WALL_MIN_FACE_SPAN:0,v))continue;
            float lo[3],hi[3];
            for(int a=0;a<3;a++) {
                lo[a]=fminf(v[a],fminf(v[a+3],v[a+6]));
                hi[a]=fmaxf(v[a],fmaxf(v[a+3],v[a+6]));
            }
            dx=fmaxf(0,fmaxf(lo[0]-centre[0],centre[0]-hi[0]));
            dy=fmaxf(0,fmaxf(lo[1]-centre[1],centre[1]-hi[1]));
            if(dx*dx+dy*dy>range*range ||
               (g_dbg.wall_height && (hi[2]<player[2]-4 || lo[2]>player[2]+4)))continue;
            if(g_dbg.wall_faces[kind]==WALL_DEBUG_MAX_FACES){g_dbg.wall_truncated=1;continue;}
            memcpy(faces[kind]+9*g_dbg.wall_faces[kind]++,v,sizeof v);
        }
    }
    static const float colors[3][3]={{.1f,.85f,1},{1,.55f,.08f},{1,.15f,.75f}};
    for(int k=0;k<3;k++)g_dbg.drawn+=render_collision_walls(r,vbo,faces[k],
        g_dbg.wall_faces[k],colors[k],mvp,g_dbg.wall_through);
}

static int ride_gather(const N2Scene *sc, const float pos[3], float heading,
                       const float vel[2], float old_heading,
                       const VehicleWheelConfig *wc, PhysRideSupport *sup,
                       WGroundHit hit[4], WGroundHit cand[4], int verdict[4]) {
    float ax[4] = { wc->front_axle, wc->front_axle, wc->rear_axle, wc->rear_axle };
    float ay[4] = { wc->front_track*0.5f, -wc->front_track*0.5f,
                    wc->rear_track *0.5f, -wc->rear_track *0.5f };
    /* droop plus this frame's fall: the swept segment, so a fast landing cannot
       tunnel through a floor between two samples. Never a recovery reach. */
    float down = g_ride_ready ? phys_ride_reach_down(&g_ride, 1.0f/60.0f)
                              : PHYS_RIDE_REACH_DOWN;
    memcpy(sup->ax,ax,sizeof ax);memcpy(sup->ay,ay,sizeof ay);
    int n=world_ride_gather(sc,pos,heading,vel,old_heading,
                            g_ride_ready?&g_ride:NULL,sup,hit,cand,verdict);
    for (int k = 0; k < 4; k++) {
        /* reference = where this wheel's contact sits under the CURRENT body
           pose, so reach is measured from the wheel, not from the car centre */
        float wz = g_ride_ready ? phys_ride_wheel_z(&g_ride, sup, k) : pos[2];
        if (sup->valid[k]) {
            /* Initial placement is seeded from the surface plane, not a live
               wheel pose; only live samples measure suspension reach. */
            if (!g_ride_ready) continue;
            /* how far outside its OWN window this contact was accepted: must
               never be positive, or the selector let in something unreachable */
            float dz = hit[k].z - wz;
            float over = dz > 0 ? dz - PHYS_RIDE_REACH_UP : -dz - down;
            if (over > g_ride_maxover) g_ride_maxover = over;
            float d = dz < 0 ? -dz : dz;
            if (d > g_ride_maxdelta) g_ride_maxdelta = d;
        }
        else if (verdict[k] == WWS_ABOVE) g_ride_rejhigh++;
        else if (verdict[k] == WWS_BELOW) g_ride_rejlow++;
        else g_ride_nocover++;
    }
    return n;
}
static PhysVehicle g_vehicle = { 1, 1, 1, 1, 1, 1 };   /* M121: this car */
static N2PhysicsAttr g_vehicle_source;
static int g_vehicle_source_valid;

/* Diagnostic only: physical source dimensions are not visual mesh bounds.
   Traffic records may share generic values; do not infer model-specific tuning. */
static int print_car_source(const unsigned char *global,long len,const char *name) {
    N2CarShapeAttr a;N2WheelAttr axles;
    if(!n2_global_car_shape(global,len,name,&a)) {
        printf("    source %-14s dimensions/inertia unavailable or invalid\n",name);
        return 0;
    }
    printf("    source %-14s chunk=0x00034600 record=0x%lx mass=%.4f t "
           "body=%.4f/%.4f/%.4f m inertia=%.5f/%.5f/%.5f t*m^2 axles=%s\n",
           name,a.record_offset,a.mass_tonnes,a.body[0],a.body[1],a.body[2],
           a.inertia[0],a.inertia[1],a.inertia[2],
           n2_global_wheel_attr(global,len,name,&axles)?"source":"geometry-fallback");
    for(int k=0;k<4;k++)printf("      wheel[%d] x=%.4f y=%.4f radius=%.4f width=%.4f m\n",
        k,a.wheel[k].x,a.wheel[k].y,a.wheel[k].radius,a.wheel[k].width);
    return 1;
}

static float source_peak_kw(const N2PhysicsAttr *a,int level) {
    float peak=0;level=level<0?0:level>3?3:level;
    for(int i=0;i<9;i++) {
        float rpm=a->idle_rpm+(a->limiter_rpm-a->idle_rpm)*(float)i/8.0f;
        float torque=a->torque[i]+(level?a->torque_gain[level][i]:0);
        float kw=torque*rpm*6.2831853f/60.0f;
        if(kw>peak)peak=kw;
    }
    return peak;
}

static void publish_performance_source(const N2PhysicsAttr *a,const unsigned char *data,long len,const char *name) {
    DrvCar stock;BrkCar brakes;CtCar contacts;N2CarShapeAttr shape;
    g_dbg.perf_stock_available=stage1_car_read(data,len,name,&stock) &&
        stage3_car_read(data,len,name,&brakes) && stage5_car_read(data,len,name,&contacts) &&
        n2_global_car_shape(data,len,name,&shape);
    if(g_dbg.perf_stock_available){
        g_dbg.perf_mass=stock.mass;
        for(int i=0;i<4;i++){g_dbg.perf_radius[i]=stock.wheel_radius[i];g_dbg.perf_width[i]=shape.wheel[i].width;}
        for(int a=0;a<2;a++){g_dbg.perf_grip[a]=stock.mu_peak[a];g_dbg.perf_spring[a]=contacts.axle[a].stiffness;
            g_dbg.perf_travel[a]=contacts.axle[a].upper-contacts.axle[a].lower;}
        g_dbg.perf_brakes[0]=brakes.service;g_dbg.perf_brakes[1]=brakes.handbrake;g_dbg.perf_brakes[2]=brakes.rear_share;
    }
    g_dbg.perf_source_available=a!=NULL;
    if(!a)return;
    for(int level=0;level<4;level++) {
        g_dbg.perf_peak_kw[level]=source_peak_kw(a,level);
        g_dbg.perf_final_drive[level]=a->gearbox[level].final_drive;
        g_dbg.perf_gears[level]=a->gearbox[level].gear_count;
    }
}
static int   g_m107 = 0;          /* M107: three-heading menu capture, audit only */
static float g_m107_h[3];

static void m94_nearest_wp(const N2Path *ap, float x, float y, int *wp, float *segd) {
    *wp = -1; *segd = 0;
    float bd = 1e30f;
    for (int i = 0; i < ap->n; i++) {
        float dx = ap->xy[i*2]-x, dy = ap->xy[i*2+1]-y, d2 = dx*dx+dy*dy;
        if (d2 < bd) { bd = d2; *wp = i; }
    }
    if (*wp >= 0) *segd = sqrtf(bd);
}
static void m94_add(M94Grp *k, long f) {
    k->generation=m94_generation;
    for (int i = 0; i < m94n; i++)
        if (m94g[i].generation == k->generation && m94g[i].kind == k->kind &&
            m94g[i].mesh == k->mesh && m94g[i].tri == k->tri) {
            m94g[i].count++;
            if (m94nev < M94_MAXEV) { m94ev[m94nev].grp = i; m94ev[m94nev].f = f; m94nev++; }
            return;
        }
    if (m94n >= M94_MAXGRP) return;
    k->count = 1; k->first = f; m94g[m94n] = *k;
    if (m94nev < M94_MAXEV) { m94ev[m94nev].grp = m94n; m94ev[m94nev].f = f; m94nev++; }
    m94n++;
}
static void m94_wall(int o, int mesh, const N2Scene *s, const float *car,
                     const N2Path *ap, long f) {
    (void)o;
    M94Grp k; memset(&k, 0, sizeof k);
    k.kind = 0; k.mesh = mesh; k.tri = -1;
    const N2Mesh *m = &s->meshes[mesh];
    memcpy(k.name,m->sname,sizeof k.name);k.cat=m->cat;k.scen=m->scen;
    k.bb[0]=k.bb[1]=k.bb[4]=1e30f; k.bb[2]=k.bb[3]=k.bb[5]=-1e30f;
    for (int v = 0; v < m->nverts; v++) { float *p = m->verts + v*5;
        if(p[0]<k.bb[0])k.bb[0]=p[0]; if(p[0]>k.bb[2])k.bb[2]=p[0];
        if(p[1]<k.bb[1])k.bb[1]=p[1]; if(p[1]>k.bb[3])k.bb[3]=p[1];
        if(p[2]<k.bb[4])k.bb[4]=p[2]; if(p[2]>k.bb[5])k.bb[5]=p[2]; }
    k.cx=car[0]; k.cy=car[1]; k.cz=car[2];
    m94_nearest_wp(ap, car[0], car[1], &k.wp, &k.segd);
    m94_add(&k, f);
}
static void m94_rail(const WRailHit *rh, const N2Scene *s, float px, float py, float pz,
                     const N2Path *ap, long f) {
    M94Grp k; memset(&k, 0, sizeof k);
    k.kind = 1; k.mesh = rh->mesh; k.tri = rh->tri;
    const N2Mesh *m=&s->meshes[rh->mesh];
    memcpy(k.name,m->sname,sizeof k.name);k.cat=m->cat;k.scen=m->scen;
    k.nz = rh->nz; k.zlo = rh->zlo; k.zhi = rh->zhi; k.edged = rh->edged;
    k.cx=px; k.cy=py; k.cz=pz;
    m94_nearest_wp(ap, px, py, &k.wp, &k.segd);
    m94_add(&k, f);
}

/* M100: locate one 0x80134010 object chunk by its 0x134011 name. Read-only. */
static int m100_nobj = 0;
static int m100_find(const unsigned char *d, long beg, long end, const char *want,
                     long *outds, uint32_t *outsz) {
    long o = beg;
    while (o + 8 <= end) {
        uint32_t mg = n2_u32(d + o), sz = n2_u32(d + o + 4);
        long ds = o + 8;
        /* advance exactly like n2_walk_meshes: magic 0 is a sized block too */
        if (mg == 0x80134010u) {
            char anm[40]; n2_mesh_name(d, ds, ds + sz, anm, sizeof anm);
            m100_nobj++;
            if (want[0] == '*') {          /* listing mode: substring filter */
                if (strstr(anm, want + 1)) printf("  [obj] %s\n", anm);
            } else if (!strcmp(anm, want)) { *outds = ds; *outsz = sz; return 1; }
        }
        else if (mg != 0 && (mg >> 28) == 8 &&
                 m100_find(d, ds, ds + sz, want, outds, outsz)) return 1;
        o = ds + sz;
    }
    return 0;
}

/* Squared XY distance from a point to a segment (M112 probe; world.c has its
 * own copy for the rail push -- this one is diagnostic and stays local). */
static float seg_d2_m112(float px,float py,float ax,float ay,float bx,float by,
                         float *ox,float *oy){
    float dx=bx-ax, dy=by-ay, L2=dx*dx+dy*dy;
    float t = L2>1e-9f ? ((px-ax)*dx+(py-ay)*dy)/L2 : 0.0f;
    if (t<0) t=0; if (t>1) t=1;
    *ox = ax+dx*t; *oy = ay+dy*t;
    float qx=px-*ox, qy=py-*oy; return qx*qx+qy*qy;
}

/* Seed neighborhood loading from a supported source slot. ai_race_prepare
 * selects the final player/opponent formation together before the countdown. */
static int race_place_on_grid(const World *w, const N2Scene *sc,
                              float carpos[3], float *heading0) {
    if (!w->city.race.active || w->city.race.ngrid <= 0 || w->city.race.ngate <= 0) return 0;
    /* Stand the car on a SHIPPED grid slot rather than rebuilding a position
       around gate 0. Event 4201 ships two 10-slot grids -- one per race
       direction, as the Phase 72 note recorded -- and the old rule kept only the
       slot's lateral offset, then re-anchored 15 m behind gate 0 at an XY with
       no covering ground at all, so the car started over void.
       Selection is measured, not named: a slot qualifies when the layer under it
       supports its OWN shipped Z (event 4201's usable grid agrees to 6 mm, the
       other cluster's Z sits 6.6 m above its ground), and among those the one
       nearest gate 0 wins -- that is the cluster belonging to this direction of
       travel (260 m from gate 0 versus 1953 m for the far-end grid). */
    const WGate *g0 = &w->city.race.gate[0];
    int best = -1; float bestd = 1e30f, bestz = 0;
    for (int i = 0; i < w->city.race.ngrid; i++) {
        float gz = w->city.race.grid[i][2];
        if(!world_race_grid_ground(sc,&w->city.ev[w->city.race.ev],w->city.race.grid[i],&gz))continue;
        float dx = w->city.race.grid[i][0] - g0->x, dy = w->city.race.grid[i][1] - g0->y;
        float d2 = dx*dx + dy*dy;
        if (d2 < bestd) { bestd = d2; best = i; bestz = gz; }
    }
    if (best < 0) {
        /* Seed residency from the shipped grid; caller must retry with the
           loaded neighborhood before releasing the countdown. */
        for(int i=0;i<w->city.race.ngrid;i++) {
            float d=hypotf(w->city.race.grid[i][0]-g0->x,w->city.race.grid[i][1]-g0->y);
            if(d<bestd){bestd=d;best=i;}
        }
        if(best>=0)memcpy(carpos,w->city.race.grid[best],3*sizeof(float));
        return 0;
    }
    carpos[0] = w->city.race.grid[best][0];
    carpos[1] = w->city.race.grid[best][1];
    carpos[2] = bestz;                       /* the layer under the slot */
        g_ride_ready = 0;   /* M130: re-arm the ride at every placement */
    if(w->city.race.grid_named)*heading0=w->city.race.grid_heading;
    else if (w->city.race.ngate > 1) {
        const WGate *g1 = &w->city.race.gate[1];
        *heading0 = atan2f(g1->y - g0->y, g1->x - g0->x);
    } else *heading0 = atan2f(g0->dy, g0->dx);
    printf("race staging: grid slot %d of %d at (%.3f, %.3f, %.3f) on its own %s "
           "layer, %.1f m from gate 0, heading %+.4f\n",
           best, w->city.race.ngrid, carpos[0], carpos[1], carpos[2], "ROAD",
           sqrtf(bestd), *heading0);
    return 1;
}

/* Inside any building/wall footprint (same rects collide_walls uses)? */
static int ss_in_wall(const float obst[][4], int nobst, float x, float y, float r) {
    for (int o = 0; o < nobst; o++)
        if (x > obst[o][0]-r && x < obst[o][2]+r &&
            y > obst[o][1]-r && y < obst[o][3]+r) return 1;
    return 0;
}

/* Pick a supported triangle near an authored region focus. This is the
 * provisional pre-car pose used to validate/build the first resident. ROAD is
 * preferred; TERRAIN is only a fallback for bundles with no nearby road. */
static int ss_nearest_surface(const N2Scene *s, float seedx, float seedy,
                              float out[3], float *heading) {
    int found = 0;
    float best = 0.0f;
    for (int pass = 0; pass < 2 && !found; pass++) {
        int want = pass == 0 ? N2_ROAD : N2_TERRAIN;
        for (int mi = 0; mi < s->count; mi++) {
            const N2Mesh *m = &s->meshes[mi];
            if (m->cat != want) continue;
            for (int q = 0; q + 2 < m->nidx; q += 3) {
                int ia=m->idx[q], ib=m->idx[q+1], ic=m->idx[q+2];
                if (ia<0 || ib<0 || ic<0 || ia>=m->nverts || ib>=m->nverts || ic>=m->nverts)
                    continue;
                const float *a=m->verts+ia*5, *b=m->verts+ib*5, *c=m->verts+ic*5;
                float ux=b[0]-a[0], uy=b[1]-a[1], uz=b[2]-a[2];
                float vx=c[0]-a[0], vy=c[1]-a[1], vz=c[2]-a[2];
                float nx=uy*vz-uz*vy, ny=uz*vx-ux*vz, nz=ux*vy-uy*vx;
                float nl=sqrtf(nx*nx+ny*ny+nz*nz);
                if (nl < 1e-5f || fabsf(nz)/nl < 0.5f) continue;
                float x=(a[0]+b[0]+c[0])/3.0f, y=(a[1]+b[1]+c[1])/3.0f;
                float d=(x-seedx)*(x-seedx)+(y-seedy)*(y-seedy);
                if (!found || d < best) {
                    float eab=ux*ux+uy*uy, eac=vx*vx+vy*vy;
                    float bcx=c[0]-b[0], bcy=c[1]-b[1], ebc=bcx*bcx+bcy*bcy;
                    float dx=ux, dy=uy;
                    if (eac > eab && eac >= ebc) { dx=vx; dy=vy; }
                    else if (ebc > eab && ebc > eac) { dx=bcx; dy=bcy; }
                    out[0]=x; out[1]=y; out[2]=(a[2]+b[2]+c[2])/3.0f;
                    *heading=atan2f(dy,dx); best=d; found=1;
                }
            }
        }
    }
    return found;
}

/* Resolve the authored focus used by the initial open-world load. Keeping this
 * in one helper lets a track selection use the same data-driven entry point
 * without tearing down the SDL/GL session. */
static int track_authored_focus(const char *troot, const char *track, float xy[2]) {
    if (!troot || !track || !xy) return 0;
    const char *stem = !strncmp(track, "STREAM", 6) ? track + 6 : track;
    char companion_path[1024], stream_path[1024];
    snprintf(companion_path, sizeof companion_path, "%s/%s.BUN", troot, stem);
    snprintf(stream_path, sizeof stream_path, "%s/%s%s", troot, track,
             strstr(track, ".BUN") ? "" : ".BUN");
    long companion_len = 0, stream_len = 0;
    unsigned char *companion = n2_read_file(companion_path, &companion_len);
    unsigned char *stream = n2_read_file(stream_path, &stream_len);
    int ok = companion && stream &&
        winst_default_focus(companion, companion_len, stream, stream_len, xy);
    free(companion); free(stream);
    return ok;
}

/* Build a complete resident map off to the side. The active resident remains
 * untouched until every CPU, collision, texture and batch step succeeds. */
static int prepare_map_switch(const char *troot, const char *track,
                              int scenery_event, int sky_profile,
                              const WResidentPolicy *policy,
                              WorldResident **out, float spawn[3],
                              float *heading) {
    if (!out || !spawn || !heading || !policy || !strcmp(track, "ALL")) return 0;
    float focus[2] = {0, 0};
    if (!track_authored_focus(troot, track, focus)) return 0;
    WorldResident *candidate = (WorldResident *)calloc(1, sizeof *candidate);
    if (!candidate) return 0;
    WResidentBuildArgs args = { troot, track, scenery_event, sky_profile, *policy };
    WResidentBuildTiming timing = {0};
    if (!world_resident_prepare(candidate, &args, focus[0], focus[1], &timing)) {
        world_resident_free(candidate); return 0;
    }
    float p[3], h = 0.0f;
    if (!ss_nearest_surface(&candidate->world.scene, focus[0], focus[1], p, &h) ||
        !world_resident_finish(candidate, p[0], p[1], p[2], &timing)) {
        world_resident_free(candidate); return 0;
    }
    memcpy(spawn, p, sizeof p); *heading = h; *out = candidate;
    return 1;
}

/* Final player pose: nearest road triangle whose full car footprint is on the
 * same layer, outside collision footprints, with useful headroom. */
static int ss_nearest_safe_road(const N2Scene *s, const float (*mbb)[4],
                                const float obst[][4], int nobst,
                                float seedx, float seedy, float hl, float hw,
                                float out[3], float *heading) {
    int found = 0; float best = 0.0f;
    for (int mi = 0; mi < s->count; mi++) {
        const N2Mesh *m = &s->meshes[mi];
        if (m->cat != N2_ROAD) continue;
        for (int q=0; q+2<m->nidx; q+=3) {
            int ia=m->idx[q], ib=m->idx[q+1], ic=m->idx[q+2];
            if (ia<0 || ib<0 || ic<0 || ia>=m->nverts || ib>=m->nverts || ic>=m->nverts)
                continue;
            const float *a=m->verts+ia*5, *b=m->verts+ib*5, *c=m->verts+ic*5;
            float x=(a[0]+b[0]+c[0])/3.0f, y=(a[1]+b[1]+c[1])/3.0f;
            float d=(x-seedx)*(x-seedx)+(y-seedy)*(y-seedy);
            if (found && d >= best) continue;
            float dx=b[0]-a[0], dy=b[1]-a[1], d2=dx*dx+dy*dy;
            float ex=c[0]-a[0], ey=c[1]-a[1], e2=ex*ex+ey*ey;
            float fx=c[0]-b[0], fy=c[1]-b[1], f2=fx*fx+fy*fy;
            if (e2>d2 && e2>=f2) { dx=ex; dy=ey; }
            else if (f2>d2 && f2>e2) { dx=fx; dy=fy; }
            float hd=atan2f(dy,dx), z=(a[2]+b[2]+c[2])/3.0f;
            WGroundHit centre; float normal[3];
            int cat=world_ground_hit(s,x,y,z,&centre);
            if (cat!=WSURF_ROAD || fabsf(centre.z-z)>0.10f ||
                ss_in_wall(obst,nobst,x,y,1.3f) ||
                !world_wall_clear_at(s,x,y,centre.z,1.3f) ||
                !world_ground_patch_normal(s,x,y,hd,hl,-hl,hw,&centre,normal) ||
                ss_ceiling_above(s,mbb,x,y,centre.z)-centre.z < SS_CLEAR_M) continue;
            out[0]=x; out[1]=y; out[2]=centre.z; *heading=hd; best=d; found=1;
        }
    }
    return found;
}

/* First waypoint at or after `from` (wrapping the closed loop) whose road layer
 * passes the M91 tests: layers come from the exact covering triangles, never
 * from world_ground_z; the whole car footprint must stand on road (ss_patch);
 * the point must be outside the collide_walls footprint (ss_in_wall); and there
 * must be SS_CLEAR_M of headroom (ss_ceiling_above). Heading is the FORWARD path
 * tangent, the direction the car will actually set off in. Returns the waypoint
 * index and writes its accepted road Z + heading, or -1 if the route has none. */
static int sl_first_safe(const N2Scene *s, const float (*mbb)[4],
                         const float *xy, int n, int from,
                         const float obst[][4], int nobst,
                         float hl, float hw, float *outz, float *outhead) {
    static SSHit hit[8192];
    for (int k = 0; k < n; k++) {
        int i = ((from + k) % n + n) % n;
        float x = xy[i*2], y = xy[i*2+1];
        int nx = (i + 1) % n;
        float head = atan2f(xy[nx*2+1] - y, xy[nx*2] - x);   /* forward tangent */
        if (ss_in_wall(obst, nobst, x, y, 1.3f)) continue;
        int nh = ss_stack(s, mbb, x, y, hit, 8192);
        for (int a = 0; a < nh; a++) {
            if (a && hit[a].z - hit[a-1].z < 0.05f) continue;   /* coincident tris */
            if (hit[a].cat != N2_ROAD) continue;
            float rz = hit[a].z, pr[5][4];
            if (!ss_patch(s, mbb, x, y, rz, head, hl, hw, pr)) continue;
            if (ss_ceiling_above(s, mbb, x, y, rz) - rz < SS_CLEAR_M) continue;
            *outz = rz; *outhead = head;
            return i;
        }
    }
    return -1;
}


/* ---- --bundle-census (Milestone 84) --------------------------------------
 * GL-free. Loads every STREAM*.BUN's geometry with the production parser (no
 * dedup, no nav, no textures -- counts are therefore per-bundle raw), then
 * answers elevation questions across bundles. Evidence only: nothing here is
 * consulted by the loader, the batcher or the spawn picker. */
typedef struct { char name[64]; N2Scene sc; float (*bb)[4]; } BCBundle;

static void bc_bounds(BCBundle *b) {
    b->bb = (float (*)[4])malloc((size_t)b->sc.count * 4 * sizeof(float));
    for (int i = 0; i < b->sc.count; i++) {
        const N2Mesh *m = &b->sc.meshes[i];
        float x0=1e30f, y0=1e30f, x1=-1e30f, y1=-1e30f;
        for (int v = 0; v < m->nverts; v++) {
            float *p = m->verts + v*5;
            if (p[0]<x0)x0=p[0]; if (p[0]>x1)x1=p[0];
            if (p[1]<y0)y0=p[1]; if (p[1]>y1)y1=p[1];
        }
        b->bb[i][0]=x0; b->bb[i][1]=y0; b->bb[i][2]=x1; b->bb[i][3]=y1;
    }
}
static void bc_mesh_bb(const N2Mesh *m, float *o) {   /* x0 x1 y0 y1 z0 z1 */
    o[0]=o[2]=o[4]=1e30f; o[1]=o[3]=o[5]=-1e30f;
    for (int v = 0; v < m->nverts; v++) {
        float *p = m->verts + v*5;
        for (int c = 0; c < 3; c++) {
            if (p[c] < o[c*2])   o[c*2]   = p[c];
            if (p[c] > o[c*2+1]) o[c*2+1] = p[c];
        }
    }
}
static int bc_family(const char *n) {          /* 1 = TEMP_, 2 = STARTFINGRAPHIC */
    if (!strncmp(n, "TEMP_", 5)) return 1;
    if (!strncmp(n, "STARTFINGRAPHIC", 15)) return 2;
    return 0;
}
static const char *bc_cat(int c) {
    return c == N2_ROAD ? "ROAD" : c == N2_TERRAIN ? "TERRAIN" :
           c == N2_SKY  ? "SKY"  : c == N2_GLOW ? "GLOW" : "OTHER";
}
/* nearest surface of one category to refz at (x,y); 1e30 if none covers it */
static float bc_surface(const BCBundle *b, int cat, float x, float y, float refz) {
    static SSHit hit[4096];
    int n = ss_stack(&b->sc, (const float (*)[4])b->bb, x, y, hit, 4096);
    float best = 1e30f, bd = 1e30f;
    for (int i = 0; i < n; i++) {
        if (hit[i].cat != cat) continue;
        float d = hit[i].z - refz; if (d < 0) d = -d;
        if (d < bd) { bd = d; best = hit[i].z; }
    }
    return best;
}

/* ---- --ground-conflict (Milestone 85) ------------------------------------
 * Control census: how far apart do two different bundles put "the ground" at
 * the same XY, under normal (non-TEMP) road, versus under L4RC's TEMP_ROAD01_
 * venue strip? Pure measurement -- nothing here is read by the loader, the
 * batcher, the spawn picker or the renderer, and no threshold is decided or
 * encoded. Raw per-bundle parse (no dedup), exactly like --bundle-census, so
 * the byte-identical re-ships between bundles are still present and visible. */
typedef struct { int sb, sm, ob, om; float sz, oz, dz; } GCSample;

/* First XY-nondegenerate triangle of the mesh, in index order -> its centroid.
 * Index order makes the pick deterministic; the centroid is by construction
 * inside the triangle, so the source bundle always covers its own sample. */
static int gc_centroid(const N2Mesh *m, float *cx, float *cy, float *cz) {
    for (int t = 0; t + 2 < m->nidx; t += 3) {
        const float *a = m->verts + m->idx[t]*5;
        const float *b = m->verts + m->idx[t+1]*5;
        const float *c = m->verts + m->idx[t+2]*5;
        float d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1]);
        if (d > -1e-9f && d < 1e-9f) continue;
        *cx = (a[0]+b[0]+c[0]) / 3.0f;
        *cy = (a[1]+b[1]+c[1]) / 3.0f;
        *cz = (a[2]+b[2]+c[2]) / 3.0f;
        return 1;
    }
    return 0;
}

/* Nearest ROAD/TERRAIN surface of bundle b to refz at (x,y). ss_stack does the
 * exact barycentric coverage test; mesh XY bounds are broad-phase only. */
static int gc_maxstack = 0;   /* deepest covering stack seen; cap-hit guard */
static int gc_nearest(const BCBundle *b, float x, float y, float refz,
                      float *oz, int *om) {
    static SSHit hit[8192];
    int n = ss_stack(&b->sc, (const float (*)[4])b->bb, x, y, hit, 8192);
    if (n > gc_maxstack) gc_maxstack = n;
    float bd = 1e30f; int found = 0;
    for (int i = 0; i < n; i++) {
        float d = hit[i].z - refz; if (d < 0) d = -d;
        if (d < bd) { bd = d; *oz = hit[i].z; *om = hit[i].mesh; found = 1; }
    }
    return found;
}

static int gc_cmp_f(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}
static int gc_cmp_dz(const void *a, const void *b) {   /* descending |dZ| */
    float x = ((const GCSample *)a)->dz, y = ((const GCSample *)b)->dz;
    return x > y ? -1 : x < y ? 1 : 0;
}
static float gc_pct(const float *v, int n, float p) {  /* nearest-rank */
    if (n <= 0) return 0;
    int i = (int)ceilf(p * (float)n) - 1;
    if (i < 0) i = 0; if (i >= n) i = n - 1;
    return v[i];
}

/* One cohort. mode 0 = every bundle's non-TEMP_ ROAD meshes; mode 1 = only
 * STREAML4RC's TEMP_ROAD01_ meshes. Identical measurement either way. */
/* The sampling pass, shared by M85 (--ground-conflict) and M86 (--pair-overlap)
 * so both read the identical population: mode 0 = every bundle's non-TEMP_ ROAD
 * meshes, mode 1 = STREAML4RC's TEMP_ROAD01_ meshes only. Caller frees. */
static GCSample *gc_collect(BCBundle *bc, int nb, int mode, int *nsrc,
                            int (*nomiss)[WORLD_MAXREG], int *out_nsm,
                            int *out_nmesh, int *out_nskip) {
    GCSample *sm = NULL; int nsm = 0, cap = 0;
    int nmesh = 0, nskip = 0;
    memset(nsrc, 0, WORLD_MAXREG * sizeof *nsrc);
    memset(nomiss, 0, WORLD_MAXREG * sizeof *nomiss);

    for (int b = 0; b < nb; b++) {
        for (int i = 0; i < bc[b].sc.count; i++) {
            const N2Mesh *m = &bc[b].sc.meshes[i];
            if (mode == 0) {
                if (m->cat != N2_ROAD) continue;
                if (!strncmp(m->sname, "TEMP_", 5)) continue;
            } else {
                if (strcmp(bc[b].name, "STREAML4RC")) continue;
                if (strncmp(m->sname, "TEMP_ROAD01_", 12)) continue;
            }
            nmesh++;
            float cx, cy, cz;
            if (!gc_centroid(m, &cx, &cy, &cz)) { nskip++; continue; }
            nsrc[b]++;
            for (int q = 0; q < nb; q++) {
                if (q == b) continue;
                float oz = 0; int om = -1;
                if (!gc_nearest(&bc[q], cx, cy, cz, &oz, &om)) { nomiss[b][q]++; continue; }
                if (nsm == cap) {
                    cap = cap ? cap * 2 : 4096;
                    sm = (GCSample *)realloc(sm, (size_t)cap * sizeof *sm);
                }
                float d = oz - cz; if (d < 0) d = -d;
                sm[nsm].sb = b; sm[nsm].sm = i; sm[nsm].ob = q; sm[nsm].om = om;
                sm[nsm].sz = cz; sm[nsm].oz = oz; sm[nsm].dz = d;
                nsm++;
            }
        }
    }
    *out_nsm = nsm; *out_nmesh = nmesh; *out_nskip = nskip;
    return sm;
}

static void gc_cohort(BCBundle *bc, int nb, const char *label, int mode) {
    int nsrc[WORLD_MAXREG], nomiss[WORLD_MAXREG][WORLD_MAXREG];
    int nsm = 0, nmesh = 0, nskip = 0;
    GCSample *sm = gc_collect(bc, nb, mode, nsrc, nomiss, &nsm, &nmesh, &nskip);

    printf("%s:\n", label);
    printf("  source meshes %d (sampled %d, skipped %d with no XY-valid triangle), "
           "cross-bundle probes %d\n", nmesh, nmesh - nskip, nskip, nsm);
    if (!nsm) { printf("  (no samples)\n\n"); free(sm); return; }
    printf("  %-11s %-11s %8s %8s %9s %9s %9s %9s %9s %9s %8s %8s %8s\n",
           "source", "other", "samples", "no-grnd", "min", "p50", "p90",
           "p95", "p99", "max", "<=1m", "<=5m", "<=20m");

    float *v = (float *)malloc((size_t)nsm * sizeof *v);
    for (int b = 0; b < nb; b++) {
        if (!nsrc[b]) continue;
        for (int q = 0; q < nb; q++) {
            if (q == b) continue;
            int n = 0, c1 = 0, c5 = 0, c20 = 0;
            for (int k = 0; k < nsm; k++) {
                if (sm[k].sb != b || sm[k].ob != q) continue;
                v[n++] = sm[k].dz;
                if (sm[k].dz <= 1.0f)  c1++;
                if (sm[k].dz <= 5.0f)  c5++;
                if (sm[k].dz <= 20.0f) c20++;
            }
            if (!n && !nomiss[b][q]) continue;
            if (!n) {   /* the other bundle never covers this source at all */
                printf("  %-11s %-11s %8d %8d %9s %9s %9s %9s %9s %9s "
                       "%8s %8s %8s\n", bc[b].name, bc[q].name, nsrc[b],
                       nomiss[b][q], "-","-","-","-","-","-","-","-","-");
                continue;
            }
            qsort(v, (size_t)n, sizeof *v, gc_cmp_f);
            printf("  %-11s %-11s %8d %8d %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f "
                   "%8d %8d %8d\n",
                   bc[b].name, bc[q].name, nsrc[b], nomiss[b][q],
                   v[0], gc_pct(v,n,0.50f), gc_pct(v,n,0.90f),
                   gc_pct(v,n,0.95f), gc_pct(v,n,0.99f), v[n-1],
                   c1, c5, c20);
        }
    }

    /* cohort-wide pooled distribution */
    for (int k = 0; k < nsm; k++) v[k] = sm[k].dz;
    qsort(v, (size_t)nsm, sizeof *v, gc_cmp_f);
    int p1 = 0, p5 = 0, p20 = 0;
    for (int k = 0; k < nsm; k++) {
        if (v[k] <= 1.0f)  p1++;
        if (v[k] <= 5.0f)  p5++;
        if (v[k] <= 20.0f) p20++;
    }
    printf("  %-11s %-11s %8s %8s %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f "
           "%8d %8d %8d\n", "POOLED", "*", "-", "-",
           v[0], gc_pct(v,nsm,0.50f), gc_pct(v,nsm,0.90f), gc_pct(v,nsm,0.95f),
           gc_pct(v,nsm,0.99f), v[nsm-1], p1, p5, p20);
    free(v);

    printf("  deepest covering stack in any probe: %d triangles (cap 8192)\n",
           gc_maxstack);
    printf("  largest disagreements (up to 10):\n");
    qsort(sm, (size_t)nsm, sizeof *sm, gc_cmp_dz);
    for (int k = 0; k < nsm && k < 10; k++) {
        const N2Mesh *a = &bc[sm[k].sb].sc.meshes[sm[k].sm];
        const N2Mesh *o = &bc[sm[k].ob].sc.meshes[sm[k].om];
        printf("    %-11s %-28s %9.3f  ->  %-11s %-28s %9.3f   dZ %9.3f\n",
               bc[sm[k].sb].name, a->sname[0] ? a->sname : "(unnamed)", sm[k].sz,
               bc[sm[k].ob].name, o->sname[0] ? o->sname : "(unnamed)", sm[k].oz,
               sm[k].dz);
    }
    printf("\n");
    free(sm);
}

/* ---- --pair-overlap (Milestone 86) ---------------------------------------
 * Same population, same coverage test and same deterministic centroids as M85;
 * this milestone reorganises them into an ordered bundle-pair matrix. The five
 * |dZ| bins are disjoint and partition the covered samples exactly:
 *   [0,1]  (1,5]  (5,20]  (20,50]  (50,inf)
 * No classification constant, threshold or composition rule is encoded here --
 * the pair labels are assigned in the written report from these numbers. The
 * two example rankings below are monotone scores over the measured pairs, not
 * cutoffs: nothing is included or excluded by them. */
typedef struct {
    int samples, covered, nocov;
    int b1, b5, b20, b50, bhi;
    float p50, dmin, dmax;
} GCPairStat;

/* Ascending |dZ| for one ordered pair -> caller's buffer; returns the count. */
static int gc_pair_dz(const GCSample *sm, int nsm, int b, int q, float *v) {
    int n = 0;
    for (int k = 0; k < nsm; k++)
        if (sm[k].sb == b && sm[k].ob == q) v[n++] = sm[k].dz;
    qsort(v, (size_t)n, sizeof *v, gc_cmp_f);
    return n;
}

/* Five deterministic quantile samples of one ordered pair, named. */
static void gc_examples(BCBundle *bc, const GCSample *sm, int nsm, int b, int q) {
    GCSample *e = (GCSample *)malloc((size_t)nsm * sizeof *e);
    int n = 0;
    for (int k = 0; k < nsm; k++)
        if (sm[k].sb == b && sm[k].ob == q) e[n++] = sm[k];
    if (!n) { free(e); printf("    (no covered samples)\n"); return; }
    qsort(e, (size_t)n, sizeof *e, gc_cmp_dz);       /* descending */
    for (int i = 0; i < n / 2; i++) { GCSample t = e[i]; e[i] = e[n-1-i]; e[n-1-i] = t; }
    const float qs[5] = { 0.0f, 0.25f, 0.50f, 0.75f, 1.0f };
    const char *qn[5] = { "min", "p25", "p50", "p75", "max" };
    for (int i = 0; i < 5 && i < n; i++) {
        int idx = (int)(qs[i] * (float)(n - 1) + 0.5f);
        const GCSample *x = &e[idx];
        const N2Mesh *a = &bc[x->sb].sc.meshes[x->sm];
        const N2Mesh *o = &bc[x->ob].sc.meshes[x->om];
        printf("    %-3s %-11s %-28s %9.3f  ->  %-11s %-28s %9.3f   dZ %9.3f\n",
               qn[i], bc[x->sb].name, a->sname[0] ? a->sname : "(unnamed)", x->sz,
               bc[x->ob].name, o->sname[0] ? o->sname : "(unnamed)", x->oz, x->dz);
    }
    free(e);
}

/* Ordered-pair matrix for one cohort. Fills pst; returns the samples (caller
 * frees) so the example blocks can quote them. */
static GCSample *gc_matrix(BCBundle *bc, int nb, const char *label, int mode,
                           GCPairStat pst[][WORLD_MAXREG], int *out_nsm) {
    int nsrc[WORLD_MAXREG], nomiss[WORLD_MAXREG][WORLD_MAXREG];
    int nsm = 0, nmesh = 0, nskip = 0;
    GCSample *sm = gc_collect(bc, nb, mode, nsrc, nomiss, &nsm, &nmesh, &nskip);
    memset(pst, 0, WORLD_MAXREG * WORLD_MAXREG * sizeof **pst);

    printf("%s:\n", label);
    printf("  source meshes %d (sampled %d, skipped %d), cross-bundle probes %d\n",
           nmesh, nmesh - nskip, nskip, nsm);
    printf("  counts are RAW sample counts; 'cover%%' is a percentage of source samples.\n");
    printf("  bins are disjoint and partition the covered samples: "
           "[0,1] (1,5] (5,20] (20,50] (50,inf)\n");
    printf("  %-11s %-11s %8s %8s %7s | %7s %7s %7s %7s %7s | %7s %9s\n",
           "source", "other", "samples", "covers", "cover%",
           "<=1m", "1-5m", "5-20m", "20-50m", ">50m", "no-cov", "p50|dZ|");

    float *v = (float *)malloc((size_t)(nsm ? nsm : 1) * sizeof *v);
    for (int b = 0; b < nb; b++) {
        if (!nsrc[b]) continue;
        for (int q = 0; q < nb; q++) {
            if (q == b) continue;
            GCPairStat *P = &pst[b][q];
            P->samples = nsrc[b];
            P->nocov   = nomiss[b][q];
            int n = gc_pair_dz(sm, nsm, b, q, v);
            P->covered = n;
            for (int k = 0; k < n; k++) {
                float d = v[k];
                if      (d <= 1.0f)  P->b1++;
                else if (d <= 5.0f)  P->b5++;
                else if (d <= 20.0f) P->b20++;
                else if (d <= 50.0f) P->b50++;
                else                 P->bhi++;
            }
            P->p50  = n ? gc_pct(v, n, 0.50f) : 0;
            P->dmin = n ? v[0] : 0;
            P->dmax = n ? v[n-1] : 0;
            if (!n && !P->nocov) continue;
            printf("  %-11s %-11s %8d %8d %6.1f%% | %7d %7d %7d %7d %7d | %7d ",
                   bc[b].name, bc[q].name, P->samples, P->covered,
                   100.0 * (double)P->covered / (double)P->samples,
                   P->b1, P->b5, P->b20, P->b50, P->bhi, P->nocov);
            if (n) printf("%9.3f\n", P->p50); else printf("%9s\n", "-");
            if (P->b1 + P->b5 + P->b20 + P->b50 + P->bhi != P->covered ||
                P->covered + P->nocov != P->samples)
                printf("      !! partition check FAILED for this row\n");
        }
    }
    free(v);
    printf("\n");
    *out_nsm = nsm;
    return sm;
}

/* ---- --event-refs (Milestone 87) -----------------------------------------
 * Does the shipped event data itself say which bundles belong together?
 * Census only: it drives the PRODUCTION parser (world_load_events) over a World
 * whose region list is filled in from the same res_list_tracks discovery the
 * engine uses, then re-reads the identical 0x3414c leaves at the identical
 * 272-byte stride purely to print the header bytes the parser does not consume.
 * No new chunk schema, no geometry inference, no manifest, no fallback. */
typedef struct {
    char stem[8];              /* region stem, e.g. "L4RA" */
    char cat[256];             /* catalog file the loader would open */
    char cat2[256];            /* next Paths file in the same dir, for cross-check */
    int  nrec, nrec2;          /* 0x3414c record counts in each */
    int  idmatch;              /* 1 = both files' id lists identical */
    const unsigned char *d; long len;
    long off;                  /* first 0x3414c leaf offset in cat */
} ERRegion;

/* The loader's own file search: first existing ROUTES<stem>/Paths<id>.bin. */
static int er_find_paths(const char *troot, const char *stem, int skip, char *out, int cap) {
    int seen = 0;
    for (int fi = 0; fi < 4000; fi++) {
        char p[1024];
        snprintf(p, sizeof p, "%s/ROUTES%s/Paths%04d.bin", troot, stem, 4000 + fi);
        FILE *f = fopen(p, "rb");
        if (!f) continue;
        fclose(f);
        if (seen++ < skip) continue;
        snprintf(out, (size_t)cap, "%s", p);
        return 4000 + fi;
    }
    out[0] = 0;
    return -1;
}

/* The selected vinyl's own GL texture, drawn as a decal over the body paint.
   0 = stock, no vinyl, which is the default. */
static RhiTexture g_car_vinyl_tex = {0};
static unsigned char *g_vinyl_data;
static long g_vinyl_len;
static uint32_t g_vinyl_keys[4096];
static char g_vinyl_names[4096][32];
/* A design of a car's VINYLS.BIN, coloured when the player picks its colours, else with its own. <name>_MASK beside
   it is where the design covers the paint. */
static int vinyl_texture(const unsigned char *data,long len,const char *name,uint32_t key,int remap,
        const float rgb[3][3],N2Tex *out) {
    if(!data || !n2_load_car_tex_by_key(data,len,key,out))return 0;
    if(!out->rgb || !out->alpha || out->dxt)return 1;   /* not a palette design: as it is */
    long n=(long)out->w*out->h;
    if(remap)shop_vinyl_colour(out->rgb,out->alpha,n,rgb);
    char mask[64];snprintf(mask,sizeof mask,"%s_MASK",name);
    N2Tex cover={0};
    if(n2_load_car_tex_by_key(data,len,shop_hash(mask),&cover) && cover.rgb && cover.w==out->w && cover.h==out->h)
        for(long i=0;i<n;i++)out->alpha[i]=cover.rgb[3*i];
    free(cover.rgb);free(cover.alpha);free(cover.dxt);
    return 1;
}

/* The preset cars of GLOBALB (0x30220, 824-byte records: car folder +8, name +40, then the name hashes of the parts
   fitted), by the hash of their name: Rachel's DDAY_PLAYER_CAR, and the rivals CALEB_GTO, NIKKI_MUSTANGGT, TOM_G35 ... */
typedef struct { char car[33]; uint32_t paint, vinyl, colour[3]; int parts[N2_PART_COUNT]; char rim[24]; int rim_style; } PresetCar;
/* Its body parts and rims, from the names the hashes can only be of: <car>_KITnn_..., <car>_KITWnn_BODY, <car>_STYLEnn_...,
   SPOILER_, EXHAUST_ and ROOF_STYLEnn, <brand>_STYLEnn_<inch>_<width>. ROOF_STYLE00 is none. */
static void preset_parts(const unsigned char *slot,PresetCar *out) {
    static const struct { int slot,part,kind; const char *form; } part[]={
        {2,N2_PART_FRONT,1,"%s_KIT%02d_FRONT_BUMPER"},{3,N2_PART_REAR,1,"%s_KIT%02d_REAR_BUMPER"},{12,N2_PART_SKIRT,1,"%s_KIT%02d_SKIRT"},
        {10,N2_PART_HOOD,2,"%s_STYLE%02d_HOOD"},{10,N2_PART_HOOD,2,"%s_STYLE%02d_HOOD_CF"},{15,N2_PART_HEADLIGHT,2,"%s_STYLE%02d_HEADLIGHT"},
        {16,N2_PART_TAILLIGHT,2,"%s_STYLE%02d_BRAKELIGHT"},{7,N2_PART_WIDE,1,"%s_KITW%02d_BODY"},{13,N2_PART_SPOILER,1000,"SPOILER_STYLE%02d"},
        {17,N2_PART_EXHAUST,4000,"EXHAUST_STYLE%02d_LEVEL1"},{8,N2_PART_SCOOP,5000,"ROOF_STYLE%02d"},{8,N2_PART_SCOOP,5100,"ROOF_STYLE%02d_DUAL"},
        {8,N2_PART_SCOOP,5200,"ROOF_STYLE%02d_OFFSET"} };
    char name[64];
    for(int p=0;p<(int)(sizeof part/sizeof *part);p++)for(int n=1;n<60;n++) {
        if(part[p].kind>=1000)snprintf(name,sizeof name,part[p].form,n);else snprintf(name,sizeof name,part[p].form,out->car,n);
        if(shop_hash(name)!=n2_u32(slot+4*part[p].slot))continue;
        out->parts[part[p].part]=part[p].kind>=1000?part[p].kind+n:(part[p].kind-1)*100+n+1;break;
    }
    static const char *const brand[]={"5ZIGEN","ADVAN","AVUS","BBS","DAVIN","DONZ","ENKEI","FOXX","GIANELLE","GIOVANNA","KAIZER","KONIG","LEXANI",
        "LOWENHART","MOMO","NFSU","OASIS","OZ","RACINGHART","ROTA","SPINNER","VOLK","WELDWHEEL","WORK"};
    uint32_t want=n2_u32(slot+4*30);
    for(int b=0;b<(int)(sizeof brand/sizeof *brand) && !out->rim[0];b++)for(int n=1;n<=10 && !out->rim[0];n++)
        for(int inch=15;inch<25 && !out->rim[0];inch++)for(int width=20;width<33;width++) {
            snprintf(name,sizeof name,"%s_STYLE%02d_%d_%d",brand[b],n,inch,width);
            if(shop_hash(name)==want){snprintf(out->rim,sizeof out->rim,"%s",brand[b]);out->rim_style=n;break;}
        }
}
static int preset_car(uint32_t hash,PresetCar *out) {
    for(long p=0;g_gdata && p+8<=g_glen;) {
        uint32_t tag=n2_u32(g_gdata+p),size=n2_u32(g_gdata+p+4);
        if((uint64_t)size>(uint64_t)(g_glen-p-8))break;
        if(tag==0x30220u)for(long r=p+8;r+824<=p+8+(long)size;r+=824) {
            char name[33]={0};memcpy(name,g_gdata+r+40,32);
            if(!name[0] || shop_hash(name)!=hash)continue;
            memset(out,0,sizeof *out);memcpy(out->car,g_gdata+r+8,32);
            out->paint=n2_u32(g_gdata+r+328);out->vinyl=n2_u32(g_gdata+r+332);
            for(int c=0;c<3;c++)out->colour[c]=n2_u32(g_gdata+r+384+4*c);
            preset_parts(g_gdata+r+72,out);
            return out->car[0]!=0;
        }
        p+=8+(long)size;
    }
    return 0;
}
/* The design with this catalogue hash in a car's VINYLS.BIN: its place in the list as load_vinyl_catalog counts it, from 1. */
static int vinyl_find(const unsigned char *data,long len,const char *car,uint32_t hash,char name[32],uint32_t *key) {
    static uint32_t keys[4096];size_t prefix=strlen(car)+1;int place=0;
    int raw=data?n2_car_tex_keys(data,len,keys,4096):0;
    for(int i=0;i<raw;i++) {
        if(!n2_car_tex_name_by_key(data,len,keys[i],name,32))continue;
        place++;
        if(strlen(name)>prefix && shop_hash(name+prefix)==hash){*key=keys[i];return place;}
    }
    return 0;
}

/* How many colours of its own choosing a design takes, by its catalogue hash. */
static int shop_vinyl_remap(uint32_t hash) {
    static ShopVinyl known[1024];static int n=-1;
    if(n<0)n=shop_catalog_vinyls(g_gdata,g_glen,known,1024);
    for(int k=0;k<n;k++)if(known[k].hash==hash)return known[k].remap;
    return 0;
}

/* The wheels of a rival's preset, in the size of the car they go on. */
static void load_preset_rims(const char *dataroot,const PresetCar *preset,CarSwitchCandidate *v) {
    if(!preset->rim_style)return;
    char path[1024];long len=0,tlen=0;static uint32_t keys[512];
    snprintf(path,sizeof path,"%s/CARS/WHEELS/GEOMETRY_%s.BIN",dataroot,preset->rim);
    unsigned char *data=n2_read_file(path,&len);
    snprintf(path,sizeof path,"%s/CARS/WHEELS/TEXTURES.BIN",dataroot);
    unsigned char *tex=n2_read_file(path,&tlen);
    int n=tex?n2_car_tex_keys(tex,tlen,keys,512):0;
    load_rim_style(data,len,keys,n,preset->rim_style,&v->rims,&v->rim_gpu,&v->nrim,tex,tlen,&v->rim_tex,&v->rim_mode,v->profile.wheel_r);
    free(data);free(tex);
}

/* One model per opponent of the event about to start. Rivals the event names a car for drive it; the others take
   different ones of the installed racing cars, SUVs only in SUV races and only there. A model already in its
   slot stays loaded. */
static void load_event_cars(const char *dataroot,char names[][64],int nnames,const char *player_car,
        const RaceAiSourceEvent *event,int suv,int field,unsigned seed,
        CarSwitchCandidate *visual,GpuMesh *wheels,char loaded[][64],float paint[][3]) {
    int used[256]={0};if(nnames>256)nnames=256;
    static ShopColour colour[120];
    int gloss=shop_catalog_colours(g_gdata,g_glen,SHOP_CAT_PAINT,"GLOSS",colour,60);
    int colours=gloss+shop_catalog_colours(g_gdata,g_glen,SHOP_CAT_PAINT,"METAL",colour+gloss,60);
    for(int k=0;k<field;k++) {
        char want[64]="";PresetCar preset={0};ShopColour own;
        int named=event && k<event->count && preset_car(event->driver[k].preset_hash,&preset);
        if(named)snprintf(want,sizeof want,"%s",preset.car);
        if(!named || !shop_catalog_find_colour(g_gdata,g_glen,preset.paint,&own)) {   /* any gloss or metallic paint */
            if(colours)own=colour[(seed*37u+(unsigned)k*53u)%(unsigned)colours];
            else {own=(ShopColour){0};own.rgb[k%3]=216;own.rgb[(k+1)%3]=64;}
        }
        for(int c=0;c<3;c++)paint[k][c]=(float)own.rgb[c]/255.0f*PAINT_GAIN;
        if(!named) {
            want[0]=0;
            for(int turn=0;turn<2 && !want[0];turn++) {   /* the second time round a car may be there twice */
                int start=nnames?(int)((seed+(unsigned)k*7919u)%(unsigned)nnames):0;
                for(int j=0;j<nnames && !want[0];j++) {
                    int at=(start+j)%nnames;
                    if((!turn && (used[at] || !strcmp(names[at],player_car))) ||
                       shop_cam_is_suv(names[at])!=(suv!=0) || !car_is_player(names[at]))continue;
                    used[at]=1;snprintf(want,sizeof want,"%s",names[at]);
                }
            }
        }
        char fit[64];snprintf(fit,sizeof fit,"%.40s %08x",want,named?event->driver[k].preset_hash:0u);   /* a rival's car is not the stock one */
        if(want[0] && !strcmp(loaded[k],fit))continue;
        car_switch_release(visual+k);loaded[k][0]=0;
        if(wheels[k].vbo.id) {
            rhi_buffer_destroy(wheels[k].vbo);rhi_buffer_destroy(wheels[k].nbo);rhi_buffer_destroy(wheels[k].ibo);
            memset(wheels+k,0,sizeof wheels[k]);
        }
        if(!want[0])continue;
        g_visual_parts=named?preset.parts:NULL;
        load_traffic_visuals(dataroot,&want,1,visual+k,wheels+k,1,"opponent");
        g_visual_parts=NULL;
        if(visual[k].gpu)snprintf(loaded[k],64,"%s",fit);
        if(visual[k].gpu && named)load_preset_rims(dataroot,&preset,visual+k);
        if(visual[k].gpu && named && preset.vinyl) {   /* the design it wears */
            char path[1024],design[32];snprintf(path,sizeof path,"%s/CARS/%s/VINYLS.BIN",dataroot,want);
            long len=0;unsigned char *data=n2_read_file(path,&len);uint32_t key=0;N2Tex tex={0};
            float rgb[3][3]={{1,1,1},{0,0,0},{.6f,.1f,.1f}};
            for(int c=0;c<3;c++)if(shop_catalog_find_colour(g_gdata,g_glen,preset.colour[c],&own))
                for(int a=0;a<3;a++)rgb[c][a]=(float)own.rgb[a]/255.0f;
            if(vinyl_find(data,len,want,preset.vinyl,design,&key) &&
               vinyl_texture(data,len,design,key,shop_vinyl_remap(preset.vinyl),(const float(*)[3])rgb,&tex)) {
                visual[k].vinyl=upload_tex_keyed(key,"VINYLS",&tex);
                if(visual[k].vinyl.id)render_texture_clamp(visual[k].vinyl);
                printf("opponent %d: %s wears %s\n",k,want,design);
            }
            free(tex.rgb);free(tex.alpha);free(tex.dxt);free(data);
        }
    }
}

/* Rachel's 350Z as its preset has it: green, with her design, tint, wide body, parts and rims. */
static void loan_car_look(const char *dataroot,Garage *g) {
    PresetCar preset;ShopColour paint;GarageFit *f;
    shop_prices_load(dataroot);
    if(!preset_car(shop_hash("DDAY_PLAYER_CAR"),&preset) || strcmp(preset.car,CAREER_LOAN_CAR) ||
       !(f=garage_fit(g,CAREER_LOAN_CAR)))return;
    if(shop_catalog_find_colour(g_gdata,g_glen,preset.paint,&paint)) {
        f->paint_on=1;for(int c=0;c<3;c++)f->paint[c]=(float)paint.rgb[c]/255.0f;
    }
    char path[1024],design[32];uint32_t key;long len=0;
    snprintf(path,sizeof path,"%s/CARS/%s/VINYLS.BIN",dataroot,preset.car);
    unsigned char *data=n2_read_file(path,&len);
    int place=vinyl_find(data,len,preset.car,preset.vinyl,design,&key);free(data);
    if(place)f->vinyl=place;
    f->spec[SPEC_TINT]=3;   /* Medium Black */
    for(int p=0;p<N2_PART_COUNT && p<GARAGE_PARTS;p++)if(preset.parts[p])f->parts[p]=preset.parts[p];
    for(int b=0;g_dbg.wheel_brands && b<g_dbg.wheel_brand_n;b++)
        if(preset.rim_style && !strcmp(g_dbg.wheel_brands[b],preset.rim)){f->wheel_brand=b;f->wheel_style=preset.rim_style;}
    printf("Career: the borrowed %s in %s with %s\n",preset.car,paint.name,place?design:"no design");
}

static void clear_car_vinyl(void) {
    rhi_texture_destroy(g_car_vinyl_tex);g_car_vinyl_tex=(RhiTexture){0};
    free(g_vinyl_data);g_vinyl_data=NULL;g_vinyl_len=0;
    g_dbg.vinyl_names=g_vinyl_names;g_dbg.vinyl_count=0;g_dbg.vinyl_current=0;
    g_dbg.vinyl_request=-1;g_dbg.vinyl_catalog_request=0;g_dbg.vinyl_catalog_ready=0;
    g_dbg.vinyl_status[0]=0;
}

/* Enumerate once per car on demand, using the same names as --vinyl list. */
static void load_vinyl_catalog(const char *root,const char *car) {
    if(g_dbg.vinyl_catalog_ready)return;
    char path[1024];snprintf(path,sizeof path,"%s/CARS/%s/VINYLS.BIN",root,car);
    g_vinyl_data=n2_read_file(path,&g_vinyl_len);
    int raw=g_vinyl_data?n2_car_tex_keys(g_vinyl_data,g_vinyl_len,g_vinyl_keys,4096):0;
    g_dbg.vinyl_names=g_vinyl_names;g_dbg.vinyl_count=0;
    for(int i=0;i<raw;i++) {
        int out=g_dbg.vinyl_count;
        if(n2_car_tex_name_by_key(g_vinyl_data,g_vinyl_len,g_vinyl_keys[i],
                                  g_vinyl_names[out],sizeof g_vinyl_names[out])) {
            g_vinyl_keys[out]=g_vinyl_keys[i];g_dbg.vinyl_count++;
        }
    }
    shop_prices_load(root);
    static ShopVinyl known[1024];int nknown=shop_catalog_vinyls(g_gdata,g_glen,known,1024);
    size_t prefix=strlen(car)+1;
    for(int i=0;i<g_dbg.vinyl_count;i++) {
        g_vinyl_info[i]=(ShopVinyl){.kind=-1};
        if(strlen(g_vinyl_names[i])<=prefix)continue;
        uint32_t hash=shop_hash(g_vinyl_names[i]+prefix);
        for(int k=0;k<nknown;k++)if(known[k].hash==hash){g_vinyl_info[i]=known[k];break;}
    }
    vinyl_colours_load();
    g_dbg.vinyl_catalog_ready=1;g_dbg.vinyl_catalog_request=0;
    if(!g_dbg.vinyl_count)snprintf(g_dbg.vinyl_status,sizeof g_dbg.vinyl_status,
                                  "No vinyl designs are available for this car.");
}

/* Upload before replacing the current decal so failed choices keep it intact. */
static int select_car_vinyl(int choice) {
    if(choice<0 || choice>g_dbg.vinyl_count)return 0;
    RhiTexture next={0};
    if(choice) {
        N2Tex tex={0};
        float rgb[3][3]={{.98f,.98f,.98f},{.02f,.02f,.02f},{.63f,.06f,.06f}};
        for(int c=0;c<3;c++)if(g_dbg.vinyl_col[c]>=0 && g_dbg.vinyl_col[c]<g_vinyl_colours)
            for(int k=0;k<3;k++)rgb[c][k]=(float)g_vinyl_colour[g_dbg.vinyl_col[c]].rgb[k]/255.0f;
        int loaded=vinyl_texture(g_vinyl_data,g_vinyl_len,g_vinyl_names[choice-1],g_vinyl_keys[choice-1],
                                 g_vinyl_info[choice-1].kind>=0?g_vinyl_info[choice-1].remap:0,(const float(*)[3])rgb,&tex);
        if(loaded)next=upload_tex_keyed(g_vinyl_keys[choice-1],"VINYLS",&tex);
        free(tex.rgb);free(tex.alpha);free(tex.dxt);
        if(!next.id) {
            if(next.id)rhi_texture_destroy(next);
            snprintf(g_dbg.vinyl_status,sizeof g_dbg.vinyl_status,
                     "Could not load this vinyl. The current design was kept.");
            return 0;
        }
        render_texture_clamp(next);
    }
    rhi_texture_destroy(g_car_vinyl_tex);g_car_vinyl_tex=next;
    g_dbg.vinyl_current=choice;g_dbg.vinyl_status[0]=0;
    return 1;
}

static Stage1Drive g_stage1;
static int g_stage1_requested;
/* S5-11 world contact source. The scene selects the support height/normal; the
 * collision polygon selected at the same query point supplies the contact's
 * surface ID (attribute byte, identity over 0..28). The collision view follows
 * world.neighborhood across resident/track switches; no-pack and no-polygon
 * paths keep the fixed default ID. */
typedef struct {
    const N2Scene *scene; const UG2TrackCollision *collision;
    const Stage1Drive *drive; const PhysRideState *ride; const int *ride_ready;
} Stage5WorldSource;
static Stage5WorldSource g_stage5_world;
static CtGround stage5_world_query(void *user,const float q[3],int wheel) {
    const Stage5WorldSource *src=user;const N2Scene *scene=src->scene;WGroundHit hit;
    const CtCar *car=&src->drive->contacts.car;
    float down=fmaxf(-car->axle[wheel/2].lower,PHYS_RIDE_REACH_DOWN);
    if(src->ride_ready && *src->ride_ready)down=fmaxf(down,phys_ride_reach_down(src->ride,1/PHYS_TICKRATE));
    float wheel_z=q[2]-car->radius[wheel];
    int found=world_wheel_support(scene,q[0],q[1],wheel_z,
        PHYS_RIDE_REACH_UP,down,&hit,NULL,NULL)!=WSURF_NONE;
    CtGround result={.found=found,.surface=CT_SURFACE_ID_DEFAULT,.normal={0,0,1}};
    if(found){
        result.height=hit.z;memcpy(result.normal,hit.normal,sizeof result.normal);
        /* S5-11.1: the hit polygon's stored attribute is the ID verbatim; the
         * domain check rejects >28 instead of indexing an undefined row. */
        int id=ct_surface_id(ug2_tc_surface_attribute(src->collision,q[0],q[1],
                                                      wheel_z,PHYS_RIDE_REACH_UP,down));
        if(id>=0)result.surface=id;
    }
    return result;
}

#include "tyre_fx_draw.h"

/* Tire marks (docs/cleanroom-driving-physics/tire-marks/, src/tire_marks.*).
 * The store is fixed-capacity and lives for the whole session (TM-10.1). */
static TmStore g_tm;
static TmVehicle g_tm_player;
static float g_tm_width[4]={.22f,.22f,.22f,.22f};   /* tyre widths; replaced from the car record */
static long g_tm_frame;
static RhiTexture g_tm_tex[TM_TEX_COUNT];
static GpuMesh g_tm_mesh;
/* TM-4: ground height under a probe at wheel-centre height (same query family as contact). */
static int tm_world_ground(void *user,int wheel,float x,float y,float z,float *height) {
    const N2Scene *scene=user;WGroundHit hit;
    const CtCar *car=&g_stage1.contacts.car;
    float down=fmaxf(-car->axle[wheel/2].lower,PHYS_RIDE_REACH_DOWN);
    if(world_wheel_support(scene,x,y,z-car->radius[wheel],PHYS_RIDE_REACH_UP,down,&hit,NULL,NULL)==WSURF_NONE)return 0;
    *height=hit.z;return 1;
}
/* Sphere against the six clip planes of a column-major MVP (TM-11.4 box tests, TM-U12). */
static int tm_mvp_frustum(void *user,const float c[3],float r) {
    const float *m=user;
    for(int plane=0;plane<6;plane++) {
        float sign=plane&1?1.0f:-1.0f;int row=plane>>1;
        float a=m[3]+sign*m[row],b=m[7]+sign*m[4+row],cc=m[11]+sign*m[8+row],d=m[15]+sign*m[12+row];
        float n=sqrtf(a*a+b*b+cc*cc);if(n<1e-9f)continue;
        if((a*c[0]+b*c[1]+cc*c[2]+d)/n<-r)return 0;
    }
    return 1;
}
/* Load the three mark textures (TM-1.3) from GLOBAL/InGameCommon.bun. A texture
 * that cannot be found leaves its strips stored but never drawn (TM-1.2). */
static void tm_load_textures(const char *dataroot) {
    char path[1024];snprintf(path,sizeof path,"%s/GLOBAL/InGameCommon.bun",dataroot);
    long length=0;unsigned char *data=n2_read_file(path,&length);
    for(int t=TM_TEX_ROAD;t<TM_TEX_COUNT;t++) {
        if(g_tm_tex[t].id){rhi_texture_destroy(g_tm_tex[t]);g_tm_tex[t]=(RhiTexture){0};}
        if(!data)continue;
        N2Tpk tpk=n2_tpk_open(data,length);N2Tex tex={0};
        /* TM-15.5: the shared pack reader's greedy 0x11 skip eats the first palette entry of these
           textures (0x11,0x11,0x11,0x7f); restore the 0x80-aligned payload start. */
        for(int b=0;b<tpk.nblk;b++)tpk.blk[b].dbase=tm_payload_base(data,tpk.blk[b].dbase);
        if(n2_tpk_decode(data,length,tpk,tm_texture_hash(t),&tex)) {
            g_tm_tex[t]=upload_tex_keyed(tm_texture_hash(t),NULL,&tex);
            /* TM-15.3: wrap addressing in U and V = the default sampler of upload_tex (no clamp). */
        }
        free(tex.rgb);free(tex.alpha);free(tex.dxt);free(tpk.blk);
    }
    free(data);
}

/* Dynamic pose exports for existing camera/HUD presentation only. No value
 * here is fed back into suspension or body integration. */
static void stage5_export_ride(const Stage1Drive*s,const float origin[3],PhysRideState*r){
 const ResBasis*b=&s->motion.axes;r->z=origin[2];r->vz=s->body.velocity[2];r->pitch=atan2f(b->forward[2],hypotf(b->forward[0],b->forward[1]));r->roll=atan2f(b->lateral[2],b->up[2]);r->pitch_rate=-(float)res_dot(s->motion.omega,b->lateral);r->roll_rate=(float)res_dot(s->motion.omega,b->forward);r->body_roll=0;r->contact_mask=s->contacts.exported_mask;
 for(int i=0;i<4;i++)r->compression[i]=s->contacts.wheel[i].travel;
}


static void stage1_presentation(const Stage1Drive *s,int *gear,int *changing) {
    const Drivetrain *d=&s->drivetrain;
    *gear=stage1_drive_gear(s);g_engine.target_rpm=stage1_drive_rpm(s);
    g_engine.load=d->throttle*d->throttle_mult;
    *changing=d->gear!=d->target_gear || d->mode==DRV_CLUTCH_DISENGAGING || d->mode==DRV_CLUTCH_OPEN;
}


/* Creates the pause menu with everything it needs: the genuine pause resources and the graphics
 * settings the Options entry edits (SPEC_GUI). Every place that creates the menu goes through here, so
 * the normal game path and the --pause-shot capture show the same entries (SPEC_GUI_ART 2.2).
 * The situation is the career free-roam pause (Return to Explore Mode, Options, Replay, Quit to Main
 * Menu): this host exposes no race lifecycle (restart / leave race) and no replay data, so the race
 * entries and an enabled Replay are not offered; the catalogue itself covers every context. */

/* TRACKMAP4000 covers L4RA only; races elsewhere still get their own maps. */
static void city_map_apply(Hud *hud, const N2Scene *scene, const WorldCity *city, const char *track, int size) {
    hud_set_map_source(hud, scene, city->nav, city->nnav, city->adjstart, city->adjlist, size);
    if (!strcmp(track, "STREAML4RA")) hud_request_city_map(hud);
}

/* Does the event author its own BARRIERS_<id> group? Every shipped event does,
 * and those placements are real scenery; the inferred closure guides then only
 * drew a second, invented fence across courses such as the 4311 stadium. */
static int event_has_authored_barriers(const char *troot, const char *track, int event) {
    static char cached_track[64]; static int cached_event = -1, cached = 0;
    if (event == cached_event && !strcmp(track, cached_track)) return cached;
    snprintf(cached_track, sizeof cached_track, "%s", track);
    cached_event = event; cached = 0;
    const char *stem = !strncmp(track, "STREAM", 6) ? track + 6 : track;
    char path[1200];
    snprintf(path, sizeof path, "%s/%.*s.BUN", troot,
             (int)(strstr(stem, ".BUN") ? strstr(stem, ".BUN") - stem : (long)strlen(stem)), stem);
    long len = 0;
    unsigned char *data = n2_read_file(path, &len);
    WGTable table;
    if (data && wg_open_file(data, (size_t)len, &table)) cached = wg_event_group_present(&table, event);
    free(data);
    return cached;
}

/* The saved graphics settings. The pause menu loads its own copy lazily, so
 * startup reads the store here. */
static StGraphics graphics_from_store(void) {
    StRegStore store; StGraphics gfx;
    st_gfx_defaults(&gfx);
    gfx.v[ST_GFX_MOTION_BLUR] = 1;   /* on until the menu's own detection or a saved choice says otherwise */
    if (st_reg_open_default(&store) == ST_OK) { st_gfx_load(&store, &gfx); st_reg_close(&store); }
    return gfx;
}

/* Full Screen Anti-Aliasing: level 0 off, 1 = 4 samples, 2 = 8. Until the option worked every saved file held 0
 * without anyone having chosen it, so 0 counts only beside FSAA_CHOSEN; before that, and with nothing saved, the
 * detected preset's level 1. */
#define FSAA_CHOSEN "OpenUG2_FSAA"
static int fsaa_samples(int level) { return level <= 0 ? 0 : level == 1 ? 4 : 8; }
static int fsaa_saved_level(StRegStore *s) {
    uint32_t v;
    if (!st_reg_exists(s, FSAA_CHOSEN) || !st_reg_exists(s, "g_PerformanceLevel") || !st_reg_get_dword(s, "g_FSAALevel", &v)) return 1;
    return v > 2 ? 2 : (int)v;
}
static int fsaa_startup_samples(void) {
    StRegStore store; int level = 1;
    if (st_reg_open_default(&store) == ST_OK) { level = fsaa_saved_level(&store); st_reg_close(&store); }
    return fsaa_samples(level);
}

/* The window sizes Display offers: the retail six and the common wide ones that fit the desktop, and the present
 * size when it is none of them. A chosen size is kept beside the retail settings, whose list has no wide sizes. */
#define SIZE_W "OpenUG2_Width"
#define SIZE_H "OpenUG2_Height"
#define VSYNC_CHOSEN "OpenUG2_VSync"   /* as FSAA_CHOSEN: earlier files hold 0 without anyone having chosen it */
static struct { int w[16], h[16], sel, at; char name[16][16]; OmText text[16]; OmHostRow row; } g_size;
static void window_sizes(SDL_Window *win) {
    static const int list[][2] = { {640,480}, {800,600}, {1024,768}, {1280,720}, {1280,960}, {1280,1024}, {1600,900}, {1600,1200},
                                   {1920,1080}, {2560,1440}, {3840,2160} };
    int w, h, n = 0, have = 0, display = SDL_GetWindowDisplayIndex(win); SDL_DisplayMode d;
    SDL_GetWindowSize(win, &w, &h);
    if (g_size.row.ntext && g_size.w[g_size.sel] == w && g_size.h[g_size.sel] == h) return;
    if (SDL_GetDesktopDisplayMode(display < 0 ? 0 : display, &d)) { d.w = w; d.h = h; }
    for (size_t i = 0; i <= sizeof list / sizeof *list; i++) {
        int last = i == sizeof list / sizeof *list, lw = last ? w : list[i][0], lh = last ? h : list[i][1];
        int here = lw == w && lh == h;
        if (last ? have : !here && (lw > d.w || lh > d.h)) continue;
        if (here) { have = 1; g_size.sel = g_size.at = n; }
        g_size.w[n] = lw; g_size.h[n] = lh;
        snprintf(g_size.name[n], sizeof g_size.name[n], "%dx%d", lw, lh);
        g_size.text[n] = (OmText){ 0, g_size.name[n] }; n++;
    }
    g_size.row = (OmHostRow){ 0xA9A76BBAu, "Resolution", g_size.text, n, &g_size.sel };
}
static int size_saved(int *w, int *h) {
    StRegStore s; uint32_t a = 0, b = 0;
    if (st_reg_open_default(&s) != ST_OK) return 0;
    int ok = st_reg_get_dword(&s, SIZE_W, &a) && st_reg_get_dword(&s, SIZE_H, &b) && a >= 64 && a <= 7680 && b >= 64 && b <= 4320;
    st_reg_close(&s);
    if (ok) { *w = (int)a; *h = (int)b; }
    return ok;
}
static int vsync_saved(void) {
    StRegStore s; uint32_t v = 1;
    if (st_reg_open_default(&s) != ST_OK) return 1;
    if (!st_reg_exists(&s, VSYNC_CHOSEN) || !st_reg_get_dword(&s, VSYNC_CHOSEN, &v)) v = 1;
    st_reg_close(&s);
    return v != 0;
}

/* Which cars the front end's filters My Cars and Career Cars hold. */
static void quick_car_flags(MmCar *c, int n, const Career *career, int career_on) {
    for (int k = 0; k < n; k++) {
        char name[32], key[48]; shop_key_text(name, sizeof name, c[k].name); snprintf(key, sizeof key, "CAR/%s", name);
        c[k].career = career_on && career_owns(career, key);
        c[k].custom = garage_find(&g_custom, c[k].name) != NULL;
    }
}

/* Car reflection, car shadow and road reflection from the settings. A command-line
 * --vehicle-quality or --[no-]road-reflections keeps its value. */
static void apply_detail_policy(DetailPolicy p, int vehicle_explicit, int road_explicit) {
    if (!p.apply) return;
    if (!vehicle_explicit) {
        g_dbg.car_reflection_rate = p.car_reflection_rate;
        g_dbg.car_reflection_detail = p.car_reflection_detail;
        g_dbg.car_shadow_quality = p.car_shadow;
    }
    if (!road_explicit) g_dbg.road_reflections = p.road_reflections;
    g_dbg.road_reflection_quality = p.road_reflection_quality;
    g_dbg.room_reflections = p.room_reflections;
}

/* The installed region scene ("STREAM<region>") whose routes hold race event `id`; 0 when none does. */
static int event_region(const char *troot, char (*tracks)[64], int ntrack, int id, char *out, size_t cap) {
    for (int k = 0; k < ntrack; k++) {
        if (strncmp(tracks[k], "STREAM", 6)) continue;
        char path[1200]; snprintf(path, sizeof path, "%s/ROUTES%s/Paths%d.bin", troot, tracks[k] + 6, id);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        fclose(f); snprintf(out, cap, "%s", tracks[k]);
        return 1;
    }
    return 0;
}

/* The region table's circuit flag of an event (0x3414C, as world.c reads it); every Paths file of a region holds
   the whole table, so one is kept while the region stays the same. */
static int event_circuit(const char *troot, const char *region, int id) {
    static char have[64]; static unsigned char *d; static long len;
    if (strcmp(have, region)) {
        char path[1200]; snprintf(path, sizeof path, "%s/ROUTES%s/Paths%d.bin", troot, region + 6, id);
        free(d); len = 0; d = n2_read_file(path, &len);
        snprintf(have, sizeof have, "%s", region);
    }
    N2Leaf leaf[4]; int nl = 0;
    if (d) n2_find_leaves(d, 0, len, 0x0003414cu, leaf, &nl, 4);
    for (int l = 0; l < nl; l++)
        for (long at = leaf[l].off; at + 272 <= leaf[l].off + leaf[l].size; at += 272)
            if ((d[at] | d[at+1] << 8) == id) return d[at+3] != 0;
    return 0;
}

typedef struct { PostRace *postrace; int open; } PostRaceFilter;
static int postrace_filter(void *user, const SDL_Event *event, SDL_Window *window, uint32_t pad_edge) {
    PostRaceFilter *filter = user;
    (void)pad_edge;
    if (!filter->open) return 0;
    pr_event(filter->postrace, event, window);
    return 1;
}

/* 1 when the region's markers hold a backward starting grid for event `id` (0x34146, as world.c reads it). */
static int event_reversible(const char *troot, const char *region, int id) {
    static char have[64]; static unsigned char *d; static long len;
    if (strcmp(have, region)) {
        char path[1200]; snprintf(path, sizeof path, "%s/ROUTES%s/TrackPosMarkersAll.bin", troot, region + 6);
        free(d); len = 0; d = n2_read_file(path, &len);
        snprintf(have, sizeof have, "%s", region);
    }
    N2Leaf leaf[4]; int nl = 0;
    if (d) n2_find_leaves(d, 0, len, 0x00034146u, leaf, &nl, 4);
    for (int l = 0; l < nl; l++)
        for (long at = leaf[l].off + 8; at + 48 <= leaf[l].off + leaf[l].size; at += 48) {
            uint32_t name, track; memcpy(&name, d + at + 8, 4); memcpy(&track, d + at + 36, 4);
            if (name == 0x8f90f7bfu && track == (uint32_t)id) return 1;
        }
    return 0;
}

#include "local_player.h"
#include "split_result_policy.h"
static CxInput g_cx;                                     /* key/button bindings (Controls screen) and joysticks */
static PauseMenu *pause_menu_build(const char *dataroot, StGraphics *gfx, StGfxCaps *caps, StRegStore *store, int *store_open) {
    PauseMenu *pm = pause_menu_create(dataroot);
    if (!pm) return NULL;
    st_gfx_defaults(gfx);
    const RhiCaps *rc = rhi_caps();
    st_gfx_caps_full(caps, 1 + (rc->max_samples >= 4) + (rc->max_samples >= 8));   /* off, 4x, 8x */
    *store_open = st_reg_open_default(store) == ST_OK;
    if (*store_open && st_reg_exists(store, "g_PerformanceLevel")) st_gfx_load(store, gfx);
    else {   /* nothing saved: the first run's detected values (settings SPEC 4.5), not zeros that switch effects off */
        OmConfig hw; om_config_default(&hw, OM_CTX_INGAME);
        st_gfx_autodetect(gfx, caps, st_perf_level(hw.cpu_mhz, hw.gpu_score), hw.gpu_score);
    }
    gfx->v[ST_GFX_VSYNC] = vsync_saved();
    if (*store_open && !st_reg_exists(store, FSAA_CHOSEN)) {   /* from here on the saved level is the player's */
        gfx->v[ST_GFX_FSAA] = 1;
        if (st_reg_exists(store, "g_PerformanceLevel")) st_reg_set_dword(store, "g_FSAALevel", 1);
        st_reg_set_dword(store, FSAA_CHOSEN, 1);
    }
    st_gfx_clamp(gfx, caps);
    pause_menu_set_options(pm, gfx, caps, *store_open ? store : NULL);
    pause_menu_set_controls(pm, &g_cx);                  /* fifth hub entry, if every original resource is present */
    PauseContext pc;
    pe_context_default(&pc);
    pause_menu_set_context(pm, &pc);
    return pm;
}

/* --import-save: writes career.sav and garage.sav, which the start-up below then loads as usual. */
static int import_original_save(const char *save, const char *dataroot) {
    char career[512], garage[512], cars[64][64]; int sel = 0, missing = 0; SaveImport in;
    const char *why = "there is no config folder";
    if (career_path(career, sizeof career)) {
        char *slash = strrchr(career, '/');
        snprintf(garage, sizeof garage, "%.*sgarage.sav", (int)(slash + 1 - career), career);
        cam_mkdir_parents(career);
        why = save_import_run(save, career, garage, cars, res_list_cars(dataroot, cars, 64, "", &sel), &in, &missing);
    }
    if (why) { fprintf(stderr, "Import: %s: %s\n", save, why); return 0; }
    printf("Import: $%lld and %d car(s) from %s (%d not installed)\n", (long long)in.money, in.ncars - missing, save, missing);
    return 1;
}

/* What the pause menu offers: free roam's entries, or a race's with Restart and, in the career, Return to Explore
   Mode. Once the race is decided neither is left (the menu's special race state has no such entries). */
static void pause_menu_say_where(PauseMenu *pm, int racing, int decided, int quick) {
    PauseContext pc;
    pe_context_default(&pc);
    if (racing) {
        pc.race = decided ? PE_RACE_SPECIAL : 1; pc.substate4 = !decided;   /* the questions that name the lost progress */
        if (quick) pc.mode = 2u;   /* not the career: no way to explore from here */
    }
    pause_menu_set_context(pm, &pc);
}

int main(int argc, char **argv) {
    collide_walls_selftest();
    phys_selftest();
    world_ground_selftest();
    audio_selftest();
    /* Point at your own NFSU2 install/data directory (contains TRACKS/, CARS/).
       Usage: nfsu2 [DATA_DIR | --path DATA_DIR] [options]
         --path DATA_DIR  game data directory (positional DATA_DIR also accepted)
         --drivetrain     opt in to stock Stage-1/2/3/4/5 drivetrain (docs/DRIVETRAIN.md)
         --drivetrain-trace FILE  record manual driving diagnostics to CSV
         --car NAME       car folder under CARS/ (default HUMMER)
         --track NAME     STREAM .BUN under TRACKS/ (default STREAML4RA).
                          The bundles overlap as route/event supersets; ALL is
                          not a supported playable open-world composition.
         --circuit PATH   circuit Paths .bin under TRACKS/ (default ROUTESL4RF/Paths4602.bin)
         --shot out.png   render one frame and exit
         --pause-shot     include authored pause UI in --shot (requires genuine UI resources)
         --pause-ui-ms T  UI-only elapsed phase for capture (default 800 ms)
         --pause-events S deterministic timed UI events, e.g. 800:Right,880:Left
         --pause-off FILE save same-frame frozen scene-only pair before UI
         --pause-reference capture independent populated authored reference with UI replay
         --resolution WxH window/render size (default 1920x1080; also used by audits)
         --carinfo CAR    dump CAR's part list + texture catalog and exit (GL-free)
         --world2         legacy alias; instance world is automatic for one STREAM
         --scenery-preview free|EVENT  load-time event-only scenery test (world2 capture/audit only)
         --sky PROFILE    authored sky: night (default), sunrise, or sunset
         --spawn start|X,Y  developer override for the automatic authored spawn
         --resident-sync  diagnostic control: prepare replacements synchronously
         --ai-drive-audit PREFIX  input-only sprint route audit; requires --event
         --follow-roam-ai  follow the first free-roam AI's simulated body and wheels
         --resident-realtime  pace resident/AI drive audits at approximately 60 Hz
         --heading DEG    requested --world2 heading; fixed car heading for --shot evidence
         --shot-yaw DEG   fixed horizontal camera yaw for --shot (overrides --heading)
         --shot-pitch DEG fixed camera elevation for --shot (positive = above)
         --dev-flame 0|1  diagnostic: hide/force exhaust flames at a fixed capture pose
         --shot-empty     hide world batches for isolated vehicle captures
         --camera OPT     start with camera option 0..4 (Bumper Hood Close Far SuperFar); not saved
         --look-back      hold look-back on for the whole run (captures)
         --projection P   gameplay camera projection: wide (default, Hor+ above 4:3) or original
         --chase D,H      chase-camera distance/height in metres (e.g. 9,1.8)
         --vehicle-quality low|medium|high  paint/glass detail and reflections
         --no-paint-shine  disable streetlight highlights on vehicle paint
         --rain 0..1      rain intensity (visual only)
         --wetness 0..1   road wetness, independent of rain
         --weather-quality low|medium|high  rain density / wet highlights / scene reflections
         --road-reflections  opt in to expensive scene reflections (default off)
         --no-road-reflections  keep surface sheen without scene reflections
         --world-cull-off  diagnostic: submit offscreen world batches
         --hud            draw the in-game player HUD (on by default; --no-hud hides it)
         --no-drivetrain  use the classic physics instead of the stock drivetrain (on by default)
         --map-detail N   minimap size: 512 (retail, default), 1024, 2048 or 4096
         --no-map-cache   bake minimaps every run; ignore OpenUG2Cache
         --lighting MODE  original (projected headlight pool, as the original
                          game; default) or modern (per-pixel beams with shadows)
         --no-career      do not keep a bank balance or write career.sav
         --touch / --no-touch  enable or disable on-screen driving controls
         --no-menu        start in free roam, without the title and main menu
         --two-players    Quick Race Street X: start with Players set to 2
         --menu N         capture front-end screen N (0 title, 1 main menu, 2 career);
                          --menu-keys KEYS then presses l r e(nter) b(ack), one every 10 frames
         --shop-open N    capture with the nearest shop's menu open on category N
                          (-1 shows the category list, where --shop-pick M moves M
                          along it); --shop-pick M then buys
                          or fits item M of that category; --shop-click X,Y[:X,Y]
                          then clicks at those 640x480 points (the button bar)
         --import-save F  start the career from a save of the original PC game: its
                          money and bought cars; an existing career is kept
         --unlock-all     every shop item for sale regardless of career progress
         --hud-mph        enable the player HUD with imperial speed units
         --hud-fitted L   which parts the HUD treats as fitted: nos,turbo | none
         --hud-fit P      widescreen HUD fitment, a project policy (not original
                          behaviour): wide (default) hangs the left/right HUD
                          groups off the screen edges when the aspect is wider
                          than 4:3; 4:3 keeps the whole HUD in a centred 4:3 frame
         --hud-inferred-redline  opt-in inferred redline trim (spec C1-5)
         --hud-no-shift-indicator  hide the shift-up icon (default on at a shift
                          RPM 500 below the gearbox upshift point; set 7 H)
         --hud-no-shift-flash    draw the shift-up icon steadily lit (no ~1 Hz flash)
         --hud-nos-level         opt-in inferred NOS level arc (C3-4; needs a level)
         --hud-nos-glow          opt-in N2O glow label, played when nitrous starts (E3)
         --hud-glyph-half-texel-inset  compatibility setting: inset glyph sampling by
                          half a texel (default off; set 8 G6 samples edge to edge)
         --hud-dest X,Y   set a navigation destination at startup (headless
                          equivalent of clicking the minimap)
         --hud-preview    --hud plus labelled sample values for readouts with
                          no live system yet: career free-roam Bank balance,
                          pending message (top-left widget mail/highlight) and
                          a nitrous tank that drains while N is held and
                          refills slowly (feeds --hud-nos-level). Normal runs
                          show none of these. Free roam supplies the career
                          free-roam context, so the top-left widget idles.
         --devui          open the ImGui developer menu at launch (make debug)
         --collision-walls show current collision wall candidate faces in 3D
         --collision-source legacy|bun select static walls (default: bun)
         --instance-audit print instance/world/support diagnostics and exit GL-free
         --tex-overrides DIR  replace textures with user DDS files from DIR
                          (docs/TEXTURE_OVERRIDES.md); off by default
         --no-tex-overrides  ignore --tex-overrides
         --tex-override-budget MiB  GPU memory cap for overrides (default 1536) */
    const char *import_save = NULL;   /* a save of the original game to start a career from */
    const char *dataroot = ".", *shot = NULL, *objdump = NULL, *carinfo = NULL;
    int render_width = 1920, render_height = 1080, resolution_set = 0;
    const char *xaudit = NULL;   /* --transform-audit REGION: GL-free placement forensics */
    float shotyaw = 1e9f;        /* --shot-yaw DEG: fixed capture heading (M132) */
    float shotpitch = 0.0f;      /* --shot-pitch DEG: camera elevation */
    int shotyaw_set = 0, shot_empty = 0;
    /* --chase D,H: chase-camera distance/height override for reproducible
       captures; --devui opens the ImGui inspector so `--shot` can grab it. */
    float chase_d = -1.0f, chase_h = -1.0f;
    int arg_cam_opt = -1, arg_look_back = 0;   /* --camera OPT / --look-back (captures) */
    int arg_cam_projection = CAM_PROJ_DEFAULT; /* --projection original|wide (SPEC 7.1) */
    /* --hud: the stage-8 player HUD. Opt-in, independent of the `1` developer
       overlay toggle, and it replaces the diagnostic overlay rather than
       stacking on top of it. --hud-preview additionally fills the readouts
       that have no live system with clearly-labelled sample values. */
    int hud_opt = 1, hud_preview_opt = 0, hud_dest_set = 0;   /* --no-hud turns it off */
    int career_opt = 1;   /* --no-career: no bank balance, no career.sav */
    int touch_opt = 0;       /* --touch: on-screen driving controls */
    TouchControls touch;
    TcDraw *touch_draw = NULL;
    int menu_opt = 1;        /* --no-menu: straight into free roam, no front end */
    int two_players_opt = 0;
    int menu_screen_opt = -1;   /* --menu N [--menu-keys KEYS]: capture front-end screen N (0 title, 1 main, 2 career) */
    const char *menu_keys_opt = NULL;   /* then these presses, one every 10 frames: l r e(nter) b(ack) */
    int msaa_opt = -1;       /* --msaa N: samples per pixel, 0 off; without it the saved setting */
    int shop_open_opt = -3;  /* --shop-open N: capture with the nearest shop open (see the frame loop) */
    int shop_pick_opt = -1;  /* --shop-pick N: then buy or fit item N of that category */
    float shop_click_opt[4] = { -1, -1, -1, -1 };   /* --shop-click X,Y[:X,Y]: then clicks at those 640x480 points */
    int drivetrain_explicit = 0, drivetrain_off = 0;          /* --drivetrain / --no-drivetrain */
    int hud_imperial = 0;
    int hud_skin = 0;
    int hud_fitted_set = 0, hud_fitted_nos = 0, hud_fitted_turbo = 0;
    HudSettings hud_settings; hud_default_settings(&hud_settings);
    float hud_dest[2] = { 0.0f, 0.0f };
    /* M132-R diagnostics. tier: 0 = baseline (old fixed 700 m, no vista),
       1 = ordinary (fog-derived range, no vista), 2 = full (range + vista). */
    int tier = 1;   /* production default: ordinary. full is opt-in (M132-R2) */
    int sky_profile = N2_SKY_NIGHT;
    int sky_profile_explicit = 0;
    const char *poseshot = NULL; /* --pose-shot PREFIX: freeze the production
                                    start pose and capture four yaws there */
    float posefrac = -1.0f;      /* --pose-frac F: seed the SAME first-safe
                                    start-line search F of the way round the
                                    authored route, so a sample pose is a real
                                    route waypoint on supported road (M133) */
    float poseseed[2] = {0,0};   /* --pose-seed X Y: run the SAME safe-road
                                    selector from an explicit seed, so two
                                    builds can be compared at one pose (M133) */
    int markrepair = 0;          /* --mark-repaired (M133): diagnostic highlight */
    int nansweep = 0;            /* --nan-sweep (M133-R): scan every emitted
                                    mesh in the loaded region(s) for a non-
                                    finite or out-of-N2_VERT_SANE vertex */
    int lodcensus = 0;           /* --lod-census (M133): structural detail-tier census */
    int lsaudit = 0;             /* --local-scene-audit (M133): source->screen
                                    attribution for everything near the car */
    int citypose = 0;            /* --city-pose: seed the existing safe-road
                                    selector at the built-up centroid */
    const char *sshot = NULL;    /* --shot-static: deterministic region-local world capture */
    int passmode = 0;            /* --shot-static-pass: 0 full, 1 opaque, 2 glow, 3 sky */
    int passbatch = -1, passbatch2 = -1;   /* opaque:N or opaque:A-B -- sky + that range (M79) */
    const char *sspawn = NULL;   /* --static-spawn-audit TRACK (M80) */
    const char *sstack = NULL; float stx = 0, sty = 0;   /* --surface-stack TRACK X Y (M81) */
    int bcensus = 0;   /* --bundle-census (M84) */
    int gconf = 0;     /* --ground-conflict (M85): cross-bundle ground control */
    int poverlap = 0;  /* --pair-overlap (M86): ordered bundle-pair overlap matrix */
    int erefs = 0;     /* --event-refs (M87): event -> bundle reference census */
    const char *daudit = NULL;  /* --drive-audit PREFIX (M88): scripted interactive drive */
    const char *raudit = NULL;  /* --race-audit PREFIX (M89): menu -> Enter -> countdown -> race */
    const char *ai_drive_audit = NULL; /* input-only route follower; reuses RA evidence */
    int follow_roam_ai = 0; /* ride along with the first simulated traffic car */
    const char *perf_csv = NULL;  /* --perf-csv FILE: per-frame section timings */
    int world_cull_off = 0; /* diagnostic A/B, never changes loading or shadows */
    int perf_still = 0;           /* --perf-still: no --shot auto-throttle */
    int collision_source = WCOLLISION_BUN;
    float perf_orbit = 0.0f;      /* --perf-orbit RAD: orbit camera step per frame */
    N2Path ai_drive_path = {0}; AiDrive ai_drive = {0}; int ai_audit_complete = 0;
    int facecensus = 0;  /* --face-census (M131): wall-face vertical span histogram */
    int slaudit = 0;   /* --startline-audit (M91): every route waypoint x every ROAD layer */
    const char *smaudit = NULL; uint32_t smkey = 0;  /* --smear-audit PREFIX TEXKEYHEX (M98) */
    const char *tpkrec = NULL; uint32_t tpkkey = 0;  /* --tpk-record PREFIX KEYHEX (M99) */
    const char *vinyl_want = NULL;   /* --vinyl NAME|list: pick from the car's own
                                   catalogue. Stock cars ship with NO vinyl, so
                                   the default is none. */
    const char *matdump = NULL, *matmesh = NULL;     /* --mesh-material PREFIX NAME (M100) */
    int fbcensus = 0;   /* --fallback-census (M102): who still takes the old path */
    int camat = 0; float camx = 0, camy = 0;   /* --cam-at X Y: aim a static capture */
    const char *b02probe = NULL;   /* --b02-probe NAME (M104): stride/field search */
    const char *shaudit = NULL;    /* --showcase-audit PREFIX [X Y] (M106) */
    int cprobe = 0; float cpx = 0, cpy = 0;   /* --cover-probe X Y (M110v) */
    const char *wprobe = NULL; float wpx = 0, wpy = 0, wpz = 0; int wpzset = 0;
    int gaudit = 0;   /* --grid-audit EVENTID (M118) */
    int rband = 0;    /* --rail-band (M119): whole-region rail-predicate survey */
    int rtrace = 0;   /* --race-trace (M120): gate targeting + route forensics */
    int fleetc = 0;   /* --fleet-census (M121): measured geometry of every car */
    const char *vcmpA = NULL, *vcmpB = NULL;   /* --vehicle-compare A B (M121) */
    int shovr = 0; float shx = 0, shy = 0;
    const char *baudit = NULL, *bmesh = NULL;   /* --batch-audit REGION MESHNAME */
    int vcensus = 0;   /* --vista-census: measure every region's backdrop candidates */
    int mapaudit = 0;  /* --map-audit: texture resolution + production distance-cull census */
    float vthresh = 3000.0f;   /* --vista-census [METRES]: candidate XY-span floor */
    int rendermode = 0, daylight = 0;   /* --rendermode 0..3 / --daylight: headless F3 matrix */
    int world2 = 1, world2_explicit = 0, instance_audit = 0;
    int resident_audit = 0;
    const char *resident_route_audit = NULL;
    const char *resident_drive_audit = NULL;  /* M151: physics-driven boundary audit */
    int resident_sync = 0; /* M154 synchronous A/B control; production prepares off-thread */
    int resident_realtime = 0;
    /* M145 diagnostic: after the resident-route-audit's two swaps complete,
       teleport within the still-active resident (no new swap) to an exact
       X,Y,HEADING pose and capture one more frame. Production resident
       builder/draw loop only; adds no new load path. */
    int resident_route_hold_set = 0;
    float resident_route_hold[3] = {0.0f, 0.0f, 0.0f};
    float resident_audit_radius = 0.0f, resident_audit_xy[2] = {0.0f, 0.0f};
    int scenery_event = 0, scenery_preview_set = 0;
    int world2_spawn_set = 0, world2_heading_set = 0;
    float world2_spawn_xy[2] = {0, 0}, world2_heading_deg = 0.0f;
    const char *carname = "HUMMER", *trackname = "STREAML4RA";
    int car_opt_set = 0;   /* --car given: the garage's last driven car does not override it */
    const char *drive_trace_path = NULL;
    const char *circuit = "ROUTESL4RF/Paths4602.bin"; int explicit_circuit = 0;
    int want_event_id = 0;   /* --event <id>: boot straight into a race event */
    int want_backward = 0;   /* --reverse: that event the other way round */
    int map_detail_opt = 0;  /* --map-detail: 512 (retail, default), 1024, 2048 or 4096 */
    int map_cache_opt = 1;   /* --no-map-cache: bake every run */
    int vehicle_quality_explicit = 0, road_reflections_explicit = 0;  /* CLI beats saved settings */
    int lighting_opt = -1;   /* --lighting original|modern; -1 is the default, original */
    int dev_flame = -1; /* diagnostic override; normal runs use the nitrous state */
    int shotframes = 40;     /* --frames N: how long --shot drives before the grab */
    int shotframes_set = 0;
    int pause_shot = 0, pause_reference=0;
    float pause_ui_ms=800;
    const char *pause_off=NULL,*pause_events=NULL;
    const char *tex_override_dir = NULL;   /* --tex-overrides DIR: HD DDS overrides (off by default) */
    int tex_override_off = 0, tex_override_budget = 0;
    int want_laps = 2;       /* --laps N: race distance for --event */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--path")) {
            if (i+1 >= argc || !argv[i+1][0] || !strncmp(argv[i+1], "--", 2)) {
                fprintf(stderr, "--path requires a data directory\n"); return 2;
            }
            dataroot = argv[++i];
        }
        else if (!strcmp(argv[i], "--shot") && i+1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--pause-shot")) pause_shot = 1;
        else if (!strcmp(argv[i], "--pause-ui-ms") && i+1<argc) pause_ui_ms=(float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--pause-events") && i+1<argc) pause_events=argv[++i];
        else if (!strcmp(argv[i], "--pause-off") && i+1<argc) pause_off=argv[++i];
        else if (!strcmp(argv[i], "--pause-reference")) {pause_reference=1;pause_shot=1;}
        else if (!strcmp(argv[i], "--resolution")) {
            char extra;
            if (i+1 >= argc ||
                strspn(argv[i+1],"0123456789x") != strlen(argv[i+1]) ||
                sscanf(argv[i+1],"%4dx%4d%c",&render_width,&render_height,&extra) != 2 ||
                render_width < 64 || render_width > 7680 ||
                render_height < 64 || render_height > 4320) {
                fprintf(stderr,"--resolution requires WIDTHxHEIGHT (64..7680 x 64..4320)\n");
                return 2;
            }
            i++; resolution_set = 1;
        }
        else if (!strcmp(argv[i], "--car")     && i+1 < argc) { carname = argv[++i]; car_opt_set = 1; }
        else if (!strcmp(argv[i], "--reverse")) want_backward = 1;
        else if (!strcmp(argv[i], "--event")   && i+1 < argc) want_event_id = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames")  && i+1 < argc) { shotframes = atoi(argv[++i]); shotframes_set = 1; }
        else if (!strcmp(argv[i], "--laps")    && i+1 < argc) want_laps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--track")   && i+1 < argc) trackname = argv[++i];
        else if (!strcmp(argv[i], "--circuit") && i+1 < argc) { circuit = argv[++i]; explicit_circuit = 1; }
        else if (!strcmp(argv[i], "--objdump") && i+1 < argc) objdump = argv[++i];
        else if (!strcmp(argv[i], "--carinfo") && i+1 < argc) carinfo = argv[++i];
        else if (!strcmp(argv[i], "--transform-audit") && i+1 < argc) xaudit = argv[++i];
        else if (!strcmp(argv[i], "--batch-audit") && i+2 < argc) { baudit = trackname = argv[++i]; bmesh = argv[++i]; }
        else if (!strcmp(argv[i], "--rendermode") && i+1 < argc) rendermode = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--vinyl") && i+1 < argc) vinyl_want = argv[++i];
        else if (!strcmp(argv[i], "--texture-detail") && i+1 < argc)
            g_dbg.tex_detail = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--vehicle-quality")) {
            if(i+1>=argc){fprintf(stderr,"--vehicle-quality expects low, medium or high\n");return 2;}
            const char *q=argv[++i];
            if(!strcmp(q,"low")){dbg_set_vehicle_quality(&g_dbg,0);vehicle_quality_explicit=1;}
            else if(!strcmp(q,"medium")){dbg_set_vehicle_quality(&g_dbg,1);vehicle_quality_explicit=1;}
            else if(!strcmp(q,"high")){dbg_set_vehicle_quality(&g_dbg,2);vehicle_quality_explicit=1;}
            else {fprintf(stderr,"--vehicle-quality expects low, medium or high\n");return 2;}
        }
        else if (!strcmp(argv[i], "--no-paint-shine")) g_dbg.paint_shine=0;
        else if (!strcmp(argv[i], "--world-cull-off")) world_cull_off=1;
        else if (!strcmp(argv[i], "--road-reflections")) {g_dbg.road_reflections=1;road_reflections_explicit=1;}
        else if (!strcmp(argv[i], "--no-road-reflections")) {g_dbg.road_reflections=0;road_reflections_explicit=1;}
        else if (!strcmp(argv[i], "--weather-quality")) {
            if(i+1>=argc){fprintf(stderr,"--weather-quality expects low, medium or high\n");return 2;}
            const char *q=argv[++i];
            if(!strcmp(q,"low"))g_dbg.weather_quality=0;
            else if(!strcmp(q,"medium"))g_dbg.weather_quality=1;
            else if(!strcmp(q,"high"))g_dbg.weather_quality=2;
            else {fprintf(stderr,"--weather-quality expects low, medium or high\n");return 2;}
        }
        else if (!strcmp(argv[i], "--rain") || !strcmp(argv[i], "--wetness")) {
            int rain=!strcmp(argv[i],"--rain"); char *end=NULL;
            if(i+1>=argc){fprintf(stderr,"weather option expects 0..1\n");return 2;}
            float v=strtof(argv[++i],&end);
            if(end==argv[i] || *end || !isfinite(v) || v<0 || v>1){
                fprintf(stderr,"weather option expects 0..1\n");return 2;
            }
            if(rain)g_dbg.rain_intensity=v; else g_dbg.road_wetness=v;
        }
        else if (!strcmp(argv[i], "--daylight")) daylight = 1;
        else if (!strcmp(argv[i], "--sky") && i+1 < argc) {
            const char *s = argv[++i];
            sky_profile_explicit = 1;
            sky_profile = n2_sky_profile_parse(s);
            if (sky_profile < 0) {
                fprintf(stderr, "unknown --sky '%s' -- expected sunrise, sunset, or night\n", s);
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--shot-static") && i+1 < argc) sshot = argv[++i];
        else if (!strcmp(argv[i], "--beam")) {
            if(i+1>=argc){fprintf(stderr,"--beam expects low, high or off\n");return 2;}
            const char *beam=argv[++i];
            if(!strcmp(beam,"low"))g_dbg.headlight_mode=0;
            else if(!strcmp(beam,"high"))g_dbg.headlight_mode=1;
            else if(!strcmp(beam,"off"))g_dbg.headlight_mode=2;
            else {fprintf(stderr,"--beam expects low, high or off\n");return 2;}
        }
        else if (!strcmp(argv[i], "--shot-yaw") && i+1 < argc) {
            shotyaw = (float)atof(argv[++i]) * 3.14159265f / 180.0f;
            shotyaw_set = 1;
        }
        else if (!strcmp(argv[i], "--shot-pitch") && i+1 < argc)
            shotpitch = (float)atof(argv[++i]) * 3.14159265f / 180.0f;
        else if (!strcmp(argv[i], "--shot-empty")) shot_empty = 1;
        else if (!strcmp(argv[i], "--camera") && i+1 < argc) {
            arg_cam_opt = atoi(argv[++i]);
            if (arg_cam_opt < 0 || arg_cam_opt >= CAM_NOPT) {
                fprintf(stderr, "--camera expects 0..4\n"); return 2;
            }
        }
        else if (!strcmp(argv[i], "--look-back")) arg_look_back = 1;
        else if (!strcmp(argv[i], "--projection") && i+1 < argc) {
            arg_cam_projection = cam_projection_policy_by_name(argv[++i]);
            if (arg_cam_projection < 0) {
                fprintf(stderr, "--projection expects original or wide\n"); return 2;
            }
        }
        else if (!strcmp(argv[i], "--chase") && i+1 < argc) {
            if (sscanf(argv[++i], "%f,%f", &chase_d, &chase_h) != 2 ||
                chase_d < 1.0f || chase_d > 400.0f ||
                chase_h < 0.2f || chase_h > 300.0f) {
                /* The upper end is for --shot-yaw/--shot-pitch capture only:
                   a defect that spans a whole district does not fit in a
                   60 m chase frame. Gameplay never asks for these. */
                fprintf(stderr, "--chase expects DISTANCE,HEIGHT in metres "
                        "(1..400, 0.2..300), e.g. --chase 9,2.6\n");
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--dev-flame")) {
            if (i+1 >= argc || (strcmp(argv[i+1], "0") && strcmp(argv[i+1], "1"))) {
                fprintf(stderr, "--dev-flame requires 0 or 1\n"); return 2;
            }
            dev_flame = argv[++i][0] == '1';
        }
        else if (!strcmp(argv[i], "--devui")) g_devui = 1;
        else if (!strcmp(argv[i], "--collision-walls")) g_dbg.wall_show = 1;
        else if (!strcmp(argv[i], "--collision-source")) {
            if(i+1>=argc || (strcmp(argv[i+1],"legacy") && strcmp(argv[i+1],"bun"))) {
                fprintf(stderr,"--collision-source requires legacy or bun\n");return 1;
            }
            collision_source=!strcmp(argv[++i],"bun")?WCOLLISION_BUN:WCOLLISION_LEGACY;
        }
        else if (!strcmp(argv[i], "--tier") && i+1 < argc) {
            const char *t = argv[++i];
            if      (!strcmp(t, "baseline")) tier = 0;
            else if (!strcmp(t, "ordinary")) tier = 1;
            else if (!strcmp(t, "full"))     tier = 2;
            else { fprintf(stderr, "unknown --tier '%s' -- expected one of:\n"
                           "  baseline   fixed 700 m world range, no vistas\n"
                           "  ordinary   fog-derived world range (default)\n"
                           "  full       ordinary + backdrop vistas "
                           "[EXPERIMENTAL: known opaque-sheet artifacts]\n", t);
                   return 2; }
        }
        else if (!strcmp(argv[i], "--pose-shot") && i+1 < argc) poseshot = argv[++i];
        else if (!strcmp(argv[i], "--city-pose")) citypose = 1;
        else if (!strcmp(argv[i], "--struct-pose")) citypose = 2;
        else if (!strcmp(argv[i], "--repair-pose")) citypose = 3;
        else if (!strcmp(argv[i], "--pose-seed") && i+2 < argc) {
            citypose = 4; poseseed[0] = (float)atof(argv[++i]);
            poseseed[1] = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--mark-repaired")) markrepair = 1;
        else if (!strcmp(argv[i], "--pose-frac") && i+1 < argc)
            posefrac = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--local-scene-audit")) lsaudit = 1;
        else if (!strcmp(argv[i], "--tex-audit")) g_world_texaudit = 1;
        else if (!strcmp(argv[i], "--tex-overrides") && i+1 < argc) tex_override_dir = argv[++i];
        else if (!strcmp(argv[i], "--no-tex-overrides")) tex_override_off = 1;
        else if (!strcmp(argv[i], "--tex-override-budget") && i+1 < argc)
            tex_override_budget = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--lod-census")) lodcensus = 1;
        else if (!strcmp(argv[i], "--nan-sweep")) nansweep = 1;
        else if (!strcmp(argv[i], "--local-scene-objects")) lsaudit = 2;
        else if (!strcmp(argv[i], "--static-spawn-audit") && i+1 < argc) sspawn = trackname = argv[++i];
        else if (!strcmp(argv[i], "--surface-stack") && i+3 < argc) {
            sstack = trackname = argv[++i]; stx = (float)atof(argv[++i]); sty = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--shot-static-pass") && i+2 < argc) {
            const char *pm = argv[++i]; sshot = argv[++i];
            if (!strncmp(pm, "opaque:", 7)) {
                passmode = 1; passbatch = atoi(pm + 7);
                const char *dash = strchr(pm + 7, '-');
                passbatch2 = dash ? atoi(dash + 1) : passbatch;
            }
            else passmode = !strcmp(pm,"opaque") ? 1 : !strcmp(pm,"glow") ? 2 :
                            !strcmp(pm,"sky")    ? 3 : 0;
            if (strcmp(pm,"full") && passmode == 0)
                fprintf(stderr, "shot-static-pass: unknown pass '%s', using full\n", pm);
        }
        else if (!strcmp(argv[i], "--bundle-census")) bcensus = 1;
        else if (!strcmp(argv[i], "--ground-conflict")) gconf = 1;
        else if (!strcmp(argv[i], "--pair-overlap")) poverlap = 1;
        else if (!strcmp(argv[i], "--event-refs")) erefs = 1;
        else if (!strcmp(argv[i], "--drive-audit") && i+1 < argc) daudit = argv[++i];
        else if (!strcmp(argv[i], "--race-audit")  && i+1 < argc) raudit = argv[++i];
        else if (!strcmp(argv[i], "--ai-drive-audit")) {
            if (i+1 >= argc || argv[i+1][0]=='-') {
                fprintf(stderr,"--ai-drive-audit requires an output prefix\n"); return 2;
            }
            ai_drive_audit = argv[++i];
        }
        else if (!strcmp(argv[i], "--follow-roam-ai")) follow_roam_ai = 1;
        else if (!strcmp(argv[i], "--perf-csv") && i+1 < argc) perf_csv = argv[++i];
        else if (!strcmp(argv[i], "--perf-still")) perf_still = 1;
        else if (!strcmp(argv[i], "--traffic-cull-off")) g_dbg.traffic_cull_off = 1;
        else if (!strcmp(argv[i], "--perf-orbit") && i+1 < argc) perf_orbit = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--traffic") && i+1 < argc) {
            g_dbg.traffic_target = atoi(argv[++i]);   /* clamped each frame, like the slider */
        }
            else if (!strcmp(argv[i], "--face-census")) facecensus = 1;
        else if (!strcmp(argv[i], "--startline-audit")) slaudit = 1;
        else if (!strcmp(argv[i], "--fallback-census")) { fbcensus = 1; n2_m102 = 1; }
        else if (!strcmp(argv[i], "--rail-census")) world_rail_census = 1;
        else if (!strcmp(argv[i], "--grid-audit") && i+1 < argc) gaudit = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--rail-band")) rband = 1;
        else if (!strcmp(argv[i], "--race-trace")) rtrace = 1;
        else if (!strcmp(argv[i], "--fleet-census")) fleetc = 1;
        else if (!strcmp(argv[i], "--vehicle-compare") && i+2 < argc) {
            vcmpA = argv[++i]; vcmpB = argv[++i]; }
        else if (!strcmp(argv[i], "--wall-probe") && i+3 < argc) {
            wprobe = argv[++i]; wpx = (float)atof(argv[++i]); wpy = (float)atof(argv[++i]);
            if (i+1 < argc && (isdigit((unsigned char)argv[i+1][0]) ||
                               ((argv[i+1][0]=='-' || argv[i+1][0]=='+') &&
                                (isdigit((unsigned char)argv[i+1][1]) || argv[i+1][1]=='.')) ||
                               argv[i+1][0]=='.'))
                { wpz = (float)atof(argv[++i]); wpzset = 1; } }
        else if (!strcmp(argv[i], "--cover-probe") && i+2 < argc) {
            cprobe = 1; cpx = (float)atof(argv[++i]); cpy = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--showcase-audit") && i+1 < argc) {
            shaudit = argv[++i];
            if (i+2 < argc && (argv[i+1][0] == '-' ? isdigit((unsigned char)argv[i+1][1])
                                                   : isdigit((unsigned char)argv[i+1][0]))) {
                shovr = 1; shx = (float)atof(argv[++i]); shy = (float)atof(argv[++i]);
            }
            raudit = shaudit;   /* reuse the menu-camera frame at rshot == 2 */
        }
        else if (!strcmp(argv[i], "--b02-probe") && i+1 < argc) {
            b02probe = argv[++i]; fbcensus = 1; n2_m102 = 1; }
        else if (!strcmp(argv[i], "--drivetrain")) { g_stage1_requested = 1; drivetrain_explicit = 1; }
        else if (!strcmp(argv[i], "--no-drivetrain")) drivetrain_off = 1;
        else if (!strcmp(argv[i], "--no-hud")) hud_opt = -1;
        else if (!strcmp(argv[i], "--no-career")) career_opt = 0;
        else if (!strcmp(argv[i], "--import-save") && i+1 < argc) import_save = argv[++i];
        else if (!strcmp(argv[i], "--shop-open") && i+1 < argc) shop_open_opt = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--touch")) touch_opt = 1;
        else if (!strcmp(argv[i], "--no-touch")) touch_opt = 0;
        else if (!strcmp(argv[i], "--no-menu")) menu_opt = 0;
        else if (!strcmp(argv[i], "--msaa") && i+1 < argc) msaa_opt = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--two-players")) two_players_opt = 1;
        else if (!strcmp(argv[i], "--menu") && i+1 < argc) menu_screen_opt = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--menu-keys") && i+1 < argc) menu_keys_opt = argv[++i];
        else if (!strcmp(argv[i], "--shop-pick") && i+1 < argc) shop_pick_opt = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--unlock-all")) g_unlock_all = 1;
        else if (!strcmp(argv[i], "--shop-click") && i+1 < argc) sscanf(argv[++i], "%f,%f:%f,%f", &shop_click_opt[0], &shop_click_opt[1], &shop_click_opt[2], &shop_click_opt[3]);
        else if (!strcmp(argv[i], "--drivetrain-trace")) {
            if(i+1>=argc || !argv[i+1][0] || argv[i+1][0]=='-') {
                fprintf(stderr,"--drivetrain-trace requires a CSV file path\n");return 2;
            }
            drive_trace_path=argv[++i];g_stage1_requested=1;drivetrain_explicit=1;
        }
        else if (!strcmp(argv[i], "--hud")) hud_opt = 1;
        else if (!strcmp(argv[i], "--hud-skin") && i + 1 < argc) {
            char *end = NULL;
            long requested = strtol(argv[++i], &end, 10);
            hud_skin = end && !*end && requested >= 0 && requested <= 10 ? (int)requested : 0;
            hud_opt = 1;
        }
        else if (!strcmp(argv[i], "--hud-mph")) { hud_opt = 1; hud_imperial = 1; }
        /* Opt-in, explicitly labelled inferred/provisional HUD settings from
           the approved capture amendments. All default off except the shift
           icon, which set 7 (H3) makes default on; its switches turn it off. */
        else if (!strcmp(argv[i], "--hud-inferred-redline")) { hud_opt = 1; hud_settings.inferred_redline = 1; }
        else if (!strcmp(argv[i], "--hud-shift-indicator")) { hud_opt = 1; hud_settings.shift_indicator = 1; } /* now the default; kept for old command lines */
        else if (!strcmp(argv[i], "--hud-no-shift-indicator")) { hud_opt = 1; hud_settings.shift_indicator = 0; }
        else if (!strcmp(argv[i], "--hud-no-shift-flash")) { hud_opt = 1; hud_settings.shift_flash = 0; }
        else if (!strcmp(argv[i], "--hud-nos-level")) { hud_opt = 1; hud_settings.inferred_nos_level = 1; }
        else if (!strcmp(argv[i], "--hud-nos-glow")) { hud_opt = 1; hud_settings.nos_glow = 1; }
        else if (!strcmp(argv[i], "--hud-fit") && i + 1 < argc) {
            int fit = ha_fit_parse(argv[++i]);
            if (fit < 0) { fprintf(stderr, "--hud-fit expects wide or 4:3\n"); return 2; }
            hud_opt = 1; hud_settings.fit_policy = fit;
        }
        else if (!strcmp(argv[i], "--hud-glyph-half-texel-inset")) { hud_opt = 1; hud_settings.glyph_half_texel_inset = 1; } /* set 8 G6 item 4 */
        /* --hud-fitted nos,turbo | none: override which performance parts the
           HUD believes are FITTED. The engine cannot yet report this (the
           performance shop models power curves and transmission only), so
           this exists to exercise the show/hide rule. It changes what is
           DRAWN, never a telemetry value. */
        else if (!strcmp(argv[i], "--hud-fitted") && i+1 < argc) {
            const char *v = argv[++i];
            hud_fitted_set = 1;
            long vn = (long)strlen(v);
            hud_fitted_nos   = n2_icontains((const unsigned char *)v, vn, "nos")   ||
                               n2_icontains((const unsigned char *)v, vn, "NOS");
            hud_fitted_turbo = n2_icontains((const unsigned char *)v, vn, "turbo") ||
                               n2_icontains((const unsigned char *)v, vn, "TURBO");
        }
        /* --hud-dest X,Y: set a navigation destination at startup. The
           production path is a click on the minimap, which a headless capture
           cannot perform; this drives the SAME g_dbg.gps_request the click
           does, so the arrow under test is the shipped one. */
        else if (!strcmp(argv[i], "--hud-dest") && i+1 < argc) {
            if (sscanf(argv[++i], "%f,%f", &hud_dest[0], &hud_dest[1]) == 2)
                hud_dest_set = 1;
            else { fprintf(stderr, "--hud-dest expects X,Y\n"); return 2; }
        }
        else if (!strcmp(argv[i], "--hud-preview")) { hud_opt = 1; hud_preview_opt = 1; }
        else if (!strcmp(argv[i], "--no-map-cache")) map_cache_opt = 0;
        else if (!strcmp(argv[i], "--lighting")) {
            const char *mode = i+1 < argc ? argv[++i] : "";
            if (!strcmp(mode, "original")) lighting_opt = 1;
            else if (!strcmp(mode, "modern")) lighting_opt = 0;
            else { fprintf(stderr, "--lighting requires original or modern\n"); return 2; }
        }
        else if (!strcmp(argv[i], "--map-detail")) {
            int value = i+1 < argc ? atoi(argv[++i]) : 0;
            if (value != 512 && value != 1024 && value != 2048 && value != 4096) {
                fprintf(stderr, "--map-detail requires 512, 1024, 2048 or 4096\n"); return 2;
            }
            map_detail_opt = value == 512 ? 0 : value;
        }
        else if (!strcmp(argv[i], "--cam-at") && i+2 < argc) {
            camat = 1; camx = (float)atof(argv[++i]); camy = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--mesh-material") && i+2 < argc) {
            matdump = argv[++i]; matmesh = argv[++i]; }
        else if (!strcmp(argv[i], "--tpk-record") && i+2 < argc) {
            tpkrec = argv[++i]; tpkkey = (uint32_t)strtoul(argv[++i], NULL, 16); }
        else if (!strcmp(argv[i], "--smear-audit") && i+2 < argc) {
            smaudit = argv[++i]; smkey = (uint32_t)strtoul(argv[++i], NULL, 16);
            raudit = smaudit;   /* reuse the M89 menu->Enter->countdown path */
        }
        else if (!strcmp(argv[i], "--vista-census")) { vcensus = 1;
            if (i+1 < argc && argv[i+1][0] >= '0' && argv[i+1][0] <= '9') vthresh = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--map-audit")) mapaudit = 1;
        else if (!strcmp(argv[i], "--world2")) { world2 = 1; world2_explicit = 1; }
        else if (!strcmp(argv[i], "--resident-audit")) {
            if (i+3 >= argc) {
                fprintf(stderr, "--resident-audit requires RADIUS X Y\n");
                return 2;
            }
            char *end = NULL;
            resident_audit_radius = strtof(argv[++i], &end);
            if (!end || *end || !isfinite(resident_audit_radius) ||
                resident_audit_radius <= 0.0f) {
                fprintf(stderr, "invalid --resident-audit radius '%s'\n", argv[i]);
                return 2;
            }
            for (int axis = 0; axis < 2; axis++) {
                end = NULL;
                resident_audit_xy[axis] = strtof(argv[++i], &end);
                if (!end || *end || !isfinite(resident_audit_xy[axis])) {
                    fprintf(stderr, "invalid --resident-audit coordinate '%s'\n", argv[i]);
                    return 2;
                }
            }
            resident_audit = 1;
        }
        else if (!strcmp(argv[i], "--resident-route-audit") && i+1 < argc)
            resident_route_audit = argv[++i];
        else if (!strcmp(argv[i], "--resident-drive-audit") && i+1 < argc)
            resident_drive_audit = argv[++i];
        else if (!strcmp(argv[i], "--resident-sync")) resident_sync = 1;
        else if (!strcmp(argv[i], "--resident-realtime")) resident_realtime = 1;
        else if (!strcmp(argv[i], "--resident-route-hold") && i+3 < argc) {
            resident_route_hold_set = 1;
            resident_route_hold[0] = (float)atof(argv[++i]);
            resident_route_hold[1] = (float)atof(argv[++i]);
            resident_route_hold[2] = (float)atof(argv[++i]);
        }
        else if (!strcmp(argv[i], "--scenery-preview")) {
            scenery_preview_set = 1;
            if (i+1 >= argc) {
                fprintf(stderr,"--scenery-preview requires free or a positive event id\n");return 2;
            }
            const char *p=argv[++i];
            if (!strcmp(p,"free")) scenery_event=-1;
            else {
                unsigned value=0;
                if (!*p) {fprintf(stderr,"empty scenery event\n");return 2;}
                for (;*p;p++) {
                    if (*p<'0'||*p>'9'||value>6553) {
                        fprintf(stderr,"invalid scenery event (expected free or 1..65535)\n");return 2;
                    }
                    value=value*10+(unsigned)(*p-'0');
                }
                if (!value||value>65535) {fprintf(stderr,"invalid scenery event\n");return 2;}
                scenery_event=(int)value;
            }
        }
        else if (!strcmp(argv[i], "--instance-audit")) instance_audit = 1;
        else if (!strcmp(argv[i], "--spawn")) {
            if (i+1 >= argc || !strncmp(argv[i+1], "--", 2)) {
                fprintf(stderr, "missing operand for --spawn (expected start or X,Y)\n");
                return 2;
            }
            const char *value = argv[++i];
            int spawn_kind = world_spawn_parse(value, world2_spawn_xy);
            if (spawn_kind == WORLD_SPAWN_INVALID) {
                fprintf(stderr, "invalid --spawn '%s' (expected start or X,Y)\n", value);
                return 2;
            }
            world2_spawn_set = spawn_kind == WORLD_SPAWN_EXPLICIT;
        }
        else if (!strcmp(argv[i], "--heading")) {
            if (i+1 >= argc || !strncmp(argv[i+1], "--", 2)) {
                fprintf(stderr, "missing operand for --heading (expected degrees)\n");
                return 2;
            }
            char *end = NULL;
            world2_heading_deg = strtof(argv[++i], &end);
            if (!end || *end || !isfinite(world2_heading_deg)) {
                fprintf(stderr, "invalid --heading '%s'\n", argv[i]);
                return 2;
            }
            world2_heading_set = 1;
        }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            printf("Usage: nfsu2 [DATA_DIR | --path DATA_DIR] [options]\n"
                   "DATA_DIR is your NFSU2 data folder (contains TRACKS/, CARS/, GLOBAL/).\n"
                   "Options are described in README.md (\"Run\") and docs/DEVELOPER_GUIDE.md.\n");
            return 0;
        }
        /* An unrecognised option, or a value option given last without its
           value, must not silently become the data directory. */
        else if (argv[i][0] == '-') {
            fprintf(stderr, "unknown option or missing value: %s (see --help)\n", argv[i]);
            return 2;
        }
        else dataroot = argv[i];
    }
    if (chase_d > 0.0f) { g_dbg.chase_distance = chase_d; g_dbg.chase_height = chase_h; }
    /* Closed-circuit loading still uses the verified route/world path. Keep an
       explicit --circuit working while free roam and sprint events use the
       instance-driven neighborhood by default. */
    if (explicit_circuit && !world2_explicit) world2 = 0;
    if (!strcmp(trackname, "ALL")) {
        if (world2_explicit) {
            fprintf(stderr, "--world2 cannot compose --track ALL; select one STREAM bundle\n");
            return 2;
        }
        world2 = 0; /* explicit legacy research union */
    }
    if ((world2_spawn_set || world2_heading_set) && !world2) {
        fprintf(stderr, "--spawn/--heading require one STREAM bundle\n");
        return 2;
    }
    /* The stock drivetrain and the HUD are on by default. Audits and captures keep
       their recorded physics unless --drivetrain is asked for explicitly. */
    if (hud_opt < 0) hud_opt = 0;
    if (drivetrain_off) { g_stage1_requested = 0; drivetrain_explicit = 0; }
    else if (!drivetrain_explicit &&
             !(daudit || raudit || ai_drive_audit || resident_drive_audit || resident_route_audit ||
               resident_audit || poseshot || shaudit || sshot || sspawn || sstack || smaudit ||
               baudit || tpkrec || matdump))
        g_stage1_requested = 1;
    if (scenery_preview_set &&
        (!world2 || (!instance_audit && !shot) || sshot || sspawn || sstack ||
         want_event_id || daudit || raudit || poseshot || shaudit)) {
        fprintf(stderr,"--scenery-preview needs one STREAM with --instance-audit or --shot; "
                       "not interactive/race/alternate-spawn modes\n");
        return 2;
    }
    if (instance_audit && !world2) {
        fprintf(stderr, "--instance-audit requires one STREAM bundle\n");
        return 2;
    }
    if (resident_audit && !world2) {
        fprintf(stderr, "--resident-audit requires one STREAM bundle\n");
        return 2;
    }
    if (follow_roam_ai && (!world2 || want_event_id || sshot || poseshot ||
                           world2_heading_set || raudit || daudit || ai_drive_audit)) {
        fprintf(stderr,"--follow-roam-ai requires free roam in one STREAM bundle, "
                       "without another drive controller or --heading\n");
        return 2;
    }
    if (resident_audit && want_event_id) {
        fprintf(stderr, "--resident-audit is free-roam only; --event is not supported\n");
        return 2;
    }
    if (resident_route_audit && !world2) {
        fprintf(stderr, "--resident-route-audit requires one STREAM bundle\n");
        return 2;
    }
    if (resident_route_audit && want_event_id) {
        fprintf(stderr, "--resident-route-audit is free-roam only; --event is not supported\n");
        return 2;
    }
    if (resident_drive_audit && !world2) {
        fprintf(stderr, "--resident-drive-audit requires one STREAM bundle\n");
        return 2;
    }
    if (resident_drive_audit && want_event_id) {
        fprintf(stderr, "--resident-drive-audit is free-roam only\n");
        return 2;
    }
    if (resident_realtime && !resident_drive_audit && !ai_drive_audit) {
        fprintf(stderr, "--resident-realtime requires --resident-drive-audit or --ai-drive-audit\n");
        return 2;
    }
    if (ai_drive_audit) {
        if (!world2 || !want_event_id || strncmp(trackname,"STREAM",6) ||
            raudit || daudit || shot || sshot || poseshot || shaudit ||
            resident_route_audit || resident_drive_audit || world2_spawn_set ||
            world2_heading_set || explicit_circuit || scenery_preview_set ||
            (shotframes_set && shotframes<=0)) {
            fprintf(stderr,"--ai-drive-audit needs one STREAM and --event, without "
                           "alternate capture, spawn or controller modes\n"); return 2;
        }
        char route[1024]; long len=0;
        snprintf(route,sizeof route,"%s/TRACKS/ROUTES%s/Paths%d.bin",
                 dataroot,trackname+6,want_event_id);
        unsigned char *data=n2_read_file(route,&len);
        N2Leaf leaf[2]; int count=0;
        if (data) n2_find_leaves(data,0,len,0x34148,leaf,&count,2);
        int valid=count==1 && leaf[0].size%24==0 && leaf[0].size/24<=4096;
        if (valid) valid=n2_load_path(data,len,&ai_drive_path)==(int)(leaf[0].size/24) &&
                         ai_drive_route_valid(&ai_drive_path);
        free(data);
        if (!valid) {
            fprintf(stderr,"AI route rejected: missing, invalid, closed or discontinuous XY chain: %s\n",route);
            free(ai_drive_path.xy); return 2;
        }
        printf("AI route loaded: %s nodes=%d (XY only; grid direction checked at start)\n",
               route,ai_drive_path.n);
        raudit=ai_drive_audit;
    }
    if (resident_route_hold_set && !resident_route_audit) {
        fprintf(stderr, "--resident-route-hold requires --resident-route-audit\n");
        return 2;
    }
    const int runtime_scenery_event = world2
        ? wg_runtime_selection(scenery_preview_set, scenery_event, want_event_id > 0 && want_backward ? want_event_id | WG_RUN_BACKWARD : want_event_id)
        : 0;
    /* --shot-static (Milestone 77): a STATIC world capture. Reuses --shot's
       capture tail, but every dynamic subsystem below is gated off it — no
       circuit load, no AI, no start-line snap, no autopilot, no throttle, no
       collision, no physics step. The camera is seeded from the final car
       position (never from a stale `spawn`) and settles for a fixed count, so
       two runs of the same command produce the same pixels. */
    if (poseshot) raudit = poseshot;   /* reuse the production menu->Enter->start */
    const int sstatic = sshot != NULL;
    if (daudit) {   /* M88: 2 s idle + 10 s forward + 20 s forward/steer + 5 s brake/coast */
        static char dashot[1024];
        snprintf(dashot, sizeof dashot, "%s_end.png", daudit);
        shot = dashot; if(!shotframes_set)shotframes = 2220;
    }
    if (sstatic) { shot = sshot; shotframes = 8; }   /* fixed settle: reproducible */
    WorldCapturePolicy capture_policy = world_capture_policy(
        world2, shot != NULL, sstatic, world2_heading_set);
    /* --drive-audit is a moving physics trace, even when --heading supplies a
       deterministic initial yaw. The ordinary --shot + --heading contract
       remains a frozen evidence capture. */
    if (daudit) {
        capture_policy.fixed_camera = 0;
        capture_policy.freeze_motion = 0;
    }
    if (resident_route_audit) {
        capture_policy.preserve_explicit_pose = 1;
        capture_policy.freeze_motion = 1;
        shotyaw = 0.0f;
    }
    if (resident_drive_audit) {
        /* M151: reuse the --shot headless machinery like daudit does, but with
           physics driving. An explicit --frames bounds a transition sample;
           otherwise the full RDA/control run owns termination. */
        static char rdashot[1024];
        snprintf(rdashot, sizeof rdashot, "%s_end.png", resident_drive_audit);
        shot = rdashot; if (!shotframes_set) shotframes = 999999;
        capture_policy.fixed_camera = 0;
        capture_policy.freeze_motion = 0;
    }
    if (capture_policy.fixed_camera && !shotyaw_set)
        shotyaw = world2_heading_deg * 3.14159265f / 180.0f;
    if (shot_empty && !shot) {
        fprintf(stderr, "--shot-empty requires --shot\n");
        return 2;
    }
    if(!pause_menu_capture_duration_valid(pause_ui_ms) || ((pause_off || pause_events) && !pause_shot)) {
        fprintf(stderr,"pause capture requires --pause-shot and a finite UI phase in [0,60000] ms\n");return 2;
    }
    if (pause_shot && !shot) {
        fprintf(stderr, "--pause-shot requires --shot\n");
        return 2;
    }
    if (carinfo) return dump_car_info(dataroot, carinfo);   /* inspect one car, GL-free, exit */
    if (vcmpA) {   /* M121: same fixed input trace, two cars, flat ROAD. GL-free. */
        const char *nmv[2] = { vcmpA, vcmpB };
        PhysVehicle pv[2];
        long pgl=0;unsigned char *pg=load_global_car_data(dataroot,&pgl);
        printf("MILESTONE: 121  vehicle comparison on flat ROAD (identical inputs)\n");
        for (int c = 0; c < 2; c++) {
            char gp2[1024]; snprintf(gp2, sizeof gp2, "%s/CARS/%s/GEOMETRY.BIN", dataroot, nmv[c]);
            long gl2 = 0; unsigned char *gd2 = n2_read_file(gp2, &gl2);
            pv[c] = phys_vehicle_from_geometry(0,0,0,0,0,0);
            if (!gd2) { printf("  %s: cannot read %s\n", nmv[c], gp2); continue; }
            N2Scene cs = {0}; N2CarConfig cc0 = {0}; uint32_t nk2[1]; int dmy = 0;
            if (n2_load_car(gd2, gl2, &cs, nk2, 0, &cc0) > 0) {
                N2CarProfile cp; memset(&cp, 0, sizeof cp);
                n2_car_profile(&cs, nmv[c], WHEEL_SEED_FRONTF, WHEEL_SEED_REARF,
                               WHEEL_SEED_TRACKF, n2_car_brake_radius(gd2, 0, gl2), &cp);
                VehicleWheelConfig wc = wheel_config_for(nmv[c], &cp, pg, pgl, &dmy);
                float bl = cp.body[1]-cp.body[0], bw = cp.body[3]-cp.body[2],
                      bh = cp.body[5]-cp.body[4];
                N2PhysicsAttr pa;
                int sourced=n2_global_physics_attr(pg,pgl,nmv[c],&pa);
                pv[c] = sourced
                    ? phys_vehicle_from_source(&pa,0,0,bh,wc.front_axle-wc.rear_axle,
                                               wc.front_track,cp.wheel_w)
                    : phys_vehicle_from_geometry(bl,bw,bh,wc.front_axle-wc.rear_axle,
                                                 wc.front_track,cp.wheel_w);
                printf("  %-10s body %.3f x %.3f x %.3f  wb %.3f track %.3f tyre %.3f\n",
                       nmv[c], bl, bw, bh, wc.front_axle - wc.rear_axle,
                       wc.front_track, cp.wheel_w);
                printf("             factors accel %.4f brake %.4f steer %.4f lat %.4f "
                       "pitch %.4f roll %.4f\n", pv[c].accel, pv[c].brake,
                       pv[c].steer, pv[c].lat, pv[c].pitch_load, pv[c].roll_load);
                printf("             source %s\n",sourced?"GLOBALB powertrain":"geometry fallback");
                print_car_source(pg,pgl,nmv[c]);
                if(sourced) {
                    printf("             power kW stock/L1/L2/L3");
                    for(int level=0;level<4;level++)printf(" %.1f",source_peak_kw(&pa,level));
                    printf("; gearbox");
                    for(int level=0;level<4;level++)printf(" %d/%.3f",
                        pa.gearbox[level].gear_count,pa.gearbox[level].final_drive);
                    putchar('\n');
                }
            }
            for (int k = 0; k < cs.count; k++) { free(cs.meshes[k].verts);
                free(cs.meshes[k].idx); free(cs.meshes[k].vcol); }
            free(cs.meshes); free(gd2);
        }
        printf("  %-10s %10s %10s %12s %12s %10s\n", "car", "0-100 s", "top km/h",
               "turn rad m", "yaw 2s deg", "slide");
        for (int c = 0; c < 2; c++) {
            /* 0-100 and settled top speed, straight line */
            float p[3]={0,0,0}, v[2]={0,0}, h=0, sp=0; int t100=-1;
            for (int t = 1; t <= 60*60; t++) {
                phys_car_step(p, v, &h, &sp, 1.0f, 0, 0, &PHYS_SURF_ROAD, &pv[c]);
                if (t100 < 0 && PHYS_KMH(sp) >= 100.0f) t100 = t;
            }
            float top = PHYS_KMH(sp);
            /* steady 50 km/h, full lock for 2 s: yaw swept and the radius it implies */
            float p2[3]={0,0,0}, v2[2], h2=0, s2=0, slide=0;
            v2[0]=50.0f/3.6f/PHYS_TICKRATE; v2[1]=0;
            float h0 = h2; double dist = 0;
            for (int t = 0; t < 120; t++) {
                float bx = p2[0], by = p2[1];
                slide = phys_car_step(p2, v2, &h2, &s2, 1.0f, 1.0f, 0,
                                      &PHYS_SURF_ROAD, &pv[c]);
                dist += sqrt((double)((p2[0]-bx)*(p2[0]-bx) + (p2[1]-by)*(p2[1]-by)));
            }
            float yaw = h2 - h0;
            float rad = yaw > 1e-4f ? (float)(dist / yaw) : 0.0f;
            printf("  %-10s %10.3f %10.2f %12.2f %12.2f %10.5f\n", nmv[c],
                   t100 < 0 ? -1.0f : t100/60.0f, top, rad, yaw*57.29578f, slide);
        }
        free(pg);
        printf("\n");
        return 0;
    }
    if (fleetc) {   /* M121: geometry and stock source coverage, GL-free, exit */
        enum { FC_MAXCARS = 128 };
        static char cl[FC_MAXCARS][64]; int sel2 = 0;
        int nc = res_list_cars(dataroot, cl, FC_MAXCARS, "", &sel2);
        long pgl=0;unsigned char *pg=load_global_car_data(dataroot,&pgl);
        int physics_records=0,shape_records=0;
        printf("MILESTONE: 121  fleet geometry census  (%d cars)\n", nc);
        printf("  %-14s %7s %7s %7s %9s %7s %7s %8s %8s\n", "car", "len", "wid", "hgt",
               "volume", "wheelR", "wheelW", "axleWB", "trackF");
        static float vol[FC_MAXCARS], wbv[FC_MAXCARS], trk[FC_MAXCARS], twd[FC_MAXCARS];
        int n = 0;
        for (int i = 0; i < nc; i++) {
            char gp2[1024]; snprintf(gp2, sizeof gp2, "%s/CARS/%s/GEOMETRY.BIN", dataroot, cl[i]);
            long gl2 = 0; unsigned char *gd2 = n2_read_file(gp2, &gl2);
            if (!gd2) continue;
            N2Scene cs = {0}; N2CarConfig cc0 = {0};
            uint32_t nk2[1];
            int nmc = n2_load_car(gd2, gl2, &cs, nk2, 0, &cc0);
            if (nmc > 0) {
                N2CarProfile cp; memset(&cp, 0, sizeof cp);
                n2_car_profile(&cs, cl[i], WHEEL_SEED_FRONTF, WHEEL_SEED_REARF,
                               WHEEL_SEED_TRACKF, n2_car_brake_radius(gd2, 0, gl2), &cp);
                float L = cp.body[1]-cp.body[0], W = cp.body[3]-cp.body[2],
                      H = cp.body[5]-cp.body[4];
                VehicleWheelConfig wc = wheel_config_for(cl[i], &cp, pg, pgl, &sel2);
                float wb = wc.front_axle - wc.rear_axle;
                N2PhysicsAttr pa;
                physics_records += n2_global_physics_attr(pg,pgl,cl[i],&pa);
                printf("  %-14s %7.3f %7.3f %7.3f %9.3f %7.3f %7.3f %8.3f %8.3f\n",
                       cl[i], L, W, H, L*W*H, cp.wheel_r, cp.wheel_w, wb, wc.front_track);
                shape_records+=print_car_source(pg,pgl,cl[i]);
                vol[n] = L*W*H; wbv[n] = wb; trk[n] = wc.front_track; twd[n] = cp.wheel_w; n++;
            }
            for (int k = 0; k < cs.count; k++) {
                free(cs.meshes[k].verts); free(cs.meshes[k].idx); free(cs.meshes[k].vcol); }
            free(cs.meshes); free(gd2);
        }
        { /* medians: sort copies, take the middle */
            float *a[4] = { vol, wbv, trk, twd };
            const char *nmz[4] = { "body volume", "axle wheelbase", "front track", "tyre width" };
            for (int k = 0; k < 4; k++) {
                for (int p2 = 1; p2 < n; p2++) { float v = a[k][p2]; int q = p2-1;
                    while (q >= 0 && a[k][q] > v) { a[k][q+1] = a[k][q]; q--; } a[k][q+1] = v; }
                printf("  median %-16s %.4f   (min %.4f max %.4f, n=%d)\n",
                       nmz[k], a[k][n/2], a[k][0], a[k][n-1], n);
            }
        }
        printf("  GLOBALB powertrain/upgrade records %d/%d\n",physics_records,nc);
        printf("  GLOBALB dimensions/inertia records %d/%d (diagnostic; traffic values may be shared)\n",
               shape_records,nc);
        free(pg);
        return 0;
    }
    char carp[1024], cartexp[1024], pathp[1024], troot[1024];
    snprintf(troot,   sizeof troot,   "%s/TRACKS", dataroot);
    snprintf(carp,    sizeof carp,    "%s/CARS/%s/GEOMETRY.BIN", dataroot, carname);
    snprintf(cartexp, sizeof cartexp, "%s/CARS/%s/TEXTURES.BIN", dataroot, carname);
    snprintf(pathp,   sizeof pathp,   "%s/TRACKS/%s", dataroot, circuit);

    /* --bundle-census (Milestone 84): every TEMP_/STARTFINGRAPHIC mesh in every
       bundle, then the elevation relationship between those footprints and the
       rest of the world. GL-free; exits when done. */
    if (bcensus) {
        static char regs[WORLD_MAXREG][64]; int dummy = 0;
        int nr = res_list_tracks(troot, regs, WORLD_MAXREG, "", &dummy);
        static BCBundle bc[WORLD_MAXREG]; int nb = 0;
        static uint32_t nokeys[1];
        printf("MILESTONE: 84  bundle-census  (raw parser output: no dedup, no textures)\n\n");
        for (int r = 0; r < nr; r++) {
            char rp[1024]; snprintf(rp, sizeof rp, "%s/%s.BUN", troot, regs[r]);
            long rl = 0; unsigned char *rd = n2_read_file(rp, &rl);
            if (!rd) { fprintf(stderr, "bundle-census: cannot read %s\n", rp); continue; }
            snprintf(bc[nb].name, sizeof bc[nb].name, "%s", regs[r]);
            n2_load_scene(rd, rl, &bc[nb].sc, nokeys, 0);
            bc_bounds(&bc[nb]);
            free(rd);
            nb++;
        }

        printf("== family members ==\n");
        printf("%-11s %-30s %-9s %-8s %-34s %8s\n",
               "bundle","name","class","category","XY / Z bounds","tris");
        for (int b = 0; b < nb; b++)
            for (int i = 0; i < bc[b].sc.count; i++) {
                const N2Mesh *m = &bc[b].sc.meshes[i];
                if (!bc_family(m->sname)) continue;
                float o[6]; bc_mesh_bb(m, o);
                char bb[64];
                snprintf(bb, sizeof bb, "[%.0f %.0f][%.0f %.0f][%.1f %.1f]",
                         o[0],o[1], o[2],o[3], o[4],o[5]);
                printf("%-11s %-30s %-9s %-8s %-34s %8d\n",
                       bc[b].name, m->sname, n2_scen_name(m->scen),
                       bc_cat(m->cat), bb, m->nidx/3);
            }

        printf("\n== per-bundle summary ==\n");
        printf("%-11s %6s %6s %8s %8s %8s %8s  %s\n",
               "bundle","TEMP_","START","meshes","ROAD","TERRAIN","BUILD","family combined XY / Z extent");
        for (int b = 0; b < nb; b++) {
            int nt = 0, ns = 0, nroad = 0, nterr = 0, nbld = 0;
            float e[6] = {1e30f,-1e30f,1e30f,-1e30f,1e30f,-1e30f};
            for (int i = 0; i < bc[b].sc.count; i++) {
                const N2Mesh *m = &bc[b].sc.meshes[i];
                if (m->cat == N2_ROAD) nroad++;
                else if (m->cat == N2_TERRAIN) nterr++;
                if (m->scen == N2_SC_BUILDING) nbld++;
                int f = bc_family(m->sname);
                if (!f) continue;
                if (f == 1) nt++; else ns++;
                float o[6]; bc_mesh_bb(m, o);
                for (int c = 0; c < 3; c++) {
                    if (o[c*2]   < e[c*2])   e[c*2]   = o[c*2];
                    if (o[c*2+1] > e[c*2+1]) e[c*2+1] = o[c*2+1];
                }
            }
            char ex[80];
            if (nt + ns) snprintf(ex, sizeof ex, "[%.0f %.0f][%.0f %.0f][%.1f %.1f]",
                                  e[0],e[1], e[2],e[3], e[4],e[5]);
            else snprintf(ex, sizeof ex, "-");
            printf("%-11s %6d %6d %8d %8d %8d %8d  %s\n", bc[b].name, nt, ns,
                   bc[b].sc.count, nroad, nterr, nbld, ex);
        }

        printf("\n== venue footprint vs the rest of the world ==\n"
               "(ROAD/TERRAIN by exact barycentric coverage; BUILDING presence by XY bbox,\n"
               " labelled as such -- a building is not a ground surface)\n");
        int printed = 0;
        for (int b = 0; b < nb && printed < 16; b++)
            for (int i = 0; i < bc[b].sc.count && printed < 16; i++) {
                const N2Mesh *m = &bc[b].sc.meshes[i];
                if (!bc_family(m->sname) || m->cat != N2_ROAD) continue;
                if ((printed % 4) && bc_family(m->sname) == 1) { printed++; continue; }
                float o[6]; bc_mesh_bb(m, o);
                float px = (o[0]+o[1])*0.5f, py = (o[2]+o[3])*0.5f, rz = 0;
                if (!ss_road_z(&bc[b].sc, (const float (*)[4])bc[b].bb, px, py,
                               (o[4]+o[5])*0.5f, &rz)) { printed++; continue; }
                printf("\n%s  %s  at (%.1f, %.1f)\n", bc[b].name, m->sname, px, py);
                printf("   supporting road Z            %.3f\n", rz);
                float ownt = bc_surface(&bc[b], N2_TERRAIN, px, py, rz);
                if (ownt < 1e29f)
                    printf("   terrain in SAME bundle       yes, nearest Z %.3f (%+.3f)\n",
                           ownt, ownt - rz);
                else
                    printf("   terrain in SAME bundle       NO\n");
                for (int q = 0; q < nb; q++) {
                    if (q == b) continue;
                    float orz = bc_surface(&bc[q], N2_ROAD,    px, py, rz);
                    float otz = bc_surface(&bc[q], N2_TERRAIN, px, py, rz);
                    int nbld = 0; float bz0 = 1e30f, bz1 = -1e30f;
                    for (int k = 0; k < bc[q].sc.count; k++) {
                        if (bc[q].sc.meshes[k].scen != N2_SC_BUILDING) continue;
                        if (px < bc[q].bb[k][0] || px > bc[q].bb[k][2] ||
                            py < bc[q].bb[k][1] || py > bc[q].bb[k][3]) continue;
                        float ob[6]; bc_mesh_bb(&bc[q].sc.meshes[k], ob);
                        if (ob[4] < bz0) bz0 = ob[4];
                        if (ob[5] > bz1) bz1 = ob[5];
                        nbld++;
                    }
                    if (orz > 1e29f && otz > 1e29f && !nbld) continue;
                    printf("   other bundle %-11s ", bc[q].name);
                    if (orz < 1e29f) printf("ROAD %.3f (%+.3f)  ", orz, orz - rz);
                    if (otz < 1e29f) printf("TERRAIN %.3f (%+.3f)  ", otz, otz - rz);
                    if (nbld) printf("BUILDING x%d bbox z[%.1f %.1f] (%+.3f)",
                                     nbld, bz0, bz1, bz0 - rz);
                    printf("\n");
                }
                printed++;
            }

        /* aggregate over EVERY family road footprint, not just the printed sample */
        printf("\n== all family road footprints: same-bundle terrain? ==\n");
        for (int b = 0; b < nb; b++) {
            int nfoot = 0, withterr = 0, withother = 0;
            float gmin = 1e30f, gmax = -1e30f;
            for (int i = 0; i < bc[b].sc.count; i++) {
                const N2Mesh *m = &bc[b].sc.meshes[i];
                if (!bc_family(m->sname) || m->cat != N2_ROAD) continue;
                float o2[6]; bc_mesh_bb(m, o2);
                float px = (o2[0]+o2[1])*0.5f, py = (o2[2]+o2[3])*0.5f, rz = 0;
                if (!ss_road_z(&bc[b].sc, (const float (*)[4])bc[b].bb, px, py,
                               (o2[4]+o2[5])*0.5f, &rz)) continue;
                nfoot++;
                if (bc_surface(&bc[b], N2_TERRAIN, px, py, rz) < 1e29f) withterr++;
                for (int q = 0; q < nb; q++) {
                    if (q == b) continue;
                    float t = bc_surface(&bc[q], N2_TERRAIN, px, py, rz);
                    if (t > 1e29f) continue;
                    withother++;
                    if (t - rz < gmin) gmin = t - rz;
                    if (t - rz > gmax) gmax = t - rz;
                    break;
                }
            }
            if (!nfoot) continue;
            printf("%-11s %d footprints: same-bundle terrain %d, other-bundle terrain %d, "
                   "other-bundle terrain dZ range %+.2f .. %+.2f m\n",
                   bc[b].name, nfoot, withterr, withother, gmin, gmax);
        }

        /* M83 follow-up: the condo XY inside L4RA alone */
        printf("\n== L4RA condo stack at (1288.592, 9.076), L4RA ALONE ==\n");
        for (int b = 0; b < nb; b++) {
            if (strcmp(bc[b].name, "STREAML4RA")) continue;
            static SSHit hit[4096];
            int n = ss_stack(&bc[b].sc, (const float (*)[4])bc[b].bb,
                             1288.592f, 9.076f, hit, 4096);
            printf("%d covering ROAD/TERRAIN triangle(s)\n", n);
            for (int a = 0; a < n; a++) {
                const N2Mesh *me = &bc[b].sc.meshes[hit[a].mesh];
                float ob[6]; bc_mesh_bb(me, ob);
                printf("  %10.3f %-8s %-30s mesh %5d tri %5d  n(%5.2f %5.2f %5.2f)"
                       "  src [%.0f %.0f][%.0f %.0f][%.1f %.1f]\n",
                       hit[a].z, bc_cat(hit[a].cat),
                       me->sname[0] ? me->sname : "(unnamed)", hit[a].mesh, hit[a].tri,
                       hit[a].n[0], hit[a].n[1], hit[a].n[2],
                       ob[0],ob[1], ob[2],ob[3], ob[4],ob[5]);
            }
            for (int i = 0; i < bc[b].sc.count; i++) {
                const N2Mesh *me = &bc[b].sc.meshes[i];
                if (strncmp(me->sname, "XB_UC_SMALLCONDOBBASE", 21)) continue;
                float ob[6]; bc_mesh_bb(me, ob);
                printf("  condo mesh %5d %-30s [%.0f %.0f][%.0f %.0f][%.1f %.1f] %d tris\n",
                       i, me->sname, ob[0],ob[1], ob[2],ob[3], ob[4],ob[5], me->nidx/3);
            }
        }
        return 0;
    }

    /* --ground-conflict (Milestone 85): the control measurement. How far apart
       do two bundles place the ground at the same XY under ordinary road, and
       does L4RC's TEMP_ROAD01_ venue strip sit outside that normal spread?
       Census only -- GL-free, exits when done, changes nothing. */
    if (gconf) {
        static char regs[WORLD_MAXREG][64]; int dummy = 0;
        int nr = res_list_tracks(troot, regs, WORLD_MAXREG, "", &dummy);
        static BCBundle bc[WORLD_MAXREG]; int nb = 0;
        static uint32_t nokeys[1];
        for (int r = 0; r < nr; r++) {
            char rp[1024]; snprintf(rp, sizeof rp, "%s/%s.BUN", troot, regs[r]);
            long rl = 0; unsigned char *rd = n2_read_file(rp, &rl);
            if (!rd) { fprintf(stderr, "ground-conflict: cannot read %s\n", rp); continue; }
            snprintf(bc[nb].name, sizeof bc[nb].name, "%s", regs[r]);
            n2_load_scene(rd, rl, &bc[nb].sc, nokeys, 0);
            bc_bounds(&bc[nb]);
            free(rd);
            nb++;
        }
        printf("MILESTONE: 85\n");
        printf("(raw per-bundle parse: no dedup, no textures. One deterministic\n"
               " centroid per source mesh = first XY-nondegenerate triangle in index\n"
               " order. Coverage in the queried bundle is exact barycentric over its\n"
               " ROAD+TERRAIN triangles; mesh XY bounds are broad-phase only.\n"
               " |dZ| in metres, percentiles by nearest rank. %d bundles.)\n\n", nb);
        gc_cohort(bc, nb, "NORMAL-ROAD DISTRIBUTION", 0);
        gc_cohort(bc, nb, "TEMP-ROAD DISTRIBUTION", 1);
        return 0;
    }

    /* --pair-overlap (Milestone 86): the same measurement reorganised per
       ordered bundle pair, because M85 showed |dZ| alone cannot discriminate.
       Census only -- GL-free, exits when done, changes nothing. */
    if (poverlap) {
        static char regs[WORLD_MAXREG][64]; int dummy = 0;
        int nr = res_list_tracks(troot, regs, WORLD_MAXREG, "", &dummy);
        static BCBundle bc[WORLD_MAXREG]; int nb = 0;
        static uint32_t nokeys[1];
        for (int r = 0; r < nr; r++) {
            char rp[1024]; snprintf(rp, sizeof rp, "%s/%s.BUN", troot, regs[r]);
            long rl = 0; unsigned char *rd = n2_read_file(rp, &rl);
            if (!rd) { fprintf(stderr, "pair-overlap: cannot read %s\n", rp); continue; }
            snprintf(bc[nb].name, sizeof bc[nb].name, "%s", regs[r]);
            n2_load_scene(rd, rl, &bc[nb].sc, nokeys, 0);
            bc_bounds(&bc[nb]);
            free(rd);
            nb++;
        }
        printf("MILESTONE: 86\n");
        printf("(raw per-bundle parse: no dedup, no textures. Deterministic centroid per\n"
               " source mesh = first XY-nondegenerate triangle in index order. Coverage in\n"
               " the queried bundle is exact barycentric over its ROAD+TERRAIN triangles;\n"
               " mesh XY bounds are broad-phase only. %d bundles.)\n\n", nb);

        static GCPairStat pn[WORLD_MAXREG][WORLD_MAXREG];
        static GCPairStat pt[WORLD_MAXREG][WORLD_MAXREG];
        int nsmn = 0, nsmt = 0;
        GCSample *smn = gc_matrix(bc, nb, "NORMAL-ROAD PAIR MATRIX", 0, pn, &nsmn);
        GCSample *smt = gc_matrix(bc, nb, "TEMP-ROAD PAIR MATRIX", 1, pt, &nsmt);

        printf("SYMMETRIC PAIR EVIDENCE (normal-road cohort):\n");
        printf("  Interpretation labels are assigned in the written report, not here --\n"
               "  no classification constant exists in this code. These are the numbers\n"
               "  the label is read off: coverage each way, median |dZ| each way, and the\n"
               "  share of covered samples inside 1 m each way.\n");
        printf("  %-25s %9s %9s %9s %9s %9s %9s\n", "pair",
               "A->B cov%", "B->A cov%", "A->B p50", "B->A p50",
               "A->B <=1m%", "B->A <=1m%");
        for (int a = 0; a < nb; a++)
            for (int b = a + 1; b < nb; b++) {
                const GCPairStat *P = &pn[a][b], *Q = &pn[b][a];
                if (!P->samples && !Q->samples) continue;
                char nm[32]; snprintf(nm, sizeof nm, "%s/%s",
                                      bc[a].name + 6, bc[b].name + 6);
                printf("  %-25s %8.1f%% %8.1f%% %9.3f %9.3f %9.1f%% %9.1f%%\n", nm,
                       P->samples ? 100.0*(double)P->covered/(double)P->samples : 0.0,
                       Q->samples ? 100.0*(double)Q->covered/(double)Q->samples : 0.0,
                       P->covered ? (double)P->p50 : 0.0,
                       Q->covered ? (double)Q->p50 : 0.0,
                       P->covered ? 100.0*(double)P->b1/(double)P->covered : 0.0,
                       Q->covered ? 100.0*(double)Q->b1/(double)Q->covered : 0.0);
            }

        /* Example blocks. The two rankings are monotone scores over the measured
           pairs -- they order the pairs, they do not admit or reject any. */
        int ib = -1, iq = -1, ob = -1, oq = -1, tb = -1, tq = -1;
        double bestn = -1, bestd = -1, bestt = -1;
        for (int b = 0; b < nb; b++)
            for (int q = 0; q < nb; q++) {
                const GCPairStat *P = &pn[b][q];
                if (b == q || !P->samples || !P->covered) continue;
                double cov = (double)P->covered / (double)P->samples;
                double sn = cov / (1.0 + (double)P->p50);   /* near-identical */
                double sd = cov * (double)P->p50;           /* overlapping, disagreeing */
                if (sn > bestn) { bestn = sn; ib = b; iq = q; }
                if (sd > bestd) { bestd = sd; ob = b; oq = q; }
                const GCPairStat *T = &pt[b][q];
                if (T->samples && T->covered) {
                    double tc = (double)T->covered / (double)T->samples;
                    if (tc > bestt) { bestt = tc; tb = b; tq = q; }
                }
            }
        printf("\nEXAMPLES (five deterministic quantiles of the pair's |dZ|):\n");
        if (ib >= 0) {
            printf("  1. strongest near-identical pair  %s -> %s  "
                   "(rank score coverage/(1+p50) = %.4f)\n",
                   bc[ib].name, bc[iq].name, bestn);
            gc_examples(bc, smn, nsmn, ib, iq);
        }
        if (ob >= 0) {
            printf("  2. strongest overlapping-but-disagreeing pair  %s -> %s  "
                   "(rank score coverage*p50 = %.3f)\n",
                   bc[ob].name, bc[oq].name, bestd);
            gc_examples(bc, smn, nsmn, ob, oq);
        }
        if (tb >= 0) {
            printf("  3. L4RC TEMP_ROAD01_ pair with greatest coverage  %s -> %s  "
                   "(coverage %.1f%%)\n", bc[tb].name, bc[tq].name, 100.0*bestt);
            gc_examples(bc, smt, nsmt, tb, tq);
        }
        free(smn); free(smt);
        return 0;
    }

    /* --event-refs (Milestone 87): trace the shipped event records to whatever
       they can identify, using the production parser only. GL-free, exits. */
    if (erefs) {
        static char regs[WORLD_MAXREG][64]; int dummy = 0;
        int nr = res_list_tracks(troot, regs, WORLD_MAXREG, "", &dummy);
        static World ew;
        static ERRegion er[WORLD_MAXREG];
        ew.neighborhood.nreg = nr;
        for (int r = 0; r < nr; r++)
            snprintf(ew.neighborhood.rgn[r].name,
                     sizeof ew.neighborhood.rgn[r].name, "%s", regs[r]);

        printf("MILESTONE: 87\n\n");
        printf("PARSER PATH:\n");
        printf("  res_list_tracks(TRACKS/) -> region names STREAM<stem>\n");
        printf("  world_load_events(w, TRACKS/)   [src/world.c:422, unmodified]\n");
        printf("    for each loaded region: stem = name+6\n");
        printf("    open the FIRST existing TRACKS/ROUTES<stem>/Paths<4000+i>.bin\n");
        printf("    n2_find_leaves(..., 0x0003414c, ..., cap 4)\n");
        printf("    each leaf = size/272 records; per record the parser consumes:\n");
        printf("      +0 u16 id  +2 u8 npoly  +3 u8 circuit  +5 u8 len100m\n");
        printf("      +8 .. +272  33 * (f32 x, f32 y) outline polygon\n");
        printf("    reject unless id >= 4000 and 3 <= npoly <= 33\n");
        printf("    e->reg is written from the DIRECTORY STEM, not from any record field\n");
        printf("  consumed downstream: world_set_mode/world_race_start use e->poly,\n");
        printf("    e->bb, e->circuit, e->node0/node1; e->reg is display-only; e->id\n");
        printf("    is matched by ev_by_id() and by --event <id>.\n");
        printf("  bytes in the 272-byte record NOT consumed anywhere: +4 (u8), +6..7 (u16).\n\n");

        /* discovery, mirroring the loader, plus the next file for a cross-check */
        for (int r = 0; r < nr; r++) {
            const char *rn = regs[r];
            const char *stem = strncmp(rn, "STREAM", 6) ? rn : rn + 6;
            snprintf(er[r].stem, sizeof er[r].stem, "%s", stem);
            er_find_paths(troot, stem, 0, er[r].cat,  sizeof er[r].cat);
            er_find_paths(troot, stem, 1, er[r].cat2, sizeof er[r].cat2);
            er[r].nrec = er[r].nrec2 = 0; er[r].idmatch = -1; er[r].off = -1;
            if (er[r].cat[0]) {
                long l = 0; unsigned char *d = n2_read_file(er[r].cat, &l);
                if (d) {
                    N2Leaf lf[4]; int nl = 0;
                    n2_find_leaves(d, 0, l, 0x0003414cu, lf, &nl, 4);
                    for (int L = 0; L < nl; L++) er[r].nrec += (int)lf[L].size / 272;
                    er[r].d = d; er[r].len = l; er[r].off = nl ? lf[0].off : -1;
                }
            }
            if (er[r].cat2[0]) {
                long l2 = 0; unsigned char *d2 = n2_read_file(er[r].cat2, &l2);
                if (d2) {
                    N2Leaf lf[4]; int nl = 0;
                    n2_find_leaves(d2, 0, l2, 0x0003414cu, lf, &nl, 4);
                    for (int L = 0; L < nl; L++) er[r].nrec2 += (int)lf[L].size / 272;
                    if (er[r].d && er[r].nrec == er[r].nrec2 && er[r].off >= 0 && nl) {
                        er[r].idmatch = 1;
                        for (int k = 0; k < er[r].nrec; k++) {
                            const unsigned char *a = er[r].d + er[r].off + k*272;
                            const unsigned char *b = d2 + lf[0].off + k*272;
                            if ((a[0]|(a[1]<<8)) != (b[0]|(b[1]<<8))) { er[r].idmatch = 0; break; }
                        }
                    } else er[r].idmatch = 0;
                    free(d2);
                }
            }
        }

        printf("CATALOG DISCOVERY (per region, exactly what the loader opens):\n");
        printf("  %-6s %-34s %6s  %-34s %6s  %s\n", "stem", "catalog file the loader opens",
               "recs", "next Paths file in that dir", "recs", "same id list?");
        for (int r = 0; r < nr; r++)
            printf("  %-6s %-34s %6d  %-34s %6d  %s\n", er[r].stem,
                   er[r].cat[0]  ? er[r].cat  + (int)strlen(troot) + 1 : "(none)", er[r].nrec,
                   er[r].cat2[0] ? er[r].cat2 + (int)strlen(troot) + 1 : "(none)", er[r].nrec2,
                   er[r].idmatch < 0 ? "-" : er[r].idmatch ? "yes" : "NO");
        printf("\n");

        int nev = world_load_events(&ew, troot);

        printf("\nEVENT REFERENCE TABLE:\n");
        printf("  'resolved bundle' is TRACKS/STREAM<stem>.BUN where <stem> is the\n"
               "  ROUTES<stem>/ directory the catalog was read from -- an exact 1:1\n"
               "  filename mapping, verified below. 'id->Paths' checks that the record's\n"
               "  own id names a file that exists in that same directory.\n");
        printf("  %4s %6s %-8s %-26s %5s %5s %6s %6s %8s %-20s %s\n",
               "idx", "id(+0)", "type(+3)", "source Paths file", "np+2", "ln+5",
               "raw+4", "raw+6", "id->Paths", "resolved bundle", "other id fields");
        int per_stem[WORLD_MAXREG]; memset(per_stem, 0, sizeof per_stem);
        int b4hist[256]; memset(b4hist, 0, sizeof b4hist);
        int b6nonzero = 0, idpaths_ok = 0, idpaths_bad = 0;
        int xtab[2][2]; memset(xtab, 0, sizeof xtab);   /* +4 flag vs +3 circuit */
        int idlo[WORLD_MAXREG], idhi[WORLD_MAXREG];
        for (int k = 0; k < WORLD_MAXREG; k++) { idlo[k] = 1 << 30; idhi[k] = -1; }
        for (int i = 0; i < nev; i++) {
            const WEvent *e = &ew.city.ev[i];
            int r = -1;
            for (int k = 0; k < nr; k++) if (!strcmp(er[k].stem, e->reg)) { r = k; break; }
            unsigned b4 = 0, b6 = 0;
            if (r >= 0 && er[r].d && er[r].off >= 0) {
                const unsigned char *b = er[r].d + er[r].off + per_stem[r]*272;
                b4 = b[4]; b6 = (unsigned)(b[6] | (b[7] << 8));
            }
            b4hist[b4 & 255]++; if (b6) b6nonzero++;
            if (b4 < 2 && e->circuit < 2) xtab[b4][e->circuit]++;
            if (r >= 0) { if (e->id < idlo[r]) idlo[r] = e->id;
                          if (e->id > idhi[r]) idhi[r] = e->id; }
            char pth[1024], bun[128];
            snprintf(pth, sizeof pth, "%s/ROUTES%s/Paths%04d.bin", troot, e->reg, e->id);
            FILE *f = fopen(pth, "rb"); int ok = f != NULL; if (f) fclose(f);
            ok ? idpaths_ok++ : idpaths_bad++;
            snprintf(bun, sizeof bun, "STREAM%s.BUN", e->reg);
            printf("  %4d %6d %-8s %-26s %5d %5d %6u %6u %8s %-20s %s\n",
                   i, e->id, n2_race_name(e->info.kind),
                   r >= 0 && er[r].cat[0] ? er[r].cat + (int)strlen(troot) + 1 : "?",
                   e->npoly, e->len100m, b4, b6, ok ? "exists" : "MISSING", bun,
                   "dir stem only");
            if (r >= 0) per_stem[r]++;
        }

        printf("\nRESOLVED BUNDLE-SET GROUPS:\n");
        int one = 0, many = 0, none = 0;
        for (int r = 0; r < nr; r++) {
            if (!per_stem[r]) continue;
            char pth[1024]; snprintf(pth, sizeof pth, "%s/STREAM%s.BUN", troot, er[r].stem);
            FILE *f = fopen(pth, "rb"); int ex = f != NULL; if (f) fclose(f);
            printf("  {STREAM%s.BUN}  %d event(s)   bundle file %s\n",
                   er[r].stem, per_stem[r], ex ? "exists" : "MISSING");
            one += per_stem[r];
        }
        for (int r = 0; r < nr; r++)
            if (!per_stem[r])
                printf("  (no events)    STREAM%s.BUN   catalog file: %s\n",
                       er[r].stem, er[r].cat[0] ? er[r].cat : "none shipped");
        printf("  events resolving to exactly one bundle : %d\n", one);
        printf("  events resolving to multiple bundles   : %d\n", many);
        printf("  events with no resolvable bundle ref   : %d\n", none);
        printf("  id -> ROUTES<stem>/Paths<id>.bin exists: %d, missing: %d\n",
               idpaths_ok, idpaths_bad);

        printf("\nUNRESOLVED CANDIDATE FIELDS (raw values):\n");
        printf("  +4 u8   distinct values seen:");
        for (int k = 0; k < 256; k++) if (b4hist[k]) printf(" %d(x%d)", k, b4hist[k]);
        printf("\n          why unresolved: no shipped table, hash or filename in the data\n"
               "          root takes this as a key; nothing in the engine reads it.\n");
        printf("          cross-tab against the parsed circuit flag (+3):\n");
        printf("            +4=0 & sprint %3d | +4=0 & circuit %3d\n", xtab[0][0], xtab[0][1]);
        printf("            +4=1 & sprint %3d | +4=1 & circuit %3d\n", xtab[1][0], xtab[1][1]);
        printf("          it is binary and correlated with, but not equal to, +3 --\n"
               "          either way it indexes nothing that names a bundle.\n");
        printf("  +6 u16  non-zero in %d of %d records\n", b6nonzero, nev);
        printf("          why unresolved: same -- no lookup exists to resolve it.\n");
        printf("  outline polygon (+8..+272): world XY only. Resolving it to bundles\n"
               "          would be geometry inference, which this milestone forbids.\n");
        printf("\n  id ranges actually observed per region directory:\n");
        for (int r = 0; r < nr; r++)
            if (per_stem[r]) printf("    %-6s %d..%d (%d events)\n",
                                    er[r].stem, idlo[r], idhi[r], per_stem[r]);
        for (int r = 0; r < nr; r++) if (er[r].d) free((void *)er[r].d);
        return 0;
    }

    /* --vista-census: measure large-span candidates in every shipped bundle and
       print the evidence the impostor classifier rests on, then exit. GL-free
       (Milestone 76). */
    if (vcensus) {
        static char regs[WORLD_MAXREG][64]; int dummy = 0;
        int nr = res_list_tracks(troot, regs, WORLD_MAXREG, "", &dummy);
        for (int r = 0; r < nr; r++) {
            char rp[1024]; snprintf(rp, sizeof rp, "%s/%s.BUN", troot, regs[r]);
            long rl = 0; unsigned char *rd = n2_read_file(rp, &rl);
            if (!rd) { fprintf(stderr, "vista-census: cannot read %s\n", rp); continue; }
            n2_vista_census(rd, rl, regs[r], vthresh, r == 0);
            free(rd);
        }
        return 0;
    }

    /* --transform-audit REGION: walk the bundle with the production object
       boundaries and print per-object placement evidence, then exit. GL-free,
       read-only, feeds nothing downstream (Milestone 74). */
    if (xaudit) {
        char xp[1024]; snprintf(xp, sizeof xp, "%s/%s.BUN", troot, xaudit);
        long xlen = 0; unsigned char *xd = n2_read_file(xp, &xlen);
        if (!xd) { fprintf(stderr, "transform-audit: cannot read %s\n", xp); return 1; }
        n2_transform_audit(xd, xlen, xaudit);
        free(xd);
        return 0;
    }

    if(!world_collision_init_source(collision_source))return 1;
    static World world;
    WorldResident *active_resident = NULL, *candidate_resident = NULL;
    WorldResident *retired_resident = NULL;
    unsigned retire_frames = 0, retire_peak_ms = 0, retire_total_ms = 0;
    WResidentBuildTiming candidate_timing = {0};
    unsigned finish_frames = 0, finish_peak_ms = 0, finish_total_ms = 0;
    const WResidentPolicy resident_policy = {1400.0f, 933.0f, 67.0f, 400.0f};
    if (world2 && !world2_spawn_set) {
        const char *stem = !strncmp(trackname,"STREAM",6) ? trackname+6 : trackname;
        char companion_path[1024], stream_path[1024];
        snprintf(companion_path,sizeof companion_path,"%s/%s.BUN",troot,stem);
        snprintf(stream_path,sizeof stream_path,"%s/%s%s",troot,trackname,
                 strstr(trackname,".BUN") ? "" : ".BUN");
        long companion_len=0, stream_len=0;
        unsigned char *companion=n2_read_file(companion_path,&companion_len);
        unsigned char *stream=n2_read_file(stream_path,&stream_len);
        int companion_read=companion!=NULL, stream_read=stream!=NULL;
        int focused=companion && stream &&
            winst_default_focus(companion,companion_len,stream,stream_len,world2_spawn_xy);
        free(companion); free(stream);
        if (!focused) {
            fprintf(stderr,"cannot derive an authored start region for %s\n",trackname);
            fprintf(stderr,"  data directory: %s\n",dataroot);
            fprintf(stderr,"  companion: %s (%s, %ld bytes)\n",companion_path,
                    companion_read?"read OK":"READ FAILED",companion_len);
            fprintf(stderr,"  stream: %s (%s, %ld bytes)\n",stream_path,
                    stream_read?"read OK":"READ FAILED",stream_len);
            return 1;
        }
        printf("open world: %s authored focus (%.3f, %.3f)\n",trackname,
               world2_spawn_xy[0],world2_spawn_xy[1]);
    }
    /* First open-world chunk: wide enough to include the neighboring airport/
       city set dressing without attempting the measured 97k-mesh whole bundle.
       A later atomic neighbor swap can reuse the same explicit radius. */
    WLoadOptions world_options = {
        world2,
        resident_audit ? resident_audit_xy[0] : world2_spawn_xy[0],
        resident_audit ? resident_audit_xy[1] : world2_spawn_xy[1],
        resident_audit ? resident_audit_radius : resident_policy.resident_radius,
        runtime_scenery_event
    };
    clock_t resident_cpu_begin = clock();
    int nm = world2 ? world_load_ex(&world, troot, trackname, &world_options)
                    : world_load(&world, troot, trackname);
    double resident_cpu_ms = 1000.0 * (double)(clock() - resident_cpu_begin) /
                             (double)CLOCKS_PER_SEC;
    if (world2 && nm <= 0) {
        fprintf(stderr, "open-world load failed for %s at requested focus "
                        "(%.3f, %.3f); exiting before SDL/GL initialization\n",
                trackname, world2_spawn_xy[0], world2_spawn_xy[1]);
        return 1;
    }
    float world2_spawn_z = 0.0f, world2_support_ref = 0.0f;
    int world2_support_cat = WSURF_NONE;
    if (world2 && nm > 0 && !world2_spawn_set && !resident_audit) {
        float provisional[3], provisional_heading=0.0f;
        if (ss_nearest_surface(&world.neighborhood.scene,
                               world2_spawn_xy[0],world2_spawn_xy[1],
                               provisional,&provisional_heading)) {
            world2_spawn_xy[0]=provisional[0];
            world2_spawn_xy[1]=provisional[1];
            world2_spawn_z=world2_support_ref=provisional[2];
            world2_support_cat=world_ground_hit(&world.neighborhood.scene,
                                                provisional[0],provisional[1],
                                                provisional[2],NULL);
            if (!world2_heading_set)
                world2_heading_deg=provisional_heading*180.0f/3.14159265f;
        }
    } else if (world2 && nm > 0) {
        float support_x = resident_audit ? resident_audit_xy[0] : world2_spawn_xy[0];
        float support_y = resident_audit ? resident_audit_xy[1] : world2_spawn_xy[1];
        float bestd = 1e30f;
        int have_reference = 0;
        for (int i = 0; i < world.neighborhood.scene.count; i++) {
            const N2Mesh *mesh = &world.neighborhood.scene.meshes[i];
            if (mesh->cat != N2_ROAD && mesh->cat != N2_TERRAIN) continue;
            for (int v = 0; v < mesh->nverts; v++) {
                const float *p = mesh->verts + v * 5;
                float dx = p[0] - support_x;
                float dy = p[1] - support_y;
                float d2 = dx * dx + dy * dy;
                if (d2 < bestd) {
                    bestd = d2;
                    world2_support_ref = p[2];
                    have_reference = 1;
                }
            }
        }
        if (have_reference) {
            WGroundHit support;
            world2_support_cat = world_ground_hit(&world.neighborhood.scene,
                                                   support_x, support_y,
                                                   world2_support_ref, &support);
            if (world2_support_cat != WSURF_NONE) world2_spawn_z = support.z;
        }
    }

    if (instance_audit) {
        const WInstStats *st = &world.neighborhood.inst_stats;
        long triangles = 0, finite_failures = 0;
        int classes[8] = {0};
        for (int i = 0; i < world.neighborhood.scene.count; i++) {
            const N2Mesh *mesh = &world.neighborhood.scene.meshes[i];
            triangles += mesh->nidx / 3;
            if (mesh->scen < 8) classes[mesh->scen]++;
            for (int v = 0; v < mesh->nverts; v++)
                for (int c = 0; c < 3; c++) {
                    float q = mesh->verts[v * 5 + c];
                    if (!isfinite(q) || fabsf(q) > 1e8f) finite_failures++;
                }
        }
        printf("INSTANCE AUDIT bundle=%s home=%d regions=%d/%d radius=%.1f\n",
               st->bundle[0] ? st->bundle : "-", st->home_region,
               st->regions_selected, st->regions_total, world_options.view_radius);
        printf("INSTANCE counts seen=%ld in-range=%ld meshes=%ld missing=%ld "
               "own-matrix=%ld instanced-ground=%ld rejected=%ld triangles=%ld "
               "vista=%d\n",
               st->instances_seen, st->instances_in_range, st->meshes_placed,
               st->missing_models, st->own_matrix_meshes,
               st->instanced_ground_meshes, st->rejected_meshes,
               triangles, world.neighborhood.vista.count);
        printf("INSTANCE model-links keyed=%ld lod-fallback=%ld unkeyed-name=%ld\n",
               st->keyed_models, st->lod_fallbacks, st->unkeyed_models);
        printf("INSTANCE scene classes none=%d terrain=%d building=%d prop=%d "
               "tree=%d wall=%d struct=%d other=%d\n",
               classes[0], classes[1], classes[2], classes[3],
               classes[4], classes[5], classes[6], classes[7]);
        printf("INSTANCE finite-coordinate-failures=%ld\n", finite_failures);
        printf("INSTANCE support spawn=(%.3f,%.3f,%.3f) reference=%.3f category=%s\n",
               world2_spawn_xy[0], world2_spawn_xy[1], world2_spawn_z,
               world2_support_ref,
               world2_support_cat == WSURF_ROAD ? "ROAD" :
               world2_support_cat == WSURF_TERRAIN ? "TERRAIN" : "NONE");
        return nm > 0 && !finite_failures && world2_support_cat != WSURF_NONE ? 0 : 1;
    }
    if (world2 && nm > 0 && world2_support_cat == WSURF_NONE) {
        fprintf(stderr, "open-world spawn (%.3f, %.3f) has no ROAD/TERRAIN support "
                        "near the authored layer reference %.3f\n",
                resident_audit ? resident_audit_xy[0] : world2_spawn_xy[0],
                resident_audit ? resident_audit_xy[1] : world2_spawn_xy[1],
                world2_support_ref);
        return 1;
    }

    /* --objdump: write the exact post-dedup, world-space scene the GPU batches
       are built from to a .obj, then exit. Independent parser-vs-renderer check:
       if this opens coherent in Blender/MeshLab, the assembly is sound and any
       on-screen mangling is strictly the GL path or camera. Runs before any GL. */
    if (objdump) {
        FILE *of = fopen(objdump, "w");
        if (!of) { fprintf(stderr, "objdump: cannot write %s\n", objdump); return 1; }
        const N2Scene *s = &world.neighborhood.scene;
        fprintf(of, "# OpenUG2 scene export  track=%s  meshes=%d (post-dedup, world space)\n",
                trackname, s->count);
        long base = 1, tv = 0, tf = 0;   /* OBJ is 1-indexed */
        for (int mi = 0; mi < s->count; mi++) {
            const N2Mesh *m = &world.neighborhood.scene.meshes[mi];
            fprintf(of, "o m%d_%.31s\n", mi, m->sname[0] ? m->sname : "mesh");
            for (int v = 0; v < m->nverts; v++) {
                const float *p = m->verts + v*5;
                fprintf(of, "v %.3f %.3f %.3f\n", p[0], p[1], p[2]);
                fprintf(of, "vt %.4f %.4f\n", p[3], p[4]);
            }
            for (int t = 0; t + 2 < m->nidx; t += 3) {
                long a = base + m->idx[t], b = base + m->idx[t+1], c = base + m->idx[t+2];
                fprintf(of, "f %ld/%ld %ld/%ld %ld/%ld\n", a,a, b,b, c,c);
            }
            base += m->nverts; tv += m->nverts; tf += m->nidx/3;
        }
        fclose(of);
        printf("objdump: wrote %s  (%ld verts, %ld tris, %d meshes)\n",
               objdump, tv, tf, s->count);
        return 0;
    }
    if (!nm) { fprintf(stderr, "no track data\n  (pass your NFSU2 data dir: nfsu2 /path/to/data)\n"); return 1; }
    N2Scene scene = world.neighborhood.scene;   /* shares world.neighborhood.scene.meshes */
    g_stage5_world.scene=&scene;
    g_stage5_world.drive=&g_stage1;g_stage5_world.ride=&g_ride;g_stage5_world.ride_ready=&g_ride_ready;
    g_stage5_world.collision=&world.neighborhood.track_collision;
    /* The stored SKYDOME references the sunrise dome/cap pair. LOC4 also
       ships structurally matching sunset/night pairs; remap only those two
       proven SKY keys before the normal world texture resolver runs. */
    for (int i = 0; i < scene.count; i++)
        if (scene.meshes[i].cat == N2_SKY)
            scene.meshes[i].texkey = n2_sky_remap_key(sky_profile, scene.meshes[i].texkey);
    const uint32_t sky_dome_key = n2_sky_remap_key(sky_profile, 0x2414a01eu);
    const uint32_t sky_cap_key  = n2_sky_remap_key(sky_profile, 0x5fb8bcd1u);
    printf("loaded %d submeshes from %d region(s)\n", nm, world.neighborhood.nreg);
    printf("terrain texture TRN_GRASSC: %s\n", world.neighborhood.have_grass ? "ok" : "-");
    int nroad = 0, nterr = 0;
    for (int i = 0; i < nm; i++) {
        if (scene.meshes[i].cat == N2_ROAD) nroad++;
        else if (scene.meshes[i].cat == N2_TERRAIN) nterr++;
    }
    printf("categories: road=%d terrain=%d other=%d\n", nroad, nterr, nm-nroad-nterr);
    /* scenery semantics from each mesh's own asset name (0x134011) */
    {   int sc[8] = {0}, named = 0;
        for (int i = 0; i < nm; i++) { int c2 = scene.meshes[i].scen;
            if (c2 < 8) sc[c2]++; if (c2) named++; }
        printf("scenery: %d/%d named (%.1f%%)", named, nm, nm ? 100.0*named/nm : 0.0);
        for (int c2 = 1; c2 <= N2_SC_OTHER; c2++)
            if (sc[c2]) printf("  %s=%d", n2_scen_name(c2), sc[c2]);
        printf("\n");
        for (int i = 0, shown = 0; i < nm && shown < 3; i++)
            if (scene.meshes[i].scen == N2_SC_PROP) { float bb[6];
                n2_mesh_bbox(&scene.meshes[i], bb); shown++;
                printf("  join sample: %-26s [%s]  bbox X[%.1f..%.1f] Y[%.1f..%.1f] Z[%.1f..%.1f]\n",
                       scene.meshes[i].sname, n2_scen_name(scene.meshes[i].scen),
                       bb[0],bb[1],bb[2],bb[3],bb[4],bb[5]); }
    }

    /* scene centroid + extent for the camera */
    float cx=0,cy=0,cz=0; long cnt=0;
    float mn[3]={1e30f,1e30f,1e30f}, mx[3]={-1e30f,-1e30f,-1e30f};
    for (int i=0;i<nm;i++) for (int v=0;v<scene.meshes[i].nverts;v++) {
        float *p = scene.meshes[i].verts + v*5;
        cx+=p[0]; cy+=p[1]; cz+=p[2]; cnt++;
        for (int c=0;c<3;c++){ if(p[c]<mn[c])mn[c]=p[c]; if(p[c]>mx[c])mx[c]=p[c]; }
    }
    if (cnt){ cx/=cnt; cy/=cnt; cz/=cnt; }
    float maxr = 1;
    for (int c=0;c<3;c++) if ((mx[c]-mn[c])/2 > maxr) maxr = (mx[c]-mn[c])/2;

    /* densest built-up spot: bin building (N2_OTHER) mesh positions into a grid
       and take the peak cell. The geometry centroid is often an open hole (the
       city spreads in a ring), so this is where to start the car for a view
       that actually frames buildings. Falls back to the centroid if no props. */
    float densx = cx, densy = cy;
    {
        static int hist[40][40]; memset(hist, 0, sizeof hist);
        float gw = (mx[0]-mn[0])/40.0f, gh = (mx[1]-mn[1])/40.0f;
        if (gw > 1e-3f && gh > 1e-3f) {
            for (int i=0;i<nm;i++) if (scene.meshes[i].cat == N2_OTHER && scene.meshes[i].nverts) {
                float *p = scene.meshes[i].verts;          /* first vertex ~ mesh location */
                int gx=(int)((p[0]-mn[0])/gw), gy=(int)((p[1]-mn[1])/gh);
                if (gx<0)gx=0; if (gx>39)gx=39; if (gy<0)gy=0; if (gy>39)gy=39;
                hist[gx][gy]++;
            }
            int best=0, bx=20, by=20;
            for (int gx=0;gx<40;gx++) for (int gy=0;gy<40;gy++)
                if (hist[gx][gy] > best) { best=hist[gx][gy]; bx=gx; by=gy; }
            if (best > 0) { densx = mn[0]+(bx+0.5f)*gw; densy = mn[1]+(by+0.5f)*gh; }
        }
    }
    printf("dense build-up centre: (%.0f,%.0f)\n", densx, densy);

    /* Building collision footprints for the LEGACY (non-world2) path.
     *
     * Sized from the scene, not a fixed 32768: phys_collect_walls emits at most
     * one rect per mesh, so scene.count is the exact bound, and world_resident.c
     * already sizes its own copy that way. The old fixed cap silently stopped
     * mid-scene -- STREAML4RA needs 36522 rects, so 3754 of them, and every mesh
     * after the cut, simply had no wall collision on that path. It also printed
     * the cap as if it were a count, which is what made it look like a whole-map
     * defect: it is not, because when world2 is on (the default) the resident's
     * own collision arrays replace these below and a failed resident build is
     * fatal. So on the default path this collection was 15.8 ms of startup work
     * whose result was thrown away unread; only --face-census still needs it. */
    float (*obst)[4] = NULL;
    int *obstsrc = NULL;             /* source mesh per rect, same collection pass */
    float (*obstz)[2] = NULL;        /* its Z span, measured in that same pass */
    int nobst = 0;
    if (!world2 || facecensus) {
        obst    = (float (*)[4])malloc((size_t)scene.count * sizeof *obst);
        obstsrc = (int *)malloc((size_t)scene.count * sizeof *obstsrc);
        obstz   = (float (*)[2])malloc((size_t)scene.count * sizeof *obstz);
        if (!obst || !obstsrc || !obstz) {
            fprintf(stderr, "collision obstacles: out of memory for %d meshes\n",
                    scene.count);
            return 1;
        }
        nobst = phys_collect_walls(&scene, obst, obstsrc, obstz, scene.count);
        phys_wall_index_build((const float (*)[4])obst,(const float (*)[2])obstz,nobst);
        printf("collision obstacles: %d buildings (legacy collision path)\n", nobst);
    }
    if (facecensus) {
        /* M131 evidence: how tall is a near-vertical face on a collision mesh?
           The threshold that separates a seam from a barrier has to come out of
           this distribution, not out of a guess. Counted per triangle, using
           the same |nz| < 0.30 criterion the narrow phase applies. */
        static const float B[] = {0.05f,0.10f,0.20f,0.30f,0.50f,0.75f,0.90f,1.20f,
                                  2.00f,4.00f,8.00f,1e9f};
        long hist[12]; memset(hist, 0, sizeof hist);
        long nface = 0, nmesh = 0;
        for (int o = 0; o < nobst; o++) {
            int mi = obstsrc[o];
            if (mi < 0 || mi >= scene.count) continue;
            const N2Mesh *m = &scene.meshes[mi]; nmesh++;
            for (int t = 0; t + 2 < m->nidx; t += 3) {
                const float *A = m->verts + m->idx[t]*5;
                const float *Bv = m->verts + m->idx[t+1]*5;
                const float *C = m->verts + m->idx[t+2]*5;
                float e1[3], e2[3], n[3];
                for (int a = 0; a < 3; a++) { e1[a]=Bv[a]-A[a]; e2[a]=C[a]-A[a]; }
                n[0]=e1[1]*e2[2]-e1[2]*e2[1]; n[1]=e1[2]*e2[0]-e1[0]*e2[2];
                n[2]=e1[0]*e2[1]-e1[1]*e2[0];
                float L=sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]); if (L<1e-9f) continue;
                if (fabsf(n[2]/L) >= 0.30f) continue;
                float lo=A[2], hi=A[2];
                if (Bv[2]<lo) lo=Bv[2]; if (C[2]<lo) lo=C[2];
                if (Bv[2]>hi) hi=Bv[2]; if (C[2]>hi) hi=C[2];
                float span = hi-lo; nface++;
                for (int b = 0; b < 12; b++) if (span < B[b]) { hist[b]++; break; }
            }
        }
        printf("FACE CENSUS %s: %ld collision meshes, %ld near-vertical faces\n",
               trackname, nmesh, nface);
        float prev = 0;
        for (int b = 0; b < 12; b++) {
            printf("FACE   span %6.2f - %6.2f m : %8ld  (%5.2f%%, cumulative %5.2f%%)\n",
                   prev, B[b] > 1e8f ? 99.99f : B[b], hist[b],
                   nface ? 100.0*hist[b]/nface : 0.0,
                   nface ? 100.0*({ long c=0; for (int q=0;q<=b;q++) c+=hist[q]; c; })/nface : 0.0);
            prev = B[b];
        }
    }

    if (import_save && !import_original_save(import_save, dataroot)) return 2;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }

    /* engine sound, most to least authentic: the car's own Gnsu20 sweep
       recordings (matched by name), else an .abk sample bank (name-hash
       pick), else the procedural synth. */
    int nsweep = audio_load_ginsu_sweeps(dataroot, carname);
    int engbank = -1, nloops = 0;
    if (!nsweep) {
        engbank = audio_bank_for_car(carname);
        nloops = audio_load_engine_bank(dataroot, engbank);
        if (!nloops && engbank != 0) { engbank = 0; nloops = audio_load_engine_bank(dataroot, 0); }
    }
    SDL_AudioDeviceID adev = audio_init();
    if (!shot && !sshot && !raudit && !resident_route_audit) audio_menu_start(adev, dataroot);
    printf("engine audio: %s (%s)\n", adev ? "on" : "unavailable",
           nsweep ? "Gnsu20 sweeps" : nloops ? "game sample bank" : "procedural synth");
    if (nsweep) printf("engine sweeps: %d for %s (%.0f-%.0f rpm)\n", nsweep, carname,
                       g_engine.gin.accel_sweep.rpm_min, g_engine.gin.accel_sweep.rpm_max);
    else if (nloops) printf("engine bank: CAR_%02d for %s (%d loops incl idle)\n",
                            engbank, carname, nloops);
    /* Captures stay single-sampled unless --msaa asks: the reference images were made that way. */
    int samples = msaa_opt >= 0 ? msaa_opt : shot || sshot || raudit || resident_route_audit ? 0 : fsaa_startup_samples();
    rhi_set_samples(samples);
    if (rhi_prepare_window(RHI_BACKEND_DEFAULT) != RHI_OK) {
        fprintf(stderr, "render backend: not available in this build\n"); return 1;
    }
    /* Hidden, fixed-size capture windows avoid the desktop's visible-window
       size clamp (notably macOS), using the same production GL draw path. */
    const int capture_window = shot || raudit || resident_route_audit;
    if (!resolution_set && !capture_window && !sshot) size_saved(&render_width, &render_height);
    uint32_t window_flags = rhi_window_flags(RHI_BACKEND_DEFAULT);
#ifdef N2_VULKAN
    /* Headless SDL drivers cannot create a Vulkan surface; desktop drivers keep presentation. */
    const char *video_driver = SDL_GetCurrentVideoDriver();
    if (video_driver && (!strcmp(video_driver, "offscreen") || !strcmp(video_driver, "dummy")))
        window_flags &= ~(uint32_t)SDL_WINDOW_VULKAN;
#endif
    SpeedBlur speed_blur = {0};
    SDL_Window *win = SDL_CreateWindow("OpenUG2",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, render_width, render_height,
        window_flags |
        (capture_window ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE));
    if (!win) { fprintf(stderr,"window: %s\n",SDL_GetError()); return 1; }
    /* The device also sets tightly packed readback rows (odd-width captures)
       and the swap interval: audits pace explicitly, so no vsync for them. */
    { RhiDeviceDesc dev = { RHI_BACKEND_DEFAULT,
                            shot || ai_drive_audit || !vsync_saved() ? 0u : (uint32_t)RHI_DEVICE_VSYNC, win };
      if (rhi_device_create(&dev) != RHI_OK) return 1; }
    const RhiCaps *caps = rhi_caps();
    printf("anti-aliasing: %d sample(s) per pixel (most %d)\n", samples > caps->max_samples ? caps->max_samples : samples > 1 ? samples : 1, caps->max_samples);
    { int32_t dw,dh; const int32_t *limit = caps->max_viewport;
      rhi_drawable_size(&dw,&dh);
      printf("render size: requested %dx%d, drawable %dx%d (%s)\n",
             render_width,render_height,dw,dh,capture_window ? "capture" : "interactive");
      if (capture_window && (dw!=render_width || dh!=render_height ||
                             dw>limit[0] || dh>limit[1])) {
          fprintf(stderr,"Cannot capture the requested resolution on this display/GL backend\n");
          rhi_device_destroy(); SDL_DestroyWindow(win); SDL_Quit();
          return 1;
      }
    }
    SDL_GameController *controller = NULL;
    for (int i = 0; i < SDL_NumJoysticks() && !controller; i++)
        if (SDL_IsGameController(i)) controller = SDL_GameControllerOpen(i);
    cx_init(&g_cx);                                      /* bindings: retail defaults, then the persisted ones */
    tc_init(&touch, touch_opt, touch_opt && SDL_NumJoysticks() == 0, touch_opt);
    if (touch_opt) touch_draw = tc_draw_create();
    if (perf_csv) pf_open(perf_csv);
    /* S3TC lets car/rim TPK textures upload their DXT blocks directly
       (glCompressedTexImage2D) instead of the CPU-decoded RGBA. */
    g_tex_s3tc = caps->tex_bc1;
    printf("texture path: %s\n", g_tex_s3tc ? "S3TC direct (glCompressedTexImage2D)"
                                            : "CPU DXT decode (no s3tc extension)");
    /* Texture detail, set before any texture is uploaded so the first upload
       already gets the requested filter. */
    { g_tex_aniso_max = caps->max_anisotropy > 1.0f ? (int)caps->max_anisotropy : 1;
      float want = g_dbg.tex_detail;
      if (want > (float)g_tex_aniso_max) want = (float)g_tex_aniso_max;
      if (want < 1.0f) want = 1.0f;
      g_tex_aniso = want; g_dbg.tex_detail = want;
      printf("texture detail: %.0fx anisotropic (max %dx)%s\n", (double)want,
             g_tex_aniso_max, g_tex_aniso_max <= 1 ? " -- extension absent" : ""); }
    /* Optional HD texture overrides; nothing is scanned or uploaded without a
       directory, so the default path is unchanged. */
    {
        /* <game>/OpenUG2Textures is picked up without a flag. */
        static char imported[1200];
        struct stat folder;
        snprintf(imported, sizeof imported, "%s/OpenUG2Textures", dataroot);
        if (!tex_override_dir && !stat(imported, &folder) && (folder.st_mode & S_IFDIR))
            tex_override_dir = imported;
    }
    if (tex_override_dir && !tex_override_off)
        tex_override_init(tex_override_dir, tex_override_budget);
#ifdef DEBUG_UI
    dbgui_init(win, SDL_GL_GetCurrentContext());
#endif

    RProg rp = render_program();
    UG2WorldPipelines wpipe;   /* sky, vista and world passes */
    render_world_pipelines(&rp, &wpipe);
    UG2CarPipelines cpipe;     /* car bodies, glass, lamp halos */
    render_car_pipelines(&rp, &cpipe);
    const UG2OverlayPipelines *ovp = render_overlay_pipelines(&rp);   /* HUD, menu, nitro */
    HeadlightShadows headlight_shadows = {0};
    RhiTexture world_headlight_tex = {0};
    RhiTexture headlight_pool_tex = {0};   /* 2PLAYERHEADLIGHT1, original-style lights */
    RhiTexture shop_icon_tex[SHOP_KINDS]; memset(shop_icon_tex, 0, sizeof shop_icon_tex);   /* SHOP_ICON_* */
    static const char *const race_icon_name[7] = { "MODE_ICON_CIRCUIT", "MODE_ICON_SPRINT", "MODE_ICON_STREET_CROSS", "MODE_ICON_DRAG",
                                                   "MODE_ICON_DRIFT", "MODE_ICON_U_RACING_LEAGUE", "MODE_ICON_SUV" };
    RhiTexture star_icon_tex[4]; memset(star_icon_tex, 0, sizeof star_icon_tex);   /* the timed drives' markers and their star on the map; the X of a sponsor's race */
    RhiTexture race_icon_tex[7]; memset(race_icon_tex, 0, sizeof race_icon_tex);   /* the race markers' MODE_ICON_* */
    RhiTexture shop_fx_tex[2] = {{0},{0}};   /* XE_RINGWAVEA, SFX_SMOKE_A_CS */
    RhiBuffer rain_vbo = {0};
    RhiBuffer wall_debug_vbo = {0};
    RoadReflections road_reflections = {0};
    RearMirror rear_mirror = {0};
    CarEnvironment car_environment={0};
    CarShadow player_shadow={0},opponent_shadow={0};

    /* Per-mesh track textures: each mesh's diffuse key (0x134012) resolves to a
       texture in the region's own STREAM TPK (grass/road/props) or the shared
       LOC4DYNTEX pack (sky/facades). Decode each distinct key once, reject any
       that decode to noise (wrong format / swizzled surface), map key->GL tex.
       Generalises the old hard-coded TRN_GRASSC/RDP_PARKING lookup across
       regions (L4RR uses ORG_GRASS_001 etc.). */
    if (smaudit) {
        printf("\nMILESTONE: 98  target texture %08x\n", smkey);
        /* re-decode the same key through the same lookup to report its source form */
        N2Tex tt = {0}; int ok = 0; const char *via = "-";
        for (int r = 0; r < world.neighborhood.nreg && !ok; r++) {
            WRegion *g = &world.neighborhood.rgn[r];
            if (!g->data) continue;
            ok = n2_tpk_decode(g->data, g->len, g->tpk, smkey, &tt);
            if (ok) via = "region STREAM TPK (n2_tpk_decode)";
        }
        if (!ok && world.neighborhood.loc4) { ok = n2_load_car_tex_by_key(world.neighborhood.loc4, world.neighborhood.loc4len, smkey, &tt);
                                 if (ok) via = "LOC4DYNTEX (n2_load_car_tex_by_key)"; }
        if (!ok && world.neighborhood.master) { ok = n2_tpk_decode(world.neighborhood.master, world.neighborhood.masterlen,
                                                      world.neighborhood.mastertpk, smkey, &tt);
                                   if (ok) via = "master TPK (n2_tpk_decode)"; }
        if (!ok) printf("  DECODE FAILED (region buffers already freed after bind)\n");
        else {
            printf("  resolved via          %s\n", via);
            printf("  dimensions            %d x %d\n", tt.w, tt.h);
            printf("  decoded surface       %s%s\n", tt.rgb ? "RGB" : "none",
                   tt.alpha ? " + alpha plane" : "");
            printf("  raw S3TC blob         %s  dxtfmt %d  dxtlen %d\n",
                   tt.dxt ? "present" : "ABSENT", tt.dxtfmt, tt.dxtlen);
            if (tt.dxt && tt.dxtfmt) {   /* same walk upload_tpk_texture_to_gpu uses */
                int bpb = (tt.dxtfmt == 1) ? 8 : 16;
                int lw = tt.w, lh = tt.h, off = 0, level = 0, complete = 0;
                for (;;) { int bw = lw<4?1:lw/4, bh = lh<4?1:lh/4, sz = bw*bh*bpb;
                           if (off + sz > tt.dxtlen) break;
                           off += sz; level++;
                           if (lw==1 && lh==1) { complete = 1; break; }
                           if (lw>1) lw/=2; if (lh>1) lh/=2; }
                printf("  encoded mip levels    %d  chain complete to 1x1: %s\n",
                       level, complete ? "YES" : "NO");
            } else
                printf("  encoded mip levels    0  (world path decodes to RGB and calls "
                       "glGenerateMipmap; the TPK chain is never retained)\n");
            free(tt.rgb); free(tt.alpha); free(tt.dxt);
        }
        printf("\n");
    }
    if (fbcensus) {
        /* Re-run the production walk in THIS translation unit so the census
           statics in nfsu2.h (which each TU owns its own copy of) are the ones
           that get filled. Same function, same buffer, same key set world.c
           assembles: region TPK + LOC4 + master. Throwaway scene; the world the
           engine renders is the one world.c already built and is untouched. */
        static uint32_t ck[16384]; int nck = 0;
        for (int r = 0; r < world.neighborhood.nreg; r++) {
            WRegion *g = &world.neighborhood.rgn[r];
            if (!g->data) continue;
            nck = n2_tpk_keys(g->data, g->tpk, ck, 16384);
            if (world.neighborhood.loc4 && nck < 16384)
                nck += n2_car_tex_keys(world.neighborhood.loc4, world.neighborhood.loc4len, ck + nck, 16384 - nck);
            if (world.neighborhood.master && nck < 16384)
                nck += n2_tpk_keys(world.neighborhood.master, world.neighborhood.mastertpk, ck + nck, 16384 - nck);
            N2Scene tmp = {0};
            n2_walk_meshes(g->data, 0, g->len, &tmp, ck, nck);
            for (int i = 0; i < tmp.count; i++) {
                free(tmp.meshes[i].verts); free(tmp.meshes[i].idx); free(tmp.meshes[i].vcol);
            }
            free(tmp.meshes);
            break;   /* single-region audit */
        }
        if (b02probe) {
            const unsigned char *rd = NULL;
            for (int r = 0; r < world.neighborhood.nreg; r++) if (world.neighborhood.rgn[r].data) { rd = world.neighborhood.rgn[r].data; break; }
            printf("\nMILESTONE: 104  0x134B02 stride/field probe  track=%s\n", trackname);
            printf("Method: for each B02 body, try every 4-aligned stride that divides it\n"
                   "exactly; at each stride try every 4-aligned (start,count) u32 field pair\n"
                   "and require a COMPLETE contiguous partition of the paired B03 usable\n"
                   "index span, every count a positive multiple of 3. Nothing is inferred\n"
                   "from names or textures.\n\n");
            for (int a = 0; a < n2_m102_ns[N2_FB_MALFORMED]; a++) {
                N2FbRec *r = &n2_m102_s[N2_FB_MALFORMED][a];
                if (r->b02off < 0) { printf("%-30s no B02 leaf\n", r->name); continue; }
                const unsigned char *p = rd + r->b02off;
                int detail = !strcmp(r->name, b02probe) || !strcmp(b02probe, "*");
                int pad = n2_skip_filler(p, (int)r->b02size);
                long body = (long)r->b02size - pad;
                const unsigned char *q = p + pad;
                /* n2_skip_filler eats EVERY leading 0x11 byte, including one that
                   is merely the low byte of the first bbox float. Test the leaf
                   at the skipped offset AND at offset 0. */
                /* pair-filler: the index-leaf convention is whole 0x1111 u16
                   words, so a lone trailing 0x11 byte is data, not filler. */
                int ppad = 0;
                while (ppad + 2 <= (int)r->b02size && p[ppad] == 0x11 && p[ppad+1] == 0x11) ppad += 2;
                long bases[3] = { pad, 0, ppad };
                for (int bi = 0; bi < 3; bi++) {
                    long base = bases[bi];
                    if (bi == 1 && base == pad) continue;
                    if (bi == 2 && (base == pad || base == 0)) continue;
                    long b2 = (long)r->b02size - base;
                    if (detail)
                        printf("   base +%-3ld (%s) body %4ld  body%%60 = %ld  -> %ld records\n",
                               base, bi == 0 ? "byte-filler skip" : bi == 1 ? "no skip"
                                                                            : "pair-filler skip",
                               b2, b2 % 60, b2 / 60);
                    if (b2 % 60) continue;
                    const unsigned char *qq = p + base;
                    long n = b2 / 60, chain = 0; int ok = 1;
                    for (long i = 0; i < n && ok; i++) {
                        uint32_t cv = n2_u32(qq + i*60 + 12);
                        uint32_t sv = n2_u32(qq + i*60 + 52);
                        uint32_t mv = n2_u32(qq + i*60 + 28);
                        if ((long)sv != chain || cv == 0 || cv % 3 ||
                            mv >= (uint32_t)r->nslot) ok = 0;
                        else chain += (long)cv;
                    }
                    if (detail || ok)
                        printf("   %-30s base +%-3ld 60B: %-7s chain %ld / avail %ld "
                               "(whole tris %ld, pad %ld) %s\n",
                               r->name, base, ok ? "VALID" : "invalid", chain, r->avail,
                               r->avail - r->avail%3, r->avail%3,
                               (ok && chain == r->avail - r->avail%3)
                                 ? " COVERS EVERY WHOLE TRIANGLE" : "");
                    if (ok && detail)
                        for (long i = 0; i < n; i++)
                            printf("       rec %ld  start %u count %u mat_id %u\n", i,
                                   n2_u32(qq + i*60 + 52), n2_u32(qq + i*60 + 12),
                                   n2_u32(qq + i*60 + 28));
                }
                if (detail)
                    printf("== %s  cat %s  slots %d  B02 size %u filler %d body %ld  "
                           "B03 usable %ld indices (%ld tris, remainder %ld)\n",
                           r->name, bc_cat(r->cat), r->nslot, r->b02size, pad, body,
                           r->avail, r->avail/3, r->avail%3);
                int nhit = 0; long hs = 0, hos = 0, hoc = 0, hn = 0;
                for (long st = 12; st <= 256 && st <= body; st += 4) {
                    if (body % st) continue;
                    long n = body / st;
                    if (n < 1 || n > 256) continue;
                    for (long os = 0; os + 4 <= st; os += 4)
                    for (long oc = 0; oc + 4 <= st; oc += 4) {
                        if (os == oc) continue;
                        long chain = 0; int ok = 1;
                        for (long i = 0; i < n && ok; i++) {
                            uint32_t sv = n2_u32(q + i*st + os);
                            uint32_t cv = n2_u32(q + i*st + oc);
                            if ((long)sv != chain) ok = 0;
                            else if (cv == 0 || cv % 3 || cv > 65535u) ok = 0;
                            else chain += (long)cv;
                        }
                        if (ok && chain == r->avail) {
                            nhit++;
                            if (nhit == 1) { hs = st; hos = os; hoc = oc; hn = n; }
                            if (detail && nhit <= 6)
                                printf("   HIT stride %3ld  n %3ld  start@+%-3ld count@+%-3ld  "
                                       "partition 0..%ld exact\n", st, n, os, oc, chain);
                        }
                    }
                }
                if (!detail) {
                    printf("%-30s body %5ld  avail %5ld  hits %2d", r->name, body, r->avail, nhit);
                    if (nhit) printf("  first: stride %ld n %ld start@+%ld count@+%ld", hs, hn, hos, hoc);
                    printf("\n");
                } else {
                    printf("   total field-layout hits: %d\n", nhit);
                    if (nhit) {
                        /* material-field candidates under the winning stride */
                        printf("   mat_id candidates at stride %ld (all values < %d):",
                               hs, r->nslot);
                        for (long om = 0; om + 4 <= hs; om += 4) {
                            if (om == hos || om == hoc) continue;
                            int ok = 1;
                            for (long i = 0; i < hn && ok; i++)
                                if (n2_u32(q + i*hs + om) >= (uint32_t)r->nslot) ok = 0;
                            if (ok) printf(" +%ld", om);
                        }
                        printf("\n");
                    }
                    printf("\n");
                }
            }
            /* one working 60-byte sibling of the same family, for comparison */
            printf("\nworking 60-byte sibling for comparison:\n");
        }
        static const char *fbn[N2_FB_NCAT] = {
            "1 validated per-submesh", "2 fallback: no 0x134B02",
            "3 fallback: multi-leaf",  "4 fallback: malformed/non-contiguous",
            "5 fallback: bad mat_id / empty or unresolved slot" };
        printf("\nMILESTONE: 102  ROAD/TERRAIN emission census  track=%s\n", trackname);
        long to = 0, tt = 0, ti = 0;
        for (int c = 0; c < N2_FB_NCAT; c++)
            { to += n2_m102_obj[c]; tt += n2_m102_tri[c]; ti += n2_m102_idx[c]; }
        printf("%-50s %8s %8s %10s %8s %8s\n", "category", "objects", "obj%",
               "indices", "tris", "tri%");
        for (int c = 0; c < N2_FB_NCAT; c++)
            printf("%-50s %8ld %7.2f%% %10ld %8ld %7.2f%%\n", fbn[c],
                   n2_m102_obj[c], to ? 100.0*n2_m102_obj[c]/to : 0.0,
                   n2_m102_idx[c], n2_m102_tri[c], tt ? 100.0*n2_m102_tri[c]/tt : 0.0);
        printf("%-50s %8ld %7.2f%% %10ld %8ld %7.2f%%\n", "TOTAL", to, 100.0, ti, tt, 100.0);
        printf("\ncategory 5 split: mat_id out of range %ld, empty slot %ld, "
               "slot key unresolved in this region's TPK set %ld\n",
               n2_m102_bad[0], n2_m102_bad[1], n2_m102_bad[2]);
        printf("emitted submesh ranges: %ld with their own resolved slot key, "
               "%ld falling back to the object's `last` key (%.3f%% of ranges)\n",
               n2_m102_rng_res, n2_m102_rng_unres,
               (n2_m102_rng_res + n2_m102_rng_unres)
                 ? 100.0*n2_m102_rng_unres/(n2_m102_rng_res + n2_m102_rng_unres) : 0.0);
        printf("\nmulti-slot fallback objects where `last` != slot 0 "
               "(the only immediate wrong-material candidates):\n");
        for (int c = 1; c < N2_FB_NCAT; c++)
            if (n2_m102_obj[c])
                printf("  %-48s %4ld of %4ld objects, %6ld tris (%.3f%% of all ROAD/TERRAIN tris)\n",
                       fbn[c], n2_m102_risk[c], n2_m102_obj[c], n2_m102_risktri[c],
                       tt ? 100.0*n2_m102_risktri[c]/tt : 0.0);
        for (int c = 1; c < N2_FB_NCAT; c++) {
            if (!n2_m102_ns[c]) continue;
            printf("\n%s -- first %d objects in load order:\n", fbn[c], n2_m102_ns[c]);
            printf("  %-30s %-8s %5s %5s %6s %9s %9s %-34s %s\n", "asset name", "cat",
                   "slots", "recs", "leaves", "fallback", "slot 0", "world XY / Z bounds", "tris");
            for (int a = 0; a < n2_m102_ns[c]; a++) {
                N2FbRec *r = &n2_m102_s[c][a];
                char bb[64];
                snprintf(bb, sizeof bb, "[%.0f %.0f][%.0f %.0f][%.1f %.1f]",
                         r->bb[0],r->bb[1], r->bb[2],r->bb[3], r->bb[4],r->bb[5]);
                printf("  %-30s %-8s %5d %5d %6d %9.8x %9.8x %-34s %6d%s\n",
                       r->name, bc_cat(r->cat), r->nslot, r->nsub, r->nleaf,
                       r->key, r->slot0, bb, r->ntri,
                       (r->nslot > 1 && r->key != r->slot0) ? "  <-- multi-slot, last != slot0"
                                                            : "");
            }
        }
        printf("\n");
    }
    /* --mesh-material (Milestone 100): re-walk ONE object's original records and
       dump its material linkage verbatim. Read-only; no parser, sampler, UV or
       asset change, and nothing is inferred from a texture name. */
    if (matdump) {
        const unsigned char *rd = NULL; long rl = 0; N2Tpk rtpk; const char *rn = "";
        for (int q = 0; q < world.neighborhood.nreg; q++) if (world.neighborhood.rgn[q].data) {
            rd = world.neighborhood.rgn[q].data; rl = world.neighborhood.rgn[q].len; rtpk = world.neighborhood.rgn[q].tpk;
            rn = world.neighborhood.rgn[q].name; break; }
        if (rd) {
            printf("MILESTONE: 100  object material dump  %s in %s\n\n", matmesh, rn);
            long ds = 0; uint32_t sz = 0;
            if (!m100_find(rd, 0, rl, matmesh, &ds, &sz))
                printf("object \"%s\" not found in %s (%d objects scanned)\n",
                       matmesh, rn, m100_nobj);
            else {
                            int cat = n2_mesh_category(rd, ds, ds + sz);

                            printf("object chunk 0x80134010 payload@%ld size %u  name \"%s\"  cat %s\n",
                                   ds, sz, matmesh, bc_cat(cat));
                            /* --- 0x134012 slot list, stored order --- */
                            N2Leaf t12[4]; int n12 = 0;
                            n2_find_leaves(rd, ds, ds + sz, 0x00134012u, t12, &n12, 4);
                            printf("\n0x134012 leaves: %d\n", n12);
                            uint32_t cand[64]; int ncand = 0;
                            for (int a = 0; a < n12; a++) {
                                printf("  leaf %d @%ld size %u  (stride-8 entries: %ld)\n",
                                       a, t12[a].off, t12[a].size, (long)t12[a].size/8);
                                for (long b = 0; b + 8 <= (long)t12[a].size; b += 8) {
                                    uint32_t k = n2_u32(rd + t12[a].off + b);
                                    uint32_t pad2 = n2_u32(rd + t12[a].off + b + 4);
                                    N2Tex tt = {0};
                                    int ok = k && n2_tpk_decode(rd, rl, rtpk, k, &tt);
                                    char nm[25] = "(unresolved)";
                                    if (ok) {   /* recover the 24-byte record name */
                                        for (int bl = 0; bl < rtpk.nblk && nm[0]=='('; bl++) {
                                            long hb = rtpk.blk[bl].hbeg, he = hb + rtpk.blk[bl].hsize;
                                            for (long z = hb; z + 0x40 < he; z++) {
                                                if (!(rd[z] >= 'A' && rd[z] <= 'Z')) continue;
                                                if (n2_u32(rd + z + 0x18) != k) continue;
                                                memcpy(nm, rd + z, 24); nm[24] = 0; break; }
                                        }
                                    }
                                    printf("    slot %-2ld payload@+%-6ld key %08x pad %08x  "
                                           "%-24s %s",
                                           b/8, b, k, pad2, ok ? nm : "-",
                                           ok ? "" : "UNRESOLVED");
                                    if (ok) printf("%d x %d", tt.w, tt.h);
                                    printf("\n");
                                    if (k && ncand < 64) cand[ncand++] = k;
                                    if (ok) { free(tt.rgb); free(tt.alpha); free(tt.dxt); }
                                }
                            }
                            /* --- what the production rule selects --- */
                            static uint32_t rkeys[16384];
                            int nrk = n2_tpk_keys(rd, rtpk, rkeys, 16384);
                            uint32_t sel = n2_mesh_texkey_cat(rd, ds, ds + sz, cat,
                                                              rkeys, nrk);
                            printf("\nn2_mesh_texkey_cat selects: %08x\n", sel);
                            printf("  rule: cat is %s -> returns `last`, the LAST non-zero u32\n"
                                   "        scanned at stride 4 over every 0x134012 leaf\n"
                                   "        (resolvability is NOT consulted for ROAD/TERRAIN)\n",
                                   bc_cat(cat));
                            /* --- geometry leaves --- */
                            N2Leaf vb[8], ib[8], sm[8]; int nvb=0, nib=0, nsm=0;
                            n2_find_leaves(rd, ds, ds + sz, 0x00134B01u, vb, &nvb, 8);
                            n2_find_leaves(rd, ds, ds + sz, 0x00134B03u, ib, &nib, 8);
                            n2_find_leaves(rd, ds, ds + sz, 0x00134B02u, sm, &nsm, 8);
                            printf("\n0x134B01 vertex leaves: %d, 0x134B03 index leaves: %d, "
                                   "0x134B02 submesh leaves: %d\n", nvb, nib, nsm);
                            for (int a = 0; a < nvb; a++) {
                                int pad3 = n2_skip_filler(rd + vb[a].off, (int)vb[a].size);
                                printf("  0x134B01[%d] @%ld size %u  filler %d  -> %d verts @24B\n",
                                       a, vb[a].off, vb[a].size, pad3,
                                       (int)((vb[a].size - pad3)/24));
                            }
                            for (int a = 0; a < nib; a++) {
                                int pad3 = n2_skip_filler(rd + ib[a].off, (int)ib[a].size);
                                printf("  0x134B03[%d] @%ld size %u  filler %d  -> %d u16 indices\n",
                                       a, ib[a].off, ib[a].size, pad3,
                                       (int)((ib[a].size - pad3)/2));
                            }
                            for (int a = 0; a < nsm; a++) {
                                int pad3 = n2_skip_filler(rd + sm[a].off, (int)sm[a].size);
                                long body = (long)sm[a].size - pad3;
                                printf("  0x134B02[%d] @%ld size %u  filler %d  body %ld  "
                                       "body%%60 = %ld\n", a, sm[a].off, sm[a].size, pad3,
                                       body, body % 60);
                            }
                            N2Sub sub[64];
                            int nsub = n2_mesh_submeshes(rd, ds, ds + sz, sub, 64);
                            printf("n2_mesh_submeshes decoded: %d record(s)%s\n", nsub,
                                   nsub ? "" : "  (returns 0: needs exactly 1 leaf and body%%60==0)");
                            for (int a = 0; a < nsub; a++)
                                printf("  sub %d  start %u count %u mat_id %u\n",
                                       a, sub[a].start, sub[a].count, sub[a].mat);
                            /* --- nearest-filter preview per candidate key --- */
                            printf("\ncandidate previews (1x nearest, no rescale):\n");
                            for (int a = 0; a < ncand; a++) {
                                N2Tex tt = {0};
                                if (!n2_tpk_decode(rd, rl, rtpk, cand[a], &tt)) {
                                    printf("  %08x  no decode\n", cand[a]); continue; }
                                char pp[1024];
                                snprintf(pp, sizeof pp, "%s_%s_slot%d_%08x_%dx%d.png",
                                         matdump, matmesh, a, cand[a], tt.w, tt.h);
                                write_png(pp, tt.w, tt.h, tt.rgb);
                                printf("  %08x %dx%d -> %s\n", cand[a], tt.w, tt.h, pp);
                                free(tt.rgb); free(tt.alpha); free(tt.dxt);
                            }
            }
            printf("\n");
        }
    }

    /* --tpk-record (Milestone 99): every RAW TPK record carrying one key, in the
       exact sources and the exact scan order world_bind_textures uses. Read-only
       -- it re-walks the same 0x7c-byte record layout n2_tpk_decode walks and
       prints the fields verbatim; no decode, sampler, UV or asset change. */
    if (tpkrec) {
        printf("MILESTONE: 99  raw TPK records for key %08x\n", tpkkey);
        printf("record layout (Nikki minus the 0x0C name pad): name@+0x00(24B) "
               "key@+0x18 Offset@+0x24 PaletteOffset@+0x28 Size@+0x2c "
               "PaletteSize@+0x30 W@+0x38(u16) H@+0x3a(u16)\n\n");
        int nfound = 0, firstw = 0, firsth = 0, firstdone = 0;
        char firstsrc[128] = "-"; uint32_t f_off=0, f_pal=0, f_psz=0;
        long f_dbase = 0; const unsigned char *f_d = NULL; long f_len = 0;
        N2Tpk firsttpk = {0};
        for (int pass = 0; pass < 4; pass++) {
            const unsigned char *d = NULL; long dl = 0; N2Tpk tp; char label[128];
            if (pass == 0) {
                int r = -1;
                for (int q = 0; q < world.neighborhood.nreg; q++) if (world.neighborhood.rgn[q].data) { r = q; break; }
                if (r < 0) continue;
                d = world.neighborhood.rgn[r].data; dl = world.neighborhood.rgn[r].len; tp = world.neighborhood.rgn[r].tpk;
                snprintf(label, sizeof label, "STREAM%s.BUN local TPK", world.neighborhood.rgn[r].name + 6);
            } else if (pass == 1) {
                if (!world.neighborhood.loc4) { printf("[LOC4 fallback: not present]\n"); continue; }
                d = world.neighborhood.loc4; dl = world.neighborhood.loc4len; tp = n2_tpk_open(d, dl);
                snprintf(label, sizeof label, "TRACKS/LOC4DYNTEX.BIN");
            } else if (pass == 2) {
                if (!world.neighborhood.master) { printf("[master fallback: not present]\n"); continue; }
                d = world.neighborhood.master; dl = world.neighborhood.masterlen; tp = world.neighborhood.mastertpk;
                snprintf(label, sizeof label, "master TPK");
            } else {
                if (!world.neighborhood.common) { printf("[common fallback: not present]\n"); continue; }
                d = world.neighborhood.common; dl = world.neighborhood.commonlen; tp = world.neighborhood.commontpk;
                snprintf(label, sizeof label, "GLOBAL/InGameCommon.bun");
            }
            for (int b = 0; b < tp.nblk; b++) {
                long hbeg = tp.blk[b].hbeg, hend = hbeg + tp.blk[b].hsize;
                long dbase = tp.blk[b].dbase;
                for (long i = hbeg; i + 0x40 < hend; i++) {
                    if (!(d[i] >= 'A' && d[i] <= 'Z')) continue;
                    if (n2_u32(d + i + 0x18) != tpkkey) continue;
                    char nm[25]; memcpy(nm, d + i, 24); nm[24] = 0;
                    for (int c = 0; c < 24; c++) if (nm[c] && (nm[c] < 32 || nm[c] > 126)) nm[c] = '.';
                    uint32_t off = n2_u32(d+i+0x24), paloff = n2_u32(d+i+0x28);
                    uint32_t sz = n2_u32(d+i+0x2c), palsz = n2_u32(d+i+0x30);
                    int w = d[i+0x38] | d[i+0x39]<<8, hh = d[i+0x3a] | d[i+0x3b]<<8;
                    int isp8 = palsz >= 1024;
                    long pixend = dbase + off + (long)w*hh;
                    long palend = dbase + paloff + 1024;
                    printf("record %d\n", nfound);
                    printf("  source file/block     %s, block %d (hdr@%ld size %ld, dbase %ld)\n",
                           label, b, hbeg, (long)tp.blk[b].hsize, dbase);
                    printf("  24-byte name          \"%s\"\n", nm);
                    printf("  key                   %08x\n", n2_u32(d+i+0x18));
                    printf("  Offset / PaletteOffset %u / %u\n", off, paloff);
                    printf("  Size / PaletteSize     %u / %u\n", sz, palsz);
                    printf("  W / H raw u16          %d x %d\n", w, hh);
                    printf("  classification         %s\n",
                           isp8 ? "P8 (PaletteSize >= 1024)"
                                : ((long)sz > (long)w*hh*9/10 ? "DXT3 (Size > W*H*0.9)"
                                                              : "DXT1"));
                    printf("  W*H                    %ld  (Size %u -> %s)\n",
                           (long)w*hh, sz,
                           (long)sz == (long)w*hh ? "EXACTLY W*H (1 byte/texel index plane)"
                           : (long)sz > (long)w*hh ? "larger than W*H" : "smaller than W*H");
                    printf("  pixel range valid      %s (dbase+Offset+W*H = %ld vs len %ld)\n",
                           pixend <= dl ? "yes" : "NO", pixend, dl);
                    printf("  palette range valid    %s (dbase+PaletteOffset+1024 = %ld)\n",
                           isp8 ? (palend <= dl ? "yes" : "NO") : "n/a", palend);
                    if (!firstdone) {
                        firstdone = 1; firstw = w; firsth = hh;
                        snprintf(firstsrc, sizeof firstsrc, "%s block %d", label, b);
                        f_off=off; f_pal=paloff; f_psz=palsz;
                        f_dbase=dbase; f_d=d; f_len=dl; firsttpk=tp;
                    }
                    nfound++;
                    i += 0x7b;
                }
            }
        }
        printf("\ntotal raw records with this key: %d\n", nfound);
        if (firstdone) {
            printf("world_bind_textures resolves FIRST: %s  ->  raw W/H %d x %d\n",
                   firstsrc, firstw, firsth);
            N2Tex chk = {0};
            int ok = n2_tpk_decode(f_d, f_len, firsttpk, tpkkey, &chk);
            printf("n2_tpk_decode returns:            %s  %d x %d   -> raw==decoded: %s\n",
                   ok ? "ok" : "FAILED", chk.w, chk.h,
                   (ok && chk.w == firstw && chk.h == firsth) ? "YES" : "NO");
            /* M145: authored draw-mode bytes and alpha range -- not printed
               by the original M99 dump, needed for batch/mode attribution. */
            if (ok) {
                int amin = 256, amax = -1;
                if (chk.alpha)
                    for (long q = 0; q < (long)chk.w*chk.h; q++) {
                        if (chk.alpha[q] < amin) amin = chk.alpha[q];
                        if (chk.alpha[q] > amax) amax = chk.alpha[q];
                    }
                printf("authored draw bytes (order,usage,blend,wz) = (%u,%u,%u,%u) "
                       "-> n2_tex_mode=%d   alpha %s [%d..%d]\n",
                       chk.order, chk.usage, chk.blend, chk.wz, n2_tex_mode(&chk),
                       chk.alpha ? "present" : "NULL(opaque)", amin, amax);
            }
            /* 1x nearest PNG of the SELECTED record, straight from its own bytes */
            if (ok && f_d && f_psz >= 1024 &&
                f_dbase + f_pal + 1024 <= f_len &&
                f_dbase + f_off + (long)firstw*firsth <= f_len) {
                unsigned char *px = (unsigned char *)malloc((size_t)firstw*firsth*3);
                const unsigned char *pal = f_d + f_dbase + f_pal;
                const unsigned char *ix  = f_d + f_dbase + f_off;
                for (long q = 0; q < (long)firstw*firsth; q++) {
                    const unsigned char *c = pal + (long)ix[q]*4;
                    px[q*3]=c[0]; px[q*3+1]=c[1]; px[q*3+2]=c[2];
                }
                char pp[1024]; snprintf(pp, sizeof pp, "%s_%08x_%dx%d.png",
                                        tpkrec, tpkkey, firstw, firsth);
                write_png(pp, firstw, firsth, px);
                printf("wrote 1x nearest PNG (no rescale, no filter): %s\n", pp);
                free(px);
                /* index-plane sanity: how much of the 256-entry palette is used */
                int used[256]; memset(used, 0, sizeof used); int nu = 0;
                for (long q = 0; q < (long)firstw*firsth; q++)
                    if (!used[ix[q]]) { used[ix[q]] = 1; nu++; }
                printf("index plane: %ld bytes read, %d distinct palette entries used\n",
                       (long)firstw*firsth, nu);
            }
            free(chk.rgb); free(chk.alpha); free(chk.dxt);
        }
        printf("\n");
    }
    static uint32_t legacy_tmapkey[2048]; static RhiTexture legacy_tmaptex[2048];
    static unsigned char legacy_tmapmode[2048];
    uint32_t *tmapkey = legacy_tmapkey;
    RhiTexture *tmaptex = legacy_tmaptex;
    unsigned char *tmapmode = legacy_tmapmode;
    int ntmap = 0;
    if (world2) {
        uint32_t resident_gpu_begin = SDL_GetTicks();
        float validate_x = resident_audit ? resident_audit_xy[0] : world2_spawn_xy[0];
        float validate_y = resident_audit ? resident_audit_xy[1] : world2_spawn_xy[1];
        active_resident = (WorldResident *)calloc(1, sizeof *active_resident);
        if (!active_resident) {
            fprintf(stderr, "world resident: out of memory\n");
            return 1;
        }
        active_resident->world = world.neighborhood;
        active_resident->center[0] = active_resident->world.center[0];
        active_resident->center[1] = active_resident->world.center[1];
        active_resident->radius = active_resident->world.radius;
        active_resident->generation = 1;
        if (!world_resident_validate_cpu(active_resident,
                                         validate_x, validate_y,
                                         world2_spawn_z) ||
            !world_resident_resources_build(&active_resident->resources,
                                            &active_resident->world, NULL)) {
            fprintf(stderr, "world resident: initial GPU/collision build failed\n");
            world_resident_free(active_resident);
            world_texture_cache_clear();
            return 1;
        }
        world.neighborhood = active_resident->world; /* non-owning active view */
        scene = active_resident->world.scene;
        tmapkey = active_resident->resources.texture_keys;
        tmaptex = active_resident->resources.textures;
        tmapmode = active_resident->resources.texture_modes;
        ntmap = active_resident->resources.texture_count;
        obst = active_resident->resources.obstacles;
        obstz = active_resident->resources.obstacle_z;
        obstsrc = active_resident->resources.obstacle_src;
        nobst = active_resident->resources.obstacle_count;
        phys_wall_index_build((const float (*)[4])obst,(const float (*)[2])obstz,nobst);
        if (resident_audit) {
            long triangles = 0;
            for (int i = 0; i < scene.count; i++) triangles += scene.meshes[i].nidx/3;
            printf("RESIDENT AUDIT track=%s center=(%.1f,%.1f) radius=%.1f "
                   "cpu=%.1fms gpu=%.1fms\n",
                   trackname, active_resident->center[0], active_resident->center[1],
                   active_resident->radius, resident_cpu_ms,
                   (double)(SDL_GetTicks() - resident_gpu_begin));
            printf("RESIDENT counts meshes=%d triangles=%ld batches=%d textures=%d "
                   "lights=%d obstacles=%d support=%s z=%.3f\n",
                   scene.count, triangles,
                   active_resident->resources.ordinary_count,
                   active_resident->resources.texture_count,
                   world.neighborhood.nlights,
                   active_resident->resources.obstacle_count,
                   world2_support_cat == WSURF_ROAD ? "ROAD" : "TERRAIN",
                   world2_spawn_z);
            world_resident_free(active_resident);
            active_resident = NULL;
            memset(&world.neighborhood, 0, sizeof world.neighborhood);
            world_city_free(&world.city);
            world_texture_cache_clear();
            rhi_device_destroy(); SDL_DestroyWindow(win); SDL_Quit();
            return 0;
        }
    } else {
        ntmap = world_bind_textures(&world, tmapkey, tmaptex, tmapmode, 2048);
        if (ntmap < 0) {
            fprintf(stderr, "world textures: allocation/upload failed\n");
            world_texture_cache_clear();
            return 1;
        }
    }
    printf("track textures bound: %d distinct\n", ntmap);
    RhiTexture district_light_tex = {0};
    for (int j = 0; j < ntmap; j++)
        if (tmapkey[j] == N2_TEX_SFX_FLARE_GLOWA) {
            district_light_tex = tmaptex[j]; break;
        }
    printf("authored light texture: %s\n",
           world.neighborhood.nlights == 0 ? "not needed" : district_light_tex.id ? "resolved" : "missing");
    if (smaudit) { int slot = -1;
        for (int j = 0; j < ntmap; j++) if (tmapkey[j] == smkey) { slot = j; break; }
        printf("M98 target %08x -> bound slot %d, GL id %u\n\n", smkey, slot,
               slot < 0 ? 0u : rhi_texture_native_id(tmaptex[slot])); }


    /* GPS self-check: route across the city so a broken graph is loud at load. */
    if (world.city.nnav > 0 && world.city.ndist >= 2) {
        int a = -1, b = -1;
        for (int i = 0; i < world.city.ndist; i++) {
            if (!strcmp(world.city.dist[i].tok, "UC")) a = i;
            if (!strcmp(world.city.dist[i].tok, "IP")) b = i;
        }
        if (a < 0) a = 0;
        if (b < 0) b = world.city.ndist - 1;
        int s0 = world_nav_nearest(&world, world.city.dist[a].cx, world.city.dist[a].cy);
        int g0 = world_nav_nearest(&world, world.city.dist[b].cx, world.city.dist[b].cy);
        static int path[8192]; float dist = 0;
        uint32_t t0 = SDL_GetTicks();
        int n = world_route(&world, s0, g0, path, 8192, &dist);
        uint32_t t1 = SDL_GetTicks();
        printf("GPS test %s (%s) -> %s (%s): %d nodes, %.0f m, %u ms\n",
               world.city.dist[a].tok, world_district_name(world.city.dist[a].tok),
               world.city.dist[b].tok, world_district_name(world.city.dist[b].tok),
               n, dist, t1 - t0);
    }

    /* Boot straight into a race event if asked (--event <id>). The Phase 71/72
       load-time A-star and checkpoint self-checks that used to run here were
       removed: they asserted on load and aborted for small events (e.g. 4301,
       where the on-circuit sample finds no reroutable pair) and flooded the
       console -- exactly the automated race telemetry the manual-testing
       protocol drops. The barrier/checkpoint logic in world.c is unchanged. */
    if (want_event_id && world.city.nev > 0) {
        int wi = -1;
        for (int i = 0; i < world.city.nev; i++) if (world.city.ev[i].id == want_event_id) wi = i;
        if (wi < 0) fprintf(stderr, "--event %d: no such race event\n", want_event_id);
        else {
            world_race_start_way(&world, troot, wi, want_laps, want_backward);
            if (rtrace) {
                printf("RT closures: %d\n", world.city.nbar);
                for (int b=0; b<world.city.nbar; b++)
                    printf("RT   barrier %d at (%.3f %.3f) dir(%.4f %.4f) nodes %d->%d\n",
                           b, world.city.bar[b].x, world.city.bar[b].y,
                           world.city.bar[b].dx, world.city.bar[b].dy,
                           world.city.bar[b].a, world.city.bar[b].b);
            }
        }
    }

    /* Scripted-object entity DEFINITIONS from the district companion L4R*.BUN.
       Read-only decode for the inspector; the data has no world placement or
       mesh (Phase 50), so these are logged as a table, not instantiated. */
    static ScriptedDef sdefs[256];
    int nsd = world_scripted_defs(&world, troot, sdefs, 256);
    printf("scripted entity defs: %d  [definitions only - no placement in data]\n", nsd);
    for (int i = 0; i < nsd; i++)
        printf("  %-24s %08x  %6.1f x%6.1f x%6.1f\n",
               sdefs[i].name, sdefs[i].hash, sdefs[i].w, sdefs[i].l, sdefs[i].h);
    /* resolve each mesh's texture once — the per-frame key scan was fine for
       one region, not for a whole city of meshes */
    RhiTexture *mtex = world2 ? active_resident->resources.mesh_textures
                          : (RhiTexture *)calloc(nm, sizeof *mtex);
    unsigned char *mtexmode = world2 ? active_resident->resources.mesh_modes
        : (unsigned char *)calloc((size_t)(nm ? nm : 1), 1);
    if (!world2)
        for (int i = 0; i < nm; i++)
            for (int j = 0; j < ntmap; j++)
                if (tmapkey[j] == scene.meshes[i].texkey) {
                    mtex[i] = tmaptex[j];
                    mtexmode[i] = (unsigned char)n2_world_draw_mode(
                        &scene.meshes[i], tmapmode[j]);
                    break;
                }
    if (nansweep) {
        long bad = 0, badobj = 0;
        for (int i = 0; i < nm; i++) {
            const N2Mesh *me = &scene.meshes[i];
            int thisbad = 0;
            for (int v = 0; v < me->nverts; v++)
                for (int c = 0; c < 3; c++) {
                    float q = me->verts[v*5+c];
                    if (q != q || q >= N2_VERT_SANE || q <= -N2_VERT_SANE) { bad++; thisbad = 1; }
                }
            if (thisbad) badobj++;
        }
        printf("NAN SWEEP %s: %ld non-finite/out-of-range vertex components "
               "across %ld meshes (of %d) %s\n", trackname, bad, badobj, nm,
               bad == 0 ? "(clean)" : "(FOUND)");
    }
    if (lodcensus) {
        /* M133 STRUCTURAL detail-tier census. No names are consulted: meshes
           are grouped purely by identical rounded XY footprint, and within a
           group we look at triangle counts and vertical offsets. If the shipped
           world really carries several detail tiers of the same object, they
           show up here as same-footprint groups with strictly decreasing
           triangle counts. */
        typedef struct { float x0,y0,x1,y1; int n, tri[8], idx[8]; } LodGrp;
        static LodGrp g[24576]; int ng = 0;
        long grouped = 0, decreasing = 0, zoff = 0, samez = 0;
        for (int i = 0; i < nm; i++) {
            const float *bb = world.neighborhood.mbb[i];
            float q[4] = { roundf(bb[0]*100)/100, roundf(bb[1]*100)/100,
                           roundf(bb[2]*100)/100, roundf(bb[3]*100)/100 };
            int f = -1;
            for (int k = 0; k < ng; k++)
                if (g[k].x0==q[0] && g[k].y0==q[1] && g[k].x1==q[2] && g[k].y1==q[3]) { f = k; break; }
            if (f < 0) { if (ng >= 24576) continue; f = ng++;
                         g[f].x0=q[0]; g[f].y0=q[1]; g[f].x1=q[2]; g[f].y1=q[3]; g[f].n=0; }
            if (g[f].n < 8) { g[f].tri[g[f].n] = scene.meshes[i].nidx/3;
                              g[f].idx[g[f].n] = i; g[f].n++; }
        }
        int shown = 0;
        for (int k = 0; k < ng; k++) {
            if (g[k].n < 2) continue;
            grouped += g[k].n;
            int dec = 1;
            for (int q = 1; q < g[k].n; q++) if (g[k].tri[q] >= g[k].tri[q-1]) dec = 0;
            float zlo[8], zhi[8];
            for (int q = 0; q < g[k].n; q++) {
                const N2Mesh *me = &scene.meshes[g[k].idx[q]];
                zlo[q]=1e30f; zhi[q]=-1e30f;
                for (int v = 0; v < me->nverts; v++) {
                    float z = me->verts[v*5+2];
                    if (z<zlo[q]) zlo[q]=z; if (z>zhi[q]) zhi[q]=z;
                }
            }
            int off = 0;
            for (int q = 1; q < g[k].n; q++) if (fabsf(zlo[q]-zlo[0]) > 0.5f) off = 1;
            if (dec) decreasing += g[k].n;
            if (off) zoff += g[k].n; else samez += g[k].n;
            if (dec && shown < 12) {
                printf("LOD group xy[%9.2f %9.2f %9.2f %9.2f] n=%d  tris", 
                       g[k].x0,g[k].y0,g[k].x1,g[k].y1,g[k].n);
                for (int q = 0; q < g[k].n; q++) printf(" %d", g[k].tri[q]);
                printf("  zlo");
                for (int q = 0; q < g[k].n; q++) printf(" %.2f", zlo[q]);
                printf("  names");
                for (int q = 0; q < g[k].n; q++)
                    printf(" %s", scene.meshes[g[k].idx[q]].sname);
                printf("\n");
                shown++;
            }
        }
        printf("LOD census %s: %d meshes, %d distinct XY footprints, %ld meshes in "
               "multi-member groups, %ld of those in strictly-decreasing-triangle "
               "groups, %ld vertically offset, %ld coincident in Z\n",
               trackname, nm, ng, grouped, decreasing, zoff, samez);
    }
    if (g_world_texaudit) {
        long nokey2 = 0, inmap = 0, notinmap = 0;
        for (int i = 0; i < nm; i++) {
            uint32_t tk = scene.meshes[i].texkey;
            if (!tk) { nokey2++; continue; }
            if (mtex[i].id) continue;
            int found = 0;
            for (int j = 0; j < ntmap; j++) if (tmapkey[j] == tk) { found = 1; break; }
            if (found) inmap++; else notinmap++;
            if (notinmap <= 6 && !found)
                printf("TEXMISS mesh %-30s cat %d key %08x  not in the bound map\n",
                       scene.meshes[i].sname, scene.meshes[i].cat, tk);
        }
        printf("TEXMISS summary: %ld meshes carry no key at all, %ld unresolved "
               "but key IS bound (lookup bug), %ld unresolved and key never bound\n",
               nokey2, inmap, notinmap);
    }
    if (mapaudit) {
        int keyed[8]={0}, unresolved[8]={0}, nokey[8]={0};
        for (int i=0;i<nm;i++) {
            int sc=scene.meshes[i].scen;
            if (sc<0 || sc>=8) sc=0;
            if (!scene.meshes[i].texkey) nokey[sc]++;
            else { keyed[sc]++; if (!mtex[i].id) unresolved[sc]++; }
        }
        printf("MAP texture resolution (source meshes):\n");
        for (int sc=1;sc<=N2_SC_OTHER;sc++)
            printf("  %-9s keyed=%5d unresolved=%5d no-key=%5d\n",
                   n2_scen_name(sc),keyed[sc],unresolved[sc],nokey[sc]);
    }
    /* load a car and drop it on the track (36-byte vertex format) */
    long clen; unsigned char *cdata = n2_read_file(carp, &clen);
    long ctlen; int car_prelight=0;
    unsigned char *ctdata = load_car_texture_data(cartexp,dataroot,&ctlen,&car_prelight);
    /* per-mesh car textures: get the TPK keys, then decode each key referenced
       by a mesh into its own GL texture (body, wheel, brake, ... bound by UVs). */
    uint32_t ckeys[2048]; int nck = ctdata ? n2_car_tex_keys(ctdata, ctlen, ckeys, 2048) : 0;
    uint32_t mapkey[128]; RhiTexture maptex[128]; char mapalpha[128], mapmode[128]; int nmap = 0;
    N2Scene car={0}; int ncar = 0; GpuMesh *cgm = NULL;
    int stock_wheel = -1;   /* representative of the complete stock wheel tier */
    float wheelT[4][16];                         /* 4 wheel placements (car-local) */
    float brakeT[4][16];                         /* hub travel/steer, no tyre spin */
    GpuMesh wheelmesh; int have_wheel = 0;       /* procedural tyre, built after GL init */
    for (int k=0;k<4;k++){ float I[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}; memcpy(wheelT[k],I,sizeof(I)); }
    float carbb[6] = {0,0,0,0,0,0};              /* body AABB min/max, for wheel placement */
    float car_floor = 0.0f;                      /* body-shell bottom, for ride clearance */
    float bloomc[4][4] = {{0}};                  /* light-cluster centroids (car-local) + valid
                                                    flag: 0 front-L, 1 front-R, 2 rear-L, 3 rear-R */
    float carWheelR = 0.0f;                       /* car's stock wheel radius (rim fit) */
    N2CarProfile carprof; memset(&carprof, 0, sizeof carprof);   /* per-car dimensions */
    N2CarConfig carcfg = {0};         /* active customization profile */
    int kit_ids[100], nkit_ids = 0, kit_cursor = 0;
    float spawn[3] = {
        world2 ? world2_spawn_xy[0] : cx,
        world2 ? world2_spawn_xy[1] : cy,
        world2 ? world2_spawn_z : cz
    };
    float heading0 = world2 && world2_heading_set
                   ? world2_heading_deg * 3.14159265f / 180.0f : 0.0f;
    if (cdata) {
        long globlen=0; unsigned char *globdata=load_global_car_data(dataroot,&globlen);
        N2Tpk globaltpk = globdata ? n2_tpk_open(globdata, globlen) : (N2Tpk){0};
        if(globdata)nck+=n2_tpk_keys(globdata,globaltpk,ckeys+nck,2048-nck);
        if (globdata && !world_headlight_tex.id) {
            N2Tex pool;
            if (n2_tpk_decode(globdata, globlen, globaltpk, shop_hash("HEADLIGHTS"), &pool)) {
                world_headlight_tex=upload_tex(&pool);
                render_texture_clamp_edges(world_headlight_tex);
                free(pool.rgb); free(pool.alpha); free(pool.dxt);
            }
        }
        if(globdata && !headlight_pool_tex.id) {
            N2Tex pool;
            if(n2_tpk_decode(globdata,globlen,globaltpk,0x45374719u,&pool)) {
                headlight_pool_tex=upload_tex(&pool);
                render_texture_clamp_edges(headlight_pool_tex);
                free(pool.rgb);free(pool.alpha);free(pool.dxt);
            }
            int icons=0;
            for(int k=0;k<SHOP_KINDS;k++) {
                N2Tex icon;
                if(!shop_icon_tex[k].id && n2_tpk_decode(globdata,globlen,globaltpk,shop_hash(shop_kinds[k].icon),&icon)) {
                    shop_icon_tex[k]=upload_tex(&icon);render_texture_clamp_edges(shop_icon_tex[k]);
                    free(icon.rgb);free(icon.alpha);free(icon.dxt);icons++;
                }
            }
            printf("shop icons: %d of %d resolved\n",icons,SHOP_KINDS);
            for(int k=0;k<7;k++) {
                N2Tex icon;
                if(!race_icon_tex[k].id && n2_tpk_decode(globdata,globlen,globaltpk,shop_hash(race_icon_name[k]),&icon)) {
                    race_icon_tex[k]=upload_tex(&icon);render_texture_clamp_edges(race_icon_tex[k]);
                    free(icon.rgb);free(icon.alpha);free(icon.dxt);
                }
            }
            for(int k=0;k<2;k++) {   /* the drives' own: the camera of a showcase, the globe of a parts run */
                N2Tex icon;static const char *const name[2]={"ICON_SHOWCASE","MODE_ICON_WORLD_CHALLENGE"};
                if(!star_icon_tex[k].id && n2_tpk_decode(globdata,globlen,globaltpk,shop_hash(name[k]),&icon)) {
                    star_icon_tex[k]=upload_tex(&icon);render_texture_clamp_edges(star_icon_tex[k]);
                    free(icon.rgb);free(icon.alpha);free(icon.dxt);
                }
            }
            if(!shop_fx_tex[0].id) {   /* the marker effects' ring wave and smoke (InGameCommon) */
                char path[1024];snprintf(path,sizeof path,"%s/GLOBAL/InGameCommon.bun",dataroot);
                long length=0;unsigned char *common=n2_read_file(path,&length);
                static const char *const fx[4]={"XE_RINGWAVEA","SFX_SMOKE_A_CS","MINIMAP_ICON_COP_STAR","MINIMAP_ICON_CROSS"};
                for(int k=0;common && k<4;k++) {
                    N2Tpk tpk=n2_tpk_open(common,length);N2Tex t={0};
                    if(n2_tpk_decode(common,length,tpk,shop_hash(fx[k]),&t)) {
                        /* SFX_SMOKE_A_CS is stored at half scale on every channel (colour peaks at
                           129, alpha at 68, where XE_RINGWAVEA spans 0..255): brought to full scale
                           here, PROVENANCE SHOP-05 */
                        if(k==1 && t.rgb && !t.dxt) {
                            for(long i=0;i<(long)t.w*t.h*3;i++) t.rgb[i]=(unsigned char)(t.rgb[i]>127?255:t.rgb[i]*2);
                            for(long i=0;t.alpha && i<(long)t.w*t.h;i++) t.alpha[i]=(unsigned char)(t.alpha[i]>127?255:t.alpha[i]*2);
                        }
                        RhiTexture *to=k<2?&shop_fx_tex[k]:&star_icon_tex[k];
                        *to=upload_tex(&t);render_texture_clamp_edges(*to);
                    }
                    free(t.rgb);free(t.alpha);free(t.dxt);free(tpk.blk);
                }
                free(common);
                printf("shop marker effects: ring %s, smoke %s\n",shop_fx_tex[0].id?"resolved":"missing",shop_fx_tex[1].id?"resolved":"missing");
            }
        }
        nkit_ids = n2_car_variant_numbers(cdata, clen, 1, kit_ids,
                                          (int)(sizeof kit_ids / sizeof kit_ids[0]));
        /* KIT00 is the stock anchor and is implicit even when the archive only
           stores optional KITnn records.  Keep it at the front of the cycle. */
        if (nkit_ids == 0 || kit_ids[0] != 0) {
            if (nkit_ids < (int)(sizeof kit_ids / sizeof kit_ids[0])) nkit_ids++;
            for (int q = nkit_ids - 1; q > 0; q--) kit_ids[q] = kit_ids[q-1];
            kit_ids[0] = 0;
        }
        printf("car kits: ");
        for (int q = 0; q < nkit_ids; q++) printf("KIT%02d%s", kit_ids[q], q+1<nkit_ids?" ":"");
        puts("");
        n2_car_skin_use(carname, ctdata, ctlen);
        ncar = n2_load_car_colored(cdata, clen, &car, ckeys, nck, &carcfg,
                                   car_prelight);
        if(n2_mod_add_plate(dataroot,cdata,clen,&car)<0)
            fprintf(stderr,"car plate: source model, texture or rear socket unavailable\n");
        ncar=car.count;
        /* Wheels are modelled once at the origin (the SolidObject transform is
           identity for every part — verified), so a lone wheel mesh renders
           buried in the body. Place it at 4 arch positions derived from the body
           AABB. ponytail: fractions, since no explicit wheel data exists in
           GEOMETRY.BIN / PARTS_ANIMATIONS.bin — tune here if a car sits wrong. */
        float tb0[3]={1e30f,1e30f,1e30f}, tb1[3]={-1e30f,-1e30f,-1e30f}; int ntv=0;
        for (int i=0;i<ncar;i++) {
            int tire = car.meshes[i].cat==N2_CAR_TIRE;
            for (int v=0; v<car.meshes[i].nverts; v++) {
                float *p=car.meshes[i].verts+v*5;
                if (tire) { ntv++; for(int a=0;a<3;a++){ if(p[a]<tb0[a])tb0[a]=p[a]; if(p[a]>tb1[a])tb1[a]=p[a]; } }
            }
        }
        if(!car_body_metrics(&car,carbb,bloomc)) {
            fprintf(stderr,"invalid car geometry\n");return 1;
        }
        car_floor = car_body_floor(&car,carbb[2]);
        stock_wheel = n2_car_prepare_wheels(&car);
        /* Lamp anchors were measured from indexed lens surfaces above. */
        cgm = upload_scene(&car);
        /* size the procedural tyre from the car's own wheel mesh (radius in X-Z,
           width in Y) so a Hummer gets big tyres and a compact gets small ones. */
        float wR = 0.33f, wHW = 0.11f;
        if (ntv) { wR = 0.25f*((tb1[0]-tb0[0])+(tb1[2]-tb0[2]));   /* mean disc radius */
                   wHW = 0.5f*(tb1[1]-tb0[1]); if (wHW<0.04f) wHW=0.04f; }
        /* Build this car's dimension profile from its OWN geometry, and drive
           the wheel/ride numbers from it instead of any absolute constant. */
        n2_car_profile(&car, carname, WHEEL_SEED_FRONTF, WHEEL_SEED_REARF,
                       WHEEL_SEED_TRACKF, n2_car_brake_radius(cdata, 0, clen),
                       &carprof);
        int wheel_from_global = 0;
        g_dbg.wheel = wheel_config_for(carname, &carprof, globdata, globlen, &wheel_from_global);
        carprof.fender_drop = g_dbg.wheel.hub_body_z > 0.001f ? 0.0f
            : car_fender_drop(&car, g_dbg.wheel.front_axle, g_dbg.wheel.rear_axle, carprof.wheel_r);
        wR = carprof.wheel_r; wHW = 0.5f * carprof.wheel_w;
        if (wHW < 0.04f) wHW = 0.04f;
        carWheelR = carprof.wheel_r;               /* aftermarket rims fit to this */
        /* Source powertrain and steering plus measured geometry for lateral grip
           and load transfer; missing records use the full geometry fallback. */
        {
            float bl = carbb[3]-carbb[0], bw = carbb[4]-carbb[1], bh = carbb[5]-carbb[2];
            float wb = g_dbg.wheel.front_axle - g_dbg.wheel.rear_axle;
            N2PhysicsAttr pa;
            int physics_from_global=n2_global_physics_attr(globdata,globlen,carname,&pa);
            if(g_stage1_requested) {
                DrvCar stock;ResCar resistance;BrkCar brakes;LatCar lateral;CtCar contacts;BodyCar body;
                if(!stage1_car_read(globdata,globlen,carname,&stock) ||
                   !stage2_car_read(globdata,globlen,carname,&resistance) ||
                   !stage3_car_read(globdata,globlen,carname,&brakes) ||
                   !stage4_car_read(globdata,globlen,carname,&lateral) ||
                   !stage5_car_read(globdata,globlen,carname,&contacts) ||
                   !stage5_body_car_read(globdata,globlen,carname,&body) || stage1_drive_init(&g_stage1,&stock,&resistance,0) ||
                   stage3_drive_brakes(&g_stage1,&brakes,0,0) ||
                   stage4_drive_lateral(&g_stage1,&lateral,1/lat_inertia(stock.mass,lateral.dimensions),0) ||
                   stage5_drive_contacts(&g_stage1,&contacts,stage5_world_query,&g_stage5_world) ||
                   stage5_drive_body(&g_stage1,&body,1,0,0)) {
                    fprintf(stderr,"--drivetrain: no valid stock Stage-1/2/3/4/5 tuning for %s\n",carname);
                    if (drivetrain_explicit) return 2;
                    fprintf(stderr,"drivetrain: keeping the classic physics for %s\n",carname);
                    g_stage1_requested = 0;
                }
                if (g_stage1_requested) {
                    tm_car_read(globdata,globlen,carname,g_tm_width);   /* TM-1.1; keeps defaults if absent */
                    printf("Stage-1/2/3/4/5 drivetrain enabled; W forward, S brake/reverse, Space handbrake.\n"
                           "  Geometric spring/aligned loads, frame handbrake/grip; full dynamic body momentum and orientation.\n"
                           "  Independent host policy: c=1 p=1, session status from ordinary host lifecycle, surface ID from the hit collision polygon attribute (identity 0..28, fixed fallback 1), q=1 X/event=0, G=1 reduction=0, initial locks=0; bottom impulses enabled. Drag/drift use legacy.\n");
                }
            }
            g_vehicle_source_valid=physics_from_global;
            if(physics_from_global)g_vehicle_source=pa;
            publish_performance_source(physics_from_global?&g_vehicle_source:NULL,globdata,globlen,carname);
            g_vehicle = physics_from_global
                ? phys_vehicle_from_source(&pa,0,0,bh,wb,g_dbg.wheel.front_track,carprof.wheel_w)
                : phys_vehicle_from_geometry(bl,bw,bh,wb,g_dbg.wheel.front_track,carprof.wheel_w);
            printf("vehicle profile %-12s body %.3f x %.3f x %.3f = %.3f m3  wb %.3f  "
                   "track %.3f  tyre %.3f\n", carname, bl, bw, bh, bl*bw*bh, wb,
                   g_dbg.wheel.front_track, carprof.wheel_w);
            printf("  geometry ratios   volume %.4f  wheelbase %.4f  track %.4f  tyre %.4f\n",
                   (bl*bw*bh)/PHYS_FLEET_VOLUME, wb/PHYS_FLEET_WHEELBASE,
                   g_dbg.wheel.front_track/PHYS_FLEET_TRACK, carprof.wheel_w/PHYS_FLEET_TYREW);
            printf("  active factors    accel %.4f  brake %.4f  steer %.4f  lat %.4f  "
                   "pitch %.4f  roll %.4f\n", g_vehicle.accel, g_vehicle.brake,
                   g_vehicle.steer, g_vehicle.lat,
                   g_vehicle.pitch_load, g_vehicle.roll_load);
            printf("  physics source    %s\n",
                   physics_from_global?"GLOBALB powertrain record":"geometry fallback");
        }
        printf("wheel stance %-12s axle F%+.3f R%+.3f (wb %.3f)  track F%.3f R%.3f  ride %+.3f  [%s]\n",
               carprof.name, g_dbg.wheel.front_axle, g_dbg.wheel.rear_axle,
               g_dbg.wheel.front_axle - g_dbg.wheel.rear_axle,
               g_dbg.wheel.front_track, g_dbg.wheel.rear_track, g_dbg.wheel.ride_y,
               wheel_from_global ? "GLOBALB car table" : "body-box fallback");
        printf("car profile %-12s wheel R %.3f (X %.3f Z %.3f) W %.3f%s  hubZ %+.3f  ride %.3f  "
               "wheelbase %.2f  track %.2f  clearance %.3f\n",
               carprof.name, carprof.wheel_r, carprof.wheel_rx, carprof.wheel_rz,
               carprof.wheel_w,
               carprof.has_tire ? "" : " (no tyre mesh: derived from body length)",
               carprof.hub_z, carprof.ride, carprof.wheelbase, carprof.track_f,
               carprof.clearance);
        wheelmesh = make_wheel(wR, wHW); have_wheel = 1;
        /* decode + upload each distinct texture actually bound by a mesh */
        for (int i = 0; i < ncar; i++) {
            uint32_t tk = car.meshes[i].texkey; if (!tk) continue;
            int seen = 0; for (int j = 0; j < nmap; j++) if (mapkey[j]==tk) seen = 1;
            if (seen || nmap >= (int)(sizeof mapkey / sizeof mapkey[0])) continue;
            N2Tex ct;
            int loaded = ctdata && n2_load_car_tex_by_key(ctdata, ctlen, tk, &ct);
            if (!loaded && globdata)
                loaded = n2_tpk_decode(globdata, globlen, globaltpk, tk, &ct);
            if (loaded) {
                mapkey[nmap] = tk; maptex[nmap] = upload_tpk_keyed(tk, carname, &ct);
                /* Preserve the existing decal policy: newly retained DXT1
                   cutout alpha is not a paint/vinyl compositing mask. */
                mapalpha[nmap] = ct.alpha != NULL && ct.dxtfmt != 1;
                mapmode[nmap] = (char)n2_tex_mode(&ct);
                nmap++;
                /* car textures are atlases (UVs in [0,1]): clamp so REPEAT
                   wrap + mip filtering can't bleed the opposite border in. */
                render_texture_clamp(maptex[nmap - 1]);
                free(ct.rgb); free(ct.alpha); free(ct.dxt);
            }
        }
        free(globaltpk.blk); free(globdata);
        printf("car textures bound: %d distinct\n", nmap);
        /* CLI and Red shop share the car's own named vinyl catalogue. */
        if(vinyl_want) {
            load_vinyl_catalog(dataroot,carname);
            if(!strcmp(vinyl_want,"list")) {
                printf("vinyl catalogue for %s (%d entries):\n",carname,g_dbg.vinyl_count);
                for(int i=0;i<g_dbg.vinyl_count;i++)
                    printf("  %08x  %s\n",g_vinyl_keys[i],g_vinyl_names[i]);
                clear_car_vinyl();free(cdata);return 0;
            }
            int pick=0;
            for(int i=0;i<g_dbg.vinyl_count && !pick;i++)
                if(n2_icontains((const unsigned char *)g_vinyl_names[i],
                               (long)strlen(g_vinyl_names[i]),vinyl_want))pick=i+1;
            if(pick && select_car_vinyl(pick))printf("vinyl: %s over the paint\n",g_vinyl_names[pick-1]);
            else fprintf(stderr,"vinyl: could not load \"%s\" (try --vinyl list)\n",vinyl_want);
        }
        if (world2 && !world2_spawn_set) {
            float hl=(carbb[3]-carbb[0])*0.5f, hw=(carbb[4]-carbb[1])*0.5f;
            if (hl<0.5f) hl=2.20f;
            if (hw<0.5f) hw=0.90f;
            float safe[3], safe_heading=0.0f;
            if (ss_nearest_safe_road(&scene,
                    (const float (*)[4])world.neighborhood.mbb,
                    obst,nobst,world_options.focus_x,world_options.focus_y,
                    hl,hw,safe,&safe_heading)) {
                memcpy(spawn,safe,sizeof safe);
                world2_spawn_xy[0]=safe[0]; world2_spawn_xy[1]=safe[1];
                world2_spawn_z=safe[2]; world2_support_ref=safe[2];
                world2_support_cat=WSURF_ROAD;
                if (!world2_heading_set) heading0=safe_heading;
                printf("open world: safe ROAD spawn (%.3f, %.3f, %.3f) heading %.3f\n",
                       safe[0],safe[1],safe[2],heading0);
            }
        }
        /* spawn on the road mesh nearest the track centre; aim inward so a
           straight run stays on the populated track (user steers in play). */
        if (!world2) {
            float bestd = 1e30f;
            for (int i = 0; i < nm; i++) if (scene.meshes[i].cat == N2_ROAD) {
                float vx = scene.meshes[i].verts[0], vy = scene.meshes[i].verts[1];
                float d = (vx-cx)*(vx-cx) + (vy-cy)*(vy-cy);
                if (d < bestd) { bestd = d;
                    spawn[0]=vx; spawn[1]=vy; spawn[2]=scene.meshes[i].verts[2]; }
            }
            heading0 = atan2f(cy - spawn[1], cx - spawn[0]);
        }
        printf("car: %d meshes, spawn (%.1f,%.1f) heading %.2f\n",
               ncar, spawn[0], spawn[1], heading0);
    }

    /* Opponents retain the initial car geometry when the player changes kits. */
    N2Scene opponent_car=car;
    GpuMesh *opponent_cgm=cgm;
    const int opponent_ncar=ncar;
    const int opponent_stock_wheel=stock_wheel;
    const N2CarProfile opponent_profile=carprof;
    const float opponent_floor=car_floor;
    wheel_config_mount(&g_dbg.wheel,&car,stock_wheel);
    const VehicleWheelConfig opponent_wheel=g_dbg.wheel;
    const N2CarConfig opponent_config=carcfg;
    uint32_t opponent_mapkey[128]; RhiTexture opponent_maptex[128];
    char opponent_mapalpha[128], opponent_mapmode[128];
    const int opponent_nmap=nmap;
    memcpy(opponent_mapkey,mapkey,(size_t)nmap*sizeof *mapkey);
    memcpy(opponent_maptex,maptex,(size_t)nmap*sizeof *maptex);
    memcpy(opponent_mapalpha,mapalpha,(size_t)nmap*sizeof *mapalpha);
    memcpy(opponent_mapmode,mapmode,(size_t)nmap*sizeof *mapmode);
    int opponent_map_separate=0;
    GpuMesh opponent_wheelmesh={0};
    if(opponent_stock_wheel<0)
        opponent_wheelmesh=make_wheel(opponent_profile.wheel_r,
                                      fmaxf(0.04f,0.5f*opponent_profile.wheel_w));
    float opponent_bloom[4][4];memcpy(opponent_bloom,bloomc,sizeof opponent_bloom);
    g_dbg.body_kit_ids=kit_ids;g_dbg.body_kit_count=nkit_ids;
    static N2PartMenu modification[N2_PART_COUNT];
    if(cdata)n2_mod_catalog(dataroot,cdata,clen,&car,modification);
    g_dbg.mod_parts=modification;g_dbg.mod_current=carcfg;

    /* Static-capture spawn (Milestone 80). Everything above is the shipped
       interactive/menu/race spawn and stays exactly as it was; this only runs
       for --shot-static / --static-spawn-audit and, when it finds a valid
       candidate, replaces `spawn` before the camera is seeded. */
    if (sstatic || sspawn || sstack) {
        const float (*mbb)[4] = (const float (*)[4])world.neighborhood.mbb;
        float oldsp[3] = { spawn[0], spawn[1], spawn[2] };
        if (citypose) {
            /* --city-pose: seed the SAME safe-road selector at the built-up
               centroid instead of the shipped spawn, so the pose it returns is
               the nearest road candidate to the dense city/airport content that
               still passes road/patch/wall/headroom. No arbitrary placement:
               only the seed moves, every acceptance test below is unchanged. */
            double cx = 0, cy = 0, cz = 0; long cn = 0;
            if (citypose == 4) {
                oldsp[0] = poseseed[0]; oldsp[1] = poseseed[1];
                densx = oldsp[0]; densy = oldsp[1];
                printf("city pose: seeding the safe-road selector at the given "
                       "seed (%.1f, %.1f)\n", oldsp[0], oldsp[1]);
            } else
            for (int i = 0; i < nm; i++) {
                int sc2 = scene.meshes[i].scen;
                if (citypose == 3) { if (!scene.meshes[i].vrepair) continue; }
                else if (citypose == 2) { if (sc2 != N2_SC_STRUCT) continue; }
                else if (sc2 != N2_SC_BUILDING && sc2 != N2_SC_STRUCT) continue;
                for (int v = 0; v < scene.meshes[i].nverts; v++) {
                    const float *p = scene.meshes[i].verts + v*5;
                    cx += p[0]; cy += p[1]; cz += p[2]; cn++;
                }
            }
            if (cn) {
                oldsp[0] = (float)(cx/cn); oldsp[1] = (float)(cy/cn); oldsp[2] = (float)(cz/cn);
                printf("city pose: seeding the safe-road selector at the "
                       "%s centroid (%.1f, %.1f, %.1f) over %ld vertices\n",
                       citypose == 3 ? "vertex-repaired-object" :
                       citypose == 2 ? "STRUCT" : "BUILDING/STRUCT",
                       oldsp[0], oldsp[1], oldsp[2], cn);
                densx = oldsp[0]; densy = oldsp[1];   /* the selector orders by THIS */
            } else printf("city pose: no BUILDING/STRUCT geometry; seed unchanged\n");
        }
        /* candidates: road-mesh vertices, nearest the dense build-up centre
           first, so the first one that passes every test IS the nearest valid */
        /* Sample road vertices across the WHOLE map: count first, then stride so
           the cap can never truncate to the meshes that happen to load first
           (that left the true nearest candidates untested). x, y, z, dist2. */
        #define SS_MAXCAND 65536
        static float cand[SS_MAXCAND][4];
        long totalrv = 0;
        for (int i = 0; i < nm; i++)
            if (scene.meshes[i].cat == N2_ROAD) totalrv += scene.meshes[i].nverts;
        int step = (int)(totalrv / SS_MAXCAND) + 1;
        int ncand = 0;
        for (int i = 0; i < nm && ncand < SS_MAXCAND; i++) {
            if (scene.meshes[i].cat != N2_ROAD) continue;
            for (int v = 0; v < scene.meshes[i].nverts && ncand < SS_MAXCAND; v += step) {
                float *p = scene.meshes[i].verts + v*5;
                cand[ncand][0] = p[0]; cand[ncand][1] = p[1]; cand[ncand][2] = p[2];
                cand[ncand][3] = (p[0]-densx)*(p[0]-densx) + (p[1]-densy)*(p[1]-densy);
                ncand++;
            }
        }
        /* nearest-first by selection, not a sort: the first candidate that passes
           every test is by construction the nearest valid one, and typically only
           a handful are ever probed. */
        static unsigned char used[SS_MAXCAND];
        memset(used, 0, (size_t)ncand);
        /* car footprint from the loaded body AABB; modest fallback if no car */
        float half_l = (carbb[3]-carbb[0]) * 0.5f, half_w = (carbb[4]-carbb[1]) * 0.5f;
        if (half_l < 0.5f) half_l = 2.20f;
        if (half_w < 0.5f) half_w = 0.90f;
        int chosen = -1; float czl = 0, cclear = 0, chead = 0;
        static float cprobe[5][4];
        int tried = 0, rej_road = 0, rej_wall = 0, rej_rail = 0;
        int rej_low = 0, rej_patch = 0;
        for (int pass = 0; pass < ncand; pass++) {
            int a = -1; float bd = 1e30f;
            for (int q = 0; q < ncand; q++)
                if (!used[q] && cand[q][3] < bd) { bd = cand[q][3]; a = q; }
            if (a < 0) break;
            used[a] = 1;
            float x = cand[a][0], y = cand[a][1], vz = cand[a][2], rz;
            tried++;
            if (!ss_road_z(&scene, mbb, x, y, vz, &rz))        { rej_road++; continue; }
            WGroundHit centre;
            if (world_ground_hit(&scene,x,y,rz,&centre)!=WSURF_ROAD)
                                                               { rej_road++; continue; }
            if (ss_in_wall(obst, nobst, x, y, 1.3f))           { rej_wall++; continue; }
            if (!world_wall_clear_at(&scene, x, y, rz, 1.3f))  { rej_rail++; continue; }
            float ceil = ss_ceiling_above(&scene, mbb, x, y, rz);
            if (ceil - rz < SS_CLEAR_M)                        { rej_low++;  continue; }
            /* the whole car footprint must stand on road, at the heading the
               static camera will use (M82) */
            float hd = ss_surface_heading(&scene,&centre);
            float pr[5][4];
            if (!ss_patch(&scene, mbb, x, y, rz, hd, half_l, half_w, pr)) { rej_patch++; continue; }
            chosen = a; czl = rz; cclear = ceil - rz; chead = hd;
            memcpy(cprobe, pr, sizeof cprobe);
            break;
        }
        if (chosen >= 0) {
            spawn[0] = cand[chosen][0]; spawn[1] = cand[chosen][1]; spawn[2] = czl;
            heading0 = chead;
        }
        if (camat) {   /* diagnostic: put the same static capture at a given XY */
            spawn[0] = camx; spawn[1] = camy;
            spawn[2] = world_ground_z(&scene, camx, camy, 0.0f);
            printf("cam-at: static capture moved to (%.3f, %.3f, %.3f)\n",
                   spawn[0], spawn[1], spawn[2]);
        }
        if (sspawn) {
            float orz = 0, oclear;
            int oroad = ss_road_z(&scene, mbb, oldsp[0], oldsp[1], oldsp[2], &orz);
            float obase = oroad ? orz : oldsp[2];
            oclear = ss_ceiling_above(&scene, mbb, oldsp[0], oldsp[1], obase);
            printf("\nMILESTONE: 80  static-spawn-audit  track=%s\n", trackname);
            printf("dense build-up centre   (%.1f, %.1f)\n", densx, densy);
            printf("candidates             %d road vertices, %d tested\n", ncand, tried);
            printf("  rejected: no road tri %d   in wall footprint %d   near rail %d   "
                   "headroom < %.0f m %d   incomplete road patch %d\n",
                   rej_road, rej_wall, rej_rail, (double)SS_CLEAR_M,
                   rej_low, rej_patch);
            printf("footprint              half-length %.3f  half-width %.3f  (from %s body AABB)\n",
                   half_l, half_w, carname);
            printf("OLD candidate          (%.3f, %.3f, %.3f)  road_tri=%s  ground_z=%.3f\n"
                   "                       overhead=%s  wall=%s  dist_to_dense=%.1f m\n",
                   oldsp[0], oldsp[1], oldsp[2], oroad ? "yes" : "NO",
                   oroad ? orz : oldsp[2],
                   oclear > 1e29f ? "open" : "BLOCKED",
                   ss_in_wall(obst, nobst, oldsp[0], oldsp[1], 1.3f) ? "INSIDE" : "clear",
                   sqrtf((oldsp[0]-densx)*(oldsp[0]-densx) + (oldsp[1]-densy)*(oldsp[1]-densy)));
            if (oclear > 1e29f)
                printf("                       overhead clearance: open (no surface above)\n");
            else
                printf("                       overhead clearance: %.2f m (surface at z=%.2f) -> %s\n",
                       oclear - obase, oclear,
                       (oclear - obase) < SS_CLEAR_M ? "FAILS the 8 m test" : "passes");
            if (chosen >= 0)
                printf("NEW candidate          (%.3f, %.3f, %.3f)  road_tri=yes  ground_z=%.3f\n"
                       "                       wall=clear  dist_to_dense=%.1f m\n",
                       spawn[0], spawn[1], spawn[2], czl, sqrtf(cand[chosen][3]));
            else
                printf("NEW candidate          FALLBACK -- no road vertex passed all tests; "
                       "static spawn left at the old point\n");
            if (chosen >= 0) {
                if (cclear > 1e29f)
                    printf("                       overhead clearance: open (no surface above) -> passes\n");
                else
                    printf("                       overhead clearance: %.2f m -> passes\n", cclear);
                printf("                       candidate road Z %.3f   heading %.4f rad\n", czl, chead);
                static const char *pl[5] = { "centre", "front-left", "front-right",
                                             "rear-left", "rear-right" };
                printf("  %-12s %12s %12s  %-8s %9s\n", "probe","X","Y","road","dZ");
                for (int q = 0; q < 5; q++)
                    printf("  %-12s %12.3f %12.3f  %-8s %+9.3f\n", pl[q],
                           cprobe[q][0], cprobe[q][1],
                           cprobe[q][2] > 0.5f ? "yes" : "NO", cprobe[q][3]);
            }
            /* same five probes on the OLD point, for comparison */
            {
                float ohd = atan2f(densy - oldsp[1], densx - oldsp[0]);
                float opr[5][4];
                int opass = ss_patch(&scene, mbb, oldsp[0], oldsp[1],
                                     obase, ohd, half_l, half_w, opr);
                printf("OLD footprint patch    %s (heading %.4f rad)\n",
                       opass ? "complete" : "INCOMPLETE", ohd);
                static const char *pl2[5] = { "centre", "front-left", "front-right",
                                              "rear-left", "rear-right" };
                for (int q = 0; q < 5; q++)
                    printf("  %-12s %12.3f %12.3f  %-8s %+9.3f\n", pl2[q],
                           opr[q][0], opr[q][1],
                           opr[q][2] > 0.5f ? "yes" : "NO", opr[q][3]);
            }
            return 0;
        }

        /* --surface-stack (Milestone 81): every covering ROAD/TERRAIN triangle
           at an XY, plus what each layer query answers there and where the car
           body actually sits. Read-only; nothing here feeds the renderer. */
        if (sstack) {
            static SSHit hit[4096];
            float ride = carprof.ride;
            float probe[9][2]; int np = 0;
            for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                probe[np][0] = stx + dx*2.0f; probe[np][1] = sty + dy*2.0f; np++;
            }
            printf("\nMILESTONE: 81  surface-stack  track=%s at (%.3f, %.3f)\n",
                   trackname, stx, sty);
            printf("static spawn (M80)  (%.3f, %.3f, %.3f)\n", spawn[0], spawn[1], spawn[2]);
            printf("car profile %-10s wheelR/ride %.3f  body z [%.3f .. %.3f]\n",
                   carname, ride, carbb[2], carbb[5]);
            printf("  chassis bottom = spawnZ + ride + body_z0 = %.3f\n", spawn[2] + ride + carbb[2]);
            printf("  chassis top    = spawnZ + ride + body_z1 = %.3f\n", spawn[2] + ride + carbb[5]);
            printf("  tyre contact   = spawnZ                  = %.3f\n", spawn[2]);
            for (int q = 0; q < np; q++) {
                float px = probe[q][0], py = probe[q][1];
                int n = ss_stack(&scene, mbb, px, py, hit, 4096);
                printf("\n-- (%.3f, %.3f)  %s  %d covering triangle(s)\n", px, py,
                       (q == 4) ? "[CENTRE]" : "", n);
                if (n) printf("%10s %-8s %-30s %6s %7s  %-22s %s\n",
                              "Z","category","asset name","mesh","tri","normal","source mesh bounds");
                for (int a = 0; a < n; a++) {
                    const N2Mesh *me = &scene.meshes[hit[a].mesh];
                    float b0[3]={1e30f,1e30f,1e30f}, b1[3]={-1e30f,-1e30f,-1e30f};
                    for (int v = 0; v < me->nverts; v++)
                        for (int c = 0; c < 3; c++) { float pp = me->verts[v*5+c];
                            if (pp<b0[c]) b0[c]=pp; if (pp>b1[c]) b1[c]=pp; }
                    char nb[32], bb[64];
                    snprintf(nb, sizeof nb, "(%5.2f %5.2f %5.2f)",
                             hit[a].n[0], hit[a].n[1], hit[a].n[2]);
                    snprintf(bb, sizeof bb, "[%.0f %.0f][%.0f %.0f][%.1f %.1f]",
                             b0[0],b1[0], b0[1],b1[1], b0[2],b1[2]);
                    printf("%10.3f %-8s %-30s %6d %7d  %-22s %s\n",
                           hit[a].z, hit[a].cat == N2_ROAD ? "ROAD" : "TERRAIN",
                           me->sname[0] ? me->sname : "(unnamed)",
                           hit[a].mesh, hit[a].tri, nb, bb);
                }
                /* what each query answers here, referenced to the static spawn Z */
                float gz = world_ground_z(&scene, px, py, spawn[2]);
                float nr = 1e30f, nt = 1e30f;
                for (int a = 0; a < n; a++) {
                    float d = hit[a].z - spawn[2]; if (d < 0) d = -d;
                    if (hit[a].cat == N2_ROAD) { float b = nr - spawn[2]; if (b<0) b=-b;
                        if (nr > 1e29f || d < b) nr = hit[a].z; }
                    else { float b = nt - spawn[2]; if (b<0) b=-b;
                        if (nt > 1e29f || d < b) nt = hit[a].z; }
                }
                printf("   world_ground_z(ref=spawnZ %.3f) = %.3f\n", spawn[2], gz);
                if (nr < 1e29f) printf("   nearest ROAD    = %.3f  (%+.3f vs spawnZ)\n", nr, nr - spawn[2]);
                else            printf("   nearest ROAD    = none\n");
                if (nt < 1e29f) printf("   nearest TERRAIN = %.3f  (%+.3f vs spawnZ)\n", nt, nt - spawn[2]);
                else            printf("   nearest TERRAIN = none\n");
            }
            return 0;
        }
    }

    /* Enumerate the selectable assets for the pre-race menu. Switching car or
       track means a whole new load, so those re-launch the process (below);
       circuit is a cheap in-place reload. */
    #define MAXTRACK WORLD_MAXREG
    #define MAXCARS  64
    #define MAXCIRC  24
    char tracklist[MAXTRACK][64]; int seltrack = 0;
    int ntrack = res_list_tracks(troot, tracklist, MAXTRACK, trackname, &seltrack);
    if (ntrack < MAXTRACK) {   /* city mode is selectable from the menu too */
        snprintf(tracklist[ntrack], sizeof tracklist[0], "ALL");
        if (!strcmp(trackname, "ALL")) seltrack = ntrack;
        ntrack++;
    }
    char carlist[MAXCARS][64]; int selcar = 0;
    int ncars = res_list_cars(dataroot, carlist, MAXCARS, carname, &selcar);
    /* Empty local texture packs identify the shipped low-detail traffic fleet.
       Pick across its sorted roster so four roaming cars do not all share the
       player's model. Each visual is loaded through the normal car path. */
    char traffic_names[MAXCARS][64]={{0}}, racer_names[MAXCARS][64]={{0}};
    int ntraffic_names=0, nracer_names=0;
    for(int i=0;i<ncars;i++) {
        char path[1024];
        snprintf(path,sizeof path,"%s/CARS/%s/TEXTURES.BIN",dataroot,carlist[i]);
        FILE *f=fopen(path,"rb");
        if(!f)continue;
        int empty=fseek(f,0,SEEK_END)==0 && ftell(f)==0;
        fclose(f);
        if(!empty && !strcmp(carlist[i],carname))continue;
        char (*names)[64]=empty?traffic_names:racer_names;
        int *n=empty?&ntraffic_names:&nracer_names;
        int at=(*n)++;
        while(at>0 && strcmp(carlist[i],names[at-1])<0) {
            memcpy(names[at],names[at-1],sizeof names[0]);
            at--;
        }
        snprintf(names[at],sizeof names[0],"%s",carlist[i]);
    }
    char circlist[MAXCIRC][256]; int selcirc = 0;
    int ncirc = res_list_circuits(troot, trackname, circlist, MAXCIRC);
    AiRoadNet roam_roads={0};
    if(world2)ai_roads_load(&roam_roads,troot);
    CarSwitchCandidate traffic[N_CAR_VISUALS]={0};
    GpuMesh traffic_wheelmesh[N_CAR_VISUALS]={0};
    static char event_cars[N_RACE_AI][64];   /* the models in the event slots */
    unsigned event_cars_seed=0;const float (*event_paints)[3]=NULL;
    int traffic_loaded=world2 && roam_roads.n;
    if(traffic_loaded) {
        load_traffic_visuals(dataroot,traffic_names,ntraffic_names,
                             traffic,traffic_wheelmesh,N_AI,"traffic");
        load_traffic_visuals(dataroot,racer_names,nracer_names,
                             traffic+N_AI,traffic_wheelmesh+N_AI,
                             N_ROAM_VISUALS-N_AI,"racer");
        roam_racer_paint(dataroot,racer_names,nracer_names);
    }
    /* honour an explicit --circuit only when it belongs to THIS region's own
       catalog; a foreign one is ignored rather than flinging the car into
       another bundle (M89). */
    if (explicit_circuit) {
        int found = 0;
        for (int i=0;i<ncirc;i++) if(!strcmp(circlist[i], circuit)) { selcirc=i; found=1; }
        if (!found)
            printf("--circuit %s is not in %s's route catalog (ROUTES%s) - ignored\n",
                   circuit, trackname,
                   strncmp(trackname,"STREAM",6) ? trackname : trackname+6);
    }
    printf("circuits available: %d (menu: Left/Right)\n", ncirc);
    /* Sprint events (Milestone 117). A region can ship race events but no closed
       circuit -- L4RB has 9 sprints and 0 loops -- and Enter only knew about the
       aipath circuit, so those regions fell through to the free-roam showcase.
       Collect this region's own events (world_load_events already tagged each
       with its ROUTES<stem> directory) so the same [ / ] selector can cycle them
       when there is no circuit list. */
    static int sprintev[WORLD_MAXEVENT]; int nsprint = 0, selsprint = 0;
    {
        const char *stem = strncmp(trackname, "STREAM", 6) ? trackname : trackname + 6;
        for (int i = 0; i < world.city.nev && nsprint < WORLD_MAXEVENT; i++)
            if (!strcmp(world.city.ev[i].reg, stem)) sprintev[nsprint++] = i;
        if (!ncirc && nsprint)
            printf("race events available: %d (menu: [ / ]) -- selected id %d "
                   "(%s, %d outline points)\n", nsprint,
                   world.city.ev[sprintev[0]].id,
                   n2_race_name(world.city.ev[sprintev[0]].info.kind),
                   world.city.ev[sprintev[0]].npoly);
    }
    if (raudit) { printf("RA circuit list for %s (bbox filter mn %.0f %.0f mx %.0f %.0f):\n",
                         trackname, mn[0], mn[1], mx[0], mx[1]);
                  for (int i = 0; i < ncirc; i++)
                      printf("RA   [%d]%s %s\n", i, i == selcirc ? "*" : " ", circlist[i]); }

    N2Path aipath = {0};
    AiCar ais[N_WORLD_AI]={0}; AiTraffic traffic_routes[N_OPENWORLD_AI]={{0}}; int start_idx = 0;
    RaceAiSource *race_ai_source=(RaceAiSource *)malloc(sizeof *race_ai_source);
    long race_ai_bytes=0;unsigned char *race_ai_data=load_global_car_data(dataroot,&race_ai_bytes);
    if(!race_ai_source || !race_ai_source_read(race_ai_data,race_ai_bytes,race_ai_source)){
        free(race_ai_source);race_ai_source=NULL;
        fprintf(stderr,"race AI: GLOBALB settings unavailable; using existing pace\n");
    }else printf("race AI: %d GLOBALB career configurations, 10 source pace levels\n",race_ai_source->count);
    free(race_ai_data);g_dbg.race_ai_source=race_ai_source;
    AiTrafficWorld traffic_world={.scene=&scene,.career_roads=&world.city.career_roads,.obst=(const float (*)[4])obst,
                                  .obstz=(const float (*)[2])obstz,
                                  .obstsrc=obstsrc,.nobst=nobst,.traffic_target=g_dbg.traffic_target};
    memcpy(traffic_world.eye,spawn,sizeof spawn);
    traffic_world.view[0]=cosf(heading0);
    traffic_world.view[1]=sinf(heading0);
    for(int k=0;k<N_OPENWORLD_AI;k++) {
        const CarSwitchCandidate *v=&traffic[ai_traffic_visual(k)];
        ai_car_from_visual(&ais[k],v,&g_dbg.wheel,carprof.wheel_w);
    }
    AiCar ai_templates[N_OPENWORLD_AI];memcpy(ai_templates,ais,sizeof ai_templates);
    AiRace race_drivers[N_RACE_AI]={0};
    LapKnockout knockout={0};
    PhysManual drag_gear={0};AiDrive drag_line={0};
    HostActorPresence actor_presence={0};
    float drag_lane=0,drag_lanes[WORLD_MAXGRID];int drag_lanen=0,drag_shift=0,drag_change=0;
    int shift_tap=0;   /* 1 up, 2 down: a press shorter than a frame still changes gear */
    int race_prepare_pending=world.city.race.active;
    actor_presence.livefn = knockout_actor_present; actor_presence.live_user = &knockout;
    /* load_circuit also REWRITES spawn/heading0 to the circuit start; a static
       capture must keep the region's own showcase spawn, so skip it entirely. */
    int ai_race = !world2, nai = 0, race_traffic_count=0;
    if (ncirc && !sstatic)
        nai = world2 ? load_roaming_circuit(dataroot,circlist[selcirc],&scene,
                                             &aipath,ais,spawn,&start_idx)
                     : load_circuit(dataroot,circlist[selcirc],&scene,&aipath,
                                    ais,spawn,&heading0,&start_idx,densx,densy);
    if (world2 && !sstatic)
        nai=ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,spawn,heading0);
    if (follow_roam_ai && nai>0 && traffic_routes[0].present) {
        memcpy(spawn,ais[0].pos,sizeof ais[0].pos);
        heading0=ais[0].head;
        printf("player follows traffic AI 0 for lane/render inspection\n");
    }
    if (nai) {
        if(ai_race)printf("AI: %d circuit racers with lap system\n",nai);
        else {
            int nt=0,nr=0;
            for(int k=0;k<nai;k++)if(traffic_routes[k].present) {
                if(ai_traffic_is_racer(k))nr++;else nt++;
            }
            printf("AI: %d slow traffic, %d roaming racers on authored free-roam paths\n",nt,nr);
        }
    }
    else if (world2 && !sstatic)
        printf("AI: no supported free-roam path near this spawn; retrying as the player drives\n");

    /* --rail-band (M119): every near-vertical ROAD/TERRAIN face in the region,
       bucketed by height, with what the rail band admits. Static and geometry
       only -- it does not need the car to drive anywhere. */
    if (rband) {
        static const char *bn[8] = { "<0.5","0.5-1","1-1.5","1.5-2","2-3","3-5","5-10",">=10" };
        long cand[2][8] = {{0}}, keep[2][8] = {{0}};
        float kmin[2] = { 1e30f, 1e30f }, kmax[2] = { -1e30f, -1e30f };
        for (int i = 0; i < nm; i++) {
            const N2Mesh *m = &scene.meshes[i];
            if (m->cat != N2_ROAD && m->cat != N2_TERRAIN) continue;
            int ci = (m->cat == N2_ROAD) ? 0 : 1;
            for (int t = 0; t + 2 < m->nidx; t += 3) {
                const float *A = m->verts + m->idx[t]*5;
                const float *B = m->verts + m->idx[t+1]*5;
                const float *C = m->verts + m->idx[t+2]*5;
                float e1[3], e2[3], n3[3];
                for (int a = 0; a < 3; a++) { e1[a]=B[a]-A[a]; e2[a]=C[a]-A[a]; }
                n3[0]=e1[1]*e2[2]-e1[2]*e2[1]; n3[1]=e1[2]*e2[0]-e1[0]*e2[2];
                n3[2]=e1[0]*e2[1]-e1[1]*e2[0];
                float L = sqrtf(n3[0]*n3[0]+n3[1]*n3[1]+n3[2]*n3[2]); if (L<1e-9f) continue;
                if (fabsf(n3[2]/L) >= 0.30f) continue;
                float zlo=A[2], zhi=A[2];
                if(B[2]<zlo)zlo=B[2]; if(C[2]<zlo)zlo=C[2];
                if(B[2]>zhi)zhi=B[2]; if(C[2]>zhi)zhi=C[2];
                float zs = zhi - zlo;
                int b = zs<0.5f?0: zs<1.0f?1: zs<1.5f?2: zs<2.0f?3:
                        zs<3.0f?4: zs<5.0f?5: zs<10.0f?6:7;
                cand[ci][b]++;
                if (zs >= 0.75f && zs <= 2.5f) {     /* the shipped rail band */
                    keep[ci][b]++;
                    if (zs < kmin[ci]) kmin[ci] = zs;
                    if (zs > kmax[ci]) kmax[ci] = zs;
                }
            }
        }
        printf("\nMILESTONE: 119  rail-band survey  track=%s  (band 0.75 .. 2.50 m)\n",
               trackname);
        printf("  %-8s %-10s", "source", "");
        for (int b = 0; b < 8; b++) printf(" %10s", bn[b]);
        printf("   (near-vertical face Z span)\n");
        for (int c = 0; c < 2; c++) {
            printf("  %-8s %-10s", c ? "TERRAIN" : "ROAD", "faces");
            for (int b = 0; b < 8; b++) printf(" %10ld", cand[c][b]);
            printf("\n  %-8s %-10s", "", "in band");
            for (int b = 0; b < 8; b++) printf(" %10ld", keep[c][b]);
            printf("   kept Zspan %.3f .. %.3f\n",
                   kmin[c] > 1e29f ? 0.0f : kmin[c], kmax[c] < -1e29f ? 0.0f : kmax[c]);
        }
        printf("\n");
    }

    /* --grid-audit (M118): every shipped 0x34146 start-grid record for one event,
       decoded field by field, with the supporting layer under each slot. Same
       file, leaf and 48-byte stride race_load_grid walks. Read-only. */
    if (gaudit) {
        const char *stem = strncmp(trackname, "STREAM", 6) ? trackname : trackname + 6;
        char gp[1024]; snprintf(gp, sizeof gp, "%s/ROUTES%s/TrackPosMarkersAll.bin",
                                troot, stem);
        long glen = 0; unsigned char *gd = n2_read_file(gp, &glen);
        printf("\nMILESTONE: 118  start-grid audit  event %d  %s\n", gaudit, gp);
        if (!gd) printf("  cannot read the marker file\n");
        else {
            N2Leaf lf[4]; int nl = 0;
            n2_find_leaves(gd, 0, glen, 0x00034146u, lf, &nl, 4);
            int slot = 0;
            for (int L = 0; L < nl; L++) {
                long off = lf[L].off + 8, end = lf[L].off + lf[L].size;
                for (; off + 48 <= end; off += 48) {
                    unsigned tid; memcpy(&tid, gd + off + 36, 4);
                    if ((int)tid != gaudit) continue;
                    float f[12];
                    for (int k = 0; k < 12; k++) memcpy(&f[k], gd + off + k*4, 4);
                    float sx = f[4], sy = f[5];
                    float gz2 = 0;
                    int cat = world_ground_at(&scene, sx, sy, f[6], &gz2);
                    printf("  slot %-2d  XY(%10.3f %10.3f)  rec+24 %9.3f  "
                           "support %-7s z %9.3f  dir(%+.4f %+.4f) hdg %+7.4f\n",
                           slot, sx, sy, f[6],
                           cat == WSURF_ROAD ? "ROAD" : cat == WSURF_TERRAIN ? "TERRAIN"
                                                                             : "NONE",
                           gz2, f[0], f[1], atan2f(f[1], f[0]));
                    slot++;
                }
            }
            printf("  %d slots for event %d\n", slot, gaudit);
            free(gd);
            if (world.city.race.active) {
                printf("  armed race gates (%d):\n", world.city.race.ngate);
                for (int g = 0; g < world.city.race.ngate; g++) {
                    const WGate *G = &world.city.race.gate[g];
                    float gz3 = 0;
                    int c3 = world_ground_at(&scene, G->x, G->y, 0.0f, &gz3);
                    printf("    gate %-2d (%10.3f %10.3f) dir(%+.4f %+.4f) hdg %+7.4f "
                           "half %.1f  support %-7s z %9.3f\n", g, G->x, G->y,
                           G->dx, G->dy, atan2f(G->dy, G->dx), G->half,
                           c3 == WSURF_ROAD ? "ROAD" : c3 == WSURF_TERRAIN ? "TERRAIN"
                                                                           : "NONE", gz3);
                }
            } else printf("  (no race armed: run with --event %d to see its gates)\n", gaudit);
        }
        printf("\n");
    }

    /* --wall-probe (M112): is a building collider a real wall at this XY, or only
       the coarse full-XY AABB that phys_collect_walls stores? Read-only. */
    if (wprobe) {
        printf("\nM112 wall-probe  mesh \"%s\"  at (%.3f, %.3f)  track=%s\n",
               wprobe, wpx, wpy, trackname);
        for (int i = 0; i < nm; i++) {
            const N2Mesh *m = &scene.meshes[i];
            if (strcmp(m->sname, wprobe)) continue;
            float bb[6] = {1e30f,-1e30f,1e30f,-1e30f,1e30f,-1e30f};
            for (int q = 0; q < m->nverts; q++) { const float *p2 = m->verts + q*5;
                if(p2[0]<bb[0])bb[0]=p2[0]; if(p2[0]>bb[1])bb[1]=p2[0];
                if(p2[1]<bb[2])bb[2]=p2[1]; if(p2[1]>bb[3])bb[3]=p2[1];
                if(p2[2]<bb[4])bb[4]=p2[2]; if(p2[2]>bb[5])bb[5]=p2[2]; }
            printf("  mesh %d  class %s  cat %s  verts %d  tris %d  texkey %08x\n",
                   i, n2_scen_name(m->scen), bc_cat(m->cat), m->nverts, m->nidx/3, m->texkey);
            printf("  AABB XY[%.1f %.1f][%.1f %.1f] Z[%.1f %.1f]  = %.1f x %.1f x %.1f m\n",
                   bb[0],bb[1], bb[2],bb[3], bb[4],bb[5],
                   bb[1]-bb[0], bb[3]-bb[2], bb[5]-bb[4]);
            /* nearest triangle in XY, and whether its face is a wall */
            float bnear = 1e30f, bnz = 0, bz0 = 0, bz1 = 0; int btri = -1;
            float bnearw = 1e30f; int btriw = -1; float bwz0 = 0, bwz1 = 0;
            for (int t = 0; t + 2 < m->nidx; t += 3) {
                const float *A = m->verts + m->idx[t]*5;
                const float *B = m->verts + m->idx[t+1]*5;
                const float *C = m->verts + m->idx[t+2]*5;
                float e1[3], e2[3], n3[3];
                for (int a = 0; a < 3; a++) { e1[a]=B[a]-A[a]; e2[a]=C[a]-A[a]; }
                n3[0]=e1[1]*e2[2]-e1[2]*e2[1]; n3[1]=e1[2]*e2[0]-e1[0]*e2[2];
                n3[2]=e1[0]*e2[1]-e1[1]*e2[0];
                float L = sqrtf(n3[0]*n3[0]+n3[1]*n3[1]+n3[2]*n3[2]); if (L<1e-9f) continue;
                float nz = n3[2]/L;
                float ox, oy, d2 = 1e30f, o2;
                o2 = seg_d2_m112(wpx,wpy,A[0],A[1],B[0],B[1],&ox,&oy); if(o2<d2)d2=o2;
                o2 = seg_d2_m112(wpx,wpy,B[0],B[1],C[0],C[1],&ox,&oy); if(o2<d2)d2=o2;
                o2 = seg_d2_m112(wpx,wpy,C[0],C[1],A[0],A[1],&ox,&oy); if(o2<d2)d2=o2;
                float zlo=A[2],zhi=A[2];
                if(B[2]<zlo)zlo=B[2]; if(C[2]<zlo)zlo=C[2];
                if(B[2]>zhi)zhi=B[2]; if(C[2]>zhi)zhi=C[2];
                if (d2 < bnear) { bnear = d2; btri = t/3; bnz = nz; bz0 = zlo; bz1 = zhi; }
                if (fabsf(nz) < 0.30f && d2 < bnearw) { bnearw = d2; btriw = t/3;
                                                       bwz0 = zlo; bwz1 = zhi; }
            }
            if (btri >= 0)
                printf("  nearest triangle       %.3f m  tri %d  nz %+.3f  triZ[%.2f %.2f]\n",
                       sqrtf(bnear), btri, bnz, bz0, bz1);
            if (wpzset) {   /* the decisive test: wall faces AT THE CAR'S HEIGHT */
                float cz0 = wpz + carprof.ride + carbb[2];
                float cz1 = wpz + carprof.ride + carbb[5];
                float bz = 1e30f; int bt = -1; float b0 = 0, b1 = 0;
                for (int t = 0; t + 2 < m->nidx; t += 3) {
                    const float *A = m->verts + m->idx[t]*5;
                    const float *B = m->verts + m->idx[t+1]*5;
                    const float *C = m->verts + m->idx[t+2]*5;
                    float e1[3], e2[3], n3[3];
                    for (int a = 0; a < 3; a++) { e1[a]=B[a]-A[a]; e2[a]=C[a]-A[a]; }
                    n3[0]=e1[1]*e2[2]-e1[2]*e2[1]; n3[1]=e1[2]*e2[0]-e1[0]*e2[2];
                    n3[2]=e1[0]*e2[1]-e1[1]*e2[0];
                    float L = sqrtf(n3[0]*n3[0]+n3[1]*n3[1]+n3[2]*n3[2]); if (L<1e-9f) continue;
                    if (fabsf(n3[2]/L) >= 0.30f) continue;
                    float zlo=A[2], zhi=A[2];
                    if(B[2]<zlo)zlo=B[2]; if(C[2]<zlo)zlo=C[2];
                    if(B[2]>zhi)zhi=B[2]; if(C[2]>zhi)zhi=C[2];
                    if (zhi < cz0 || zlo > cz1) continue;
                    float ox, oy, d2 = 1e30f, o2;
                    o2 = seg_d2_m112(wpx,wpy,A[0],A[1],B[0],B[1],&ox,&oy); if(o2<d2)d2=o2;
                    o2 = seg_d2_m112(wpx,wpy,B[0],B[1],C[0],C[1],&ox,&oy); if(o2<d2)d2=o2;
                    o2 = seg_d2_m112(wpx,wpy,C[0],C[1],A[0],A[1],&ox,&oy); if(o2<d2)d2=o2;
                    if (d2 < bz) { bz = d2; bt = t/3; b0 = zlo; b1 = zhi; }
                }
                printf("  car envelope Z[%.3f %.3f] (contact %.3f + ride %.3f + body)\n",
                       cz0, cz1, wpz, carprof.ride);
                if (bt >= 0)
                    printf("  nearest wall face AT CAR HEIGHT  %.3f m  tri %d  triZ[%.2f %.2f]"
                           "  -> %s\n", sqrtf(bz), bt, b0, b1,
                           sqrtf(bz) <= 1.3f ? "REAL CONTACT (within r=1.3)"
                                             : "no contact at r=1.3");
                else
                    printf("  nearest wall face AT CAR HEIGHT  none -- the rect here is a "
                           "FALSE POSITIVE\n");
            }
            if (btriw >= 0)
                printf("  nearest WALL face      %.3f m  tri %d  triZ[%.2f %.2f]  (|nz| < 0.30)\n",
                       sqrtf(bnearw), btriw, bwz0, bwz1);
            else printf("  nearest WALL face      none in this mesh\n");
            /* how much of the stored AABB footprint the geometry actually occupies */
            const int G = 64; int hit = 0;
            for (int gy = 0; gy < G; gy++) for (int gx = 0; gx < G; gx++) {
                float sx = bb[0] + (bb[1]-bb[0]) * (gx+0.5f)/G;
                float sy = bb[2] + (bb[3]-bb[2]) * (gy+0.5f)/G;
                for (int t = 0; t + 2 < m->nidx; t += 3) {
                    const float *A = m->verts + m->idx[t]*5;
                    const float *B = m->verts + m->idx[t+1]*5;
                    const float *C = m->verts + m->idx[t+2]*5;
                    float d = (B[1]-C[1])*(A[0]-C[0]) + (C[0]-B[0])*(A[1]-C[1]);
                    if (d > -1e-9f && d < 1e-9f) continue;
                    float u = ((B[1]-C[1])*(sx-C[0]) + (C[0]-B[0])*(sy-C[1])) / d;
                    float v = ((C[1]-A[1])*(sx-C[0]) + (A[0]-C[0])*(sy-C[1])) / d;
                    if (u < 0 || v < 0 || 1.0f-u-v < 0) continue;
                    hit++; break;
                }
            }
            printf("  AABB footprint occupancy %.1f%% (%d of %d sample cells contain "
                   "projected geometry)\n", 100.0*hit/(G*G), hit, G*G);
            printf("  probe point is %s the stored rect (r=0 test)\n",
                   (wpx > bb[0] && wpx < bb[1] && wpy > bb[2] && wpy < bb[3])
                     ? "INSIDE" : "outside");
        }
        printf("\n");
    }

    /* --cover-probe (M110 visual recovery): every mesh with a triangle covering
       one XY, regardless of category -- so ground that exists but is not
       classified as ground is visible in the evidence. Read-only. */
    if (cprobe) {
        printf("\nM110 cover-probe at (%.3f, %.3f)  track=%s\n", cpx, cpy, trackname);
        printf("  %-30s %-8s %-8s %10s %9s %-34s\n",
               "asset name", "cat", "class", "texkey", "z", "world XY / Z bounds");
        int nfound = 0;
        for (int i = 0; i < nm; i++) {
            const N2Mesh *m = &scene.meshes[i];
            if (cpx < world.neighborhood.mbb[i][0] || cpx > world.neighborhood.mbb[i][2] ||
                cpy < world.neighborhood.mbb[i][1] || cpy > world.neighborhood.mbb[i][3]) continue;
            for (int t = 0; t + 2 < m->nidx; t += 3) {
                const float *A = m->verts + m->idx[t]*5;
                const float *B = m->verts + m->idx[t+1]*5;
                const float *C = m->verts + m->idx[t+2]*5;
                float d = (B[1]-C[1])*(A[0]-C[0]) + (C[0]-B[0])*(A[1]-C[1]);
                if (d > -1e-9f && d < 1e-9f) continue;
                float u = ((B[1]-C[1])*(cpx-C[0]) + (C[0]-B[0])*(cpy-C[1])) / d;
                float v = ((C[1]-A[1])*(cpx-C[0]) + (A[0]-C[0])*(cpy-C[1])) / d;
                float w = 1.0f - u - v;
                if (u < 0 || v < 0 || w < 0) continue;
                float z = u*A[2] + v*B[2] + w*C[2];
                float bb[6] = {1e30f,-1e30f,1e30f,-1e30f,1e30f,-1e30f};
                for (int q = 0; q < m->nverts; q++) { const float *pv = m->verts + q*5;
                    if(pv[0]<bb[0])bb[0]=pv[0]; if(pv[0]>bb[1])bb[1]=pv[0];
                    if(pv[1]<bb[2])bb[2]=pv[1]; if(pv[1]>bb[3])bb[3]=pv[1];
                    if(pv[2]<bb[4])bb[4]=pv[2]; if(pv[2]>bb[5])bb[5]=pv[2]; }
                char bs[64]; snprintf(bs, sizeof bs, "[%.0f %.0f][%.0f %.0f][%.1f %.1f]",
                                      bb[0],bb[1], bb[2],bb[3], bb[4],bb[5]);
                printf("  %-30s %-8s %-8s %10.8x %9.3f %-34s\n",
                       m->sname[0] ? m->sname : "(unnamed)", bc_cat(m->cat),
                       n2_scen_name(m->scen), m->texkey, z, bs);
                nfound++;
                break;
            }
        }
        printf("  total covering meshes: %d   world_ground_z(ref -12.087) = %.3f\n",
               nfound, world_ground_z(&scene, cpx, cpy, -12.087f));
        printf("\n");
    }

    /* Showcase/menu pose (Milestone 108). L4RA's shipped showcase spot is the
       dense build-up centre, and that XY has NO covering ROAD/TERRAIN triangle
       at all (M106): world_ground_z returns its own reference there, so the car
       hangs at whatever Z the previous spawn happened to have. Re-pick it with
       the same triangle tests --shot-static uses, take Z from the chosen
       candidate's OWN supporting road layer, and face the car along the local
       road (reversed tangent, M107) instead of at a point hundreds of metres
       away. Menu/showcase only: the Enter branch, sl_first_safe, the race route
       start and the --shot-static selector are all downstream and untouched, and
       if nothing passes, the shipped pose is left exactly as it was. */
    if (!capture_policy.preserve_explicit_pose && !sstatic && !sspawn && !sstack &&
        (citypose || !strcmp(trackname, "STREAML4RA"))) {
        const float (*wmbb)[4] = (const float (*)[4])world.neighborhood.mbb;
        float hl = (carbb[3]-carbb[0]) * 0.5f, hw = (carbb[4]-carbb[1]) * 0.5f;
        if (hl < 0.5f) hl = 2.20f;
        if (hw < 0.5f) hw = 0.90f;
        float oldsp[3] = { spawn[0], spawn[1], spawn[2] };
        if (citypose) {
            /* --city-pose: seed the SAME safe-road selector at the built-up
               centroid instead of the shipped spawn, so the pose it returns is
               the nearest road candidate to the dense city/airport content that
               still passes road/patch/wall/headroom. No arbitrary placement:
               only the seed moves, every acceptance test below is unchanged. */
            double cx = 0, cy = 0, cz = 0; long cn = 0;
            if (citypose == 4) {
                oldsp[0] = poseseed[0]; oldsp[1] = poseseed[1];
                densx = oldsp[0]; densy = oldsp[1];
                printf("city pose: seeding the safe-road selector at the given "
                       "seed (%.1f, %.1f)\n", oldsp[0], oldsp[1]);
            } else
            for (int i = 0; i < nm; i++) {
                int sc2 = scene.meshes[i].scen;
                if (citypose == 3) { if (!scene.meshes[i].vrepair) continue; }
                else if (citypose == 2) { if (sc2 != N2_SC_STRUCT) continue; }
                else if (sc2 != N2_SC_BUILDING && sc2 != N2_SC_STRUCT) continue;
                for (int v = 0; v < scene.meshes[i].nverts; v++) {
                    const float *p = scene.meshes[i].verts + v*5;
                    cx += p[0]; cy += p[1]; cz += p[2]; cn++;
                }
            }
            if (cn) {
                oldsp[0] = (float)(cx/cn); oldsp[1] = (float)(cy/cn); oldsp[2] = (float)(cz/cn);
                printf("city pose: seeding the safe-road selector at the "
                       "%s centroid (%.1f, %.1f, %.1f) over %ld vertices\n",
                       citypose == 3 ? "vertex-repaired-object" :
                       citypose == 2 ? "STRUCT" : "BUILDING/STRUCT",
                       oldsp[0], oldsp[1], oldsp[2], cn);
                densx = oldsp[0]; densy = oldsp[1];   /* the selector orders by THIS */
            } else printf("city pose: no BUILDING/STRUCT geometry; seed unchanged\n");
        }
        #define SC_MAXC 65536
        static float sc[SC_MAXC][4]; long trv = 0;
        for (int i = 0; i < nm; i++)
            if (scene.meshes[i].cat == N2_ROAD) trv += scene.meshes[i].nverts;
        int stp = (int)(trv / SC_MAXC) + 1, nc = 0;
        for (int i = 0; i < nm && nc < SC_MAXC; i++) {
            if (scene.meshes[i].cat != N2_ROAD) continue;
            for (int v = 0; v < scene.meshes[i].nverts && nc < SC_MAXC; v += stp) {
                float *p = scene.meshes[i].verts + v*5;
                sc[nc][0]=p[0]; sc[nc][1]=p[1]; sc[nc][2]=p[2];
                sc[nc][3]=(p[0]-oldsp[0])*(p[0]-oldsp[0]) + (p[1]-oldsp[1])*(p[1]-oldsp[1]);
                nc++;
            }
        }
        static unsigned char scu[SC_MAXC]; memset(scu, 0, (size_t)nc);
        int rj_road=0, rj_wall=0, rj_low=0, rj_patch=0, tried=0, found=0;
        float px=0, py=0, pz=0, phd=0;
        for (int pass = 0; pass < nc && !found; pass++) {
            int a = -1; float bd = 1e30f;
            for (int q = 0; q < nc; q++) if (!scu[q] && sc[q][3] < bd) { bd = sc[q][3]; a = q; }
            if (a < 0) break;
            scu[a] = 1; tried++;
            float x = sc[a][0], y = sc[a][1], vz = sc[a][2], rz;
            /* Z comes from this candidate's own vertex as the layer reference */
            if (!ss_road_z(&scene, wmbb, x, y, vz, &rz))    { rj_road++; continue; }
            if (ss_in_wall(obst, nobst, x, y, 1.3f))        { rj_wall++; continue; }
            float ceil = ss_ceiling_above(&scene, wmbb, x, y, rz);
            if (ceil - rz < SS_CLEAR_M)                     { rj_low++;  continue; }
            /* local road tangent from the supporting triangle's longest XY edge,
               reversed so the car presents its front three-quarter (M107) */
            static SSHit sh[8192];
            int nh = ss_stack(&scene, wmbb, x, y, sh, 8192);
            float tx = 1, ty = 0; int gotT = 0;
            for (int k = 0; k < nh && !gotT; k++) {
                if (sh[k].cat != N2_ROAD) continue;
                float dz = sh[k].z - rz; if (dz < 0) dz = -dz;
                if (dz > 0.05f) continue;
                const N2Mesh *me = &scene.meshes[sh[k].mesh];
                int t = sh[k].tri * 3;
                const float *A = me->verts + me->idx[t]*5;
                const float *B = me->verts + me->idx[t+1]*5;
                const float *C = me->verts + me->idx[t+2]*5;
                const float *e[3][2] = { {A,B}, {B,C}, {C,A} };
                float best = -1;
                for (int j = 0; j < 3; j++) {
                    float ex = e[j][1][0]-e[j][0][0], ey = e[j][1][1]-e[j][0][1];
                    float L = ex*ex + ey*ey;
                    if (L > best) { best = L; tx = ex; ty = ey; }
                }
                gotT = 1;
            }
            if (!gotT) { rj_patch++; continue; }
            float ht = atan2f(ty, tx);
            ht = ht > 0 ? ht - 3.14159265f : ht + 3.14159265f;   /* reversed tangent */
            float pr[5][4];
            if (!ss_patch(&scene, wmbb, x, y, rz, ht, hl, hw, pr)) { rj_patch++; continue; }
            px = x; py = y; pz = rz; phd = ht; found = 1;
        }
        if (found) {
            spawn[0] = px; spawn[1] = py; spawn[2] = pz; heading0 = phd;
            printf("showcase pose: (%.3f, %.3f, %.3f) heading %+.4f  "
                   "[nearest road candidate passing road/patch/wall/headroom; "
                   "was (%.3f, %.3f, %.3f), %.1f m away]\n",
                   px, py, pz, phd, oldsp[0], oldsp[1], oldsp[2],
                   sqrtf((px-oldsp[0])*(px-oldsp[0]) + (py-oldsp[1])*(py-oldsp[1])));
            printf("  probed %d: rejected road %d, wall %d, headroom %d, patch/tangent %d\n",
                   tried, rj_road, rj_wall, rj_low, rj_patch);
        } else
            printf("showcase pose: no valid road candidate; keeping the shipped pose "
                   "(%.3f, %.3f, %.3f)\n", oldsp[0], oldsp[1], oldsp[2]);
    }

    /* --showcase-audit (Milestone 106): is the shipped menu/showcase pose a safe,
       coherent place to park the car, and what is the nearest road that is?
       Read-only measurement using the SAME triangle tests --shot-static uses; it
       does not run the M80 selector, does not touch the Enter branch or the route
       start, and does not alter --shot-static's own spawn. */
    if (shaudit) {
        const float (*smbb)[4] = (const float (*)[4])world.neighborhood.mbb;
        float hl = (carbb[3]-carbb[0]) * 0.5f, hw = (carbb[4]-carbb[1]) * 0.5f;
        if (hl < 0.5f) hl = 2.20f;
        if (hw < 0.5f) hw = 0.90f;
        printf("\nMILESTONE: 106  showcase spawn audit  track=%s\n", trackname);
        printf("car footprint half_l %.3f half_w %.3f  SS_PATCH_DZ %.2f  SS_CLEAR_M %.2f\n",
               hl, hw, SS_PATCH_DZ, SS_CLEAR_M);
        printf("shipped showcase pose (%.3f, %.3f, %.3f)  heading %+.4f\n",
               spawn[0], spawn[1], spawn[2], heading0);
        printf("dense build-up centre  (%.3f, %.3f)\n", densx, densy);

        static SSHit hit[8192];
        int nh = ss_stack(&scene, smbb, spawn[0], spawn[1], hit, 8192);
        printf("\ncovering ROAD/TERRAIN triangles at the showcase XY: %d\n", nh);
        for (int a = 0; a < nh; a++)
            printf("   %-8s z %9.3f  %-28s n(%.2f %.2f %.2f)\n",
                   bc_cat(hit[a].cat), hit[a].z,
                   scene.meshes[hit[a].mesh].sname[0] ?
                   scene.meshes[hit[a].mesh].sname : "(unnamed)",
                   hit[a].n[0], hit[a].n[1], hit[a].n[2]);
        float srz = 0;
        int hasroad = ss_road_z(&scene, smbb, spawn[0], spawn[1], spawn[2], &srz);
        int inwall = ss_in_wall(obst, nobst, spawn[0], spawn[1], 1.3f);
        float sceil = ss_ceiling_above(&scene, smbb, spawn[0], spawn[1],
                                       hasroad ? srz : spawn[2]);
        float pr[5][4];
        int spatch = hasroad && ss_patch(&scene, smbb, spawn[0], spawn[1], srz,
                                         heading0, hl, hw, pr);
        printf("   road support          %s%s\n", hasroad ? "yes, z " : "NO", "");
        if (hasroad) printf("     nearest road z      %.3f (%+.3f vs pose z)\n", srz, srz - spawn[2]);
        printf("   car-footprint patch   %s\n", spatch ? "ok" : "FAIL");
        printf("   collide_walls foot    %s\n", inwall ? "INSIDE a building rect" : "clear");
        printf("   overhead clearance    %.3f m %s\n",
               sceil > 1e29f ? 99999.0 : sceil - (hasroad ? srz : spawn[2]),
               (sceil - (hasroad ? srz : spawn[2])) >= SS_CLEAR_M ? "" : "(BELOW SS_CLEAR_M)");
        { int nb = 0; float bd = 1e30f; const char *bn = "-";
          for (int o = 0; o < nobst; o++) {
              float cxr = 0.5f*(obst[o][0]+obst[o][2]), cyr = 0.5f*(obst[o][1]+obst[o][3]);
              float dx = cxr-spawn[0], dy = cyr-spawn[1], d2 = dx*dx+dy*dy;
              if (spawn[0] > obst[o][0] && spawn[0] < obst[o][2] &&
                  spawn[1] > obst[o][1] && spawn[1] < obst[o][3]) nb++;
              if (d2 < bd) { bd = d2; bn = "(rect)"; }
          }
          printf("   building rects containing this XY: %d   nearest rect centre %.2f m away %s\n",
                 nb, sqrtf(bd), bn); }

        /* nearest valid road candidates, same tests, ranked by displacement */
        #define SH_MAXC 65536
        static float shc[SH_MAXC][4]; long trv = 0;
        for (int i = 0; i < nm; i++)
            if (scene.meshes[i].cat == N2_ROAD) trv += scene.meshes[i].nverts;
        int stp = (int)(trv / SH_MAXC) + 1, nc = 0;
        for (int i = 0; i < nm && nc < SH_MAXC; i++) {
            if (scene.meshes[i].cat != N2_ROAD) continue;
            for (int v = 0; v < scene.meshes[i].nverts && nc < SH_MAXC; v += stp) {
                float *p = scene.meshes[i].verts + v*5;
                shc[nc][0]=p[0]; shc[nc][1]=p[1]; shc[nc][2]=p[2];
                shc[nc][3]=(p[0]-spawn[0])*(p[0]-spawn[0]) + (p[1]-spawn[1])*(p[1]-spawn[1]);
                nc++;
            }
        }
        static unsigned char shu[SH_MAXC]; memset(shu, 0, (size_t)nc);
        int rj_road=0, rj_wall=0, rj_low=0, rj_patch=0, tried=0, got=0;
        printf("\nnearest valid road candidates (%d road vertices sampled, stride %d):\n", nc, stp);
        printf("  %-4s %10s %10s %9s %9s %9s %s\n", "rank", "X", "Y", "Z", "heading",
               "dist m", "clearance");
        for (int pass = 0; pass < nc && got < 3; pass++) {
            int a = -1; float bd2 = 1e30f;
            for (int q = 0; q < nc; q++) if (!shu[q] && shc[q][3] < bd2) { bd2 = shc[q][3]; a = q; }
            if (a < 0) break;
            shu[a] = 1; tried++;
            float x = shc[a][0], y = shc[a][1], vz = shc[a][2], rz;
            if (!ss_road_z(&scene, smbb, x, y, vz, &rz)) { rj_road++; continue; }
            if (ss_in_wall(obst, nobst, x, y, 1.3f))     { rj_wall++; continue; }
            float ceil = ss_ceiling_above(&scene, smbb, x, y, rz);
            if (ceil - rz < SS_CLEAR_M)                  { rj_low++;  continue; }
            float hd = atan2f(densy - y, densx - x);
            float p2[5][4];
            if (!ss_patch(&scene, smbb, x, y, rz, hd, hl, hw, p2)) { rj_patch++; continue; }
            /* report DISTINCT places: road meshes share vertices, so the same
               XY can be sampled many times over. Purely a reporting rule. */
            static float shown[3][2]; int dup = 0;
            for (int q = 0; q < got; q++) {
                float dx2 = shown[q][0]-x, dy2 = shown[q][1]-y;
                if (dx2*dx2 + dy2*dy2 < 25.0f) dup = 1;
            }
            if (dup) continue;
            shown[got][0] = x; shown[got][1] = y;
            got++;
            printf("  %-4d %10.3f %10.3f %9.3f %9.4f %9.2f %9.3f\n", got, x, y, rz, hd,
                   sqrtf(shc[a][3]), ceil > 1e29f ? 99999.0 : ceil - rz);
        }
        printf("  probed %d candidates: rejected road %d, wall %d, headroom %d, patch %d\n",
               tried, rj_road, rj_wall, rj_low, rj_patch);
        if (shovr) {
            /* M107: resolve Z from the candidate's OWN supporting road layer --
               nearest road vertex sets the reference, never world_ground_z(...,0)
               which resolves to whatever deck sits closest to zero. */
            float vz = 0; float bd3 = 1e30f;
            for (int i = 0; i < nm; i++) {
                if (scene.meshes[i].cat != N2_ROAD) continue;
                for (int v = 0; v < scene.meshes[i].nverts; v++) {
                    float *p = scene.meshes[i].verts + v*5;
                    float dx2 = p[0]-shx, dy2 = p[1]-shy, d2 = dx2*dx2+dy2*dy2;
                    if (d2 < bd3) { bd3 = d2; vz = p[2]; }
                }
            }
            float oz = 0;
            int okz = ss_road_z(&scene, smbb, shx, shy, vz, &oz);
            printf("\nM107 candidate Z: nearest road vertex z %.3f (%.2f m away) -> "
                   "ss_road_z = %.3f  [%s]\n", vz, sqrtf(bd3), oz,
                   okz ? "supported" : "NO ROAD");
            printf("   for comparison, world_ground_z(x,y,0) = %.3f  (the M106 mistake)\n",
                   world_ground_z(&scene, shx, shy, 0.0f));
            /* local road tangent from the supporting triangle's longest XY edge */
            int nh2 = ss_stack(&scene, smbb, shx, shy, hit, 8192);
            float tx = 1, ty = 0; int gotT = 0;
            for (int a = 0; a < nh2 && !gotT; a++) {
                if (hit[a].cat != N2_ROAD) continue;
                float d3 = hit[a].z - oz; if (d3 < 0) d3 = -d3;
                if (d3 > 0.05f) continue;              /* the layer we stand on */
                const N2Mesh *me = &scene.meshes[hit[a].mesh];
                int t = hit[a].tri * 3;
                const float *A = me->verts + me->idx[t]*5;
                const float *B = me->verts + me->idx[t+1]*5;
                const float *C = me->verts + me->idx[t+2]*5;
                const float *e[3][2] = { {A,B}, {B,C}, {C,A} };
                float best = -1;
                for (int k = 0; k < 3; k++) {
                    float dx2 = e[k][1][0]-e[k][0][0], dy2 = e[k][1][1]-e[k][0][1];
                    float L = dx2*dx2 + dy2*dy2;
                    if (L > best) { best = L; tx = dx2; ty = dy2; }
                }
                float L = sqrtf(tx*tx + ty*ty); if (L > 1e-6f) { tx /= L; ty /= L; }
                gotT = 1;
                printf("   supporting triangle: mesh %d %s tri %d  longest XY edge "
                       "(%.4f, %.4f)  length %.2f m\n", hit[a].mesh,
                       me->sname[0] ? me->sname : "(unnamed)", hit[a].tri, tx, ty, sqrtf(best));
            }
            float hdens = atan2f(densy - shy, densx - shx);
            float htan  = atan2f(ty, tx);
            printf("   heading A dense-centre  %+.4f rad (%+.1f deg)\n", hdens, hdens*57.29578f);
            printf("   heading B road tangent  %+.4f rad (%+.1f deg)\n", htan,  htan*57.29578f);
            printf("   heading C tangent + pi  %+.4f rad (%+.1f deg)\n",
                   htan > 0 ? htan-3.14159265f : htan+3.14159265f,
                   (htan > 0 ? htan-3.14159265f : htan+3.14159265f)*57.29578f);
            printf("\nTEMPORARY capture override: showcase pose -> (%.3f, %.3f, %.3f)\n",
                   shx, shy, oz);
            spawn[0] = shx; spawn[1] = shy; spawn[2] = oz;
            heading0 = hdens;
            g_m107_h[0] = hdens; g_m107_h[1] = htan;
            g_m107_h[2] = htan > 0 ? htan-3.14159265f : htan+3.14159265f;
            g_m107 = 1;
        }
        printf("\n");
    }



    /* --startline-audit (Milestone 91): why does the route line start below its
       own ground layer, and is there a safe start on this route at all?
       Every waypoint, oriented by its LOCAL PATH TANGENT, is opened up into all
       of its exact covering ROAD/TERRAIN triangles -- no current-spawn Z is used
       to pick a layer. Each distinct ROAD level is then put through the three
       existing production-side tests, unchanged and unrelaxed: ss_patch (car
       footprint within SS_PATCH_DZ), ss_in_wall (collide_walls footprint) and
       ss_ceiling_above (SS_CLEAR_M headroom). Diagnostic only. */
    if (slaudit && aipath.n > 0) {
        float half_l = (carbb[3]-carbb[0]) * 0.5f, half_w = (carbb[4]-carbb[1]) * 0.5f;
        if (half_l < 0.5f) half_l = 2.20f;
        if (half_w < 0.5f) half_w = 0.90f;
        printf("MILESTONE: 91\n");
        printf("track=%s circuit=%s waypoints=%d start_idx=%d\n",
               trackname, circlist[selcirc], aipath.n, start_idx);
        printf("car footprint half_l=%.3f half_w=%.3f  SS_PATCH_DZ=%.2f "
               "SS_CLEAR_M=%.2f  wall radius 1.3 (same as collide_walls)\n",
               half_l, half_w, SS_PATCH_DZ, SS_CLEAR_M);
        printf("layers are distinct covering triangles grouped only where their Z "
               "coincide within 0.05 m (coincident-triangle de-dup, not a policy)\n\n");

        /* cumulative path length, for path-distance (not straight-line) reporting */
        double *cum = (double *)malloc((size_t)aipath.n * sizeof *cum);
        double total = 0; cum[0] = 0;
        for (int i = 1; i < aipath.n; i++) {
            float dx = aipath.xy[i*2]-aipath.xy[(i-1)*2];
            float dy = aipath.xy[i*2+1]-aipath.xy[(i-1)*2+1];
            total += sqrt((double)(dx*dx+dy*dy)); cum[i] = total;
        }
        { float dx = aipath.xy[0]-aipath.xy[(aipath.n-1)*2];
          float dy = aipath.xy[1]-aipath.xy[(aipath.n-1)*2+1];
          total += sqrt((double)(dx*dx+dy*dy)); }

        int nroadlayer = 0, neligible = 0;
        int *safe = (int *)malloc((size_t)aipath.n * sizeof *safe);
        float *safez = (float *)malloc((size_t)aipath.n * sizeof *safez);
        int nsafe = 0;
        static SSHit hit[8192];

        for (int i = 0; i < aipath.n; i++) {
            float x = aipath.xy[i*2], y = aipath.xy[i*2+1];
            int ip = (i - 1 + aipath.n) % aipath.n, in = (i + 1) % aipath.n;
            float head = atan2f(aipath.xy[in*2+1]-aipath.xy[ip*2+1],
                                aipath.xy[in*2]  -aipath.xy[ip*2]);
            int n = ss_stack(&scene, (const float (*)[4])world.neighborhood.mbb, x, y, hit, 8192);
            int wall = ss_in_wall(obst, nobst, x, y, 1.3f);
            int printed = 0, isafe = 0; float bestz = 0;
            for (int a = 0; a < n; a++) {
                if (a && hit[a].z - hit[a-1].z < 0.05f) continue;   /* coincident */
                if (hit[a].cat != N2_ROAD) continue;
                nroadlayer++;
                float rz = hit[a].z;
                float pr[5][4];
                int patch = ss_patch(&scene, (const float (*)[4])world.neighborhood.mbb, x, y, rz,
                                     head, half_l, half_w, pr);
                float ceil = ss_ceiling_above(&scene, (const float (*)[4])world.neighborhood.mbb, x, y, rz);
                float clear = ceil - rz;
                int ok = patch && !wall && clear >= SS_CLEAR_M;
                if (ok) { neligible++; if (!isafe) { isafe = 1; bestz = rz; } }
                if (i == start_idx || ok || !printed) {
                    printf("wp %-4d (%9.3f %9.3f) tan %+7.4f  ROAD z %9.3f  "
                           "patch %s wall %s clear %8.3f  => %s\n",
                           i, x, y, head, rz, patch ? "ok " : "FAIL",
                           wall ? "IN " : "out", clear > 1e29f ? 99999.0 : clear,
                           ok ? "ELIGIBLE" : "rejected");
                    printed = 1;
                }
            }
            if (!printed)
                printf("wp %-4d (%9.3f %9.3f) tan %+7.4f  no covering ROAD "
                       "(%d ROAD/TERRAIN tris total, wall %s)\n",
                       i, x, y, head, n, wall ? "IN" : "out");
            if (isafe) { safe[nsafe] = i; safez[nsafe] = bestz; nsafe++; }
            if (i == start_idx) {
                printf("  --- start_idx %d full layer stack (%d covering tris) ---\n", i, n);
                for (int a = 0; a < n; a++)
                    printf("      %-8s z %9.3f  mesh %-28s n(%.2f %.2f %.2f)\n",
                           hit[a].cat == N2_ROAD ? "ROAD" : "TERRAIN", hit[a].z,
                           scene.meshes[hit[a].mesh].sname[0] ?
                           scene.meshes[hit[a].mesh].sname : "(unnamed)",
                           hit[a].n[0], hit[a].n[1], hit[a].n[2]);
                printf("      in collide_walls footprint (r=1.3): %s\n", wall ? "YES" : "no");
                for (int a = 0; a < n; a++) {
                    if (hit[a].cat != N2_ROAD) continue;
                    printf("      world_ground_z(ref=%9.3f) = %9.3f\n",
                           hit[a].z, world_ground_z(&scene, x, y, hit[a].z));
                }
                printf("      world_ground_z(ref=%9.3f showcase spawn Z) = %9.3f\n",
                       spawn[2], world_ground_z(&scene, x, y, spawn[2]));
            }
        }

        printf("\neligible route-road layers: %d / %d  (waypoints with >=1 safe "
               "layer: %d / %d)\n", neligible, nroadlayer, nsafe, aipath.n);
        printf("route closed length %.2f m over %d waypoints\n", total, aipath.n);
        if (!nsafe) printf("nearest safe candidate: NONE on this route\n");
        else {
            printf("nearest safe candidates from start_idx %d, by PATH distance:\n", start_idx);
            for (int k = 0; k < 5 && k < nsafe; k++) {
                int bi = -1; double bd = 1e30;
                for (int q = 0; q < nsafe; q++) {
                    if (safe[q] < 0) continue;
                    double f = cum[safe[q]] - cum[start_idx];
                    if (f < 0) f += total;
                    double b = total - f;
                    double dmin = f < b ? f : b;
                    if (dmin < bd) { bd = dmin; bi = q; }
                }
                if (bi < 0) break;
                int wp = safe[bi]; safe[bi] = -1;
                double f = cum[wp] - cum[start_idx]; if (f < 0) f += total;
                printf("  wp %-4d (%9.3f %9.3f) z %9.3f  path-distance %8.2f m (%s)\n",
                       wp, aipath.xy[wp*2], aipath.xy[wp*2+1], safez[bi], bd,
                       f <= total - f ? "forward" : "backward");
            }
        }
        free(cum); free(safe); free(safez);
        return 0;
    }

    RhiTexture texTerr = world2 ? active_resident->resources.terrain_texture
        : (world.neighborhood.have_grass
           ? upload_tex_keyed(0x5671B2B5u /* TRN_GRASSC */, NULL, &world.neighborhood.grass)
           : (RhiTexture){0});
    RhiTexture texWheel = make_wheel_tex();   /* radial alloy-rim look for the tyres */

    /* Aftermarket rim library. NOT CARS/WHEELS/GEOMETRY.BIN -- that file is a
       64-byte stub; the real geometry is per brand (GEOMETRY_BBS.BIN,
       GEOMETRY_ENKEI.BIN, ...) in the same chunk format as a car, so the
       ordinary car walker reads it. Each brand file holds its styles under
       STYLEnn tokens, which is the SAME token hoods use inside a car, so the
       style selector here is wheel_style_id rather than hood_style. */
    /* NFSU first: GEOMETRY_NFSU.BIN is the game's STOCK rim set (the wheels a
       car ships with), so it is the authentic default; the rest are the
       aftermarket brands, still selectable in the debug panel. */
    static const char wheel_brands[][24] = {
        "NFSU",
        "BBS","ENKEI","VOLK","OZ","MOMO","ADVAN","AVUS","KONIG",
        "LOWENHART","RACINGHART","ROTA","WORK","5ZIGEN","LEXANI",
        "GIANELLE","OASIS","DAVIN","DONZ","FOXX","GIOVANNA","KAIZER","WELDWHEEL"   /* the last six for SUVs; a save keeps the place in this list */
    };
    const int n_wheel_brands = (int)(sizeof wheel_brands / sizeof wheel_brands[0]);
    (void)n_wheel_brands;   /* only read by the ImGui panel (debug builds) */
    N2Scene wheellib; memset(&wheellib, 0, sizeof wheellib);
    GpuMesh *wheelgm = NULL; int nwheelgm = 0, wheel_style = 1;
    long wllen = 0; unsigned char *wldata = NULL;
    int wheel_brand = 0;
    {   char wlp[1024];
        snprintf(wlp, sizeof wlp, "%s/CARS/WHEELS/GEOMETRY_%s.BIN",
                 dataroot, wheel_brands[wheel_brand]);
        wldata = n2_read_file(wlp, &wllen);
    }
    /* WHEELS/TEXTURES.BIN holds 274 texture slots (measured). This array used
       to be 64 entries, which silently truncated the table at slot 63: only a
       rim whose diffuse key happened to land in that first 64 ever resolved
       (LEXANI did, by luck), and every other brand fell back to flat colour.
       Sized well clear of 274 so a larger table still fits; n2_car_tex_keys
       stops at maxk, so an undersized array fails quietly rather than loudly. */
    uint32_t wkeys[512]; int nwkeys = 0;
    long wtlen = 0; unsigned char *wtdata = NULL;   /* kept resident: the rim
                       diffuse is decoded out of it on every style/brand swap */
    {   char wtp[1024];
        snprintf(wtp, sizeof wtp, "%s/CARS/WHEELS/TEXTURES.BIN", dataroot);
        wtdata = n2_read_file(wtp, &wtlen);
        if (wtdata) nwkeys = n2_car_tex_keys(wtdata, wtlen, wkeys,
                                             (int)(sizeof wkeys / sizeof wkeys[0]));
    }
    RhiTexture rimtex = {0}; int rimmode=N2_DRAW_OPAQUE;
    if (load_rim_style(wldata, wllen, wkeys, nwkeys, wheel_style,
                       &wheellib, &wheelgm, &nwheelgm,
                       wtdata, wtlen, &rimtex, &rimmode, carWheelR))
        printf("rims: %s style %d, %d mesh(es)\n", wheel_brands[wheel_brand], wheel_style, nwheelgm);
    else
        printf("rims: library unavailable, using procedural wheels\n");


    /* static world -> per-(cell,texture) interleaved batches; the CPU-side
       scene stays alive for the physics/ground queries */
    /* Phase 21: skybox + neon/glow are pulled into their own batch lists so
       they can get their own draw pass (camera-locked/depth-off for the
       sky, additive-blended at frame end for neon) instead of blending into
       the ordinary opaque city batches. Print a note if a region genuinely
       has no SKYDOME mesh — the shader just falls back to the flat fog
       clear colour, which is correct but worth knowing about. */
    RhiTexture sky_textures[3][2] = {{{0}}};
    int sky_ready = !sky_profile_explicit && !capture_window && !tex_override_dir;
    SkyMorph sky_morph;
    sky_morph_reset(&sky_morph);
    if (sky_ready && world.neighborhood.loc4) {
        const uint32_t source[2] = {n2_sky_remap_key(N2_SKY_SUNRISE, 0x2414a01eu),
                                    n2_sky_remap_key(N2_SKY_SUNRISE, 0x5fb8bcd1u)};
        for (int p = 0; p < 3; p++) for (int part = 0; part < 2; part++) {
            uint32_t key = n2_sky_remap_key(p, source[part]);
            N2Tex tex = {0};
            if (n2_load_car_tex_by_key(world.neighborhood.loc4, world.neighborhood.loc4len, key, &tex))
                sky_textures[p][part] = upload_tpk_keyed(key, "LOC4DYNTEX", &tex);
            free(tex.rgb); free(tex.alpha); free(tex.dxt);
            if (!sky_textures[p][part].id) sky_ready = 0;
        }
    } else sky_ready = 0;
    N2Batch *skybatch = world2 ? active_resident->resources.sky : NULL;
    int nsky = world2 ? active_resident->resources.sky_count
                      : upload_cat_batches(&scene, N2_SKY, mtex, &skybatch, NULL);
    N2Batch *glowbatch = world2 ? active_resident->resources.glow : NULL;
    int nglow = world2 ? active_resident->resources.glow_count
                       : upload_cat_batches(&scene, N2_GLOW, mtex, &glowbatch, NULL);
    printf("sky: %d batch(es)%s, neon/glow: %d batch(es)\n", nsky,
           nsky ? "" : " (no SKYDOME mesh found in this region set)", nglow);

    /* M132: authored backdrop impostors, batched into their own list. They come
       from world.neighborhood.vista, which no ground / collision / nav / spawn query can see,
       so this is purely a rendering tier. */
    N2Batch *vbatch = world2 ? active_resident->resources.vista : NULL;
    int nvista = world2 && tier == 2 ? active_resident->resources.vista_count : 0;
    long vista_tris = 0;
    int *vmesh = world2 ? active_resident->resources.vista_mesh : NULL;
    float vista_far = 2000.0f;
    /* Ordinary and baseline never batch or draw vista content. The shared
       world_bind_textures pass may already have resolved a vista key into
       tmap; this gate prevents vista-specific upload and per-frame work. The
       separate scene keeps exclusion from ground/collision/nav/spawn provable. */
    if (world2 && tier == 2 && world.neighborhood.vista.count) {
        for (int i = 0; i < world.neighborhood.vista.count; i++)
            vista_tris += world.neighborhood.vista.meshes[i].nidx/3;
        for (int k = 0; k < nvista; k++)
            for (int c = 0; c < 2; c++) {
                float a = fabsf(vbatch[k].bbox_min[c]);
                float b2 = fabsf(vbatch[k].bbox_max[c]);
                if (a > vista_far) vista_far = a;
                if (b2 > vista_far) vista_far = b2;
            }
        vista_far *= 2.5f;
        printf("vista batched: %d meshes (%ld tris) -> %d batches, far plane %.0f m\n",
               world.neighborhood.vista.count, vista_tris, nvista, vista_far);
    } else if (!world2 && tier == 2 && world.neighborhood.vista.count) {
        printf("vista: EXPERIMENTAL tier requested (--tier full); known "
               "opaque-sheet artifacts remain\n");
        RhiTexture *vtex = (RhiTexture *)calloc((size_t)world.neighborhood.vista.count, sizeof *vtex);
        for (int i = 0; i < world.neighborhood.vista.count; i++)
            for (int j = 0; j < ntmap; j++)
                if (tmapkey[j] == world.neighborhood.vista.meshes[i].texkey) { vtex[i] = tmaptex[j]; break; }
        /* ONE batch per vista mesh, and the source mesh index kept alongside.
           The foreground decision below needs REAL geometry distance, and a
           merged batch has no per-mesh vertices left to measure. Vista scenes
           are small (188 and 29 meshes), so the extra draw calls are noise. */
        /* vmesh grows WITH vbatch: upload_cat_batches is free to emit more
           than one batch for a mesh (it splits on BATCH_MAXVERTS), so sizing
           this array by mesh count would under-allocate the moment a backdrop
           sheet exceeds the vertex limit. */
        for (int i = 0; i < world.neighborhood.vista.count; i++) {
            N2Scene one = { &world.neighborhood.vista.meshes[i], 1, 1 };
            RhiTexture t1 = vtex[i];
            N2Batch *part = NULL;
            int np = upload_cat_batches(&one, world.neighborhood.vista.meshes[i].cat, &t1, &part, NULL);
            if (np) {
                vbatch = (N2Batch *)realloc(vbatch, (size_t)(nvista+np) * sizeof *vbatch);
                vmesh  = (int *)realloc(vmesh,      (size_t)(nvista+np) * sizeof *vmesh);
                memcpy(vbatch + nvista, part, (size_t)np * sizeof *part);
                for (int q = 0; q < np; q++) vmesh[nvista+q] = i;
                nvista += np;
            }
            free(part);
        }
        /* deterministic proof that every batch has a valid source mesh */
        for (int k = 0; k < nvista; k++)
            assert(vmesh[k] >= 0 && vmesh[k] < world.neighborhood.vista.count);
        int textured = 0;
        for (int i = 0; i < world.neighborhood.vista.count; i++) {
            vista_tris += world.neighborhood.vista.meshes[i].nidx/3;
            if (vtex[i].id) textured++;
        }
        /* the pass needs a frustum that actually reaches the backdrop */
        for (int k = 0; k < nvista; k++)
            for (int c = 0; c < 2; c++) {
                float a = fabsf(vbatch[k].bbox_min[c]), b2 = fabsf(vbatch[k].bbox_max[c]);
                if (a > vista_far) vista_far = a;
                if (b2 > vista_far) vista_far = b2;
            }
        vista_far *= 2.5f;      /* the camera can stand on the far side of them */
        printf("vista batched: %d meshes (%ld tris, %d textured) -> %d batches, "
               "far plane %.0f m\n", world.neighborhood.vista.count, vista_tris, textured,
               nvista, vista_far);
        free(vtex);
    }

    /* --mark-repaired: the vertex-repaired meshes batched on their own, drawn
       after the world in flat magenta. Diagnostic image only; never enabled in
       a production capture. */
    N2Batch *rbatch = NULL; int nrep = 0;
    if (markrepair) {
        static N2Mesh rm[4096]; int nrm = 0;
        for (int i = 0; i < nm && nrm < 4096; i++)
            if (scene.meshes[i].vrepair) rm[nrm++] = scene.meshes[i];
        static RhiTexture rtx[4096]; memset(rtx, 0, sizeof rtx);
        for (int c = 0; c <= N2_GLOW; c++) {
            N2Scene rs = { rm, nrm, 4096 };
            N2Batch *part = NULL;
            int np = upload_cat_batches(&rs, c, rtx, &part, NULL);
            if (np) {
                rbatch = (N2Batch *)realloc(rbatch, (size_t)(nrep+np) * sizeof *rbatch);
                memcpy(rbatch + nrep, part, (size_t)np * sizeof *part);
                nrep += np;
            }
            free(part);
        }
        printf("mark-repaired: %d repaired meshes -> %d batches\n", nrm, nrep);
        for (int i = 0, shown = 0; i < nm && shown < 61; i++) {
            if (!scene.meshes[i].vrepair) continue;
            const float *bb = world.neighborhood.mbb[i];
            float best = 1e30f;
            for (int j = 0; j < nm; j++) {
                if (scene.meshes[j].cat != N2_ROAD) continue;
                const float *rb = world.neighborhood.mbb[j];
                float dx = (bb[0]+bb[2])*0.5f, dy = (bb[1]+bb[3])*0.5f;
                float qx = dx < rb[0] ? rb[0]-dx : (dx > rb[2] ? dx-rb[2] : 0);
                float qy = dy < rb[1] ? rb[1]-dy : (dy > rb[3] ? dy-rb[3] : 0);
                float d = qx*qx+qy*qy; if (d < best) best = d;
            }
            printf("REPAIRMESH %-30s xy(%.1f %.1f) tris %d  nearest road %.1f m\n",
                   scene.meshes[i].sname, (bb[0]+bb[2])*0.5f, (bb[1]+bb[3])*0.5f,
                   scene.meshes[i].nidx/3, sqrtf(best));
            shown++;
        }
    }

    N2Batch *wbatch = world2 ? active_resident->resources.ordinary : NULL;
    int *meshbatch = world2 ? active_resident->resources.mesh_batch
                            : (int *)malloc((size_t)(nm ? nm : 1) * sizeof *meshbatch);
    int nbatch = world2 ? active_resident->resources.ordinary_count
        : upload_world_batches(&scene, (const float (*)[4])world.neighborhood.mbb,
                               mtex, texTerr, &wbatch, bmesh, meshbatch,
                               mtexmode);
    /* the local-scene audit reads per-mesh texture resolution every frame, so
       the table has to outlive batching when it is enabled */
    if (!world2 && !lsaudit) { free(mtex); mtex = NULL; }
    if (!world2) { free(mtexmode); mtexmode = NULL; }
    printf("world batched: %d meshes -> %d batches\n", nm, nbatch);
    if (baudit) return 0;   /* --batch-audit: report printed above, nothing to draw */

    /* F3 debug pipeline: wrap the existing world VBOs/IBOs in WorldMeshBatch so
       render_world_map can draw them with the prelight/normal/wireframe shader.
       Shared GL handles (owned by wbatch) -> no extra VRAM, no separate upload. */
    RhiShader dbgshader = world_debug_shader_load("src/world_debug_120.vert",
                                                  "src/world_debug_120.frag");
    WorldMeshBatch *wmbatch = world2 ? active_resident->resources.debug_batches
        : (WorldMeshBatch *)calloc((size_t)(nbatch > 0 ? nbatch : 1),
                                   sizeof *wmbatch);
    if (!world2)
        for (int k = 0; k < nbatch; k++) {
            wmbatch[k].vbo = wbatch[k].vbo; wmbatch[k].ibo = wbatch[k].ibo;
            wmbatch[k].index_count = wbatch[k].index_count;
            wmbatch[k].chunk_id = (uint32_t)k;
        }
    int g_debug_mode = rendermode;   /* F3 cycles: 0 default, 1 prelight, 2 normals, 3 wireframe */
    if (daylight) g_dbg.night_mode = 0;   /* --daylight: headless mode matrix needs light */
    if (shot_empty) g_dbg.show_track = 0; /* isolated vehicle capture */
    if (!dbgshader.id) fprintf(stderr, "world_debug shaders failed to load; F3 disabled\n");

    /* unit-quad for the 2D HUD (drawn in NDC via uMVP) */
    GpuMesh quad = make_quad();

    /* stage-8 player HUD: art comes straight from the shipped packs under
       dataroot; a missing pack is reported, not fatal. */
    Hud *hud = NULL;
    int city_map_size = 0;
    StGraphics saved_gfx = graphics_from_store();
    LightingPolicy lighting = lighting_policy(&saved_gfx);
    /* Career state (career.h). Captures never read or write it, so evidence
       frames do not depend on the machine's save. */
    Career career; char career_file[512] = "";
    int career_on = career_opt && (!shot || shop_open_opt != -3 || menu_screen_opt >= 0), career_writable = 0, career_recorded = 0, career_pay = 0;
    career_new(&career);
    static WorldTips tips; int tips_loaded = 0;
    ShopSite shop_sites[SHOP_MAX_SITES]; int shop_nsites = 0, shop_near = -1, race_near = -1;
    static ShopFxDef shop_fx_def[SHOP_KINDS][SHOP_FX_PARTS];   /* the region's marker particle definitions */
    char shop_track[64] = "";
    static ShopMenu shop_menu;
    ShopUi *shop_ui = NULL;   /* created on the first shop visit */
    /* The front end (main_menu.h): title, main menu and career screens over the showroom, at start and
       after Quit to Main Menu. Captures and audits skip it unless --menu asks for a screen. */
    MainMenu *main_menu = NULL; int menu_failed = 0, career_saved = 0;
    static LapRecords laps; char laps_file[512] = ""; int laps_writable = 0; LapTimer lap_timer = {0};
    /* Quick Race: the event being raced (0: none), its start still waiting for the region's scene, and where
       the career's car stood. race_over_pending ends a career or quick race's result screen. */
    static MmTrack quick_track[160]; static MmCar quick_car[256]; static int quick_car_index[256]; int nquick_track = -1, nquick_car = 0;
    MmRace quick_race = { .opponents = { 2, 4 }, .difficulty = g_dbg.race_ai_difficulty, .catch_up = 1,
                          .laps = (want_laps < 1 ? 2 : want_laps > MM_MAX_LAPS ? MM_MAX_LAPS : want_laps) - 1, .traffic = 1 };
    quick_race.local_players = two_players_opt;
    int quick_ev = 0, quick_wait = 0, quick_start = 0, quick_end = 0, quick_home_car = -1, quick_previewing = 0, career_race_live = 0;
    FreeRun free_run = {0}; int free_run_failed = 0, free_run_setup_held = 0;
    float quick_home_pos[3] = { 0, 0, 0 }, quick_home_heading = 0.0f; char quick_home_track[64] = "";
    int loan_car = -1, loan_guided = 0;   /* a new career's borrowed car; its way to the car lot is shown */
    int menu_wanted = menu_opt && (menu_screen_opt >= 0 ||
        (!shot && !sshot && !raudit && !daudit && !resident_route_audit && !resident_drive_audit && !pause_shot && !drive_trace_path));
    int menu_reopen = menu_wanted ? (menu_screen_opt >= 0 ? menu_screen_opt : MM_SPLASH) : -1;   /* screen to open next frame */
    int menu_cursor_before = SDL_ENABLE, menu_cursor_shown = 0, menu_stock_pending = 0, career_look_pending = 0;
    static ShopPlatform shop_room = { .kind = -1 };
    ShopCamPreset shop_cam_cur = shop_cam_static[0]; int shop_cam_live = 0;   /* the shop view, eased between presets */
    float shop_cam_aim[3] = { 0, 0, 0 }, shop_cam_view = 0.0f;
    int shop_click_pending = 0;
    const char *shop_notice = NULL;
    if (career_on && career_path(career_file, sizeof career_file)) {
        int loaded = career_load(&career, career_file);
        career_saved = loaded > 0;
        career_writable = loaded >= 0;
        if (loaded < 0) fprintf(stderr, "Career: %s is unreadable; playing without saving over it.\n", career_file);
        else printf("Career: $%lld, %d events won (%s)\n", (long long)career.money, career_wins(&career),
                    loaded ? career_file : "new");
        /* garage.sav beside career.sav */
        snprintf(g_garage_file, sizeof g_garage_file, "%s", career_file);
        char *slash = strrchr(g_garage_file, '/');
        if (slash && (size_t)(slash + 1 - g_garage_file) + 11 < sizeof g_garage_file) {
            strcpy(slash + 1, "garage.sav");
            snprintf(laps_file, sizeof laps_file, "%.*slaps.sav", (int)(slash + 1 - g_garage_file), g_garage_file);
            laps_writable = lap_records_load(&laps, laps_file) >= 0;
            if (!laps_writable) fprintf(stderr, "Laps: %s is unreadable; records are not saved over it.\n", laps_file);
            snprintf(g_custom_file, sizeof g_custom_file, "%.*scustom.sav", (int)(slash + 1 - g_garage_file), g_garage_file);
            g_custom_on = garage_load(&g_custom, g_custom_file) >= 0;
            if (!g_custom_on) fprintf(stderr, "Garage: %s is unreadable; customized cars are not saved over it.\n", g_custom_file);
            int gl = garage_load(&g_garage, g_garage_file);
            g_garage_on = gl >= 0;
            if (gl < 0) fprintf(stderr, "Garage: %s is unreadable; installed parts are not saved over it.\n", g_garage_file);
            else printf("Garage: %d car(s) with installed parts%s%s\n", g_garage.n, g_garage.current[0] ? ", last driven " : "", g_garage.current);
        }
    }
    FeProfile profiles;
    int profiles_on = career_on && fep_init(&profiles, career_file, 1);
    if (profiles_on && !shot && !sshot && !pause_shot) {
        char last[ST_NAME_MAX + 1];
        ChBinding binding = { &career, &g_garage, &laps, &g_cx, career_file, g_garage_file, laps_file, &career_saved, &g_custom, g_custom_file };
        if (fep_last(&profiles, last) && ch_change(&profiles, last, CH_LOAD, &binding))
            career_writable = g_garage_on = laps_writable = g_custom_on = 1;
    }
    apply_detail_policy(detail_policy(&saved_gfx), vehicle_quality_explicit, road_reflections_explicit);
    /* Last frame's HUD state. The minimap pick must invert the SAME transform
       the player clicked on, so it reads the state that was actually drawn
       rather than re-deriving one from a half-updated frame. */
    HudState hud_last_state; memset(&hud_last_state, 0, sizeof hud_last_state);
    int hud_prev_nitro = 0;
    float hud_preview_tank = HUD_PREVIEW_TANK_START;   /* --hud-preview sample tank */
    double hud_preview_clock_ms = 0.0;
    if (hud_opt || want_event_id) {
        hud = hud_init(dataroot);
        if (hud) {
            hud_set_preview(hud, hud_preview_opt);
            hud_configure(hud, &hud_settings);
            city_map_size = map_detail_opt;   /* the retail maps unless --map-detail asks */
            hud_set_map_sync(hud, shot != NULL);
            hud_set_map_cache(hud, map_cache_opt);
            city_map_apply(hud, &scene, &world.city, trackname, city_map_size);
            const char *miss = hud_missing(hud);
            printf("player HUD: on%s%s, fit %s\n",
                   hud_preview_opt ? " (PREVIEW sample values)" : "",
                   miss[0] ? "" : ", all art loaded", ha_fit_name(hud_settings.fit_policy));
            if (miss[0]) printf("player HUD: missing art -> %s\n", miss);
        } else printf("player HUD: initialisation failed; running without it\n");
    }

    /* A stock car's paint: its factory colour, silver when the car table gives none. The debug pane's paint
       override still allows any colour live. */
    float paint[3] = { 0.70f, 0.70f, 0.75f };
    char paint_of[64] = "";   /* the car it belongs to */
    float carpos[3] = { spawn[0], spawn[1], spawn[2] };
    float car_up[3] = { 0, 0, 1 };   /* chassis up, lerped toward the ground normal */
    if (ai_race && !world.city.race.active && shot && !sstatic && !capture_policy.freeze_motion && !daudit && aipath.n > 0) {
        /* --shot skips the menu (and its Enter-key start-line snap), so the
           showcase density-spawn would leave the car parked off-circuit in
           the void on proxy regions. Snap to the start line like a race. */
        carpos[0] = aipath.xy[start_idx*2]; carpos[1] = aipath.xy[start_idx*2+1];
        carpos[2] = world_ground_z(&scene, carpos[0], carpos[1], carpos[2]);
        int nx = (start_idx+1) % aipath.n;
        heading0 = atan2f(aipath.xy[nx*2+1]-carpos[1], aipath.xy[nx*2]-carpos[0]);
    }
    /* an armed race wins: start on its own grid, facing through the start line */
    if (!sstatic && !capture_policy.freeze_motion)
        race_place_on_grid(&world, &scene, carpos, &heading0);
    float heading = heading0, speed = 0.0f, vel[2] = {0,0};
    float steer_filtered = 0.0f;
    PlayerMotion player_motion={.awaiting_drive=1};
    float cam[3] = { spawn[0], spawn[1], spawn[2]+5 };
    float landing_offset=0,landing_velocity=0;
    if (sstatic) {
        /* Documented static view: the ordinary chase pose, placed analytically
           at its converged position so the settle loop has nothing left to ease
           — eye = car - heading*chase_distance, raised by chase_height. */
        carpos[2] = world_ground_z(&scene, carpos[0], carpos[1], carpos[2]);
        float chase=car_chase_distance(carbb,g_dbg.chase_distance);
        cam[0] = carpos[0] - cosf(heading0)*chase;
        cam[1] = carpos[1] - sinf(heading0)*chase;
        cam[2] = carpos[2] + g_dbg.chase_height;
    }
    {   /* report the drop the model actually permits, not just the request */
        float sride = carprof.ride * (g_dbg.wheel_scale > 0.05f ? g_dbg.wheel_scale : 1.0f);
        float sbody = body_ride_height(sride, car_floor, g_dbg.body_drop + carprof.fender_drop + g_dbg.wheel.hub_body_z);
        float applied = sride - sbody;
        printf("stance %-12s requested body drop %.3f m, applied %.3f m%s "
               "(wheels remain on contact)\n", carname, g_dbg.body_drop, applied,
               applied < g_dbg.body_drop - 0.001f ? " [clearance limited]" : "");
    }
    float orbit_yaw=0.0f, orbit_pitch=0.2f;
    int mlook=0, orbit_was_active=0, free_was_active=0;
    float free_yaw=0,free_pitch=0;
    CamMouseLook mouse_look={0};
    CamPose displayed_camera={0};CamCarFrame displayed_camera_frame={0};
    int displayed_camera_ready=0;
    int mouse_look_back=0;
    int p_lap = 0, p_prev = 0;   /* player lap + previous loop-progress */
    /* race flow: 0 = countdown, 1 = driving, 2 = finished.  The temporary
       synthetic frontend is opt-in (`make menu`); normal builds boot directly
       into the authored free-roam pose until the real menu asset work is ready. */
    const int COUNTDOWN = 180, LAP_TARGET = 2;
#ifdef OPENUG2_MENU
    int race_state = (shot || resident_route_audit || resident_drive_audit) ? 1 : 3;
#else
    int race_state = 1;
#endif
    if(race_prepare_pending && !sstatic && !capture_policy.freeze_motion) {
        ai_race=1;nai=0;race_state=0;
    }
    int racetimer = 0, finish_place = 0;
    HudRaceClock hud_race_clock={0};
    PostRaceInfo results_info={0}; PostRace *postrace=NULL;
    int outrun_slot=-1;Uint32 outrun_until=0; /* free-roam outrun shown on the race HUD */
    int outrun_offer=-1,outrun_challenge=0;   /* challengeable rival; Enter Race pressed */
    const char *outrun_notice=NULL;Uint32 outrun_notice_until=0;
#ifdef OPENUG2_MENU
    Fe frontend;
    FeDraw *frontend_draw = NULL;
    int frontend_open = !shot && !sshot && !raudit && !daudit;
    if (frontend_open) {
        const FeMenuEntry entries[] = {
            {"FREE ROAM", FE_ACTION_FREE_ROAM, 1},
            {"RACE SELECT", FE_ACTION_RACE_SELECT, 1},
            {"QUIT", FE_ACTION_QUIT, 1},
        };
        fe_init(&frontend);
        fe_set_entries(&frontend, entries, 3);
        frontend_draw = fed_init();
        if (!frontend_draw) frontend_open = 0;
    }
#endif
    if(g_stage1_requested && !g_stage1.ready) {
        fprintf(stderr,"--drivetrain requires a loaded car with valid stock tuning\n");return 2;
    }
    FILE *drive_trace_file=NULL;
    unsigned long long drive_trace_tick=0;
    if(drive_trace_path) {
        drive_trace_file=fopen(drive_trace_path,"w");
        if(!drive_trace_file || !drive_trace_header(drive_trace_file)) {
            fprintf(stderr,"Cannot start drivetrain trace: %s\n",drive_trace_path);
            if(drive_trace_file)fclose(drive_trace_file);
            return 1;
        }
        printf("Driving trace: %s (manual controls remain active)\n",drive_trace_path);
    }
    GpsGuide *gps_guide=gps_guide_create(world2?troot:NULL,shot!=NULL);
    GpsMarker *gps_marker=NULL;
    int gps_marker_tried=0;
    int gear = 1; float shift_t = 0.0f;   /* virtual gearbox (engine audio) */
    int gear_changing = 0;                /* host gear-change interval, for the HUD (F1) */
    int start_settle=0;
    float menuspin = 0.0f;   /* orbit-camera angle on the menu screen */
    int running = 1, shotframe = 0, final_status = 0;
    if (menu_wanted && menu_screen_opt < 0 && !menu_keys_opt)
        running = boot_sequence_play(dataroot, adev);
    int pending_car = -1, pending_track = -1;
    int car_reload_force = 0;   /* reload the same car from its files: back to stock (Start New Career) */
    static ExhaustFlame exhaust_flame;
    float nitro_fx = 0.0f;                 /* eased visual/boost state, 0..1 */
    uint32_t t0 = SDL_GetTicks();   /* --shot prints avg ms/frame at exit */
    HostFinishPolicy finish_policy={0}; HostReturnPolicy return_policy={0};
    (void)finish_policy; (void)return_policy;
    /* tyre skid marks: a ring buffer of oriented ground SEGMENTS (ax,ay,az,
       bx,by,bz, life) — life starts at 1 and decays so marks fade over time.
       bx,by,bz) forming continuous ribbons; plus drift smoke particles. */
    #define MAXSKID 700
    static float skid[MAXSKID][7]; int skidn = 0, skidhead = 0;
    float prevL[3] = {0,0,0}, prevR[3] = {0,0,0}; int skidpen = 0;  /* pen-down state */
    KnockoutFinishStep knockout_step={&knockout,&world.city.race,carpos,ais,race_drivers,
                                      &ai_race,&race_state,&finish_place,&racetimer};
    finish_policy.step=knockout_finish_step; finish_policy.step_user=&knockout_step;
    /* Clean-room drivetrain mode lays spec'd tire marks instead (src/tire_marks.*);
       the arcade ribbons above remain only for the legacy physics path. */
    tm_init(&g_tm,128);memset(&g_tm_player,0,sizeof g_tm_player);g_tm_frame=0;
    tm_load_textures(dataroot);
    {   /* streamed vertex/colour buffers; static up-normals and quad indices */
        static float normals[TM_MAX_VERTICES*3];static uint16_t indices[TM_MAX_VERTICES/4*6];
        for(int i=0;i<TM_MAX_VERTICES;i++)normals[i*3+2]=1.0f;
        for(int q=0;q<TM_MAX_VERTICES/4;q++) {
            static const int pattern[6]={0,1,2,0,2,3};
            for(int k=0;k<6;k++)indices[q*6+k]=(uint16_t)(q*4+pattern[k]);
        }
        g_tm_mesh=(GpuMesh){0};
        g_tm_mesh.vbo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STREAM,0,NULL});
        g_tm_mesh.cbo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STREAM,0,NULL});
        g_tm_mesh.nbo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STATIC,sizeof normals,normals});
        g_tm_mesh.ibo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_INDEX,RHI_UPDATE_STATIC,sizeof indices,indices});
    }
    static TyreFxDraw tyre_fx;
    #define MAXSMOKE 512
    static struct { float p[3], v[3], life, size; } smoke[MAXSMOKE]; int smoken = 0;
    /* Contact-forensics accumulators. Audit-only reads; no production state is
       fed back from these measurements. Index is WSURF_ROAD / TERRAIN. */
    long ca_frames[3]={0}, ca_patch_ok[3]={0}, ca_patch_bad[3]={0};
    long ca_missing[3]={0}, ca_mixed[3]={0};
    float ca_fmin[3]={1e30f,1e30f,1e30f}, ca_fmax[3]={-1e30f,-1e30f,-1e30f};
    float ca_rmin[3]={1e30f,1e30f,1e30f}, ca_rmax[3]={-1e30f,-1e30f,-1e30f};
    float ca_axlemax[3]={0,0,0};
    WResidentBuildArgs resident_args = {
        troot, trackname, runtime_scenery_event, sky_profile, resident_policy
    };
    int resident_scenery_applied=runtime_scenery_event;
    float failed_resident_cell[2] = {NAN, NAN};
    int resident_route_frame = 0, resident_route_swaps = 0;
    int resident_route_pending = 0, resident_route_failed = 0;
    float resident_route_expected[2] = {0.0f, 0.0f};
    float resident_route_visited[3][2] = {{0.0f, 0.0f}};
    int resident_route_visited_count = 0;
    if (resident_route_audit) {
        world_set_mode(&world, MODE_FREEROAM, -1);
        world.city.race.active = 0;
        nai = 0;
        resident_route_visited[0][0] = active_resident->center[0];
        resident_route_visited[0][1] = active_resident->center[1];
        resident_route_visited_count = 1;
    }
    /* M151: physics-driven boundary crossing audit. The car is driven through
       normal throttle/steer → phys_car_step; carpos is NEVER directly written
       after the initial spawn. A nav-graph route selects successive waypoints
       that cross at least two 400 m resident cell boundaries. */
    #define RDA_MAX_SWAPS 4
    #define RDA_WINDOW 30  /* frames ± around each swap for wall/rail logging */
    typedef struct {
        long frame; uint32_t wall_ms;
        float old_center[2], new_center[2];
        unsigned long old_gen, new_gen;
        float pos[3], vel[2], speed_kmh, heading_rad;
        int grounded, contact_mask;
        float ride_z, ride_vz, ride_pitch, ride_roll;
        int scene_meshes, batches, textures, lights, obstacles;
        int invalid_batch, invalid_src;
        float max_pos_delta, max_z_delta, max_cam_delta;
        /* build timing split (ms) */
        uint32_t t_neighborhood, t_validate, t_textures, t_batches, t_collision, t_activate;
        uint32_t t_total, t_cpu_background;
        int walls_near, rails_near;  /* wall/rail responses in ±RDA_WINDOW */
    } RDASwapRecord;
    RDASwapRecord rda_swaps[RDA_MAX_SWAPS];
    int rda_nswaps = 0, rda_failed = 0;
    long rda_frame = 0;
    int rda_nav_path[4096]; int rda_nav_n = 0, rda_nav_at = 0;
    float rda_target[3] = {0}; /* current nav target XYZ */
    int rda_have_target = 0;
    float rda_visited_centers[8][2]; int rda_visited_n = 0;
    float rda_max_pos_delta = 0, rda_max_z_delta = 0, rda_max_cam_delta = 0;
    float rda_prev_pos[3] = {0,0,0}, rda_prev_cam[3] = {0,0,0};
    int rda_control_mode = 0;  /* 0 = drive-to-boundary, 1 = control (stay in cell) */
    long rda_control_start = 0, rda_control_limit = 0;
    float rda_control_max_pos_delta = 0, rda_control_max_z_delta = 0;
    uint32_t rda_control_longest_ms = 0;
    if (resident_drive_audit) {
        world_set_mode(&world, MODE_FREEROAM, -1);
        world.city.race.active = 0;
        nai = 0;
        rda_visited_centers[0][0] = active_resident->center[0];
        rda_visited_centers[0][1] = active_resident->center[1];
        rda_visited_n = 1;
        /* Build a route from spawn toward the next cell boundary using nav nodes.
           Use world_resident_route_point to find a supported nav node in an
           unvisited cell, then A* from nearest-to-car to nearest-to-target. */
        float rp[3], rc[2];
        if (world_resident_route_point(&resident_policy, active_resident,
                &world.city, carpos[0], carpos[1], carpos[2],
                (const float (*)[2])rda_visited_centers, rda_visited_n, rp, rc)) {
            int s = world_nav_nearest(&world, carpos[0], carpos[1]);
            int g = world_nav_nearest(&world, rp[0], rp[1]);
            rda_nav_n = world_route(&world, s, g, rda_nav_path, 4096, NULL);
            rda_nav_at = 0;
            rda_target[0] = rp[0]; rda_target[1] = rp[1]; rda_target[2] = rp[2];
            rda_have_target = 1;
            printf("RDA route: spawn=(%.3f,%.3f,%.3f) -> target=(%.3f,%.3f,%.3f) "
                   "cell=(%.0f,%.0f) route=%d nodes\n",
                   carpos[0], carpos[1], carpos[2], rp[0], rp[1], rp[2],
                   rc[0], rc[1], rda_nav_n);
        } else {
            fprintf(stderr, "RDA: no unvisited cell reachable from spawn\n");
            rda_failed = 1;
        }
        rda_prev_pos[0] = carpos[0]; rda_prev_pos[1] = carpos[1]; rda_prev_pos[2] = carpos[2];
    }
    HostCareerStart career_start={0};
    WResidentJob *resident_job = NULL;
    unsigned resident_wait_frames = 0;
    long pf_frame = 0;
    save_notice_init(dataroot, g_cx.profile ? g_cx.profile->name : "");
    NoticeCursor notice_cursor = {SDL_ENABLE, 0, 0};
    career_start.report=save_notice_report;
    PhysClock sim_clock={0};
    Uint64 sim_counter=SDL_GetPerformanceCounter();
    const double sim_frequency=(double)SDL_GetPerformanceFrequency();
    const int deterministic_sim=shot || raudit || daudit || resident_route_audit || resident_drive_audit;
    float throttle=0,player_wheel_angle=0;int handbrake=0,nitro_active=0;
    /* One-tick display delay: interpolate only copies, never gameplay state. */
    AiCar pose_before={0},pose_now={0};
    finish_policy.can_finish=split_can_finish; finish_policy.can_user=&g_p2;
    finish_policy.override_place=split_override_place; finish_policy.override_user=&g_p2;
    return_policy.expired=split_results_expired; return_policy.expired_user=&g_p2;
    DrivePresentation dynamic_before={0},dynamic_now={0};
    AiCar ai_pose_before[N_WORLD_AI]={0},ai_pose_now[N_WORLD_AI]={0};
    int pose_ready=0,ai_pose_present[N_WORLD_AI]={0};
    unsigned ai_pose_generation[N_WORLD_AI]={0};
    float shake_before=0,shake_now=0;
    PostRaceReturnPolicy postrace_return={&postrace,dataroot,!deterministic_sim,&results_info,NULL};
    return_policy.blocked=postrace_return_blocked; return_policy.blocked_user=&postrace_return;
    float camera_want_before[3]={0},camera_target_before[3]={0};
    GameCam gc; gamecam_init(&gc);   /* docs/CAMERA.md */
    if (arg_cam_opt >= 0) { gc.settings.opt[0] = arg_cam_opt; gamecam_apply_option(&gc); }
    int saved_mouse_look=gc.settings.mouse_look, saved_camera=gc.settings.opt[0], vsync_at=-1, level_at=0;   /* values in use */
    int camera_history_mode=-1;
    int heat_ticks=0,heat_running=0;
    finish_policy.rank=drift_finish_rank;
    char heat_context[160]={0};
    HostHudFrame hud_frame = {0};
    RaceLog race_log={0};g_dbg.race_log=&race_log;
    unsigned log_serial=0;int log_event=-1;
    PauseMenu *pause_menu = NULL;
    int pause_cursor = SDL_ENABLE;
    /* Graphics options: the menu edits these in place and writes them on Back
     * from Display. Start with saved values before the menu is first built. */
    StGraphics opt_gfx = saved_gfx;StGfxCaps opt_caps;StRegStore opt_store;int opt_store_open=0;
    while (running) {
        pf_mark(PF_FRAME_TOP);
        uint32_t resident_frame_begin = SDL_GetTicks();
        Uint64 resident_frame_counter = SDL_GetPerformanceCounter();
        double frame_seconds=(resident_frame_counter-sim_counter)/sim_frequency;
        sim_counter=resident_frame_counter;
        float frame_scale=deterministic_sim?1:(float)fmin(frame_seconds*PHYS_TICKRATE,8);
        if (free_run.state == FR_RETURN_TRACK || free_run.state == FR_RETURN_CAR) frame_scale = 0;
        int sim_reset=0,presentation_snap=0;
        HostEventFilter event_filter[3] = {{0}};
        int pause_frame = pause_menu_is_open(pause_menu);
        postrace_return.paused=&pause_frame;
        int postrace_frame = pr_is_open(postrace);
        pause_frame |= postrace_frame;
        PostRaceFilter postrace_filter_context = {postrace, postrace_frame};
        event_filter[2] = (HostEventFilter){postrace_filter, &postrace_filter_context};
        if (retired_resident) {
            uint32_t begin = SDL_GetTicks();
            /* ponytail: work quota, not a hard millisecond deadline. Keep GL
             * cleanup on this thread; only the inactive owner is consumed. */
            int done = world_resident_retire_step(&retired_resident, 256);
            uint32_t elapsed = SDL_GetTicks() - begin;
            retire_frames++; retire_total_ms += elapsed;
            if (elapsed > retire_peak_ms) retire_peak_ms = elapsed;
            if (done) printf("resident retired frames=%u total=%u ms peak-step=%u ms\n",
                             retire_frames, retire_total_ms, retire_peak_ms);
        }
        /* M89 race audit: one synthetic RETURN at 1 s, delivered through SDL so
           the production race_state==3 Enter branch runs exactly as written. */
        static long ra_f = 0; static int ra_sent = 0, ra_start = -1;
        static double ra_dist = 0; static float ra_peak = 0, ra_px = 0, ra_py = 0;
        static int ra_walls = 0, ra_rails = 0, ra_clamp = 0, ra_stall = -1, ra_bad = 0;
        static double ra_clampsum = 0; static int ra_cd = -1; static int ra_done = 0;
        pause_frame |= save_notice_active();
        event_filter[0] = (HostEventFilter){notice_filter, NULL};
        static float ra_maxresid = 0, ra_maxpre = 0;
        static int ra_prev_mask = -1;
        static WGroundHit ra_prev_ground; static int ra_have_ground = 0, ra_ground_spikes = 0;
        /* Context can change without input, for example when approaching a shop. */
        unsigned touch_ctx = 0;
        if (world.city.race.active && world.city.race.kind == N2_RACE_DRAG) touch_ctx |= TC_CTX_DRAG;
        if (outrun_offer >= 0 || race_near >= 0) touch_ctx |= TC_CTX_OUTRUN;
        if (shop_near >= 0) touch_ctx |= TC_CTX_SHOP;
        tc_set_frame(&touch, pause_frame || main_menu_is_open(main_menu) || shop_ui_is_open(shop_ui), touch_ctx, touch.aspect);
        if (raudit) {
            if (ra_f == 0)
                printf("RA menu showcase pos(%.3f %.3f %.3f) hdg %+.4f  race_state %d\n",
                       carpos[0], carpos[1], carpos[2], heading, race_state);
            if (ra_f == 60 && !ra_sent) {
                SDL_Event ke; memset(&ke, 0, sizeof ke);
                ke.type = SDL_KEYDOWN; ke.key.state = SDL_PRESSED;
                ke.key.keysym.sym = SDLK_RETURN; ke.key.keysym.scancode = SDL_SCANCODE_RETURN;
                SDL_PushEvent(&ke); ra_sent = 1;
                printf("RA Enter pushed at frame 60\n");
            }
        }
        if(g_dbg.traffic_target<0)g_dbg.traffic_target=0;
        if(g_dbg.traffic_target>N_TRAFFIC_MAX)g_dbg.traffic_target=N_TRAFFIC_MAX;
        /* Quick Race's Traffic Level: none, the usual number, twice that, all there are */
        traffic_world.traffic_target=quick_ev?(const int[4]){0,N_AI,2*N_AI,N_TRAFFIC_MAX}[quick_race.traffic]:g_dbg.traffic_target;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) { running = 0; continue; }
            /* Recompute suppression for every event: a menu can open earlier in this queue. */
            int touch_menu = main_menu_is_open(main_menu) || shop_ui_is_open(shop_ui) || pause_menu_is_open(pause_menu);
            int tw, th; SDL_GetWindowSize(win, &tw, &th);
            tc_set_window_size(&touch, tw, th);
            tc_set_frame(&touch, touch_menu || pause_frame, touch_ctx, th > 0 ? (float)tw / th : 1.0f);
            /* SDL also synthesises mouse events for fingers. Handle each touch once. */
            if (touch.enabled && ((e.type == SDL_MOUSEMOTION && e.motion.which == SDL_TOUCH_MOUSEID) ||
                ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) && e.button.which == SDL_TOUCH_MOUSEID))) continue;
            uint32_t touch_edge = 0;
#ifdef OPENUG2_LOCAL_PLAYER_H
            if (lp_touch_event(&g_cx, &e))
#endif
                touch_edge = tc_event(&touch, &e);
            g_cx.virt_edge = touch_edge;
            /* Feed upstream's pointer handlers, including the pause/options press and release path. */
            if (touch.enabled && touch_menu) tc_pointer_event(&touch, &e, tw, th,
                !pause_menu_is_open(pause_menu) && (main_menu_is_open(main_menu) || shop_ui_is_open(shop_ui)));
            uint32_t pad_edge = cx_joy_edges(&g_cx, &e);   /* every event, so hat state stays current while paused */
            if (host_event_filter(event_filter, 3, &e, win, pad_edge)) continue;
            if (main_menu_is_open(main_menu)) {   /* the front end takes every key, pad press and click */
                if (pause_menu_is_open(pause_menu) && !main_menu_dialog_open(main_menu)) {   /* its option screens */
                    int used = 0;
                    if (e.type == SDL_MOUSEMOTION || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) {
                        int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
                        float vx, vy; int mx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, my = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
                        if (ww > 0 && wh > 0) {
                            pause_menu_to_virtual(pause_menu_transform(ww, wh), mx, my, &vx, &vy);
                            used = main_menu_pointer(main_menu, vx, vy, e.type == SDL_MOUSEBUTTONDOWN);
                        }
                    }
                    if (!used) pause_menu_event(pause_menu, &e, win);
                    continue;
                }
                if (e.type == SDL_TEXTINPUT) main_menu_text(main_menu, e.text.text);
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_BACKSPACE && main_menu_screen(main_menu) == MM_PROFILE_NAME) {
                    main_menu_erase(main_menu); continue;
                }
                int in = -1;
                if (e.type == SDL_KEYDOWN) {
                    SDL_Keycode k = e.key.keysym.sym;
                    if (k == SDLK_LEFT) in = MM_LEFT;
                    else if (k == SDLK_RIGHT) in = MM_RIGHT;
                    else if (k == SDLK_UP) in = MM_UP;
                    else if (k == SDLK_DOWN) in = MM_DOWN;
                    else if (!e.key.repeat && (k == SDLK_ESCAPE || k == SDLK_BACKSPACE)) in = MM_BACK;
                    else if (!e.key.repeat && k == SDLK_DELETE) in = MM_DELETE;
                    else if (!e.key.repeat && (k == SDLK_RETURN || k == SDLK_KP_ENTER))
                        in = main_menu_screen(main_menu) == MM_PROFILE_NAME ? MM_TEXT_ACCEPT : MM_ACCEPT;
                } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                    int bt = e.cbutton.button;
                    in = bt == SDL_CONTROLLER_BUTTON_DPAD_UP ? MM_UP : bt == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? MM_DOWN : bt == SDL_CONTROLLER_BUTTON_X ? MM_DELETE :
                         bt == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? MM_LEFT : bt == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? MM_RIGHT :
                         bt == SDL_CONTROLLER_BUTTON_A || bt == SDL_CONTROLLER_BUTTON_START ? MM_ACCEPT : bt == SDL_CONTROLLER_BUTTON_B ? MM_BACK : -1;
                }
                if (in >= 0) main_menu_key(main_menu, in);
                if (e.type == SDL_MOUSEMOTION || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) {
                    int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
                    if (ww > 0 && wh > 0) {
                        float vx, vy; int mx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, my = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
                        pause_menu_to_virtual(pause_menu_transform(ww, wh), mx, my, &vx, &vy);
                        main_menu_pointer(main_menu, vx, vy, e.type == SDL_MOUSEBUTTONDOWN);
                    }
                }
                if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT) main_menu_key(main_menu, MM_BACK);
                continue;
            }
            if (shop_ui_is_open(shop_ui)) {   /* the shop screens take every key and pad press */
                int in = -1;
                if (e.type == SDL_KEYDOWN) {
                    SDL_Keycode k = e.key.keysym.sym;
                    if (k == SDLK_LEFT) in = SHOP_UI_LEFT;
                    else if (k == SDLK_RIGHT) in = SHOP_UI_RIGHT;
                    else if (k == SDLK_UP) in = SHOP_UI_UP;
                    else if (k == SDLK_DOWN) in = SHOP_UI_DOWN;
                    else if (!e.key.repeat && (k == SDLK_ESCAPE || k == SDLK_BACKSPACE)) in = SHOP_UI_BACK;
                    else if (!e.key.repeat && (k == SDLK_RETURN || k == SDLK_KP_ENTER ||
                             cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_ENTER_RACE))) in = SHOP_UI_ACCEPT;
                } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                    int bt = e.cbutton.button;
                    in = shop_controller_button(bt);
                } else if (pad_edge & (1u<<CB_ACT_ENTER_RACE)) in = SHOP_UI_ACCEPT;
                if (in >= 0) shop_ui_key(shop_ui, in);
                /* the mouse: the PC button bar and the quit confirmation; right click goes back */
                if (e.type == SDL_MOUSEMOTION || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) {
                    int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
                    if (ww > 0 && wh > 0) {
                        float vx, vy; int mx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, my = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
                        pause_menu_to_virtual(pause_menu_transform(ww, wh), mx, my, &vx, &vy);
                        shop_ui_pointer(shop_ui, vx, vy, e.type == SDL_MOUSEBUTTONDOWN);
                    }
                    continue;
                }
                if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT) { shop_ui_key(shop_ui, SHOP_UI_BACK); continue; }
                if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP || e.type == SDL_CONTROLLERBUTTONDOWN || pad_edge) continue;
            }
            if (shop_near >= 0 && outrun_offer < 0 && fabsf(g_dbg.kmh) < 3.0f &&
                ((e.type == SDL_KEYDOWN && !e.key.repeat &&
                  cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_ENTER_RACE)) ||
                 (pad_edge & (1u<<CB_ACT_ENTER_RACE)))) {
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                spec_tint_load(dataroot); shop_prices_load(dataroot);
                g_shop_career = career_on ? &career : NULL;
                if (career_on && g_career_data_ok) {   /* entering a shop finds it (SHOP-03) */
                    if (career_find_shop(&career, &shop_sites[shop_near])) { if (career_writable) cam_mkdir_parents(career_file); save_notice_report(career_writable && career_save(&career, career_file), 1); }
                }
                shop_build(&shop_menu, shop_near, shop_sites[shop_near].kind, &career, career_on);
                if (shop_menu.kind == SHOP_CARLOT || shop_menu.kind == SHOP_GARAGE || shop_menu.kind == SHOP_PERFORMANCE) shop_car_stats(&shop_menu, dataroot);
                shop_ui_open(shop_ui, &shop_menu);
                printf("SHOP: entered %s\n", shop_kinds[shop_menu.kind].label);
                continue;
            }
            if (g_star_near >= 0 && g_run < 0 && fabsf(g_dbg.kmh) < 3.0f && !shop_ui_is_open(shop_ui) &&
                ((e.type == SDL_KEYDOWN && !e.key.repeat && cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_ENTER_RACE)) ||
                 (pad_edge & (1u<<CB_ACT_ENTER_RACE)))) {   /* at a star: the call */
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                g_star_call = g_star_near;
                challenge_call(shop_ui, &g_chal.c[g_star[g_star_call]]);
                continue;
            }
            if (career_on && g_roam_mail && !shop_ui_is_open(shop_ui) && !pause_menu_is_open(pause_menu) &&
                ((e.type == SDL_KEYDOWN && !e.key.repeat && cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_READ_SMS)) ||
                 (pad_edge & (1u<<CB_ACT_READ_SMS)))) {   /* the newest unread message, or the mailbox */
                career_mail_open(&shop_ui, dataroot, &career);
                continue;
            }
            if (race_near >= 0 && race_near < g_offer_n && outrun_offer < 0 && fabsf(g_dbg.kmh) < 3.0f && !shop_ui_is_open(shop_ui) &&
                ((e.type == SDL_KEYDOWN && !e.key.repeat &&
                  cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_ENTER_RACE)) ||
                 (pad_edge & (1u<<CB_ACT_ENTER_RACE)))) {   /* a career race: the retail engage dialog */
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                career_race_call(shop_ui, &g_career_data.ev[g_offer_ev[race_near]], world_event_caption(&world.city, g_offer_world[race_near], g_career_data.ev[g_offer_ev[race_near]].name));
                g_career_race_ev = g_offer_ev[race_near];
                printf("Career: offered %s\n", g_career_data.ev[g_career_race_ev].name);
                continue;
            }
            int local_lost=lp_lost(&g_cx,&e);
            int local_event=lp_event(&g_cx,&e,pad_edge,pause_frame);
            int pause_allowed = 1;
#ifdef OPENUG2_MENU
            pause_allowed = !frontend_open;
#endif
            int pause_key = e.type == SDL_KEYDOWN && cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_PAUSE);
            int pause_start = (touch_edge & (1u << CB_ACT_PAUSE)) || (e.type == SDL_CONTROLLERBUTTONDOWN &&
                               e.cbutton.button == SDL_CONTROLLER_BUTTON_START) ||
                              (e.type == SDL_JOYBUTTONDOWN &&
                               cx_joy_button_is(&g_cx, e.jbutton.which, e.jbutton.button, CB_ACT_PAUSE));
            if (local_lost) pause_start = 1;
            if (pause_allowed && (pause_key || pause_start) && !pause_menu_is_open(pause_menu)) {
                if (pause_key && e.key.repeat) continue;
                /* Consume the whole opening frame so no queued input reaches driving. */
                pause_frame = 1;
                if (!pause_menu) pause_menu = pause_menu_build(dataroot, &opt_gfx, &opt_caps, &opt_store, &opt_store_open);
                if (pause_menu) {
                    FeMapIcon icons[FWM_MAX_ICONS];
                    ShopProgress progress=shop_progress_of(&career);
                    int map_ok=career_on && g_career_data_ok && !ai_race && !world.city.race.active &&
                        race_state==1 && world2 && !g_career_away && pending_track<0 && pending_car<0;
                    if(map_ok)career_offers_update(dataroot,&career,&world,trackname);
                    int count=map_ok?fwm_city_snapshot(dataroot,career_region,8,icons,FWM_MAX_ICONS,shop_sites,shop_nsites,&progress,
                        &g_career_data,g_offer_ev,g_offer_pos,g_offer_n):0;
                    pause_menu_set_worldmap(pause_menu,map_ok,icons,count,carpos[0],carpos[1],heading,world.city.nav && world.city.nnav>1);
                }
                if (pause_menu) {
                    pause_menu_set_mouse_look(pause_menu,&gc.settings.mouse_look); pause_menu_set_camera(pause_menu, &gc.settings.opt[0]); window_sizes(win); pause_menu_set_resolution(pause_menu, &g_size.row);
                    pause_menu_say_where(pause_menu, world.city.race.active && ai_race, race_state == 2, quick_ev != 0);
                    pause_menu_open(pause_menu);
                    pause_cursor = SDL_ShowCursor(SDL_QUERY);
                    SDL_ShowCursor(SDL_ENABLE);
                    SDL_SetRelativeMouseMode(SDL_FALSE); mlook = 0;
                    audio_pause(adev, 1);
                    printf("pause: opened at (%.3f %.3f %.3f), speed %.3f\n",
                           carpos[0], carpos[1], carpos[2], speed);
                } else fprintf(stderr, "pause: unable to create menu\n");
                continue;
            }
            if (pause_menu_is_open(pause_menu)) {
#ifdef DEBUG_UI
                /* Finish held inspector input without forwarding pause-menu presses. */
                if (g_devui && (e.type == SDL_KEYUP || e.type == SDL_MOUSEBUTTONUP)) dbgui_event(&e);
#endif
                pause_menu_event(pause_menu, &e, win);
                continue;
            }
            if (pause_frame || local_event) continue;
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_1 &&
                !e.key.repeat && !cx_key_bound(&g_cx, (int)e.key.keysym.scancode)) {   /* a binding wins over the overlay key */
                g_devui = !g_devui;
                printf("developer overlay: %s (toggle: 1)\n", g_devui ? "on" : "off");
                continue;
            }
            /* Pad presses of once-per-press actions (the keyboard ones are handled by the key-down paths below). */
            if (pad_edge) {
                shift_tap|=(pad_edge&(1u<<CB_ACT_SHIFT_UP)?1:0)|(pad_edge&(1u<<CB_ACT_SHIFT_DOWN)?2:0);
                if (race_state==1 && !g_dbg.freecam && world.city.race.active && world.city.race.kind==N2_RACE_DRAG) {
                    if (pad_edge & ((1u<<CB_ACT_SHIFT_UP)|(1u<<CB_ACT_SHIFT_DOWN))) { drag_shift=(pad_edge&(1u<<CB_ACT_SHIFT_UP))?1:-1; continue; }
                    if (pad_edge & ((1u<<CB_ACT_STEER_LEFT)|(1u<<CB_ACT_STEER_RIGHT))) { drag_change=(pad_edge&(1u<<CB_ACT_STEER_LEFT))?1:-1; continue; }
                }
                if ((pad_edge & (1u<<CB_ACT_ENTER_RACE)) && outrun_offer>=0) { outrun_challenge=1; continue; }
                if ((pad_edge & (1u<<CB_ACT_CAMERA)) && race_state != 3) {
                    int drift_ev=world.city.race.active && world.city.race.kind==N2_RACE_DRIFT;
                    int ev_id=world.city.race.active && world.city.race.ev>=0
                        ? world.city.ev[world.city.race.ev].id : 0;
                    gamecam_cycle(&gc,1,cam_drift_allowed(drift_ev,ev_id));
                    continue;
                }
            }
            int text_input=0;
#ifdef DEBUG_UI
            text_input=g_devui && dbgui_want_text();
#endif
            if(e.type==SDL_KEYDOWN && !e.key.repeat && !text_input) {
                SDL_Keycode key=e.key.keysym.sym;
                int evsc=(int)e.key.keysym.scancode;
                shift_tap|=(cx_key_is(&g_cx,evsc,CB_ACT_SHIFT_UP)?1:0)|(cx_key_is(&g_cx,evsc,CB_ACT_SHIFT_DOWN)?2:0);
                if((key==SDLK_PERIOD || key==SDLK_KP_PERIOD) && !cx_key_bound(&g_cx,evsc)){g_dbg.race_log_mark=1;continue;}
                if(race_state==1 && !g_dbg.freecam && world.city.race.active &&
                   world.city.race.kind==N2_RACE_DRAG) {
                    /* Shift Up/Down change gear, the steering actions change lane (Controls bindings) */
                    int sup=cx_key_is(&g_cx,evsc,CB_ACT_SHIFT_UP), sdn=cx_key_is(&g_cx,evsc,CB_ACT_SHIFT_DOWN);
                    int chl=cx_key_is(&g_cx,evsc,CB_ACT_STEER_LEFT), chr=cx_key_is(&g_cx,evsc,CB_ACT_STEER_RIGHT);
                    if(sup || sdn){drag_shift=sup?1:-1;continue;}
                    if(chl || chr){drag_change=chl?1:-1;continue;}
                }
            }
#ifdef DEBUG_UI
            if (g_devui) {
                dbgui_event(&e);
                if ((e.type==SDL_KEYDOWN||e.type==SDL_KEYUP) && dbgui_want_keyboard()) continue;
            }
#endif
            if (e.type == SDL_QUIT) running = 0;
#ifdef OPENUG2_MENU
            else if (frontend_open && e.type == SDL_CONTROLLERBUTTONDOWN) {
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP)
                    fe_input(&frontend, FE_INPUT_UP);
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
                    fe_input(&frontend, FE_INPUT_DOWN);
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A ||
                         e.cbutton.button == SDL_CONTROLLER_BUTTON_START)
                    fe_input(&frontend, FE_INPUT_CONFIRM);
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B ||
                         e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK)
                    fe_input(&frontend, FE_INPUT_BACK);
            }
#endif
            /* HUD minimap: left-click inside the panel sets a destination.
               This is the production path for navigation -- it must not
               require the ImGui panel, which plain builds do not have. */
            else if (hud && e.type == SDL_MOUSEBUTTONDOWN &&
                     e.button.button == SDL_BUTTON_LEFT && !touch.enabled) {
                int32_t mw = 1, mh = 1; rhi_drawable_size(&mw, &mh);
                int ww = 1, wh = 1; SDL_GetWindowSize(win, &ww, &wh);
                /* event coords are in window points; the drawable may be
                   larger on a HiDPI display, and NDC is what the HUD uses. */
                float nx = (float)e.button.x / (ww > 0 ? (float)ww : 1.0f) * 2.0f - 1.0f;
                float ny = 1.0f - (float)e.button.y / (wh > 0 ? (float)wh : 1.0f) * 2.0f;
                float px = 0, py = 0;
                if (hud_pick(hud, nx, ny, &px, &py)) {
                    g_dbg.gps_want_x = px; g_dbg.gps_want_y = py;
                    g_dbg.gps_request = 1;
                    printf("HUD: destination picked at (%.1f, %.1f)\n", px, py);
                }
                (void)mw; (void)mh;
            }
            else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                SDL_SetRelativeMouseMode(SDL_FALSE);mlook=0;g_dbg.freecam=0;
            }
            else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT) {
#ifdef DEBUG_UI
                if(g_devui && dbgui_want_mouse())continue;
#endif
                if(!gc.settings.mouse_look || !displayed_camera_ready || g_dbg.freecam || race_state==3)continue;
                cam_mouse_look_begin(&mouse_look,&displayed_camera,&displayed_camera_frame);
                mouse_look_back=gc.look_back;
                SDL_SetRelativeMouseMode(SDL_TRUE);mlook=1;
            }
            else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_RIGHT) {
                if(mlook){SDL_SetRelativeMouseMode(SDL_FALSE);mlook=0;}
            }
            else if (e.type == SDL_MOUSEMOTION && g_dbg.freecam) {
                free_yaw -= e.motion.xrel*.005f;
                free_pitch=fmaxf(-1.5f,fminf(1.5f,free_pitch-e.motion.yrel*.005f));
            }
            else if (e.type == SDL_MOUSEMOTION && mlook) {
                cam_mouse_look_move(&mouse_look,e.motion.xrel*.005f,e.motion.yrel*.005f);
            }
            else if (e.type == SDL_KEYDOWN) {
                SDL_Keycode k = e.key.keysym.sym;
                int kbound = cx_key_bound(&g_cx, (int)e.key.keysym.scancode);   /* developer keys stand back for bindings */
#ifdef OPENUG2_MENU
                if (frontend_open && !e.key.repeat &&
                    (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_RETURN ||
                     k == SDLK_SPACE || k == SDLK_ESCAPE)) {
                    fe_input(&frontend, k == SDLK_UP ? FE_INPUT_UP :
                              k == SDLK_DOWN ? FE_INPUT_DOWN :
                              k == SDLK_ESCAPE ? FE_INPUT_BACK : FE_INPUT_CONFIRM);
                }
                else
#endif
                if (k == SDLK_g && hud && !e.key.repeat && !kbound) {
                    gps_guide_cancel(gps_guide, &g_dbg);   /* cancel guidance */
                    printf("HUD: destination cleared\n");
                }
                else if (cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_ENTER_RACE) && !e.key.repeat &&
                         outrun_offer >= 0) {
                    outrun_challenge = 1;   /* Enter Race beside a rival: outrun challenge */
                }
                else if (cx_key_is(&g_cx, (int)e.key.keysym.scancode, CB_ACT_CAMERA) && !e.key.repeat && race_state != 3) {
                    /* Change Camera (binding): next view, with Shift previous (SPEC 2.3). */
                    int drift_ev=world.city.race.active && world.city.race.kind==N2_RACE_DRIFT;
                    int ev_id=world.city.race.active && world.city.race.ev>=0
                        ? world.city.ev[world.city.race.ev].id : 0;
                    gamecam_cycle(&gc,(e.key.keysym.mod & KMOD_SHIFT)?-1:1,cam_drift_allowed(drift_ev,ev_id));
                }
                else if (k == SDLK_f && race_state != 3 && !kbound) {
                    if(!e.key.repeat){g_dbg.freecam ^= 1;mlook=0;}
                }
                else if (k == SDLK_F3) {   /* cycle world render debug view */
                    if (dbgshader.id) {
                        g_debug_mode = (g_debug_mode + 1) & 3;
                        static const char *dm[4] = { "default", "prelight",
                                                     "normals", "wireframe" };
                        printf("render mode %d: %s\n", g_debug_mode, dm[g_debug_mode]);
                    }
                }
                else if (k == SDLK_F6 && !e.key.repeat && wldata) {
                    int styles[100], ns = n2_car_variant_numbers(wldata, wllen, 2, styles, 100);
                    int next = 0;
                    while (next < ns && styles[next] <= wheel_style) next++;
                    if (next == ns) next = 0;
                    g_dbg.wheel_load_failed = 1;
                    /* Skip broken styles without stranding F6 on one. */
                    for (int attempt = 0; attempt < ns; attempt++) {
                        int requested = styles[(next + attempt) % ns];
                        if (!load_rim_style(wldata, wllen, wkeys, nwkeys, requested,
                                       &wheellib, &wheelgm, &nwheelgm,
                                       wtdata, wtlen, &rimtex, &rimmode, carWheelR)) continue;
                        wheel_style = requested;presentation_snap=1;
                        g_dbg.wheel_style = wheel_style;
                        g_dbg.wheel_load_failed = 0;
                        printf("rims -> %s style %d (%d mesh(es))\n",
                               wheel_brands[wheel_brand], wheel_style, nwheelgm);
                        break;
                    }
                }
                else if (k == SDLK_k && !e.key.repeat && nkit_ids>0 && !kbound && !g_shop_txn) {
                    g_dbg.body_kit_request=kit_ids[(kit_cursor+1)%nkit_ids];
                }
                else if (race_state == 3) {   /* pre-race menu navigation */
                    /* Queue car/track changes for the frame-thread transition
                       below; the SDL window and GL context stay alive. */
                    if (k==SDLK_f) {
                        /* Free-roam is a gameplay mode, not a debug camera: keep
                           the supported showcase road pose, open the whole loaded
                           bundle's nav graph, and enable ordinary WASD physics. */
                        world_set_mode(&world, MODE_FREEROAM, -1);
                        world.city.race.active = 0;
                        vel[0]=vel[1]=0; speed=0; p_lap=p_prev=0;
                        stage1_drive_reset(&g_stage1,vel,heading);
                        ai_race=0;
                        if(ncirc)load_roaming_circuit(dataroot,circlist[selcirc],
                            &scene,&aipath,ais,carpos,&start_idx);
                        nai=ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
                        race_state = 1; racetimer = 0;
                        printf("freeroam: whole %s bundle driveable from (%.3f %.3f %.3f)\n",
                               trackname, carpos[0], carpos[1], carpos[2]);
                    } else if ((k==SDLK_LEFT || k==SDLK_RIGHT) && ncars > 1) {
                        selcar = (selcar + (k==SDLK_RIGHT?1:ncars-1)) % ncars;
                        pending_car = selcar;
                    } else if ((k==SDLK_UP || k==SDLK_DOWN) && ntrack > 1) {
                        seltrack = (seltrack + (k==SDLK_DOWN?1:ntrack-1)) % ntrack;
                        pending_track = seltrack;
                    } else if ((k==SDLK_LEFTBRACKET || k==SDLK_RIGHTBRACKET) &&
                               !ncirc && nsprint > 1) {
                        selsprint = (selsprint + (k==SDLK_RIGHTBRACKET?1:nsprint-1)) % nsprint;
                        printf("sprint selected: event %d (%d outline points)\n",
                               world.city.ev[sprintev[selsprint]].id,
                               world.city.ev[sprintev[selsprint]].npoly);
                    } else if ((k==SDLK_LEFTBRACKET || k==SDLK_RIGHTBRACKET) && ncirc > 1) {
                        selcirc = (selcirc + (k==SDLK_RIGHTBRACKET?1:ncirc-1)) % ncirc;
                        nai = load_circuit(dataroot, circlist[selcirc], &scene,
                                           &aipath, ais, spawn, &heading0, &start_idx, densx, densy);
                        carpos[0]=spawn[0]; carpos[1]=spawn[1]; carpos[2]=spawn[2];
        g_ride_ready = 0;   /* M130: re-arm the ride at every placement */
                        heading=heading0; vel[0]=vel[1]=0; speed=0; p_lap=p_prev=0;
                        stage1_drive_reset(&g_stage1,vel,heading);
                    } else if (k==SDLK_RETURN || k==SDLK_SPACE) {
                        /* Snap the player from the showcase spot to the circuit
                           start line so the race itself is fair. start_idx is
                           only the waypoint nearest the showcase spot, and it is
                           not necessarily standable: on L4RA/Paths4175 it has no
                           covering ground at all and sits inside a building
                           footprint (M91). Take the first waypoint AHEAD of it
                           whose own road layer passes the footprint, wall and
                           headroom tests, and start the lap there. */
                        if (world.city.race.active || (!aipath.n && nsprint > 0)) {
                            /* No closed circuit here: arm the selected shipped
                               event through the same world_race_start() the
                               --event path uses, then place the player with the
                               same grid rule. Gates, corridor, barriers, HUD and
                               world_race_update all come from that call. */
                            int ev = world.city.race.active?world.city.race.ev:sprintev[selsprint];
                            int ng = world_race_start(&world, troot, ev, want_laps);
                            if (ng > 0 && race_place_on_grid(&world, &scene, carpos, &heading)) {
                                printf("sprint armed: event %d, %d gates\n",
                                       world.city.ev[ev].id, ng);
                            } else
                                printf("sprint event %d could not be armed (%d gates) - "
                                       "starting from the showcase pose\n",
                                       world.city.ev[ev].id, ng);
                            vel[0]=vel[1]=0; speed=0;
                            stage1_drive_reset(&g_stage1,vel,heading);
                        }
                        else if (aipath.n > 0) {
                            float hl = (carbb[3]-carbb[0])*0.5f, hw = (carbb[4]-carbb[1])*0.5f;
                            if (hl < 0.5f) hl = 2.20f;
                            if (hw < 0.5f) hw = 0.90f;
                            float sz = 0, sh = 0;
                            int seed = start_idx + 1;
                            if (posefrac >= 0.0f)
                                seed = start_idx + 1 + (int)(posefrac * aipath.n);
                            int si = sl_first_safe(&scene, (const float (*)[4])world.neighborhood.mbb,
                                                   aipath.xy, aipath.n, seed,
                                                   obst, nobst, hl, hw, &sz, &sh);
                            if (si >= 0) {
                                start_idx = si;              /* lap logic uses the real start */
                                carpos[0]=aipath.xy[si*2]; carpos[1]=aipath.xy[si*2+1];
                                carpos[2]=sz; heading=sh;
                            g_ride_ready = 0;   /* M130: re-arm the ride at every placement */
                                printf("start line: waypoint %d (%.3f, %.3f, %.3f) "
                                       "heading %+.4f [first safe forward candidate]\n",
                                       si, carpos[0], carpos[1], carpos[2], heading);
                            } else {
                                printf("start line: no waypoint on this route passes the "
                                       "footprint/wall/headroom tests - using start_idx %d "
                                       "unchanged\n", start_idx);
                                carpos[0]=aipath.xy[start_idx*2]; carpos[1]=aipath.xy[start_idx*2+1];
                                carpos[2]=world_ground_z(&scene, carpos[0], carpos[1], carpos[2]);
                                g_ride_ready = 0;
                                int nx=(start_idx+1)%aipath.n;
                                heading=atan2f(aipath.xy[nx*2+1]-carpos[1], aipath.xy[nx*2]-carpos[0]);
                            }
                            vel[0]=vel[1]=0; speed=0;
                            stage1_drive_reset(&g_stage1,vel,heading);
                        }
                        race_prepare_pending=world.city.race.active;
                        nai=race_prepare_pending?0:(ncirc?load_roaming_circuit(dataroot,circlist[selcirc],
                            &scene,&aipath,ais,carpos,&start_idx):0);
                        ai_race=1;race_state = 0; racetimer = 0;   /* -> 3-2-1 countdown */
                    }
                }
            }
        }

        FeAction pause_action = pause_menu_update(pause_menu, (float)fmin(frame_seconds, .1));
        if (pause_menu_is_open(pause_menu) && gc.settings.opt[0] != saved_camera) { gamecam_apply_option(&gc); gamecam_save(&gc); }   /* Options, Player, Camera */
        saved_camera = gc.settings.opt[0];
        if (g_cx.profile) {
            const StAudio *au = &g_cx.profile->audio;
            audio_profile_volumes(au->master, au->engine, au->tire, au->sfx);
        }
        int settings_result = pause_menu_take_save_result(pause_menu);
        if (settings_result) save_notice_report(settings_result > 0, 0);
        if(gc.settings.mouse_look!=saved_mouse_look){
            gamecam_save(&gc);saved_mouse_look=gc.settings.mouse_look;
        }
        FeMapDestination map_destination;
        if(pause_menu_take_destination(pause_menu,&map_destination) && pending_track<0 && pending_car<0) {
            g_dbg.gps_want_x=map_destination.x;g_dbg.gps_want_y=map_destination.y;g_dbg.gps_request=1;
        }
        if (pause_menu) {
            /* Apply / re-init hook (SPEC_GUI 5.4). Changes in opt_gfx are requested immediately and
             * serviced here, at the start of the frame after the change. Lighting, car reflection and
             * shadow, road reflection, the minimap, the window size, vsync and anti-aliasing follow the settings;
             * the remaining values are not wired yet. */
            OptionsMenu *om = pause_menu_options(pause_menu);
            if (pause_action == FE_ACTION_QUIT && !main_menu_is_open(main_menu) && menu_opt && !menu_failed) lp_stop(&g_cx);
            if (g_size.sel != g_size.at) {   /* Resolution: the window itself */
                g_size.at = g_size.sel;
                SDL_RestoreWindow(win);
                SDL_SetWindowSize(win, g_size.w[g_size.at], g_size.h[g_size.at]);
                SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
                if (opt_store_open) {
                    st_reg_set_dword(&opt_store, SIZE_W, (uint32_t)g_size.w[g_size.at]); st_reg_set_dword(&opt_store, SIZE_H, (uint32_t)g_size.h[g_size.at]);
                }
                printf("options: window %dx%d\n", g_size.w[g_size.at], g_size.h[g_size.at]);
            }
            if (vsync_at < 0) { vsync_at = opt_gfx.v[ST_GFX_VSYNC]; level_at = opt_gfx.v[ST_GFX_PERF_LEVEL]; }
            if (opt_gfx.v[ST_GFX_VSYNC] != vsync_at) {
                /* every Level Of Detail preset switches vsync off (SPEC 4.2); here only its own row does */
                if (opt_gfx.v[ST_GFX_PERF_LEVEL] != level_at) opt_gfx.v[ST_GFX_VSYNC] = vsync_at;
                else {
                    rhi_set_vsync(opt_gfx.v[ST_GFX_VSYNC]);
                    if (opt_store_open) st_reg_set_dword(&opt_store, VSYNC_CHOSEN, opt_gfx.v[ST_GFX_VSYNC] != 0);
                }
                vsync_at = opt_gfx.v[ST_GFX_VSYNC];
            }
            level_at = opt_gfx.v[ST_GFX_PERF_LEVEL];
            if (om_take_reinit_request(om)) {
                om_take_apply_request(om);
                if (msaa_opt < 0) rhi_set_samples(fsaa_samples(opt_gfx.v[ST_GFX_FSAA]));
                lighting = lighting_policy(&opt_gfx);
                apply_detail_policy(detail_policy(&opt_gfx), vehicle_quality_explicit, road_reflections_explicit);
            } else if (om_take_apply_request(om)) {
                lighting = lighting_policy(&opt_gfx);
                apply_detail_policy(detail_policy(&opt_gfx), vehicle_quality_explicit, road_reflections_explicit);
                fprintf(stderr, "options: lighting, car reflection/shadow and road reflection updated\n");
            }
        }
        if (pause_action != FE_ACTION_NONE && main_menu_is_open(main_menu)) {   /* the front end's option screens closed */
            main_menu_options_done(main_menu);
            sim_reset = 1;
        }
        else if (pause_action == FE_ACTION_QUIT && (!menu_opt || menu_failed)) running = 0;
        else if (pause_action != FE_ACTION_NONE) {
            if (pause_action == FE_ACTION_QUIT && free_run.state == FR_DRIVING) {
                free_run_return(&free_run); free_run_failed = 0;
                speed = vel[0] = vel[1] = 0; sim_reset = 1;
            }
            else if (pause_action == FE_ACTION_RESTART && world.city.race.active) {   /* the same race from its grid; a tournament keeps its points */
                int again = world.city.race.ev;
                if (world_race_start_way(&world, troot, again, world.city.race.maxlaps, world.city.ev[again].backward) > 0) {
                    race_place_on_grid(&world, &scene, carpos, &heading);
                    race_prepare_pending = 1; ai_race = 1; nai = 0; g_dbg.gps_n = 0;
                    race_state = 0; racetimer = 0; speed = vel[0] = vel[1] = 0; g_ride_ready = 0;
                    stage1_drive_reset(&g_stage1, vel, heading);
                    tour_race_again(&g_tour);
                    printf("pause: Restart, event %d\n", world.city.ev[again].id);
                }
            }
            else if (pause_action == FE_ACTION_QUIT || pause_action == FE_ACTION_EXPLORE) {   /* a race in progress ends unrecorded */
                if (world.city.race.active) { world_race_stop(&world); world_set_mode(&world, MODE_FREEROAM, -1); }
                if (ai_race || world.city.race.active || race_state != 1) {
                    ai_race = 0; race_prepare_pending = 0; race_state = 1; racetimer = 0; nai = 0;
                }
                g_career_race_ev = -1; career_race_live = 0; g_tour.races = 0;
                if (quick_ev && pause_action == FE_ACTION_QUIT) quick_end = 2;
                if (g_career_away) {   /* back to the city the race was offered in */
                    for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], g_career_home)) pending_track = k;
                    g_career_return_pending = 1; g_career_away = 0;
                } else if (g_career_beside) {
                    memcpy(carpos, g_career_return_pos, sizeof carpos); heading = g_career_return_heading; g_ride_ready = 0;
                    vel[0] = vel[1] = 0; speed = 0; stage1_drive_reset(&g_stage1, vel, heading);
                }
                g_career_beside = 0;
                if (pause_action == FE_ACTION_EXPLORE) printf("pause: Return to Explore Mode\n");
                else {
                    if (!quick_ev) menu_reopen = MM_MAIN;
                    printf("pause: Quit to Main Menu\n");
                }
            }
            /* The adapter returns RESUME when the screen's exit script has finished (SPEC_GUI_ART 2.4:
             * 320 ms after Return to Explore Mode / Back / Start). The paused frames never simulated, and
             * the next frame simulates and accepts driving input again. The world map and Replay are not
             * offered by this host's pause context; if one arrives anyway the game resumes. */
            else if (pause_action != FE_ACTION_RESUME)
                fprintf(stderr, "pause: action %d is not supported by this host; resuming\n", (int)pause_action);
            audio_pause(adev, 0);
            SDL_ShowCursor(pause_cursor);
            SDL_SetRelativeMouseMode(g_dbg.freecam && race_state != 3 ? SDL_TRUE : SDL_FALSE);
            sim_reset = 1;
            printf("pause: resumed at (%.3f %.3f %.3f), speed %.3f\n",
                   carpos[0], carpos[1], carpos[2], speed);
        }
        if (pause_frame) frame_scale = 0;
        if (sky_ready) sky_morph_step(&sky_morph, frame_scale / PHYS_TICKRATE);

#ifdef OPENUG2_MENU
        if (frontend_open) {
            const Uint8 *fks = SDL_GetKeyboardState(NULL);
            int held = fks[SDL_SCANCODE_DOWN] ? 1 : fks[SDL_SCANCODE_UP] ? -1 : 0;
            fe_held(&frontend, held, frame_scale/PHYS_TICKRATE);
            fe_update(&frontend, frame_scale/PHYS_TICKRATE);
            FeAction action = fe_poll_action(&frontend);
            if (action == FE_ACTION_QUIT) running = 0;
            else if (action == FE_ACTION_RACE_SELECT) frontend_open = 0;
            else if (action == FE_ACTION_FREE_ROAM) {
                world_set_mode(&world, MODE_FREEROAM, -1);
                world.city.race.active = 0;
                vel[0]=vel[1]=0; speed=0; p_lap=p_prev=0;
                stage1_drive_reset(&g_stage1,vel,heading);
                ai_race=0;
                if(ncirc)load_roaming_circuit(dataroot,circlist[selcirc],
                    &scene,&aipath,ais,carpos,&start_idx);
                nai=ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
                race_state = 1; racetimer = 0; frontend_open = 0;
                printf("freeroam: whole %s bundle driveable from (%.3f %.3f %.3f)\n",
                       trackname, carpos[0], carpos[1], carpos[2]);
            }
        }
#endif

        /* Track changes are transactional: build the new resident and its
           navigation/event catalog first, then atomically swap the active
           pointers. A failed load leaves the current drive untouched. */
        /* Keep the requesting car loaded until its body work has settled. */
        if (pending_car >= 0 && !g_shop_txn) {
            sim_reset=1;
            int requested = pending_car;
            pending_car = -1;
            int reload = car_reload_force; car_reload_force = 0;
            pause_menu_clear_worldmap(pause_menu);
            if (requested >= 0 && requested < ncars && (requested != selcar || reload)) {
                const char *next_car = carlist[requested];
                if (fabsf(PHYS_KMH(speed)) > 1.0f) {
                    printf("car switch deferred: stop the car before selecting %s\n", next_car);
                } else {
                    CarSwitchCandidate candidate;
                    DrvCar next_stage1;ResCar next_resistance;BrkCar next_brakes;LatCar next_lateral;CtCar next_contacts;BodyCar next_body;
                    if (!prepare_car_switch(&candidate, dataroot, next_car) ||
                        (g_stage1_requested && (!stage1_car_read(candidate.globaldata,candidate.globallen,next_car,&next_stage1) ||
                         !stage2_car_read(candidate.globaldata,candidate.globallen,next_car,&next_resistance) ||
                         !stage3_car_read(candidate.globaldata,candidate.globallen,next_car,&next_brakes) ||
                         !stage4_car_read(candidate.globaldata,candidate.globallen,next_car,&next_lateral) ||
                         !stage5_car_read(candidate.globaldata,candidate.globallen,next_car,&next_contacts) ||
                         !stage5_body_car_read(candidate.globaldata,candidate.globallen,next_car,&next_body)))) {
                        car_switch_release(&candidate);
                        fprintf(stderr, "car switch failed for %s; keeping %s\n",
                                next_car, carname);
                    } else {
                        if(g_p2.active) { lp_stop(&g_cx);quick_end=1; }
                        if (cgm != opponent_cgm) {
                            free_scene_gpu(cgm, ncar); n2_free_scene(&car);
                        }
                        car = candidate.scene; cgm = candidate.gpu; ncar = candidate.nmesh;
                        stock_wheel = candidate.stock_wheel;
                        candidate.gpu = NULL; memset(&candidate.scene, 0, sizeof candidate.scene);
                        free(cdata); free(ctdata);
                        cdata = candidate.data; clen = candidate.len;
                        ctdata = candidate.texdata; ctlen = candidate.texlen;
                        candidate.data = candidate.texdata = NULL;
                        memcpy(ckeys, candidate.keys, sizeof ckeys); nck = candidate.nkeys;
                        carbb[0] = candidate.bb[0]; carbb[1] = candidate.bb[1];
                        carbb[2] = candidate.bb[2]; carbb[3] = candidate.bb[3];
                        carbb[4] = candidate.bb[4]; carbb[5] = candidate.bb[5];
                        memcpy(bloomc, candidate.bloom, sizeof bloomc);
                        car_floor = car_body_floor(&car, carbb[2]);
                        carprof = candidate.profile; carcfg = candidate.config;
                        g_dbg.wheel = candidate.wheel; carWheelR = carprof.wheel_r;
                        float bl = carbb[3]-carbb[0], bw = carbb[4]-carbb[1];
                        float bh = carbb[5]-carbb[2];
                        float wb=g_dbg.wheel.front_axle-g_dbg.wheel.rear_axle;
                        g_vehicle_source_valid=candidate.has_physics;
                        if(candidate.has_physics)g_vehicle_source=candidate.physics;
                        g_dbg.perf_power_level=g_dbg.perf_transmission_level=0;
                        publish_performance_source(candidate.has_physics?&g_vehicle_source:NULL,candidate.globaldata,candidate.globallen,next_car);
                        g_vehicle = candidate.has_physics
                            ? phys_vehicle_from_source(&candidate.physics,0,0,bh,wb,
                                  g_dbg.wheel.front_track,carprof.wheel_w)
                            : phys_vehicle_from_geometry(bl,bw,bh,wb,
                                  g_dbg.wheel.front_track,carprof.wheel_w);
                        car_texture_map_clear(maptex,nmap,opponent_map_separate
                            ? NULL : opponent_maptex,opponent_map_separate ? 0 : opponent_nmap);
                        opponent_map_separate=1;
                        nmap=0;
                        for (int i = 0; i < candidate.ntextures; i++) {
                            mapkey[nmap]=candidate.tex_keys[i];
                            maptex[nmap]=candidate.textures[i];
                            mapalpha[nmap]=candidate.alpha[i];
                            mapmode[nmap++]=candidate.mode[i];
                            candidate.textures[i]=(RhiTexture){0};
                        }
                        /* The procedural tyre follows the newly measured radius. */
                        if (have_wheel) {
                            rhi_buffer_destroy(wheelmesh.vbo);
                            rhi_buffer_destroy(wheelmesh.nbo);
                            rhi_buffer_destroy(wheelmesh.ibo);
                            wheelmesh = make_wheel(carprof.wheel_r,
                                                   fmaxf(0.04f, 0.5f*carprof.wheel_w));
                        }
                        /* Refit the currently selected rim against the new car. */
                        load_rim_style(wldata, wllen, wkeys, nwkeys, wheel_style,
                                       &wheellib, &wheelgm, &nwheelgm,
                                       wtdata, wtlen, &rimtex, &rimmode, carWheelR);
                        nkit_ids = n2_car_variant_numbers(cdata, clen, 1, kit_ids, 100);
                        if (nkit_ids == 0 || kit_ids[0] != 0) {
                            if (nkit_ids < 100) nkit_ids++;
                            for (int q = nkit_ids - 1; q > 0; q--) kit_ids[q] = kit_ids[q-1];
                            kit_ids[0] = 0;
                        }
                        n2_mod_catalog(dataroot, cdata, clen, &car, modification);
                        /* Vinyl UVs belong to the previous car; a successful
                           swap starts the new car without that decal. */
                        g_fit_pending = 0;
                        clear_car_vinyl();
                        carname = next_car; selcar = requested; kit_cursor = 0;
                        if(g_stage1_requested) {
                            stage1_drive_init(&g_stage1,&next_stage1,&next_resistance,0);
                            stage3_drive_brakes(&g_stage1,&next_brakes,0,0);
                            stage4_drive_lateral(&g_stage1,&next_lateral,1/lat_inertia(next_stage1.mass,next_lateral.dimensions),0);
                            stage5_drive_contacts(&g_stage1,&next_contacts,stage5_world_query,&g_stage5_world);
                            stage5_drive_body(&g_stage1,&next_body,1,0,0);
                            tm_car_read(candidate.globaldata,candidate.globallen,next_car,g_tm_width);
                            vel[0]=vel[1]=0;speed=0;sim_reset=1;
                        }
                        g_dbg.body_kit_current = 0; g_dbg.mod_current = carcfg;
                        g_ride_ready = 0;
                        printf("car switched in process: %s (position and world preserved)\n", carname);
                        car_switch_release(&candidate);
                    }
                }
            }
        }
        if (pending_track >= 0 && !g_shop_txn) {
            sim_reset=1;
            int requested = pending_track;
            pending_track = -1;
            pause_menu_clear_worldmap(pause_menu);
            if (requested >= 0 && requested < ntrack && requested != seltrack) {
                const char *next_track = tracklist[requested];
                WorldResident *next_resident = NULL;
                float next_spawn[3], next_heading = 0.0f;
                WorldCity next_city; memset(&next_city, 0, sizeof next_city);
                if (!world2) {
                    fprintf(stderr, "track switch requires the resident world; keeping %s\n",
                            trackname);
                    continue;
                }
                /* The resident API has a single-loader contract. Cancel any
                   streaming job before starting this user-requested load. */
                if (resident_job) world_resident_job_cancel(&resident_job);
                if (candidate_resident) {
                    world_resident_free(candidate_resident);
                    candidate_resident = NULL;
                }
                int ok = fabsf(PHYS_KMH(speed)) <= 1.0f &&
                    prepare_map_switch(troot, next_track, scenery_preview_set?scenery_event:-1,
                                       sky_profile, &resident_policy,
                                       &next_resident, next_spawn, &next_heading);
                if (ok) ok = world_city_load(&next_city, &next_resident->world,
                                             troot, next_track) > 0;
                if (!ok) {
                    world_resident_free(next_resident);
                    world_city_free(&next_city);
                    fprintf(stderr, "track switch failed for %s; keeping %s\n",
                            next_track, trackname);
                } else {
                    if(g_p2.active) { lp_stop(&g_cx);quick_end=1; }
                    WorldCity old_city = world.city;
                    WorldResident *old_resident = NULL;
                    gps_guide_cancel(gps_guide, &g_dbg);
                    world_resident_activate(&active_resident, &next_resident);
                    old_resident = next_resident;
                    world.neighborhood = active_resident->world;
                    world.city = next_city;
                    /* Route indices belong to the city being replaced. */
                    g_dbg.gps_n = g_dbg.gps_request = 0;
                    world_city_free(&old_city);
                    world_props_reset();
                    if (retired_resident) world_resident_free(retired_resident);
                    retired_resident = old_resident;
                    scene = active_resident->world.scene;
                    nm = scene.count;
                    WorldResidentResources *wr = &active_resident->resources;
                    tmapkey = wr->texture_keys; tmaptex = wr->textures;
                    tmapmode = wr->texture_modes; ntmap = wr->texture_count;
                    mtex = wr->mesh_textures; mtexmode = wr->mesh_modes;
                    meshbatch = wr->mesh_batch;
                    texTerr = wr->terrain_texture;
                    reset_car_environment(&car_environment);
                    wbatch = wr->ordinary; nbatch = wr->ordinary_count;
                    skybatch = wr->sky; nsky = wr->sky_count;
                    glowbatch = wr->glow; nglow = wr->glow_count;
                    vbatch = wr->vista; nvista = tier == 2 ? wr->vista_count : 0;
                    vmesh = wr->vista_mesh; wmbatch = wr->debug_batches;
                    obst = wr->obstacles; obstz = wr->obstacle_z;
                    obstsrc = wr->obstacle_src; nobst = wr->obstacle_count;
                    phys_wall_index_build((const float (*)[4])obst,(const float (*)[2])obstz,nobst);
                    traffic_world.obst=(const float (*)[4])obst;
                    traffic_world.obstz=(const float (*)[2])obstz;
                    traffic_world.obstsrc=obstsrc;traffic_world.nobst=nobst;
                    district_light_tex = (RhiTexture){0};
                    for (int j = 0; j < ntmap; j++)
                        if (tmapkey[j] == N2_TEX_SFX_FLARE_GLOWA) {
                            district_light_tex = tmaptex[j]; break;
                        }
                    vista_far = 2000.0f;
                    for (int k = 0; k < nvista; k++)
                        for (int c = 0; c < 2; c++) {
                            float a = fabsf(vbatch[k].bbox_min[c]);
                            float b = fabsf(vbatch[k].bbox_max[c]);
                            if (a > vista_far) vista_far = a;
                            if (b > vista_far) vista_far = b;
                        }
                    if (nvista) vista_far *= 2.5f;
                    trackname = next_track; seltrack = requested;
                    g_offer_dirty = 1;
                    /* The HUD borrows this city's nav graph for its map bakes; the old one was freed above. */
                    if (hud) city_map_apply(hud, &scene, &world.city, trackname, city_map_size);
                    resident_args.trackname = trackname;
                    resident_args.scenery_event=resident_scenery_applied=scenery_preview_set?scenery_event:-1;
                    memcpy(spawn, next_spawn, sizeof spawn);
                    memcpy(carpos, next_spawn, sizeof carpos);
                    world2_spawn_xy[0] = next_spawn[0];
                    world2_spawn_xy[1] = next_spawn[1];
                    world2_spawn_z = next_spawn[2];
                    world2_support_ref = next_spawn[2];
                    world2_support_cat = WSURF_ROAD;
                    heading0 = next_heading; heading = next_heading;
                    vel[0] = vel[1] = 0.0f; speed = 0.0f;
                    stage1_drive_reset(&g_stage1,vel,heading);
                    p_lap = p_prev = 0; g_ride_ready = 0;
                    ncirc = res_list_circuits(troot, trackname, circlist, MAXCIRC);
                    selcirc = 0;
                    ai_race = 0;race_prepare_pending=0;race_state=1;racetimer=0;
                    memcpy(ais,ai_templates,sizeof ai_templates);
                    if(ncirc)load_roaming_circuit(dataroot,circlist[0],&scene,
                                      &aipath,ais,carpos,&start_idx);
                    memcpy(traffic_world.eye,carpos,sizeof traffic_world.eye);
                    traffic_world.view[0]=cosf(heading);
                    traffic_world.view[1]=sinf(heading);
                    nai = ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
                    if(roam_roads.n && !traffic_loaded) {
                        load_traffic_visuals(dataroot,traffic_names,ntraffic_names,
                                             traffic,traffic_wheelmesh,N_AI,"traffic");
                        load_traffic_visuals(dataroot,racer_names,nracer_names,
                                             traffic+N_AI,traffic_wheelmesh+N_AI,
                                             N_ROAM_VISUALS-N_AI,"racer");
                        roam_racer_paint(dataroot,racer_names,nracer_names);
                        traffic_loaded=1;
                    }
                    if(!ncirc){free(aipath.xy);aipath.xy=NULL;aipath.n=0;}
                    nsprint = selsprint = 0;
                    { const char *stem = strncmp(trackname, "STREAM", 6)
                                      ? trackname : trackname + 6;
                      for (int i = 0; i < world.city.nev && nsprint < WORLD_MAXEVENT; i++)
                          if (!strcmp(world.city.ev[i].reg, stem)) sprintev[nsprint++] = i; }
                    nsd = world_scripted_defs(&world, troot, sdefs, 256);
                    printf("track switched in process: %s (generation %lu)\n",
                           trackname, active_resident->generation);
                    if (quick_wait) { quick_wait = 0; quick_start = 1; }
                    else if (g_career_switch_ev >= 0) {   /* the career race this switch was for (SHOP-11) */
                        const ShopCareerEvent *x = &g_career_data.ev[g_career_switch_ev];
                        int wi = -1; for (int k = 0; k < world.city.nev; k++) if (world.city.ev[k].id == x->track[0]) wi = k;
                        int laps = x->laps[0] > 0 ? x->laps[0] : 2;
                        if (wi >= 0 && world_race_start_way(&world, troot, wi, laps, x->backward[0]) > 0) {
                            race_place_on_grid(&world, &scene, carpos, &heading);
                            race_prepare_pending = 1; ai_race = 1; nai = 0;
                            race_state = 0; racetimer = 0; speed = vel[0] = vel[1] = 0; g_ride_ready = 0;
                            stage1_drive_reset(&g_stage1, vel, heading);
                            g_career_race_ev = g_career_switch_ev; g_career_away = 1;
                            printf("Career: %s started in %s, %d laps\n", x->name, trackname, laps);
                        } else {
                            printf("Career: %s could not start in %s\n", x->name, trackname);
                            g_career_race_ev = -1; g_career_away = 1;   /* go back home next frame */
                            for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], g_career_home)) pending_track = k;
                            g_career_return_pending = 1; g_career_away = 0;
                        }
                        g_career_switch_ev = -1;
                    } else if (g_career_return_pending) {   /* back in the city, beside the race's marker */
                        g_career_return_pending = 0;
                        memcpy(carpos, g_career_return_pos, sizeof carpos);
                        heading = g_career_return_heading; g_ride_ready = 0;
                        vel[0] = vel[1] = 0; speed = 0; stage1_drive_reset(&g_stage1, vel, heading);
                        printf("Career: back in %s\n", trackname);
                    }
                }
            }
        }

        /* Both K and the panel use one stopped-car transaction, before drawing. */
        if(g_dbg.vinyl_catalog_request)load_vinyl_catalog(dataroot,carname);
        if(g_dbg.vinyl_request>=0) {
            int choice=g_dbg.vinyl_request;g_dbg.vinyl_request=-1;
            select_car_vinyl(choice);
        }
        if(g_fit_pending>1)g_fit_pending--;
        if(g_dbg.body_kit_request>=0 || g_dbg.mod_request_slot>=0 || g_fit_pending==1) {
            int requested=g_dbg.body_kit_request, cursor=kit_cursor;
            int part=g_dbg.mod_request_slot,value=g_dbg.mod_request_value;
            int restoring=g_fit_pending==1 && requested<0 && part<0;
            if(restoring)g_fit_pending=0;
            else{g_dbg.body_kit_request=-1;g_dbg.mod_request_slot=-1;}
            const char *error=NULL;
            BodyKitCandidate kit={0};N2CarConfig next=carcfg;
            if(restoring) {                       /* a stored setup, in one transaction */
                if(g_fit_restore.kit>=0) {
                    for(int i=0;i<nkit_ids;i++)if(kit_ids[i]==g_fit_restore.kit)cursor=i;
                    next.body_kit=g_fit_restore.kit;
                }
                for(int p=0;p<N2_PART_COUNT && p<GARAGE_PARTS;p++) {
                    int v=g_fit_restore.parts[p],found=v==0;
                    for(int i=0;v>0 && i<modification[p].count;i++)if(modification[p].options[i].value==v)found=1;
                    if(v>=0 && found)next.parts[p]=v;
                }
            } else if(part>=0) {
                int found=0;
                if(part<N2_PART_COUNT)for(int i=0;i<modification[part].count;i++)
                    if(modification[part].options[i].value==value)found=1;
                if(!found)error="That part is not available for this car.";
                else next.parts[part]=value;
                if(carcfg.parts[N2_PART_WIDE] && (part==N2_PART_FRONT || part==N2_PART_REAR || part==N2_PART_SKIRT))   /* the original's words */
                    error="You must remove your wide body kit before you can install these parts.";
            } else {
                cursor=-1;
                for(int i=0;i<nkit_ids;i++)if(kit_ids[i]==requested)cursor=i;
                if(cursor<0)error="That kit is not available for this car.";
                else if(requested && carcfg.parts[N2_PART_WIDE])
                    error="You must remove your wide body kit before you can install these parts.";
                next.body_kit=requested;
                for(int p=0;p<N2_PART_SPOILER;p++)
                    if(p!=N2_PART_AUDIO && p!=N2_PART_ENGINE)next.parts[p]=0;
            }
            if(fabsf(PHYS_KMH(speed))>1.0f)error="Stop the car before changing parts.";
            if(!error && memcmp(&next,&carcfg,sizeof next)) {
                if(!prepare_body_kit(&kit,cdata,clen,ckeys,nck,&next,ctdata,ctlen,
                                     &car,mapkey,nmap,dataroot))error="Part could not be loaded or attached. Current parts kept.";
                else {
                    float pos[3]={carpos[0],carpos[1],carpos[2]}, v[2]={0,0};
                    float scale=g_dbg.wheel_scale>0.05f?g_dbg.wheel_scale:1.0f;
                    float ride=body_ride_height(carprof.ride*scale,
                                                car_body_floor(&kit.scene,kit.bb[2]),
                                                g_dbg.body_drop+(g_dbg.wheel.hub_body_z>0.001f?g_dbg.wheel.hub_body_z:
                                                    car_fender_drop(&kit.scene,g_dbg.wheel.front_axle,
                                                    g_dbg.wheel.rear_axle,carprof.wheel_r)));
                    float z0=pos[2]+ride+kit.bb[2], z1=pos[2]+ride+kit.bb[5];
                    if(collide_body_walls(pos,v,heading,kit.bb,obst,obstz,nobst,z0,z1,
                                          &scene,obstsrc,NULL,0)>0 ||
                       world_body_wall_push(&scene,pos,v,heading,kit.bb,z0,z1,NULL) ||
                       ss_ceiling_above(&scene,(const float (*)[4])world.neighborhood.mbb,
                                        carpos[0],carpos[1],carpos[2])<z1)
                        error="Not enough clearance here. Current parts kept.";
                }
                if(!error) {
                    if(cgm!=opponent_cgm){free_scene_gpu(cgm,ncar);n2_free_scene(&car);}
                    car=kit.scene;cgm=kit.gpu;ncar=car.count;stock_wheel=kit.stock_wheel;presentation_snap=1;
                    memcpy(carbb,kit.bb,sizeof carbb);memcpy(bloomc,kit.bloom,sizeof bloomc);
                    car_floor=car_body_floor(&car,carbb[2]);
                    for(int a=0;a<3;a++){carprof.body[a*2]=carbb[a];carprof.body[a*2+1]=carbb[a+3];}
                    carprof.clearance=carprof.ride+carbb[2];
                    for(int j=0;j<kit.ntextures;j++) {
                        mapkey[nmap]=kit.keys[j];maptex[nmap]=kit.textures[j];
                        mapalpha[nmap]=kit.alpha[j];mapmode[nmap++]=kit.mode[j];
                    }
                    memset(&kit.scene,0,sizeof kit.scene);kit.gpu=NULL;kit.ntextures=0;
                    carprof.fender_drop=g_dbg.wheel.hub_body_z>0.001f?0.0f:
                        car_fender_drop(&car,g_dbg.wheel.front_axle,g_dbg.wheel.rear_axle,carprof.wheel_r);
                    carcfg=next;kit_cursor=cursor;g_dbg.body_kit_current=carcfg.body_kit;
                    g_dbg.mod_current=carcfg;
                    g_dbg.insp_sel=-1;
                }
            }
            body_kit_release(&kit);
            if(error)snprintf(g_dbg.body_kit_status,sizeof g_dbg.body_kit_status,"%s",error);
            else if(part>=0)snprintf(g_dbg.body_kit_status,sizeof g_dbg.body_kit_status,"%s installed.",n2_part_labels[part]);
            else snprintf(g_dbg.body_kit_status,sizeof g_dbg.body_kit_status,"KIT%02d preset installed.",carcfg.body_kit);
            printf("body kit: %s\n",g_dbg.body_kit_status);
            if(g_shop_txn && !restoring)g_shop_txn_result=error?-1:1;
        }

        if (resident_route_audit &&
            (resident_route_frame == 2 || resident_route_frame == 6)) {
            float next_pos[3], next_center[2];
            if (!world_resident_route_point(
                    &resident_policy, active_resident, &world.city,
                    carpos[0], carpos[1], carpos[2],
                    (const float (*)[2])resident_route_visited,
                    resident_route_visited_count, next_pos, next_center)) {
                fprintf(stderr, "resident route: no supported unvisited cell from "
                        "generation %lu\n", active_resident->generation);
                resident_route_failed = 1;
            } else {
                heading = atan2f(next_pos[1] - carpos[1],
                                 next_pos[0] - carpos[0]);
                shotyaw = heading;
                memcpy(carpos, next_pos, sizeof next_pos);
                vel[0] = vel[1] = 0.0f;
                stage1_drive_reset(&g_stage1,vel,heading);
                speed = 0.0f;
                resident_route_expected[0] = next_center[0];
                resident_route_expected[1] = next_center[1];
                resident_route_pending = 1;
                printf("resident route step=%d player=(%.3f,%.3f,%.3f) "
                       "target=(%.0f,%.0f)\n",
                       resident_route_swaps + 1,
                       carpos[0], carpos[1], carpos[2],
                       next_center[0], next_center[1]);
            }
        }

        /* M154: only CPU/file preparation runs on the single worker. Join before
           consuming its candidate; GL finishing may span frames. The active grid
           stays immutable while the worker builds its detached grid. Unpaced
           capture/audit runs retain synchronous preparation: their simulated
           time can outrun wall-clock I/O by orders of magnitude. The paced
           physics-driven audit exercises the ordinary asynchronous path. */
        /* Race-grid placement may be kilometres from the menu resident.
         * Prepare it during countdown, then keep following the player. */
        int resident_enabled = !g_p2.active && world2 && (race_state == 0 || race_state == 1) &&
            (!shot || want_event_id || daudit || resident_drive_audit) && !sstatic &&
            (!capture_policy.freeze_motion || resident_route_audit || resident_drive_audit);
        int wanted_scenery=world.city.mode==MODE_RACE_EVENT && world.city.active_ev>=0
            ?world.city.ev[world.city.active_ev].id|(world.city.ev[world.city.active_ev].backward?WG_RUN_BACKWARD:0):runtime_scenery_event;
        if(world.city.mode==MODE_FREEROAM && !scenery_preview_set) {
            int active=career_on && g_career_data_ok && !quick_ev && !deterministic_sim && !drive_trace_path;
            ShopProgress progress=shop_progress_of(active?&career:NULL);
            wanted_scenery=career_closure_event(active,-1,progress.stage);
        }
        if(career_roads_select(&world.city.career_roads,
                world.city.mode==MODE_FREEROAM?wanted_scenery:-1) && g_dbg.gps_n>0)
            g_dbg.gps_request=1;
        if(resident_enabled && wanted_scenery!=resident_args.scenery_event) {
            world_resident_job_cancel(&resident_job);
            world_resident_free(candidate_resident);candidate_resident=NULL;
            failed_resident_cell[0]=failed_resident_cell[1]=NAN;
            resident_args.scenery_event=wanted_scenery;
        }
        float target[2] = {0, 0};
        int resident_wanted = resident_enabled &&
                world_resident_target(&resident_policy, carpos[0], carpos[1],
                                      active_resident->center[0],
                                      active_resident->center[1], target);
        if(resident_enabled && resident_scenery_applied!=resident_args.scenery_event) {
            if(!resident_wanted)memcpy(target,active_resident->center,sizeof target);
            resident_wanted=1;
        }
        int background = resident_scenery_applied==resident_args.scenery_event && race_state != 0 && (!raudit || (ai_drive_audit && resident_realtime)) && !resident_sync && !resident_route_audit &&
                         (!shot || (resident_drive_audit && resident_realtime));
        if (candidate_resident && (!resident_wanted || !background ||
            candidate_resident->center[0] != target[0] ||
            candidate_resident->center[1] != target[1])) {
            printf("resident partial upload discarded: obsolete target\n");
            world_resident_free(candidate_resident);
            candidate_resident = NULL;
        }
        WorldResident *prepared = NULL;
        WResidentBuildTiming prepared_timing = {0};
        if (resident_job) resident_wait_frames++;
        int prepared_status = world_resident_job_take(&resident_job, &prepared,
                                                      &prepared_timing);
        if (prepared_status && (!resident_wanted ||
            prepared->center[0] != target[0] || prepared->center[1] != target[1])) {
            printf("resident CPU result discarded: obsolete target (%.0f,%.0f)\n",
                   prepared->center[0], prepared->center[1]);
            world_resident_free(prepared);
            prepared = NULL;
            prepared_status = 0;
        }
        if (resident_wanted) {
            if (!(target[0] == failed_resident_cell[0] &&
                  target[1] == failed_resident_cell[1])) {
                float saved_pos[3] = {carpos[0], carpos[1], carpos[2]};
                float saved_vel[2] = {vel[0], vel[1]};
                float saved_heading = heading;
                PhysRideState saved_ride = g_ride;
                int saved_ride_ready = g_ride_ready;
                float pre_swap_center[2] = {active_resident->center[0],
                                             active_resident->center[1]};
                uint32_t build_begin = SDL_GetTicks();
                WResidentBuildTiming build_timing = {0};
                int build_status = 0; /* pending is not a failed build */
                if (!background) {
                    candidate_resident = calloc(1, sizeof *candidate_resident);
                    build_status = candidate_resident &&
                        world_resident_build(candidate_resident, &resident_args,
                                          target[0], target[1],
                                          carpos[0], carpos[1], carpos[2],
                                          &build_timing) ? 1 : -1;
                } else if (candidate_resident || prepared_status) {
                    if (!candidate_resident) {
                        candidate_resident = prepared;
                        prepared = NULL;
                        candidate_timing = prepared_timing;
                        finish_frames = finish_peak_ms = finish_total_ms = 0;
                    }
                    build_status = prepared_status < 0 ? -1 :
                        world_resident_finish_step(candidate_resident,
                            carpos[0], carpos[1], carpos[2], 128, &candidate_timing);
                    build_timing = candidate_timing;
                    unsigned elapsed = SDL_GetTicks() - build_begin;
                    finish_frames++; finish_total_ms += elapsed;
                    if (elapsed > finish_peak_ms) finish_peak_ms = elapsed;
                } else if (!resident_job) {
                    resident_wait_frames = 0;
                    if (!world_resident_job_start(&resident_job, &resident_args,
                                                  target[0], target[1]))
                        build_status = -1;
                }
                if (build_status < 0) {
                    world_resident_free(candidate_resident);
                    candidate_resident = NULL;
                    failed_resident_cell[0] = target[0];
                    failed_resident_cell[1] = target[1];
                    fprintf(stderr, "resident build failed at cell (%.0f, %.0f); "
                            "keeping generation %lu\n", target[0], target[1],
                            active_resident->generation);
                    if(race_state==0) { running=0; final_status=1; }
                } else if (build_status > 0) {
                    uint32_t activate_begin = SDL_GetTicks();
                    world_resident_activate(&active_resident,
                                            &candidate_resident);
                    resident_scenery_applied=resident_args.scenery_event;
                    world.neighborhood = active_resident->world;
                    m94_generation=active_resident->generation;
                    ra_have_ground=0; /* old mesh indices belong to the old resident */
                    scene = active_resident->world.scene;
                    nm = scene.count;
                    WorldResidentResources *wr = &active_resident->resources;
                    tmapkey = wr->texture_keys;
                    tmaptex = wr->textures;
                    tmapmode = wr->texture_modes;
                    ntmap = wr->texture_count;
                    mtex = wr->mesh_textures;
                    mtexmode = wr->mesh_modes;
                    meshbatch = wr->mesh_batch;
                    texTerr = wr->terrain_texture;
                    free_car_environment(&car_environment);
                    wbatch = wr->ordinary; nbatch = wr->ordinary_count;
                    skybatch = wr->sky; nsky = wr->sky_count;
                    glowbatch = wr->glow; nglow = wr->glow_count;
                    vbatch = wr->vista;
                    nvista = tier == 2 ? wr->vista_count : 0;
                    vmesh = wr->vista_mesh;
                    wmbatch = wr->debug_batches;
                    obst = wr->obstacles; obstz = wr->obstacle_z;
                    obstsrc = wr->obstacle_src; nobst = wr->obstacle_count;
                    phys_wall_index_build((const float (*)[4])obst,(const float (*)[2])obstz,nobst);
                    traffic_world.obst=(const float (*)[4])obst;
                    traffic_world.obstz=(const float (*)[2])obstz;
                    traffic_world.obstsrc=obstsrc;traffic_world.nobst=nobst;
                    district_light_tex = (RhiTexture){0};
                    for (int j = 0; j < ntmap; j++)
                        if (tmapkey[j] == N2_TEX_SFX_FLARE_GLOWA) {
                            district_light_tex = tmaptex[j]; break;
                        }
                    vista_far = 2000.0f;
                    for (int k = 0; k < nvista; k++)
                        for (int c = 0; c < 2; c++) {
                            float a = fabsf(vbatch[k].bbox_min[c]);
                            float b2 = fabsf(vbatch[k].bbox_max[c]);
                            if (a > vista_far) vista_far = a;
                            if (b2 > vista_far) vista_far = b2;
                        }
                    if (nvista) vista_far *= 2.5f;
                    if (background) {
                        /* One retired owner. An unusually rapid second swap
                         * drains it rather than dropping ownership or delaying
                         * the new collision neighborhood. */
                        if (retired_resident)
                            printf("resident retirement backlog: draining before next swap\n");
                        world_resident_free(retired_resident);
                        retired_resident = candidate_resident;
                        retire_frames = retire_peak_ms = retire_total_ms = 0;
                    } else world_resident_free(candidate_resident);
                    candidate_resident = NULL;
                    failed_resident_cell[0] = failed_resident_cell[1] = NAN;
                    assert(!memcmp(carpos, saved_pos, sizeof saved_pos));
                    assert(!memcmp(vel, saved_vel, sizeof saved_vel));
                    assert(heading == saved_heading);
                    assert(g_ride_ready == saved_ride_ready);
                    assert(!memcmp(&g_ride, &saved_ride, sizeof g_ride));
                    uint32_t build_end = SDL_GetTicks();
                    uint32_t blocking_ms = build_end - build_begin;
                    if (background) {
                        finish_total_ms += build_end - activate_begin;
                        if (finish_peak_ms > blocking_ms) blocking_ms = finish_peak_ms;
                        printf("resident finish sliced steps=%u total=%u ms peak-step=%u ms\n",
                               finish_frames, finish_total_ms, blocking_ms);
                    }
                    printf("resident prepare=%s CPU=%u ms frames-running=%u "
                           "blocking-finish=%u ms "
                           "[validate=%u tex=%u batches=%u collision=%u]\n",
                           background ? "worker" : "sync",
                           build_timing.neighborhood_ms,
                           background ? resident_wait_frames : 0,
                           blocking_ms,
                           build_timing.validate_ms, build_timing.textures_ms,
                           build_timing.batches_ms, build_timing.collision_ms);
                    printf("resident activated gen=%lu center=(%.0f,%.0f) "
                           "meshes=%d batches=%d textures=%d lights=%d "
                           "obstacles=%d build=%u ms\n",
                           active_resident->generation,
                           active_resident->center[0], active_resident->center[1],
                           nm, nbatch, ntmap, world.neighborhood.nlights, nobst,
                           blocking_ms);
                    /* M151: record boundary crossing telemetry */
                    if (resident_drive_audit && rda_nswaps < RDA_MAX_SWAPS) {
                        RDASwapRecord *r = &rda_swaps[rda_nswaps];
                        r->frame = rda_frame;
                        r->wall_ms = blocking_ms; /* peak step for sliced finish */
                        r->old_center[0] = pre_swap_center[0];
                        r->old_center[1] = pre_swap_center[1];
                        r->new_center[0] = active_resident->center[0];
                        r->new_center[1] = active_resident->center[1];
                        r->old_gen = active_resident->generation - 1;
                        r->new_gen = active_resident->generation;
                        r->pos[0] = carpos[0]; r->pos[1] = carpos[1]; r->pos[2] = carpos[2];
                        r->vel[0] = vel[0]; r->vel[1] = vel[1];
                        r->speed_kmh = PHYS_KMH(speed);
                        r->heading_rad = heading;
                        r->grounded = g_ride.contact_mask ? 1 : 0;
                        r->contact_mask = (int)g_ride.contact_mask;
                        r->ride_z = g_ride.z; r->ride_vz = g_ride.vz;
                        r->ride_pitch = g_ride.pitch; r->ride_roll = g_ride.roll;
                        r->scene_meshes = nm; r->batches = nbatch;
                        r->textures = ntmap;
                        r->lights = world.neighborhood.nlights;
                        r->obstacles = nobst;
                        /* check for invalid ownership */
                        int inv_batch = 0, inv_src = 0;
                        for (int j = 0; j < nobst; j++)
                            if (obstsrc[j] < 0 || obstsrc[j] >= nm) inv_src++;
                        for (int j = 0; j < nm; j++)
                            if (meshbatch[j] < -1 || meshbatch[j] >= nbatch) inv_batch++;
                        r->invalid_batch = inv_batch;
                        r->invalid_src = inv_src;
                        r->t_total = background ? finish_total_ms : build_end - build_begin;
                        r->t_neighborhood = build_timing.neighborhood_ms;
                        r->t_cpu_background = background ? build_timing.neighborhood_ms : 0;
                        r->t_validate = build_timing.validate_ms;
                        r->t_textures = build_timing.textures_ms;
                        r->t_batches = build_timing.batches_ms;
                        r->t_collision = build_timing.collision_ms;
                        r->t_activate = build_end - activate_begin;
                        r->max_pos_delta = 0; r->max_z_delta = 0; r->max_cam_delta = 0;
                        r->walls_near = 0; r->rails_near = 0;
                        /* track visited center */
                        if (rda_visited_n < 8) {
                            rda_visited_centers[rda_visited_n][0] = active_resident->center[0];
                            rda_visited_centers[rda_visited_n][1] = active_resident->center[1];
                            rda_visited_n++;
                        }
                        rda_nswaps++;
                        printf("RDA SWAP %d: frame=%ld peak-step=%u ms total-work=%u ms "
                               "[neigh=%u valid=%u tex=%u batch=%u coll=%u act=%u] "
                               "old=(%.0f,%.0f) new=(%.0f,%.0f) gen=%lu "
                               "player=(%.3f,%.3f,%.3f) speed=%.1f km/h "
                               "grounded=%d contact=0x%x "
                               "meshes=%d batches=%d textures=%d obstacles=%d "
                               "inv_batch=%d inv_src=%d\n",
                               rda_nswaps, rda_frame, r->wall_ms, r->t_total,
                               r->t_neighborhood, r->t_validate, r->t_textures,
                               r->t_batches, r->t_collision, r->t_activate,
                               r->old_center[0], r->old_center[1],
                               r->new_center[0], r->new_center[1], r->new_gen,
                               carpos[0], carpos[1], carpos[2], r->speed_kmh,
                               r->grounded, r->contact_mask,
                               nm, nbatch, ntmap, nobst, inv_batch, inv_src);
                        /* Plan next route segment to the next unvisited cell */
                        float rp2[3], rc2[2];
                        if (world_resident_route_point(&resident_policy,
                                active_resident, &world.city,
                                carpos[0], carpos[1], carpos[2],
                                (const float (*)[2])rda_visited_centers,
                                rda_visited_n, rp2, rc2)) {
                            int s2 = world_nav_nearest(&world, carpos[0], carpos[1]);
                            int g2 = world_nav_nearest(&world, rp2[0], rp2[1]);
                            rda_nav_n = world_route(&world, s2, g2, rda_nav_path, 4096, NULL);
                            rda_nav_at = 0;
                            rda_target[0] = rp2[0]; rda_target[1] = rp2[1]; rda_target[2] = rp2[2];
                            printf("RDA reroute: -> target=(%.3f,%.3f) cell=(%.0f,%.0f) "
                                   "route=%d nodes\n",
                                   rp2[0], rp2[1], rc2[0], rc2[1], rda_nav_n);
                        } else {
                            rda_have_target = 0;  /* no more cells; will start control run */
                            printf("RDA: no more unvisited cells after %d swaps\n", rda_nswaps);
                        }
                    }
                }
            }
        }
        /* Includes a ready result whose cell has since been marked failed. */
        world_resident_free(prepared);
        if (resident_route_pending) {
            int source_fail = 0;
            for (int i = 0; i < nobst; i++)
                if (obstsrc[i] < 0 || obstsrc[i] >= scene.count) source_fail++;
            for (int i = 0; i < nm; i++)
                if (meshbatch[i] < -1 || meshbatch[i] >= nbatch) source_fail++;
            WGroundHit route_support;
            int route_cat = world_ground_hit(&scene, carpos[0], carpos[1],
                                             carpos[2], &route_support);
            if (active_resident->center[0] != resident_route_expected[0] ||
                active_resident->center[1] != resident_route_expected[1] ||
                route_cat == WSURF_NONE || source_fail) {
                fprintf(stderr, "resident route: activation validation failed "
                        "center=(%.0f,%.0f) support=%d source-fail=%d\n",
                        active_resident->center[0], active_resident->center[1],
                        route_cat, source_fail);
                resident_route_failed = 1;
            } else {
                resident_route_swaps++;
                resident_route_visited[resident_route_visited_count][0] =
                    active_resident->center[0];
                resident_route_visited[resident_route_visited_count][1] =
                    active_resident->center[1];
                resident_route_visited_count++;
                printf("resident route accepted step=%d gen=%lu center=(%.0f,%.0f) "
                       "meshes=%d batches=%d textures=%d obstacles=%d "
                       "support=%s z=%.3f source-fail=0\n",
                       resident_route_swaps, active_resident->generation,
                       active_resident->center[0], active_resident->center[1],
                       nm, nbatch, ntmap, nobst,
                       route_cat == WSURF_ROAD ? "ROAD" : "TERRAIN",
                       route_support.z);
            }
            resident_route_pending = 0;
        }
        tc_set_frame(&touch, pause_frame || main_menu_is_open(main_menu) || shop_ui_is_open(shop_ui), touch.ctx, touch.aspect);
        g_cx.virt_held = tc_held(&touch);
        const Uint8 *ks = SDL_GetKeyboardState(NULL);
        /* driving inputs -> Physics module (velocity-vector arcade kinematics:
           throttle along the heading, steering rotates it, tyres scrub the
           sideways component so hard cornering at speed slides/drifts). */
        char heat_current[160];
        snprintf(heat_current,sizeof heat_current,"%s/%d/%d/%d/%d",trackname,
                 world.city.mode,world.city.active_ev,ai_race,race_state);
        if(g_dbg.heat_clear || strcmp(heat_context,heat_current)) {
            heatmap_clear(&g_dbg.heatmap);heat_ticks=0;g_dbg.heat_clear=0;
            snprintf(heat_context,sizeof heat_context,"%s",heat_current);
        }
        if(race_prepare_pending && race_state==0 && !resident_job && !candidate_resident) {
            lp_stop(&g_cx);
            sim_reset=1;drag_shift=drag_change=0;race_prepare_pending=0;g_dbg.race_error[0]=0;
            knockout=(LapKnockout){0};
            if(!race_place_on_grid(&world,&scene,carpos,&heading)) {
                snprintf(g_dbg.race_error,sizeof g_dbg.race_error,"This course has no usable starting grid in the loaded area.");
                fprintf(stderr,"race start rejected: no supported grid in the loaded neighborhood\n");
                world_race_stop(&world);world_set_mode(&world,MODE_FREEROAM,-1);
                ai_race=0;race_state=1;memcpy(ais,ai_templates,sizeof ai_templates);
                ss_nearest_surface(&scene,carpos[0],carpos[1],carpos,&heading);
                nai=ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
            } else {
                AiCar player={.pos={carpos[0],carpos[1],carpos[2]},.head=heading,
                    .half_length=(carbb[3]-carbb[0])*.5f,.half_width=(carbb[4]-carbb[1])*.5f,
                    .height=carbb[5]-carbb[2]};
                for(int k=0;k<4;k++) {
                    player.support.ax[k]=k<2?g_dbg.wheel.front_axle:g_dbg.wheel.rear_axle;
                    player.support.ay[k]=(k&1?-.5f:.5f)*(k<2?g_dbg.wheel.front_track:g_dbg.wheel.rear_track);
                }
                traffic_world.race_source=g_dbg.race_ai_enabled?race_ai_source:NULL;
                traffic_world.race_source_choice=g_dbg.race_ai_choice;
                traffic_world.race_difficulty=quick_ev?quick_race.difficulty:g_dbg.race_ai_difficulty;
                traffic_world.race_player=&world.city.race;
                const ShopCareerEvent *career_ev=g_career_race_ev>=0 && g_career_race_ev<g_career_data.nev?&g_career_data.ev[g_career_race_ev]:NULL;
                const RaceAiSourceEvent *named=NULL;
                traffic_world.race_field=0;
                for(int j=0;career_ev && race_ai_source && j<race_ai_source->count;j++)if(race_ai_source->event[j].key==career_ev->hash) {
                    named=race_ai_source->event+j;   /* this event's own drivers, not those of the first event on its track */
                    traffic_world.race_field=named->count;
                    if(traffic_world.race_source_choice<0)traffic_world.race_source_choice=j;
                }
                {
                    const N2EventInfo *info=&world.city.ev[world.city.race.ev].info;
                    shop_prices_load(dataroot);   /* GLOBALB: the preset cars and the car table */
                    Uint32 began=SDL_GetTicks();static float event_paint[N_RACE_AI][3];
                    load_event_cars(dataroot,racer_names,nracer_names,carname,named,career_ev && career_ev->suv,
                        named?named->count:info->kind==N2_RACE_URL?N_RACE_AI:3,(unsigned)world.city.ev[world.city.race.ev].id+31u*event_cars_seed++,
                        traffic+N_ROAM_VISUALS,traffic_wheelmesh+N_ROAM_VISUALS,event_cars,event_paint);
                    event_paints=event_paint;
                    printf("race opponents: cars ready in %u ms\n",(unsigned)(SDL_GetTicks()-began));
                }
                for(int k=0;k<N_RACE_AI;k++) {
                    ais[k]=ai_templates[N_AI+k%(N_ROAM_VISUALS-N_AI)];
                    ai_car_from_visual(&ais[k],&traffic[ai_event_visual(k)],&g_dbg.wheel,carprof.wheel_w);
                }
                nai=ai_race_prepare(troot,&world.city.ev[world.city.race.ev],&world.city.race,
                                    &traffic_world,&aipath,ais,race_drivers,&player);
                for(int k=0;event_paints && k<nai && k<N_RACE_AI;k++)memcpy(ais[k].col,event_paints[k],sizeof ais[k].col);
                const WEvent *event=&world.city.ev[world.city.race.ev];
                int wanted=event->info.kind==N2_RACE_URL?5:3;
                g_dbg.race_ai_active=nai && race_drivers[0].source
                    ?race_ai_source_select(race_ai_source,event->id,named?named->count:wanted,traffic_world.race_source_choice):-1;
                if(quick_ev && !quick_race.catch_up)for(int k=0;k<N_RACE_AI;k++)race_drivers[k].source_catch_up=0;
                for(int k=0;k<N_RACE_AI;k++){
                    g_dbg.race_ai_skill[k]=race_drivers[k].source?race_drivers[k].source_skill:-1;
                    g_dbg.race_ai_scale[k]=race_drivers[k].source_scale;
                    g_dbg.race_ai_catchup[k]=race_drivers[k].source_catch_up;
                }
                if(g_dbg.race_ai_active>=0)printf("race AI: %s, difficulty %d, source skill/catch-up adaptation\n",
                    race_ai_source->event[g_dbg.race_ai_active].name,traffic_world.race_difficulty);
                if(aipath.n<2 || (!event->info.downhill && nai!=wanted)) {
                    if(aipath.n<2)snprintf(g_dbg.race_error,sizeof g_dbg.race_error,"This course's route is not available yet.");
                    else snprintf(g_dbg.race_error,sizeof g_dbg.race_error,"This course needs %d opponents; only %d starting slots are usable.",wanted,nai);
                    fprintf(stderr,"race start rejected: event %d has no usable course or complete grid (%d/%d opponents)\n",
                            event->id,nai,wanted);
                    world_race_stop(&world);world_set_mode(&world,MODE_FREEROAM,-1);
                    ai_race=0;race_state=1;free(aipath.xy);aipath=(N2Path){0};
                    memcpy(ais,ai_templates,sizeof ai_templates);
                    nai=ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
                } else {
                    if(named && named->count>0 && nai>named->count) {   /* fewer rivals than the mode's usual field */
                        nai=named->count;
                        printf("Career: %d opponent%s, %s\n",nai,nai==1?"":"s",named->driver[0].name);
                    }
                    if(quick_ev) {   /* the whole field was placed; those beyond the chosen number stay away */
                        int field=quick_race.opponents[event->info.kind==N2_RACE_URL]+1;
                        if(nai>field)nai=field;
                        printf("Quick Race: %d opponents, difficulty %d, catch up %d, %d laps, traffic %d\n",nai,
                            quick_race.difficulty,quick_race.catch_up,world.city.race.maxlaps,quick_race.traffic);
                    }
                    lap_knockout_prepare(&knockout,quick_ev && quick_race.lap_knockout,
                        &world.city.race,race_drivers,nai);
                    if(knockout.count)printf("Lap KO: %d entrants, %d laps\n",knockout.count,world.city.race.maxlaps);
                    memcpy(carpos,player.pos,sizeof player.pos);
                    heading=world.city.race.grid_named && !event->info.downhill?
                        player.head:ai_course_heading(&aipath,carpos);
                    drag_gear=(PhysManual){.gear=1,.rpm=g_vehicle_source_valid?g_vehicle_source.idle_rpm:800};drag_line=(AiDrive){0};
                    if(world.city.race.kind==N2_RACE_DRAG && aipath.n>1) {
                        ai_drive_join(&drag_line,&aipath,carpos,heading,race_drivers[0].drive.error_limit);
                        drag_lane=ai_course_lateral(&aipath,carpos);drag_lanen=0;
                        for(int slot=0;slot<world.city.race.ngrid;slot++) {
                            const float *g=world.city.race.grid[slot];float z;
                            if(hypotf(g[0]-carpos[0],g[1]-carpos[1])>60 ||
                               !world_race_grid_ground(&scene,&world.city.ev[world.city.race.ev],g,&z))continue;
                            float lane=ai_course_lateral(&aipath,g);int duplicate=0;
                            for(int j=0;j<drag_lanen;j++)if(fabsf(drag_lanes[j]-lane)<.5f)duplicate=1;
                            if(!duplicate)drag_lanes[drag_lanen++]=lane;
                        }
                        printf("Drag controls: W throttle, S brake, A/D or arrows change lane once, E upshift, Q downshift\n");
                    }
                    if (quick_ev && quick_race.local_players && event->info.kind==N2_RACE_STREETX) {
                        if (!g_stage1.ready || !world2 || !nracer_names ||
                            !lp_prepare(&g_cx,dataroot,racer_names[0],&traffic[ai_event_visual(0)],
                                        &ais[0],&aipath,active_resident,&g_stage5_world)) {
                            snprintf(g_dbg.race_error,sizeof g_dbg.race_error,"Two players: this course or car is unavailable in the resident area.");
                            fprintf(stderr,"%s\n",g_dbg.race_error);
                            quick_end=1;
                        } else hud_configure(g_p2.hud,&hud_settings);
                    }
                    ai_race=1;racetimer=0;speed=vel[0]=vel[1]=0;g_ride_ready=0;
                    stage1_drive_reset(&g_stage1,vel,heading);
                    race_traffic_count=0;traffic_world.ambient_only=1;
                    race_log_stop(&race_log);
                    if(g_dbg.race_log_auto)g_dbg.race_log_start=1;
                    if(race_has_traffic(event->info.kind,event->info.downhill)) {
                        memcpy(ais+N_RACE_AI,ai_templates,sizeof ai_templates);
                        memcpy(traffic_world.eye,carpos,sizeof traffic_world.eye);
                        traffic_world.view[0]=cosf(heading);traffic_world.view[1]=sinf(heading);
                        race_traffic_count=ai_traffic_spawn(&roam_roads,&traffic_world,
                            ais+N_RACE_AI,traffic_routes,carpos,heading);
                    }
                }
            }
        }
        if(!ai_race || !world.city.race.active)race_traffic_count=0;
        traffic_world.ambient_only=ai_race && world.city.race.active;
        traffic_world.race_pace=g_dbg.race_pace;
        int draw_nai=race_traffic_count?N_RACE_AI+race_traffic_count:nai;
        traffic_world.ambient=ais+N_RACE_AI;traffic_world.ambient_routes=traffic_routes;
        traffic_world.ambient_count=race_traffic_count;
        if((!ai_race || !world.city.race.active) && g_p2.active)lp_stop(&g_cx);
        int current_log_event=world.city.race.active?world.city.ev[world.city.race.ev].id:-1;
        if(race_log.file && log_event>=0 && log_event!=current_log_event)race_log_stop(&race_log);
        if(g_dbg.race_log_start) {
            g_dbg.race_log_start=0;
            char path[1024],stamp[40];time_t now=time(NULL);struct tm *date=localtime(&now);
            if(date)strftime(stamp,sizeof stamp,"%Y%m%d-%H%M%S",date);
            else snprintf(stamp,sizeof stamp,"%ld",(long)now);
            char *base=SDL_GetBasePath();
            int event=world.city.race.active?world.city.ev[world.city.race.ev].id:0;
            int length=snprintf(path,sizeof path,"%srace-log-%s-event-%d-%u.csv",base?base:"",stamp,event,++log_serial);
            SDL_free(base);
            if(length>0 && length<(int)sizeof path && race_log_start(&race_log,path)) {
                log_event=current_log_event;
                race_log_write(&race_log,"OPENUG2_RACE_LOG,1,60Hz simulation,10Hz samples\n");
                race_log_write(&race_log,"SESSION,%d,%d,%d,%.1f,%d,",event,world.city.race.kind,
                    world.city.race.active?world.city.ev[world.city.race.ev].info.downhill:0,
                    g_dbg.race_pace,g_dbg.traffic_target);
                race_log_text(&race_log,trackname);race_log_write(&race_log,",");
                race_log_text(&race_log,carname);race_log_write(&race_log,"\n");
                race_log_write(&race_log,"PLAYER columns: tick,seconds,event,state,gate,lap,x,y,z,heading,kmh,throttle,steer,wheels,groundZ,surface,walls,vehicleHit,frameMs,dragLane,gear,rpm,failed,asset\n");
                race_log_write(&race_log,"CAR columns: tick,id,role,x,y,z,heading,kmh,targetKmh,wheels,visible,segment,error,blocked,failed,gate,respawns,stopReason\n");
                race_log_flush(&race_log);
            } else if(length<0 || length>=(int)sizeof path)
                snprintf(race_log.status,sizeof race_log.status,"Log path is too long");
        }
        if(g_dbg.race_log_mark) {
            g_dbg.race_log_mark=0;
            if(race_log.file) {
                WGroundHit hit={0};int cat=world_ground_hit(&scene,carpos[0],carpos[1],carpos[2],&hit);
                RaceLogMark mark={.pos={carpos[0],carpos[1],carpos[2]},.speed=PHYS_KMH(speed),
                    .event=world.city.race.active?world.city.ev[world.city.race.ev].id:0,.gate=world.city.race.next};
                snprintf(mark.asset,sizeof mark.asset,"%s",cat!=WSURF_NONE && hit.mesh>=0 && hit.mesh<scene.count?scene.meshes[hit.mesh].sname:"");
                snprintf(mark.note,sizeof mark.note,"%s",g_dbg.race_log_note);
                race_log_mark(&race_log,&mark);
                for(int k=0;k<draw_nai;k++)if(lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes)) {
                    int racer=ai_race && k<nai;
                    race_log_write(&race_log,"MARKCAR,%ld,%ld,%d,%s,%.3f,%.3f,%.3f,%.5f,%.2f,%.2f,%d,%d,%.3f,%d\n",
                        race_log.marks,race_log.tick,k,racer?"opponent":"traffic",ais[k].pos[0],ais[k].pos[1],ais[k].pos[2],
                        ais[k].head,PHYS_KMH(ais[k].spd),PHYS_KMH(ais[k].target_speed),ais[k].ride.contact_mask,
                        racer?race_drivers[k].drive.segment:traffic_routes[ai_actor_slot(k,ai_race)].from,
                        racer?race_drivers[k].drive.error:traffic_routes[ai_actor_slot(k,ai_race)].lane_offset,
                        racer?race_drivers[k].blocked:0);
                }
                race_log_flush(&race_log);
            } else snprintf(race_log.status,sizeof race_log.status,"Start recording before marking a problem");
        }
        if(g_dbg.race_log_flush){g_dbg.race_log_flush=0;race_log_flush(&race_log);}
        if(g_dbg.race_log_stop){g_dbg.race_log_stop=0;race_log_stop(&race_log);}
        int motion_suspended = pause_frame;
        int heat_active=g_dbg.heat_record && race_state==1 &&
                        !sstatic && !capture_policy.freeze_motion;
        if(heat_active != heat_running) {
            memset(g_dbg.heatmap.actors,0,sizeof g_dbg.heatmap.actors);heat_ticks=0;
        }
        heat_running=heat_active;
        motion_suspended |= free_run_waiting(&free_run);
        g_ai_contact_hook=heat_active?traffic_heat_contact:NULL;
        int starting_car_ready = 1, starting_car_missing = !career.nowned;
        /* Inputs and rendering remain per frame; vehicle motion, contacts,
           race timers and effects advance together at PHYS_TICKRATE. */
        if(sim_reset){sim_clock=(PhysClock){0};frame_seconds=0;sim_counter=SDL_GetPerformanceCounter();}
        /* Drop paused wall time rather than simulating it when the menu closes. */
        if (motion_suspended) sim_clock = (PhysClock){0};
        int sim_steps=motion_suspended?0:deterministic_sim?1:phys_clock_steps(&sim_clock,frame_seconds);
        int stage1_active=g_stage1_requested &&
            !(world.city.race.active && (world.city.race.kind==N2_RACE_DRAG || world.city.race.kind==N2_RACE_DRIFT));
        g_dbg.perf_stock_drivetrain=stage1_active;
        static int stage1_previous=-1;
        if(g_stage1_requested && stage1_active!=stage1_previous) {
            stage1_drive_reset(&g_stage1,vel,heading);
            printf("drivetrain: %s\n",stage1_active?"Stage 1/2/3/4/5 + dynamic body (supplied c=1, p=1; ordinary session lifecycle)":"legacy race-mode physics (drag/drift outside Stage 1)");
            stage1_previous=stage1_active;presentation_snap=1;
        }
        int pf_spawns=0;
        struct { int garage_ready, hud_blocked, front_car, legacy_smoke; } frame_policy={1,0,0,1};
        int player_placed=!g_ride_ready && speed==0 && vel[0]==0 && vel[1]==0;
        starting_car_ready = !g_profile_changed;
        float sim_wheel_scale=g_dbg.wheel_scale>0.05f?g_dbg.wheel_scale:1.0f;
        float car_ride=carprof.ride*sim_wheel_scale;
        frame_policy.front_car = free_run.state != FR_OFF || free_run_setup_held;
        float car_body_ride=body_ride_height(car_ride,car_floor,g_dbg.body_drop+carprof.fender_drop+g_dbg.wheel.hub_body_z);
        /* The dynamic body's origin is the model's: its hubs already stand hub_body_z above it. Only what the fit
           adds beyond that lowers the drawn body. */
        float dynamic_body_drop=fminf(0,car_body_ride-car_ride+g_dbg.wheel.hub_body_z);
        frame_policy.garage_ready &= !g_profile_changed || !strcmp(g_dbg.car_name, carname);
        /* Shops: one site per authored marker effect in the track's STREAM bundle,
           read again only when the track changes. */
        if (strcmp(shop_track, trackname)) {
            snprintf(shop_track, sizeof shop_track, "%s", trackname);
            char path[1024]; long length = 0;
            snprintf(path, sizeof path, "%s/%s.BUN", troot, trackname);
            unsigned char *bundle = n2_read_file(path, &length);
            shop_nsites = bundle ? shop_sites_from_effects(bundle, length, shop_sites, 0, SHOP_MAX_SITES) : 0;
            free(bundle);
            /* the marker particles are defined in the region bundle: STREAML4RA -> L4RA.BUN */
            memset(shop_fx_def, 0, sizeof shop_fx_def);
            const char *stem = strncmp(trackname, "STREAM", 6) ? trackname : trackname + 6;
            snprintf(path, sizeof path, "%s/%s.BUN", troot, stem);
            length = 0; bundle = n2_read_file(path, &length);
            int ndefs = bundle ? shop_fx_defs_from_bundle(bundle, length, shop_fx_def) : 0;
            free(bundle);
            printf("shops: %d sites in %s, %d marker particle definitions\n", shop_nsites, trackname, ndefs);
            for (int i = 0; i < shop_nsites; i++)
                printf("  %s at %.1f,%.1f,%.1f (%d marker parts)\n", shop_kinds[shop_sites[i].kind].label,
                       shop_sites[i].pos[0], shop_sites[i].pos[1], shop_sites[i].pos[2], shop_sites[i].beams);
        }
        frame_policy.garage_ready &= !g_shop_txn;
        /* Garage: the last driven car at start (unless --car chose one), then each car's stored setup
           whenever it loads. */
        int front_car = quick_previewing || quick_ev || g_customizing;
        if (frame_policy.garage_ready && (g_garage_on || front_car || frame_policy.front_car) && g_dbg.car_name[0]) {
            static int start_done; static char loaded_car[32];
            int profile_load = g_profile_changed;
            if (g_profile_changed) { start_done = 1; strcpy(loaded_car, "*"); g_profile_changed = 0; starting_car_ready = 1; }
            if (!start_done && g_dbg.car_list && g_dbg.n_cars > 0) {
                start_done = 1;
                for (int i = 0; !car_opt_set && g_garage.current[0] && i < g_dbg.n_cars; i++)
                    if (!strcmp(g_dbg.car_list[i], g_garage.current) && i != g_dbg.sel_car) { g_shop_want_car = i; break; }
            }
            front_car |= frame_policy.front_car;
            int filter = !front_car ? MM_CARS_CAREER : g_customizing ? MM_CARS_MINE : main_menu_car_filter(main_menu);
            if (free_run.state != FR_OFF || free_run_setup_held) filter = free_run.car_filter;
            int setup = filter == MM_CARS_CAREER ? SETUP_CAREER : filter == MM_CARS_MINE ? SETUP_CUSTOM : SETUP_STOCK;
            if (setup != SETUP_STOCK && !garage_find(setup == SETUP_CUSTOM ? &g_custom : &g_garage, g_dbg.car_name)) setup = SETUP_STOCK;
            if (loaded_car[0] && !strcmp(loaded_car, g_dbg.car_name) && setup != g_fit_setup && pending_car < 0 && g_shop_want_car < 0 &&
                fabsf(PHYS_KMH(speed)) <= 1.0f) {   /* the same car in its other setup: from stock again, dressed below next frame */
                pending_car = selcar; car_reload_force = 1; snprintf(loaded_car, sizeof loaded_car, "?");
            } else if ((strcmp(loaded_car, g_dbg.car_name) || (career_look_pending && pending_car < 0)) && g_shop_want_car < 0) {
                career_look_pending = 0;
                g_fit_setup = setup;
                int first_load = !loaded_car[0];
                snprintf(loaded_car, sizeof loaded_car, "%s", g_dbg.car_name);
                if (!first_load) {   /* another car: its own look, not the previous car's paint and neon */
                    g_dbg.paint_override = 0; g_dbg.neon_on = 0; vinyl_colours_reset();
                    for (int s = 0; s < SPEC_COUNT; s++) spec_set(s, 0);
                    g_dbg.rim_paint = 1; g_dbg.rim_color[0] = .85f; g_dbg.rim_color[1] = .88f; g_dbg.rim_color[2] = .92f;
                    g_dbg.wheel_brand = 0; g_dbg.wheel_style = 1; g_dbg.wheel_reload = 1;
                }
                char key[48], nm[32]; shop_key_text(nm, sizeof nm, g_dbg.car_name); snprintf(key, sizeof key, "CAR/%s", nm);
                int previewing = front_car || (shop_ui_is_open(shop_ui) && !career_owns(&career, key));
                if (!profile_load && !previewing && strcmp(g_garage.current, g_dbg.car_name) && garage_name_ok(g_dbg.car_name)) {
                    snprintf(g_garage.current, sizeof g_garage.current, "%s", g_dbg.car_name);
                    cam_mkdir_parents(g_garage_file); save_notice_report(garage_save(&g_garage, g_garage_file), 1);
                }
                const GarageFit *f = setup == SETUP_STOCK ? NULL : garage_find(setup == SETUP_CUSTOM ? &g_custom : &g_garage, g_dbg.car_name);
                if (f) {
                    g_fit_restore = *f; g_fit_pending = 12;   /* frames: let the car's archives settle first */
                    if (f->wheel_brand >= 0 && f->wheel_brand < g_dbg.wheel_brand_n && f->wheel_style > 0) {
                        g_dbg.wheel_brand = f->wheel_brand; g_dbg.wheel_style = f->wheel_style; g_dbg.wheel_reload = 1; }
                    if (f->paint_on >= 0) { g_dbg.paint_override = f->paint_on; memcpy(g_dbg.paint, f->paint, sizeof g_dbg.paint); }
                    if (f->neon_on >= 0) { g_dbg.neon_on = f->neon_on; memcpy(g_dbg.neon_col, f->neon, sizeof g_dbg.neon_col); }
                    if (f->rim_on >= 0) { g_dbg.rim_paint = f->rim_on; memcpy(g_dbg.rim_color, f->rim, sizeof g_dbg.rim_color); }
                    for (int c = 0; c < 3; c++) if (f->vcol[c] >= 0) g_dbg.vinyl_col[c] = f->vcol[c];
                    if (f->vinyl >= 0) { g_dbg.vinyl_catalog_request = !g_dbg.vinyl_catalog_ready; g_dbg.vinyl_request = f->vinyl; }
                    if (f->engine >= 0) g_dbg.perf_power_level = f->engine;
                    if (f->gearbox >= 0) g_dbg.perf_transmission_level = f->gearbox;
                    spec_tint_load(dataroot);
                    for (int s = 0; s < SPEC_COUNT; s++) if (f->spec[s] >= 0) spec_set(s, f->spec[s]);
                    printf("Garage: restoring %s\n", f->car);
                }
            }
        }
        if (career_on && starting_car_ready && g_dbg.car_name[0] && starting_car_missing) {   /* the car you start with is yours */
            char name[32], key[48]; shop_key_text(name, sizeof name, g_dbg.car_name);
            snprintf(key, sizeof key, "CAR/%s", name);
            if (career_grant(&career, key)) { if (career_writable) cam_mkdir_parents(career_file); save_notice_report(career_writable && career_save(&career, career_file), 1); }
        }
        {
            int roam = free_run.state == FR_OFF && !g_customizing && race_state == 1 && !ai_race && !world.city.race.active && (!shot || shop_open_opt != -3) && !main_menu_is_open(main_menu);
            float ground_pos[3] = { carpos[0], carpos[1], carpos[2] };
            shop_near = roam ? shop_site_near(shop_sites, shop_nsites, ground_pos, SHOP_ENTER_M) : -1;
            race_near = -1;   /* a career race's marker within reach (SHOP-11): its 8 m square and half a car */
            if (career_on) { shop_prices_load(dataroot); career_offers_update(dataroot, &career, &world, trackname); }
            if (career_on && g_chal_read && g_chal.n && !tips_loaded) {
                char path[1024]; long len = 0;
                snprintf(path, sizeof path, "%s/TRACKS/ROUTESL4RA/PathsFreeRoam.bin", dataroot);
                unsigned char *data = n2_read_file(path, &len);
                world_tips_parse(&tips, &g_chal, data, len); free(data); tips_loaded = 1;
            }
            if (career_on && roam && !pause_frame && !quick_ev && g_run < 0 && g_chal_read) {
                int old_owned = career.nowned; int64_t old_money = career.money;
                if (world_tip_collect(&tips, &g_chal, &career, carpos[0], carpos[1]) >= 0) {
                    if (career_writable) cam_mkdir_parents(career_file);
                    if (!career_writable || !career_save(&career, career_file)) {
                        career.nowned = old_owned; career.money = old_money;
                        if (career_writable) fprintf(stderr, "Career: could not write %s\n", career_file);
                    } else g_unread = career_unread(&career);
                }
            }
            for (int i = 0; roam && career_on && shop_near < 0 && i < g_offer_n; i++) {
                float dx = g_offer_pos[i][0] - ground_pos[0], dy = g_offer_pos[i][1] - ground_pos[1];
                if (fabsf(dx) < CAREER_ENGAGE_M && fabsf(dy) < CAREER_ENGAGE_M && fabsf(g_offer_pos[i][2] - ground_pos[2]) < 8.0f) { race_near = i; break; }
            }
            g_star_near = -1;
            for (int i = 0; roam && career_on && g_run < 0 && shop_near < 0 && race_near < 0 && i < g_star_n; i++)
                if (fabsf(g_star_pos[i][0] - ground_pos[0]) < CAREER_ENGAGE_M && fabsf(g_star_pos[i][1] - ground_pos[1]) < CAREER_ENGAGE_M &&
                    fabsf(g_star_pos[i][2] - ground_pos[2]) < 8.0f) { g_star_near = i; break; }
            g_roam_mail = roam && career_on;
            if (roam && career_on && !shop_ui_is_open(shop_ui)) {   /* messages come while driving about */
                static float since; float dt = shot ? 1.0f / 60.0f : (float)fmin(frame_seconds, .1);
                g_roam_seconds += dt; since += dt;
                if (since > 1.0f) {
                    since = 0; int came = career_messages_update(&career);
                    if (came) {
                        if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                        snprintf(g_mail_notice, sizeof g_mail_notice, came > 1 ? "%d new messages: Read SMS key" : "New message: Read SMS key", came);
                        g_mail_notice_until = SDL_GetTicks() + 6000;
                        if (career_writable) { cam_mkdir_parents(career_file); career_save(&career, career_file); }
                    }
                }
            }
            if (g_run >= 0 && !roam && !shop_ui_is_open(shop_ui)) { printf("Career: the drive to %s was left\n", g_chal.c[g_run].name); g_run = -1; }
            if (g_run >= 0 && !g_run_retry && !shop_ui_is_open(shop_ui)) {   /* on the way: the time runs */
                const Challenge *c = &g_chal.c[g_run];
                g_run_left -= shot ? 1.0f / 60.0f : (float)fmin(frame_seconds, .1);
                float far = hypotf(g_run_goal[0] - ground_pos[0], g_run_goal[1] - ground_pos[1]);
                if (far < CHALLENGE_REACH_M && fabsf(g_run_goal[2] - ground_pos[2]) < 12.0f) {
                    printf("Career: %s reached with %.1f s left\n", c->name, g_run_left);
                    if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                    if (c->type == CHALLENGE_SHOWCASE) {
                        career.money += c->pay; career_flag_set(&career, "CHAL", c->hash);
                        if (career_writable) { cam_mkdir_parents(career_file); career_save(&career, career_file); }
                        uint32_t art = 0; static const char *const table[2] = { "SHOWCASE", "FRONTEND" };
                        for (int k = 0; k < 2 && !art; k++) {
                            char path[1024]; long len = 0; snprintf(path, sizeof path, "%s/FRONTEND/MAGAZINES_%s.BIN", dataroot, table[k]);
                            unsigned char *data = n2_read_file(path, &len); art = challenge_cover(data, len, c->title, c->hash >> 8 & 1); free(data);
                        }
                        g_cover = g_run; g_run = -1; g_offer_dirty = 1; g_dbg.gps_n = 0; speed = vel[0] = vel[1] = 0;
                        if (!shop_ui_open_cover(shop_ui, art)) printf("Career: no cover picture for %s\n", c->name);   /* the note follows either way */
                    } else { g_unique_open = g_run; g_run = -1; g_dbg.gps_n = 0; speed = vel[0] = vel[1] = 0; }
                } else if (g_run_left <= 0) {
                    printf("Career: too late for %s, %.0f m short\n", c->name, far);
                    g_run_retry = 1; speed = vel[0] = vel[1] = 0;
                    if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                    shop_ui_open_call(shop_ui, "", "", shop_ui_text(shop_ui, shop_hash("WORLD_CHALLENGE_FAIL"), "You did not get to the target zone on time. ^Do you wish to retry?"));
                }
            }
            if (!roam && !g_customizing && shop_ui_is_open(shop_ui)) shop_ui_close(shop_ui);
            if (career_on && !career_on_loan(&career)) loan_guided = 0;
            else if (career_on && roam && !loan_guided && shop_nsites > 0 && world.city.nav) {   /* the opening: guidance to the nearest car lot */
                float best = 1e30f;
                for (int i = 0; i < shop_nsites; i++) {
                    float dx = shop_sites[i].pos[0] - carpos[0], dy = shop_sites[i].pos[1] - carpos[1];
                    if (shop_sites[i].kind == SHOP_CARLOT && dx*dx + dy*dy < best) {
                        best = dx*dx + dy*dy; g_dbg.gps_want_x = shop_sites[i].pos[0]; g_dbg.gps_want_y = shop_sites[i].pos[1];
                    }
                }
                if (best < 1e30f) { g_dbg.gps_request = 1; printf("Career: borrowed 350Z, guidance to the car lot\n"); }
                loan_guided = 1;
            }
            if (shop_near >= 0 && shop_sites[shop_near].kind == SHOP_GRAPHICS && !g_dbg.vinyl_catalog_ready)
                g_dbg.vinyl_catalog_request = 1;
            /* --shop-open N [--shop-pick M]: the same key presses a player makes. -2 shows only the
               engage dialog, -1 enters the shop, N >= 0 opens category N, M then chooses item M. */
            if (shop_open_opt > -3 && shop_open_opt != -1000 && shop_near >= 0 && !shop_ui_is_open(shop_ui) && g_dbg.wheel_brands) {
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                spec_tint_load(dataroot); shop_prices_load(dataroot);
                g_shop_career = career_on ? &career : NULL;
                if (career_on && g_career_data_ok) {   /* entering a shop finds it (SHOP-03) */
                    if (career_find_shop(&career, &shop_sites[shop_near])) { if (career_writable) cam_mkdir_parents(career_file); save_notice_report(career_writable && career_save(&career, career_file), 1); }
                }
                shop_build(&shop_menu, shop_near, shop_sites[shop_near].kind, &career, career_on);
                if (shop_menu.kind == SHOP_CARLOT || shop_menu.kind == SHOP_GARAGE || shop_menu.kind == SHOP_PERFORMANCE) shop_car_stats(&shop_menu, dataroot);
                shop_ui_open(shop_ui, &shop_menu);
                if (shop_open_opt >= -1) shop_ui_key(shop_ui, SHOP_UI_ACCEPT);
                if (shop_open_opt == -1) for (int k = 0; k < shop_pick_opt; k++) shop_ui_key(shop_ui, SHOP_UI_RIGHT);   /* along the category list */
                if (shop_open_opt >= 0) {
                    int multi = shop_menu.kind != SHOP_CARLOT && shop_menu.ncat > 1;
                    if (multi) { for (int k = 0; k < shop_open_opt; k++) shop_ui_key(shop_ui, SHOP_UI_RIGHT); shop_ui_key(shop_ui, SHOP_UI_ACCEPT); }
                    for (int k = 0; k < shop_pick_opt; k++) shop_ui_key(shop_ui, SHOP_UI_RIGHT);
                    if (shop_pick_opt >= 0) shop_ui_key(shop_ui, SHOP_UI_ACCEPT);
                }
                shop_click_pending = shop_click_opt[0] >= 0 ? 20 : 0;   /* frames: let the bar load first */
                shop_open_opt = -1000;   /* once */
            }
            if (shop_open_opt > -3 && shop_open_opt != -1000 && g_star_near >= 0 && !shop_ui_is_open(shop_ui)) {   /* at a star: the call, and its answer */
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                g_star_call = g_star_near; challenge_call(shop_ui, &g_chal.c[g_star[g_star_call]]);
                if (shop_open_opt >= -1) shop_ui_key(shop_ui, SHOP_UI_ACCEPT);
                shop_open_opt = -1000;   /* once */
            }
            if (shop_open_opt > -3 && shop_open_opt != -1000 && shop_near < 0 && race_near >= 0 && !shop_ui_is_open(shop_ui)) {
                /* beside a career race marker: -2 shows its engage dialog, -1 and up accept it */
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                career_race_call(shop_ui, &g_career_data.ev[g_offer_ev[race_near]], world_event_caption(&world.city, g_offer_world[race_near], g_career_data.ev[g_offer_ev[race_near]].name));
                g_career_race_ev = g_offer_ev[race_near];
                if (shop_open_opt >= -1) shop_ui_key(shop_ui, SHOP_UI_ACCEPT);
                shop_open_opt = -1000;   /* once */
            }
            static char notice[64];
            shop_notice = SDL_GetTicks() < g_mail_notice_until ? g_mail_notice : NULL;
            if (shop_near >= 0 && !shop_ui_is_open(shop_ui)) {
                snprintf(notice, sizeof notice, fabsf(g_dbg.kmh) < 3.0f ? "Enter Race key: %s" : "Stop to enter: %s",
                         shop_kinds[shop_sites[shop_near].kind].label);
                shop_notice = notice;
            } else if (g_star_near >= 0 && !shop_ui_is_open(shop_ui)) {
                snprintf(notice, sizeof notice, fabsf(g_dbg.kmh) < 3.0f ? "Enter Race key: %s" : "Stop for the call: %s", g_chal.c[g_star[g_star_near]].type == CHALLENGE_SHOWCASE ? "photographer" : "unique part");
                shop_notice = notice;
            } else if (race_near >= 0 && race_near < g_offer_n && !shop_ui_is_open(shop_ui)) {
                snprintf(notice, sizeof notice, fabsf(g_dbg.kmh) < 3.0f ? "Enter Race key: %.40s" : "Stop to enter: %.40s",
                         world_event_caption(&world.city, g_offer_world[race_near], g_career_data.ev[g_offer_ev[race_near]].name));
                shop_notice = notice;
            }
        }
        if (shop_ui_inside(shop_ui) && shop_menu.kind == SHOP_GARAGE)
            shop_ui_dyno_car(shop_ui, g_dbg.car_name, g_vehicle_source_valid ? g_vehicle_source.torque : NULL,
                             g_vehicle_source.torque_gain, g_vehicle_source.idle_rpm,
                             g_vehicle_source.limiter_rpm, g_dbg.perf_power_level);
        /* Car lot and safe house: the car under the cursor is the car on the turntable. Leaving
           without buying or selecting it brings back the car you came in with. */
        {
            static int entry_car = -1, was_open;
            int open = shop_ui_is_open(shop_ui) && shop_menu.open && (shop_menu.kind == SHOP_CARLOT || shop_menu.kind == SHOP_GARAGE);
            if (open && !was_open) { entry_car = g_dbg.sel_car; g_shop_car_committed = entry_car; g_shop_car_chosen = 0; }
            if (open) {
                int f = shop_ui_focus_item(shop_ui);
                if (f >= 0 && shop_menu.item[f].action == SHOP_DO_CAR && shop_menu.item[f].a != g_dbg.sel_car && g_shop_want_car < 0)
                    g_shop_want_car = shop_menu.item[f].a;
            } else if (was_open) {
                int restore = shop_car_on_close(entry_car, g_shop_car_chosen, g_shop_car_committed, g_dbg.sel_car, g_shop_want_car);
                if (restore >= 0) g_shop_want_car = restore;
            }
            if (!open && was_open) g_shop_car_chosen = 0;
            was_open = open;
        }
        /* Quick Race: start once its region is loaded; after the result, or a quit, put the career's car back
           where it stood and show the track list again. Nothing is recorded in the career. */
        if (free_run.state != FR_OFF && free_run.state != FR_DRIVING && free_run.state != FR_RECOVERY) {
            FrAction next = free_run_step(&free_run, seltrack, selcar, pending_track, pending_car,
                g_fit_pending || g_shop_want_car >= 0 || car_reload_force || g_dbg.wheel_reload ||
                g_dbg.vinyl_request >= 0 || g_dbg.vinyl_catalog_request ||
                g_dbg.body_kit_request >= 0 || g_dbg.mod_request_slot >= 0,
                world2 && ncar > 0 && selcar >= 0 && selcar < ncars);
            if (next == FR_SWITCH_TRACK) pending_track = free_run.state == FR_TRACK ? free_run.target_track : free_run.home_track;
            else if (next == FR_SWITCH_CAR) pending_car = free_run.car;
            else if (next == FR_ENTER) {
                if (free_run_enter(&world, &ai_race, &race_prepare_pending, &race_state, &racetimer,
                                   &speed, vel, &g_ride_ready, &sim_reset)) {
                    p_lap = p_prev = 0; g_dbg.gps_n = 0;
                    stage1_drive_reset(&g_stage1, vel, heading);
                    memcpy(ais, ai_templates, sizeof ai_templates);
                    if (ncirc) load_roaming_circuit(dataroot, circlist[selcirc], &scene, &aipath, ais, carpos, &start_idx);
                    nai = ai_traffic_spawn(&roam_roads, &traffic_world, ais, traffic_routes, carpos, heading);
                    main_menu_free_run_result(main_menu, 1);
                } else { free_run_failed = 1; free_run_return(&free_run); }
            } else if (next == FR_FAILED) {
                fprintf(stderr, "Free Run: track or car unavailable\n");
                free_run_failed = 1; free_run_return(&free_run);
            } else if (next == FR_RETURNED || next == FR_RETURN_FAILED) {
                if (next == FR_RETURNED) {
                    memcpy(carpos, free_run.home_pos, sizeof carpos); heading = free_run.home_heading;
                    g_ride_ready = 0; stage1_drive_reset(&g_stage1, vel, heading); sim_reset = 1;
                } else fprintf(stderr, "Free Run: could not restore the previous track or car\n");
                if (next == FR_RETURNED) { free_run_restore_career(&free_run, &career_on); loan_guided = 0; }   /* the way to the car lot is shown again */
                if (free_run_failed) main_menu_free_run_result(main_menu, 0);
                else menu_reopen = MM_MAIN;
                free_run_failed = 0;
            }
        }
        if (quick_wait && pending_track < 0) { quick_wait = 0; quick_end = 1; }   /* the scene could not be loaded */
        if (quick_start) {
            quick_start = 0;
            int wi = -1; for (int k = 0; k < world.city.nev; k++) if (world.city.ev[k].id == quick_ev) wi = k;
            if (wi >= 0 && world_race_start_way(&world, troot, wi, quick_race.laps + 1, quick_race.reverse && event_reversible(troot, trackname, quick_ev)) > 0) {
                race_place_on_grid(&world, &scene, carpos, &heading);
                race_prepare_pending = 1; ai_race = 1; nai = 0;
                race_state = 0; racetimer = 0; speed = vel[0] = vel[1] = 0; g_ride_ready = 0; sim_reset = 1;
                gps_guide_cancel(gps_guide, &g_dbg);
                stage1_drive_reset(&g_stage1, vel, heading);
                printf("Quick Race: %d started in %s\n", quick_ev, trackname);
            } else { fprintf(stderr, "Quick Race: %d could not start in %s\n", quick_ev, trackname); quick_end = 1; }
        }
        if (quick_ev && world.city.race.active && race_state == 2 &&
            host_return_ready(&return_policy,racetimer,(int)(5 * PHYS_TICKRATE))) quick_end = 1;
        if (quick_end) {
            lp_stop(&g_cx);
            menu_reopen = quick_end == 2 ? MM_MAIN : MM_QR_TRACK;   /* 2: Quit to Main Menu */
            quick_end = 0; quick_ev = 0;
            world_race_stop(&world); world_set_mode(&world, MODE_FREEROAM, -1);
            ai_race = 0; race_prepare_pending = 0; race_state = 1; racetimer = 0; nai = 0;
            speed = vel[0] = vel[1] = 0; stage1_drive_reset(&g_stage1, vel, heading); sim_reset = 1;
            if (quick_home_track[0] && strcmp(trackname, quick_home_track)) {
                for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], quick_home_track)) pending_track = k;
                memcpy(g_career_return_pos, quick_home_pos, sizeof g_career_return_pos); g_career_return_heading = quick_home_heading;
                g_career_return_pending = 1;
            } else { memcpy(carpos, quick_home_pos, sizeof carpos); heading = quick_home_heading; g_ride_ready = 0; }
            printf("Quick Race: over\n");
        }
        /* Settle against the old career before menu actions can replace it. A part still on its way when a shop
           of Customize is left settles on a later frame, into the car's Customize setup. */
        shop_settle(&shop_menu, shop_ui, &career, career_writable, career_file);
        if (g_customizing && !shop_ui_is_open(shop_ui)) {   /* out of a shop of Customize: choose another */
            g_customizing = 0;
            if (menu_reopen < 0) menu_reopen = MM_CUST_SHOP;
        }
        /* The front end: opened at start and by Quit to Main Menu; Resume Career goes back to the
           city where the car stands, Start New Career begins again from an empty career and garage
           with the stock car at the start of the city. */
        {
            static float boot_pos[3], boot_heading; static char boot_track[64];
            if (!boot_track[0] && trackname) {
                memcpy(boot_pos, carpos, sizeof boot_pos); boot_heading = heading;
                snprintf(boot_track, sizeof boot_track, "%s", trackname);
            }
            if (menu_reopen >= 0 && !menu_failed) {
                gps_guide_cancel(gps_guide, &g_dbg);
                if (!main_menu) main_menu = main_menu_create(dataroot);
                if (!main_menu_available(main_menu)) {
                    menu_failed = 1;
                    fprintf(stderr, "main menu: %s; starting in free roam\n", main_menu_status(main_menu));
                } else {
                    if (shop_ui_is_open(shop_ui)) shop_ui_close(shop_ui);
                    int first = menu_reopen > MM_CUST_SHOP ? MM_MAIN : menu_reopen;
                    if (nquick_track < 0) {   /* the tracks of every installed region, and the player's cars */
                        nquick_track = 0;
                        shop_prices_load(dataroot);
                        for (int id = 4000; id < 5000 && nquick_track < (int)(sizeof quick_track / sizeof quick_track[0]); id++) {
                            N2EventInfo info; char region[64];
                            if (!g_gdata || !n2_event_info(g_gdata, g_glen, id, &info) || info.kind == N2_RACE_UNKNOWN || info.length <= 0) continue;
                            if (!event_region(troot, tracklist, ntrack, id, region, sizeof region)) continue;
                            quick_track[nquick_track++] = (MmTrack){ id, info.kind, info.length,
                                event_circuit(troot, region, id), race_has_traffic(info.kind, info.downhill), event_reversible(troot, region, id), { "", "" } };
                        }
                        static ShopMenu all; shop_menu_begin(&all, 0, SHOP_CARLOT); shop_menu_category(&all, "Cars");
                        for (int k = 0; k < ncars && nquick_car < 256; k++) {
                            if (!car_is_player(carlist[k])) continue;
                            shop_menu_item(&all, carlist[k], "", SHOP_DO_CAR, k, 0, 0); quick_car_index[nquick_car++] = k;
                        }
                        g_dbg.car_list = carlist; g_dbg.n_cars = ncars;
                        shop_car_stats(&all, dataroot);
                        nquick_car = all.nitem < nquick_car ? all.nitem : nquick_car;
                        for (int k = 0; k < nquick_car; k++) {
                            snprintf(quick_car[k].name, sizeof quick_car[k].name, "%s", carlist[quick_car_index[k]]);
                            memcpy(quick_car[k].stat, all.item[k].stat, sizeof quick_car[k].stat); quick_car[k].has_stat = all.item[k].has_stat;
                        }
                        printf("Quick Race: %d tracks, %d cars\n", nquick_track, nquick_car);
                    }
                    int first_car = 0; for (int k = 0; k < nquick_car; k++) if (quick_car_index[k] == selcar) first_car = k;
                    for (int k = 0; k < 2 * nquick_track; k++) {
                        double best = lap_record(&laps, quick_track[k/2].id + (k & 1) * LAP_BACKWARD); char text[64] = "";
                        if (best > 0) hud_race_time(best, text);
                        snprintf(quick_track[k/2].best[k & 1], sizeof quick_track[0].best[0], "%.15s", text);
                    }
                    main_menu_set_profiles(main_menu, profiles_on ? &profiles : NULL);
                    quick_car_flags(quick_car, nquick_car, &career, career_on);
                    main_menu_set_quick_race(main_menu, quick_track, nquick_track, quick_car, nquick_car, first_car);
                    main_menu_set_race(main_menu, &quick_race);
                    main_menu_open(main_menu, (MmScreen)first, (free_run.state == FR_RECOVERY ? free_run.career : career_on) && (career_saved || career.nevents > 0));
                    menu_screen_opt = -1;
                    printf("main menu: open\n");
                }
            }
            menu_reopen = -1;
            static int menu_key_wait = 10;
            if (menu_keys_opt && *menu_keys_opt && (main_menu_is_open(main_menu) || g_customizing) && --menu_key_wait <= 0) {
                char c = *menu_keys_opt++; menu_key_wait = 10;
                static const char names[] = "lrudebk";   /* k: delete */
                static const int mm[7] = { MM_LEFT, MM_RIGHT, MM_UP, MM_DOWN, MM_ACCEPT, MM_BACK, MM_DELETE };
                static const SDL_Keycode sym[7] = { SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RETURN, SDLK_ESCAPE, SDLK_DELETE };
                const char *at = strchr(names, c);
                if (at && pause_menu_is_open(pause_menu)) {   /* the option screens */
                    SDL_Event ke; memset(&ke, 0, sizeof ke);
                    ke.type = SDL_KEYDOWN; ke.key.state = SDL_PRESSED; ke.key.keysym.sym = sym[at - names];
                    ke.key.keysym.scancode = SDL_GetScancodeFromKey(sym[at - names]);
                    pause_menu_event(pause_menu, &ke, win);
                } else if (at && g_customizing) shop_ui_key(shop_ui, mm[at - names]);   /* the same six keys, in the same order */
                else if (at) main_menu_key(main_menu, mm[at - names]);
            }
            MmAction act = main_menu_update(main_menu, shot ? 1.0f/60.0f : (float)fmin(frame_seconds, .1));
            /* Quick Race's car select: the car under the cursor stands on the turntable; leaving it without a race
               brings the career's car back */
            int shown_car = main_menu_car(main_menu);
            if (shown_car >= 0) shown_car = quick_car_index[shown_car];
            if (free_run.state == FR_OFF && (shown_car >= 0 || act == MM_QUICK_RACE || act == MM_CUSTOMIZE ||
                act == MM_RESUME_CAREER || act == MM_NEW_CAREER)) free_run_setup_held = 0;
            if (shown_car >= 0 && free_run.state == FR_OFF) {
                if (!quick_previewing) { quick_previewing = 1; quick_home_car = selcar; }
                if (shown_car != selcar) pending_car = shown_car;
            } else if (quick_previewing && free_run.state == FR_OFF && !quick_ev && !g_customizing && act != MM_QUICK_RACE && act != MM_CUSTOMIZE && act != MM_FREE_RUN) {
                if (quick_home_car >= 0 && quick_home_car != selcar) pending_car = quick_home_car;
                else quick_previewing = 0;
            }
            /* One visibility owner across shop, Customize and front-end transitions. */
            int want_cursor = main_menu_is_open(main_menu) || act == MM_CUSTOMIZE || g_customizing || shop_ui_inside(shop_ui);
            if (want_cursor && !menu_cursor_shown) SDL_SetRelativeMouseMode(SDL_FALSE);
            shop_cursor_update(want_cursor, &menu_cursor_shown, &menu_cursor_before);
            if (main_menu_shop(main_menu) == SHOP_GRAPHICS && main_menu_is_open(main_menu) && shown_car == selcar && !g_dbg.vinyl_catalog_ready)
                g_dbg.vinyl_catalog_request = 1;   /* the Graphics Shop lists this car's vinyls */
            if (free_run.state == FR_RECOVERY && (act == MM_QUICK_RACE || act == MM_CUSTOMIZE ||
                act == MM_RESUME_CAREER || act == MM_NEW_CAREER)) {
                fprintf(stderr, "Free Run: restore the previous car and track before continuing\n");
                menu_reopen = MM_QR_MODE; act = MM_NONE;
            }
            if (act == MM_DELETE_CAR && main_menu_car(main_menu) >= 0) {
                const char *name = quick_car[main_menu_car(main_menu)].name;
                if (g_shop_txn && g_shop_txn_custom && !strcmp(g_shop_txn_car, name)) shop_cancel();
                custom_delete(name);
                printf("Customize: %s deleted\n", name);
            }
            if (act == MM_PROFILE_LOAD || act == MM_PROFILE_CREATE || act == MM_PROFILE_DELETE) {
                const char *name = main_menu_profile_name(main_menu);
                if (profiles_on && act == MM_PROFILE_CREATE) cam_mkdir_parents(career_file);
                ChBinding binding = { &career, &g_garage, &laps, &g_cx, career_file, g_garage_file, laps_file, &career_saved, &g_custom, g_custom_file };
                int operation = act == MM_PROFILE_CREATE ? CH_CREATE : act == MM_PROFILE_DELETE ? CH_DELETE : CH_LOAD;
                int ok = profiles_on && ch_change(&profiles, name, operation, &binding);
                if (ok && act != MM_PROFILE_DELETE) {
                    career_writable = g_garage_on = g_custom_on = 1;
                    quick_car_flags(quick_car, nquick_car, &career, career_on);
                    main_menu_cars_changed(main_menu);
                    laps_writable = 1;
                    g_fit_pending = 0; g_profile_changed = 1; car_reload_force = 1;
                    speed = vel[0] = vel[1] = 0; sim_reset = 1;
                    pending_car = selcar; g_shop_want_car = -1;
                    for (int k = 0; k < ncars; k++)
                        if (!strcmp(carlist[k], g_garage.current)) pending_car = k;
                    g_shop_txn = g_shop_txn_buy = g_shop_txn_result = g_shop_car_chosen = 0;
                    g_dbg.wheel_brand = 0; g_dbg.wheel_style = 1; g_dbg.wheel_reload = 1;
                    g_offer_dirty = 1; g_career_race_ev = g_career_switch_ev = -1; g_career_return_pending = g_career_away = 0;
                    career_recorded = career_pay = career_race_live = 0; g_dbg.gps_n = 0;
                    quick_previewing = 0; quick_home_car = -1;
                    loan_car = -1; loan_guided = 0; memset(&lap_timer, 0, sizeof lap_timer);
                    for (int k = 0; k < nquick_track * 2; k++) {   /* forward and backward, as when the tracks were listed */
                        char text[64] = ""; double best = lap_record(&laps, quick_track[k/2].id + (k & 1) * LAP_BACKWARD);
                        if (best > 0) hud_race_time(best, text);
                        snprintf(quick_track[k/2].best[k & 1], sizeof quick_track[0].best[0], "%.15s", text);
                    }
                }
                main_menu_profile_result(main_menu, ok, career_saved);
            }
            static int owned_seen = -1, custom_seen = -1;   /* the starting car is granted after the menu has opened */
            if (main_menu_is_open(main_menu) && (career.nowned != owned_seen || g_custom.n != custom_seen)) {
                owned_seen = career.nowned; custom_seen = g_custom.n;
                quick_car_flags(quick_car, nquick_car, &career, career_on);
                main_menu_cars_changed(main_menu);
            }
            if (act == MM_QUIT) { printf("main menu: Quit Game confirmed\n"); running = 0; }
            else if (act == MM_OPEN_OPTIONS) {   /* the pause menu's option screens, from the front-end hub */
                if (!pause_menu) pause_menu = pause_menu_build(dataroot, &opt_gfx, &opt_caps, &opt_store, &opt_store_open);
                if (pause_menu) { pause_menu_set_mouse_look(pause_menu, &gc.settings.mouse_look); pause_menu_set_camera(pause_menu, &gc.settings.opt[0]); window_sizes(win); pause_menu_set_resolution(pause_menu, &g_size.row); }
                if (!pause_menu_open_options(pause_menu)) {
                    fprintf(stderr, "main menu: Options unavailable (%s)\n", pause_menu_status(pause_menu));
                    main_menu_options_done(main_menu);
                }
            }
            else if (act == MM_CUSTOMIZE) {   /* the shop's own screens and room, with everything open and free */
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                spec_tint_load(dataroot); shop_prices_load(dataroot);
                g_customizing = 1; g_shop_career = NULL;
                shop_build(&shop_menu, -1, main_menu_shop(main_menu), &career, 0);
                shop_menu.free = 1;
                if (shop_menu.kind == SHOP_PERFORMANCE) shop_car_stats(&shop_menu, dataroot);
                shop_ui_open(shop_ui, &shop_menu); shop_ui_key(shop_ui, SHOP_UI_ACCEPT);   /* no engage dialog: it was just chosen */
                printf("Customize: %s in %s\n", carname, shop_kinds[shop_menu.kind].label);
            }
            else if (act == MM_FREE_RUN) {
                int ti = -1; for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], "STREAML4RA")) ti = k;
                if (free_run.state == FR_RECOVERY) {
                    free_run.target_track = ti; free_run.state = FR_TRACK; free_run.requested = 0;
                } else {
                    int chosen = main_menu_quick_car(main_menu);
                    int filter = main_menu_quick_car_filter(main_menu);
                    int car = free_run_selected_car(quick_car_index, nquick_car, chosen, selcar);
                    free_run_begin(&free_run, ti, seltrack, car, filter, &career_on, carpos, heading);
                    pending_car = car != selcar || car_reload_force ? car : -1;
                }
                career_on = 0; free_run_failed = 0; free_run_setup_held = 1; quick_previewing = 0;
                quick_ev = quick_wait = quick_start = quick_end = 0;
                g_career_switch_ev = g_career_race_ev = -1; career_race_live = 0;
                g_career_away = g_career_return_pending = 0;
                outrun_slot = outrun_offer = -1; outrun_challenge = 0;
                outrun_until = outrun_notice_until = 0; outrun_notice = NULL;
                shop_near = race_near = -1; g_shop_career = NULL;
                if (shop_ui_is_open(shop_ui)) shop_ui_close(shop_ui);
                free_run_stop(&world, &ai_race, &race_prepare_pending, &race_state, &racetimer,
                              &speed, vel, &g_ride_ready, &sim_reset);
                stage1_drive_reset(&g_stage1, vel, heading);
                free_run_hold_frame(&player_placed, &sim_steps);
                nai = 0;
            }
            else if (act == MM_QUICK_RACE) {
                char region[64] = ""; int ti = -1;
                quick_ev = main_menu_track(main_menu); quick_wait = quick_start = 0;
                memcpy(quick_home_pos, carpos, sizeof quick_home_pos); quick_home_heading = heading;
                snprintf(quick_home_track, sizeof quick_home_track, "%s", trackname);
                if (event_region(troot, tracklist, ntrack, quick_ev, region, sizeof region))
                    for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], region)) ti = k;
                printf("Quick Race: track %d in %s, %s\n", quick_ev, region, carname);
                if (ti < 0) quick_end = 1;
                else if (!strcmp(region, trackname)) quick_start = 1;
                else { pending_track = ti; quick_wait = 1; }
            }
            else if (act == MM_OPTIONS_BACK && pause_menu_is_open(pause_menu)) {   /* the bar's Back: the key's way */
                SDL_Event ke; memset(&ke, 0, sizeof ke);
                ke.type = SDL_KEYDOWN; ke.key.state = SDL_PRESSED;
                ke.key.keysym.sym = SDLK_ESCAPE; ke.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
                pause_menu_event(pause_menu, &ke, win);
            }
            else if (act == MM_RESUME_CAREER) printf("main menu: Resume Career ($%lld, %d events won)\n", (long long)career.money, career_wins(&career));
            else if (act == MM_NEW_CAREER) {
                shop_cancel();
                g_fit_pending = 0;
                career_new(&career);
                loan_car = -1; loan_guided = 0;   /* the opening: Rachel's 350Z, until a car is chosen at a car lot (CAR-05) */
                for (int k = 0; k < ncars; k++) if (!strcmp(carlist[k], CAREER_LOAN_CAR)) loan_car = k;
                if (loan_car >= 0) career_grant(&career, CAREER_LOAN_KEY);
                host_career_start(&career_start,&career,career_file,career_on,career_writable,&career_saved);
                if (g_garage_on) { garage_new(&g_garage);
                    if (loan_car >= 0) { snprintf(g_garage.current, sizeof g_garage.current, "%s", CAREER_LOAN_CAR); loan_car_look(dataroot, &g_garage); }
                    cam_mkdir_parents(g_garage_file); save_notice_report(garage_save(&g_garage, g_garage_file), 1); }
                else if (career_on) save_notice_report(0, 1);
                g_offer_dirty = 1; g_career_race_ev = -1;
                gps_guide_cancel(gps_guide, &g_dbg);
                menu_stock_pending = 1;   /* the car goes back to stock */
                if (strcmp(trackname, boot_track)) {   /* the city it started in */
                    for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], boot_track)) pending_track = k;
                    memcpy(g_career_return_pos, boot_pos, sizeof g_career_return_pos); g_career_return_heading = boot_heading;
                    g_career_return_pending = 1; g_career_away = 0;
                } else {
                    memcpy(carpos, boot_pos, sizeof carpos); heading = boot_heading; g_ride_ready = 0;
                    vel[0] = vel[1] = 0; speed = 0; stage1_drive_reset(&g_stage1, vel, heading); sim_reset = 1;
                }
                printf("main menu: Start New Career\n");
            }
            if (menu_stock_pending) {   /* a new career's car: its own stock look, rims, parts and performance */
                menu_stock_pending = 0;
                g_dbg.paint_override = 0; g_dbg.neon_on = 0; vinyl_colours_reset();
                for (int sp = 0; sp < SPEC_COUNT; sp++) spec_set(sp, 0);
                g_dbg.rim_paint = 1; g_dbg.rim_color[0] = .85f; g_dbg.rim_color[1] = .88f; g_dbg.rim_color[2] = .92f;
                g_dbg.wheel_brand = 0; g_dbg.wheel_style = 1; g_dbg.wheel_reload = 1;
                pending_car = loan_car >= 0 ? loan_car : selcar; car_reload_force = 1;
                career_look_pending = 1;   /* and, once loaded, what the garage holds for it */
            }
        }
        if (shop_ui_is_open(shop_ui)) {   /* the shop screens: a choice buys and installs */
            g_shop_career = g_customizing ? NULL : &career;
            if (shop_click_pending > 0) {
                --shop_click_pending;
                if (shop_click_pending == 0) shop_ui_pointer(shop_ui, shop_click_opt[0], shop_click_opt[1], 1);
                if (shop_click_pending == 0 && shop_click_opt[2] >= 0) {   /* the second click 20 frames later */
                    shop_click_opt[0] = shop_click_opt[2]; shop_click_opt[1] = shop_click_opt[3]; shop_click_opt[2] = -1; shop_click_pending = 20; }
            }
            int pick = shop_ui_update(shop_ui, shot ? 1.0f/60.0f : (float)fmin(frame_seconds, .1), career.money, g_customizing ? NULL : shop_owned, shop_item_fitted);
            if (shop_ui_take_quit(shop_ui)) {   /* "Quit to Main Menu?" OK: the main menu, or the end without one */
                printf("SHOP: Quit Game confirmed\n");
                if (menu_opt && !menu_failed) { shop_ui_close(shop_ui); menu_reopen = MM_MAIN; }
                else running = 0;
            }
            {   /* Visibility is handled by the shared owner above. */
            }
            if (pick >= 0 && !g_shop_txn && shop_menu.item[pick].action == SHOP_DO_SPONSOR) {
                char text[160]; g_sponsor_pick = shop_menu.item[pick].a;
                challenge_fill(shop_ui_text(shop_ui, shop_hash("SPONSOR_ACCEPT"), "Want to sign on with %s?"), shop_menu.item[pick].label, text, sizeof text);
                shop_ui_close(shop_ui);
                shop_ui_open_call(shop_ui, "", shop_ui_text(shop_ui, shop_hash("SPONSORSHIPS_TITLE"), "Sponsorships"), text);
                pick = -1;
            }
            if (pick >= 0 && !g_shop_txn) {
                int chosen_before = g_shop_car_chosen; g_shop_car_chosen = 0;
                shop_choose(&shop_menu, pick, &career, career_on && !g_customizing, career_writable, career_file);
                if (!g_shop_txn) challenge_reward_taken(&shop_menu, &shop_menu.item[pick], &career, career_writable, career_file);
                const ShopItem *chosen = &shop_menu.item[pick];
                if (!g_shop_car_chosen) g_shop_car_chosen = chosen_before;   /* nothing changed hands this time */
                else if (chosen->action == SHOP_DO_CAR) {
                    int promised = shop_menu.kind == SHOP_CARLOT && !shop_menu.first_car && chosen->key[0] && !career_owns(&career, chosen->key) ? career_free_car(&career) : 0;
                    if (promised && career_grant(&career, chosen->key)) {   /* the sponsor's car */
                        char car_key[24]; snprintf(car_key, sizeof car_key, "FREECAR/%d", promised); career_revoke(&career, car_key);
                        if (career_writable) { cam_mkdir_parents(career_file); career_save(&career, career_file); }
                        shop_menu.open = 0;   /* the others cost money again */
                        printf("Career: sponsor car %s\n", chosen->label);
                    }
                    if (shop_menu.first_car && career_choose_first_car(&career, chosen->key)) {   /* Rachel's car goes back */
                        garage_remove(&g_garage, CAREER_LOAN_CAR);   /* a 350Z bought later is a stock one */
                        if (career_writable) cam_mkdir_parents(career_file);
                        save_notice_report(career_writable && career_save(&career, career_file), 1);
                        shop_menu.open = 0;
                        printf("Career: first car %s\n", chosen->label);
                    }
                    /* the car to start with next time; it was only being previewed when it was loaded */
                    if (!g_garage_on && career_on) save_notice_report(0, 1);
                    if (g_garage_on && garage_name_ok(chosen->label) && strcmp(g_garage.current, chosen->label)) {
                        snprintf(g_garage.current, sizeof g_garage.current, "%s", chosen->label);
                        cam_mkdir_parents(g_garage_file); save_notice_report(garage_save(&g_garage, g_garage_file), 1);
                    }
                }
                shop_ui_notice(shop_ui, shop_menu.message);
                if (!shop_menu.open) shop_ui_close(shop_ui);
            }
        }
        {
            int read = shop_ui_take_read(shop_ui);
            if (read >= 0 && read < g_mail_n && !career_flag(&career, "READ", g_mail_hash[read])) {
                career_flag_set(&career, "READ", g_mail_hash[read]); g_mail[read].unread = 0; g_mail_notice_until = 0; g_unread = career_unread(&career);
                if (career_writable) { cam_mkdir_parents(career_file); career_save(&career, career_file); }
            }
        }
        if ((g_star_call >= 0 || g_run_retry) && !shop_ui_is_open(shop_ui)) {   /* the call, or the question after a late arrival, is answered */
            int yes = shop_ui_take_race(shop_ui), c = g_run_retry ? g_run : g_star[g_star_call]; float road[2], pos[3];
            if (yes && c >= 0 && challenge_place(&g_chal.c[c], g_place_data, g_place_len, g_run_goal, road)) {
                if (g_run_retry && shop_event_place(g_place_data, g_place_len, g_chal.c[c].start, pos, road)) {   /* from the star again */
                    memcpy(carpos, pos, sizeof carpos); race_state = 1; speed = vel[0] = vel[1] = 0; g_ride_ready = 0; sim_reset = 1;
                    heading = atan2f(road[1] - pos[1], road[0] - pos[0]);
                }
                g_run = c; g_run_left = (float)g_chal.c[c].seconds; g_run_far = hypotf(g_run_goal[0] - carpos[0], g_run_goal[1] - carpos[1]);
                g_dbg.gps_want_x = g_run_goal[0]; g_dbg.gps_want_y = g_run_goal[1]; g_dbg.gps_request = 1;
                printf("Career: %s, %d s to (%.0f, %.0f)\n", g_chal.c[c].name, g_chal.c[c].seconds, g_run_goal[0], g_run_goal[1]);
            } else g_run = -1;
            g_star_call = -1; g_run_retry = 0;
        }
        if (g_cover >= 0 && !shop_ui_is_open(shop_ui)) {   /* the picture is taken: what it brings */
            const Challenge *c = &g_chal.c[g_cover]; char text[400], title[96]; g_cover = -1;
            snprintf(title, sizeof title, "%s", shop_ui_text(shop_ui, text_key_more(c->title, "_TITLE"), "Magazine cover"));
            snprintf(text, sizeof text, "%s^^%s: $%d", shop_ui_text(shop_ui, text_key_more(c->title, "_BODY"), "Magazine cover awarded!"),
                     shop_ui_text(shop_ui, shop_hash("HUD_MAGAZINE_REWARD"), "Bank Reward for Magazine"), c->pay);
            shop_ui_open_note(shop_ui, title, shop_ui_text(shop_ui, shop_hash("MAGAZINES_TITLE"), "Magazines"), text);
        }
        if (g_sponsor_pick >= 0 && !shop_ui_is_open(shop_ui)) {   /* "Want to sign on with ...?" is answered */
            const CareerSponsor *s = &g_chal.sponsor[g_sponsor_pick];
            if (shop_ui_take_race(shop_ui)) {
                char key[32]; snprintf(key, sizeof key, "SPONSOR/%d/%08x", s->stage, s->hash);
                if (career_grant(&career, key)) career.money += s->bonus;
                if (career_writable) { cam_mkdir_parents(career_file); career_save(&career, career_file); }
                g_offer_dirty = 1; printf("Career: signed with %s, $%d now and $%d for each URL win\n", s->name, s->bonus, s->per_win);
            } else g_sponsor_ask = 1;   /* back to the list */
            g_sponsor_pick = -1;
        }
        if (career_on && g_roam_mail && g_run < 0 && g_unique_open < 0 && g_star_near < 0 && race_near < 0 && shop_near < 0 && !career_on_loan(&career) && !shop_ui_is_open(shop_ui) && !pause_menu_is_open(pause_menu) && fabsf(g_dbg.kmh) < 3.0f) {
            /* at the first standstill; left without one, again at the next after driving on */
            int due = g_sponsor_ask ? career_sponsor_due(&career) : 0;
            if (due) {
                if (!shop_ui) shop_ui = shop_ui_create(dataroot);
                shop_prices_load(dataroot); g_sponsor_ask = 0;
                if (career_sponsor_menu(&shop_menu, shop_ui, due)) {
                    shop_ui_open(shop_ui, &shop_menu); shop_ui_key(shop_ui, SHOP_UI_ACCEPT);
                    printf("Career: stage %d: %d sponsors to choose from\n", due, shop_menu.nitem);
                }
            }
        } else if (career_on && g_roam_mail && fabsf(g_dbg.kmh) > 60.0f) g_sponsor_ask = 1;
        if (g_unique_open >= 0) {   /* at the shop in time: its unique parts, one to keep */
            const Challenge *c = &g_chal.c[g_unique_open]; int site = shop_near;
            for (int i = 0; site < 0 && i < shop_nsites; i++)
                if (hypotf(shop_sites[i].pos[0] - g_run_goal[0], shop_sites[i].pos[1] - g_run_goal[1]) < 25.0f) site = i;
            if (!shop_ui) shop_ui = shop_ui_create(dataroot);
            spec_tint_load(dataroot); shop_prices_load(dataroot); g_shop_career = &career;
            int kind = c->reward[0] == 62 ? SHOP_GRAPHICS : c->type == CHALLENGE_PERF ? SHOP_PERFORMANCE : SHOP_BODY, have = 0;
            if (kind == SHOP_GRAPHICS && !g_dbg.vinyl_catalog_ready) g_dbg.vinyl_catalog_request = 1;   /* loaded within a frame or two */
            else {
                if (site >= 0) {
                    shop_build(&shop_menu, site, kind, &career, 1);
                    have = c->type == CHALLENGE_PERF ? shop_keep_perf(&shop_menu, &career) : shop_keep_uniques(&shop_menu, c->reward[0]);
                }
                if (have) {
                    shop_ui_open(shop_ui, &shop_menu); shop_ui_key(shop_ui, SHOP_UI_ACCEPT);
                    g_unique_menu = g_unique_open; printf("Career: %d unique parts to choose from\n", have);
                } else {   /* an SUV has no wide bodies, a finished car nothing left to give */
                    career_flag_set(&career, "CHAL", c->hash); career.money += 500; g_offer_dirty = 1;
                    if (career_writable) { cam_mkdir_parents(career_file); career_save(&career, career_file); }
                    printf("Career: no unique part for this car, $500 instead\n");
                }
                g_unique_open = -1;
            }
        }
        if (g_unique_menu >= 0 && !shop_ui_is_open(shop_ui) && !g_shop_txn) g_unique_menu = -1;   /* left without one: the star stays */
        if (shop_ui && shop_ui_take_race(shop_ui) && g_career_race_ev >= 0) {   /* Accept: the career race starts */
            int wi = -1, region = 0, slot = -1; const ShopCareerEvent *x = &g_career_data.ev[g_career_race_ev];
            for (int i = 0; i < g_offer_n; i++) if (g_offer_ev[i] == g_career_race_ev) { wi = g_offer_world[i]; region = g_offer_region[i]; slot = i; }
            tour_begin(&g_tour, x->ntrack, N_RACE_AI + 1); g_tour_notice[0] = 0;
            if (slot >= 0) {   /* where to go on driving afterwards: at the marker, facing the road */
                memcpy(g_career_return_pos, g_offer_pos[slot], sizeof g_career_return_pos);
                float rx = g_offer_road[slot][0] - g_offer_pos[slot][0], ry = g_offer_road[slot][1] - g_offer_pos[slot][1];
                g_career_return_heading = hypotf(rx, ry) > 2 ? atan2f(ry, rx) : heading;
            }
            if (wi < 0 && slot >= 0) {   /* another region: load its scene, then start there */
                char want[64]; snprintf(want, sizeof want, "STREAM%s", career_region[region]);
                int ti = -1; for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], want)) ti = k;
                if (ti >= 0) {
                    g_career_switch_ev = g_career_race_ev; pending_track = ti;
                    printf("Career: %s needs %s\n", x->name, want);
                } else { printf("Career: %s: no scene %s\n", x->name, want); g_career_race_ev = -1; }
                slot = -2;   /* handled */
            }
            if (slot != -2) {
            int laps = x->laps[0] > 0 ? x->laps[0] : 2;
            if (wi >= 0 && world_race_start_way(&world, troot, wi, laps, x->backward[0]) > 0) {
                race_place_on_grid(&world, &scene, carpos, &heading);
                race_prepare_pending = 1; ai_race = 1; nai = 0;
                race_state = 0; racetimer = 0; speed = vel[0] = vel[1] = 0; g_ride_ready = 0;
                stage1_drive_reset(&g_stage1, vel, heading);
                g_career_beside = slot >= 0;
                printf("Career: %s started on track %d, %d laps\n", x->name, x->track[0], laps);
            } else { printf("Career: %s could not start\n", x->name); g_career_race_ev = -1; }
            }
        } else if (!shop_ui_is_open(shop_ui) && !world.city.race.active && race_state == 1 && g_career_race_ev >= 0 && !ai_race &&
                   g_career_switch_ev < 0 && !g_career_away)
            g_career_race_ev = -1;   /* declined */
        /* a finished career race: results gate the existing return to free roam, back in the city
           beside the race's marker when the race ran in another region's scene */
        if (g_career_race_ev >= 0 && world.city.race.active) career_race_live = 1;   /* recording the result clears g_career_race_ev */
        if (!world.city.race.active && race_state == 1) career_race_live = 0;
        int race_over = career_race_live && world.city.race.active && race_state == 2 && career_recorded &&
            host_return_ready(&return_policy,racetimer,(int)(5 * PHYS_TICKRATE));
        if (race_over && g_tour.done < g_tour.races && g_career_race_ev >= 0) {   /* the tournament's next race, in the same scene */
            const ShopCareerEvent *x = &g_career_data.ev[g_career_race_ev];
            int wi = -1; for (int k = 0; k < world.city.nev; k++) if (world.city.ev[k].id == x->track[g_tour.done]) wi = k;
            int laps = x->laps[g_tour.done] > 0 ? x->laps[g_tour.done] : 2;
            if (wi >= 0 && world_race_start_way(&world, troot, wi, laps, x->backward[g_tour.done]) > 0) {
                race_place_on_grid(&world, &scene, carpos, &heading);
                race_prepare_pending = 1; ai_race = 1; nai = 0;
                race_state = 0; racetimer = 0; speed = vel[0] = vel[1] = 0; g_ride_ready = 0;
                stage1_drive_reset(&g_stage1, vel, heading); sim_reset = 1;
                career_recorded = 0; race_over = 0;
                printf("Career: %s, race %d of %d on track %d, %d laps\n", x->name, g_tour.done + 1, g_tour.races, x->track[g_tour.done], laps);
            } else printf("Career: %s, race %d could not start\n", x->name, g_tour.done + 1);
        }
        if (race_over) {
            career_race_live = 0; g_tour.races = 0;
            world_race_stop(&world); world_set_mode(&world, MODE_FREEROAM, -1);
            ai_race = 0; race_prepare_pending = 0; race_state = 1; racetimer = 0; nai = 0;
            g_career_race_ev = -1;
            if (g_career_away) {
                for (int k = 0; k < ntrack; k++) if (!strcmp(tracklist[k], g_career_home)) pending_track = k;
                g_career_return_pending = 1; g_career_away = 0;
            } else if (g_career_beside) {
                memcpy(carpos, g_career_return_pos, sizeof carpos); heading = g_career_return_heading; g_ride_ready = 0;
                vel[0] = vel[1] = 0; speed = 0; stage1_drive_reset(&g_stage1, vel, heading); sim_reset = 1;
            }
            g_career_beside = 0;
            g_offer_dirty = 1;
        }
        /* Results can open after the frame pause decision. */
        if (pr_is_open(postrace)) { pause_frame = 1; sim_steps = 0; }
#ifdef AUDIO_HAS_BUS_PAUSE
        audio_pause(adev, pause_frame);
#else
        if (adev) SDL_PauseAudioDevice(adev, pause_frame);
#endif
        int beam_keys=!pause_frame,driving_keys=!g_dbg.freecam && !pause_frame && !shop_ui_is_open(shop_ui) && !main_menu_is_open(main_menu);
#ifdef DEBUG_UI
        beam_keys=beam_keys && !dbgui_want_keyboard();
        driving_keys=driving_keys && !(g_devui && dbgui_want_text());
#endif
        int beam_high=g_dbg.headlight_mode==1 || (beam_keys && ks[SDL_SCANCODE_L] && !cx_key_bound(&g_cx,SDL_SCANCODE_L));
        int beam_flash=beam_keys && ks[SDL_SCANCODE_J] && !cx_key_bound(&g_cx,SDL_SCANCODE_J);
        driving_keys &= free_run.state != FR_RETURN_TRACK && free_run.state != FR_RETURN_CAR;
        int headlights_on=(g_dbg.night_mode && (g_dbg.headlight_mode!=2 || beam_high)) || beam_flash;
        int race_nos_allowed = !world.city.race.active || world.city.race.ev<0 ||
            (world.city.ev[world.city.race.ev].info.kind!=N2_RACE_STREETX &&
             world.city.ev[world.city.race.ev].info.kind!=N2_RACE_DRIFT);
        /* Gameplay camera: per-car record, event set-up and look-back (held). */
        gamecam_load_car(&gc,dataroot,carname);
        int gc_drift=world.city.race.active && world.city.race.kind==N2_RACE_DRIFT;
        gamecam_event(&gc,world.city.race.active,world.city.race.ev,gc_drift);
        gc.look_back=race_state!=3 && (arg_look_back || (beam_keys && driving_keys && cx_action_down(&g_cx,ks,CB_ACT_LOOK_BACK)));
        cam_set_look_back(&gc.cam,gc.look_back);
        AiCar live_pose={.pos={carpos[0],carpos[1],carpos[2]},.vel={vel[0],vel[1]},.head=heading,.spd=speed,
            .wheel_angle=player_wheel_angle,.steer=steer_filtered,.ride=g_ride,.ride_ready=g_ride_ready};
        if(stage1_active)memcpy(live_pose.wheel_steer,g_stage1.wheel_angle,sizeof live_pose.wheel_steer);
        /* Loads, grid placement and debug moves can happen outside ticks. */
        int pose_snap=!pose_ready || sim_reset || presentation_snap || memcmp(live_pose.pos,pose_now.pos,sizeof live_pose.pos) ||
           live_pose.head!=pose_now.head || live_pose.ride_ready!=pose_now.ride_ready;
        if(pose_snap || !stage1_active || race_state!=1 || shop_ui_is_open(shop_ui) || main_menu_is_open(main_menu))
            tyre_fx_reset(&tyre_fx.fx);
        if(pose_snap) {
            pose_before=live_pose;shake_before=shake_now=landing_offset;
            gc.have_prev=0;cam_request_snap(&gc.cam);
        }
        pose_now=live_pose;
        if(pose_snap){dynamic_now=drive_presentation_capture(&g_stage1);dynamic_before=dynamic_now;}
        for(int k=0;k<draw_nai;k++) {
            if(!pose_ready || sim_reset || memcmp(ais[k].pos,ai_pose_now[k].pos,sizeof ais[k].pos) ||
               ais[k].head!=ai_pose_now[k].head || ais[k].half_length!=ai_pose_now[k].half_length ||
               ais[k].half_width!=ai_pose_now[k].half_width)ai_pose_before[k]=ais[k];
            ai_pose_now[k]=ais[k];
        }
        pose_ready=1;
        stage1_drive_controls(&g_stage1,!deterministic_sim && g_cx.profile?g_cx.profile->player[0].transmission:0,
            cx_action_down(&g_cx,ks,CB_ACT_SHIFT_UP) || (shift_tap&1),cx_action_down(&g_cx,ks,CB_ACT_SHIFT_DOWN) || (shift_tap&2),
            stage1_active && race_state==1 && driving_keys && !pause_frame && !deterministic_sim && !g_dbg.freecam);
        shift_tap=0;
        for(int sim_tick=0;sim_tick<sim_steps;sim_tick++) {
        int pose_nai=draw_nai;
        if(!world.city.race.active)knockout=(LapKnockout){0};
        pose_before=pose_now;dynamic_before=dynamic_now;shake_before=landing_offset;
        int drag_failure_checked=0;
        for(int k=0;k<draw_nai;k++) {
            ai_pose_before[k]=ai_pose_now[k];
            ai_pose_present[k]=lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes);
            int slot=ai_actor_slot(k,ai_race);
            ai_pose_generation[k]=slot>=0?traffic_routes[slot].respawns:0;
        }
        throttle=0.0f;
        if (race_state == 1 && driving_keys) {
            float bound_throttle = cx_throttle(&g_cx, ks);      /* Throttle / Back-Reverse bindings, pad axes */
            if      (bound_throttle > 0.0f) throttle = bound_throttle;
            else if (shot && !sstatic && !capture_policy.freeze_motion && !perf_still) throttle = 1.0f;
            else if (bound_throttle < 0.0f)      throttle = bound_throttle;
        }
        float steer = !driving_keys?0:cx_steer(&g_cx, ks);   /* Steering bindings, +1 left */
        handbrake = (race_state==1 && driving_keys && cx_action_down(&g_cx, ks, CB_ACT_HANDBRAKE));
        /* Auto-drive (camera-spring test): steady throttle + smooth sine steer fed
           straight into the physics, so the car throws itself through an S-curve
           hands-free. Interactive only -- gated on !shot so it never fights the
           headless --shot A* autopilot below. */
        if (g_dbg.auto_drive && !shot && race_state==1 && driving_keys) {
            static float adt = 0.0f; adt += 0.02f;      /* ~5 s period at 60 Hz */
            throttle = 1.0f;
            steer = sinf(adt) * 0.35f;                  /* gentle S -- hard lock scrubs
                                                           off all the speed and it creeps */
        }
        /* M88 drive audit: keyboard-equivalent scripted input. Observes only --
           it replaces the key state, nothing downstream is altered or tuned. */
        static long da_f = 0;
        static double da_dist = 0; static float da_peak = 0, da_prevx = 0, da_prevy = 0;
        static int da_walls = 0, da_rails = 0, da_clamp = 0, da_stall = -1, da_bad = 0;
        static double da_clampsum = 0;
        if (daudit) {
            if      (da_f < 120)  { throttle =  0.0f; steer = 0.0f; }
            /* Exercise service braking while still on the early straight;
               the later S phase can instead select reverse after an obstacle. */
            else if (stage1_active && da_f >= 300 && da_f < 345)
                                 { throttle = -1.0f; steer = 0.0f; }
            else if (stage1_active && da_f >= 210 && da_f < 240)
                                 { throttle = 1.0f; steer = .35f; }
            else if (stage1_active && da_f >= 255 && da_f < 285)
                                 { throttle = 1.0f; steer = -.35f; }
            else if (da_f < 720)  { throttle =  1.0f; steer = 0.0f; }
            else if (da_f < 1920) { throttle =  1.0f;
                                    steer = ((da_f - 720) / 120) % 2 ? -1.0f : 1.0f; }
            else if (da_f < 2070) { throttle = -1.0f; steer = 0.0f; }   /* brake */
            else                  { throttle =  0.0f; steer = 0.0f; }   /* coast */
            handbrake = stage1_active && da_f>=170 && da_f<185;
            if(handbrake){throttle=0;steer=.2f;}
        }
        if (poseshot && race_state == 1) {   /* frozen: the start pose, untouched */
            throttle = 0.0f; steer = 0.0f; handbrake = 1;
            vel[0] = 0.0f; vel[1] = 0.0f; speed = 0.0f;   /* capture mode: no drift */
            stage1_drive_reset(&g_stage1,vel,heading);
        } else if (ai_drive_audit && race_state == 1) {
            if (!ai_drive.path && !ai_drive.failed) {
                if (!world.city.race.active || world.city.race.ev<0 ||
                    world.city.race.ev>=world.city.nev ||
                    world.city.ev[world.city.race.ev].id!=want_event_id ||
                    world.city.ev[world.city.race.ev].circuit ||
                    !ai_drive_init(&ai_drive,&ai_drive_path,carpos,heading)) {
                    ai_drive.failed=1;
                    fprintf(stderr,"AI start rejected: inactive event or grid not aligned/near route\n");
                } else printf("AI start segment=%d direction=%+d offset=%.2f m remaining=%.2f m "
                              "cross-track=%.3f m; fixed route, no pose writes\n",
                              ai_drive.segment,ai_drive.direction,ai_drive.start,
                              ai_drive.length-ai_drive.start,ai_drive.error);
            }
            AiDriveInput input=ai_drive_step(&ai_drive,carpos,heading,speed);
            throttle=input.throttle; steer=input.steer; handbrake=input.handbrake;
            if (ra_f%60==0 || ai_drive.failed || ai_drive.finished)
                printf("AI f%ld segment=%d progress=%.2f/%.2f m error=%.3f m "
                       "target=(%.3f %.3f) target_kmh=%.2f input=%+.3f/%+.3f "
                       "stalled=%d finished=%d failed=%d\n",ra_f,ai_drive.segment,
                       ai_drive.progress-ai_drive.start,ai_drive.length-ai_drive.start,
                       ai_drive.error,ai_drive.target[0],ai_drive.target[1],ai_drive.target_kmh,
                       throttle,steer,ai_drive.stalled,ai_drive.finished,ai_drive.failed);
        } else if (raudit && race_state == 1) {   /* keyboard-equivalent, race only */
            long r = ra_start < 0 ? 0 : ra_f - ra_start;
            if      (r < 600)  { throttle = 1.0f; steer = 0.0f; }
            else if (r < 1800) { throttle = 1.0f; steer = ((r-600)/120) % 2 ? -1.0f : 1.0f; }
            else if (r < 1950) { throttle = -1.0f; steer = 0.0f; }
            else               { throttle =  0.0f; steer = 0.0f; }
            handbrake = 0;
        }
        /* M151: physics-driven nav-node-following controller. Produces throttle +
           steer through the normal input variables; phys_car_step does the rest. */
        if (resident_drive_audit && rda_have_target && !rda_control_mode) {
            /* advance along A* path: skip all nodes within 20 m */
            while (rda_nav_n > 1 && rda_nav_at < rda_nav_n - 1) {
                float nx = world.city.nav[rda_nav_path[rda_nav_at]*2];
                float ny = world.city.nav[rda_nav_path[rda_nav_at]*2+1];
                float adx = nx - carpos[0], ady = ny - carpos[1];
                if (adx*adx + ady*ady > 400.0f) break; /* 20m */
                rda_nav_at++;
            }
            /* aim toward the farthest route node within 80 m — this smooths the
               path and avoids aiming at a node behind a building wall */
            float tx, ty;
            if (rda_nav_n > 1 && rda_nav_at < rda_nav_n) {
                int look = rda_nav_at;
                for (int k = rda_nav_at; k < rda_nav_n && k < rda_nav_at + 10; k++) {
                    float lx = world.city.nav[rda_nav_path[k]*2];
                    float ly = world.city.nav[rda_nav_path[k]*2+1];
                    float ld = (lx-carpos[0])*(lx-carpos[0]) + (ly-carpos[1])*(ly-carpos[1]);
                    if (ld < 6400.0f) look = k;  /* 80m */
                }
                tx = world.city.nav[rda_nav_path[look]*2];
                ty = world.city.nav[rda_nav_path[look]*2+1];
            } else {
                tx = rda_target[0]; ty = rda_target[1];
            }
            float ddx = tx - carpos[0], ddy = ty - carpos[1];
            float dd = sqrtf(ddx*ddx + ddy*ddy);
            /* stuck detection: if speed < 2 km/h for > 120 frames (2s), reverse
               briefly then resume. This handles wall-pinned situations. */
            static int rda_stuck_count = 0, rda_reverse_timer = 0;
            float abs_spd = speed < 0 ? -speed : speed;
            if (PHYS_KMH(abs_spd) < 3.0f && rda_frame > 60)
                rda_stuck_count++;
            else
                rda_stuck_count = 0;
            if (rda_stuck_count > 180) {  /* 3s stuck -> reverse + reroute */
                rda_reverse_timer = 120;  /* reverse for 2s */
                rda_stuck_count = 0;
                /* reroute from current position — the original A* may cross
                   buildings the car can't physically traverse */
                int s3 = world_nav_nearest(&world, carpos[0], carpos[1]);
                int g3 = world_nav_nearest(&world, rda_target[0], rda_target[1]);
                if (s3 >= 0 && g3 >= 0) {
                    rda_nav_n = world_route(&world, s3, g3, rda_nav_path, 4096, NULL);
                    rda_nav_at = 0;
                }
            }
            if (rda_reverse_timer > 0) {
                throttle = -0.7f;
                /* steer toward the heading-aligned axis so we back away from
                   the wall and turn toward open road */
                steer = (rda_reverse_timer > 60) ? -0.8f : 0.8f;
                rda_reverse_timer--;
            } else if (dd > 0.5f) {
                float want_hdg = atan2f(ddy, ddx);
                float err = want_hdg - heading;
                while (err >  3.14159265f) err -= 6.28318530f;
                while (err < -3.14159265f) err += 6.28318530f;
                /* proportional steer: ±1 at ≥30 deg error */
                steer = err / 0.52f;
                if (steer >  1.0f) steer =  1.0f;
                if (steer < -1.0f) steer = -1.0f;
                /* slow down for sharp turns */
                float abserr = err < 0 ? -err : err;
                throttle = abserr > 0.8f ? 0.3f : 1.0f;
            } else {
                throttle = 1.0f; steer = 0.0f;
            }
            handbrake = 0;
            /* periodic progress log */
            if (rda_frame % 600 == 0) {
                float cdx = carpos[0] - active_resident->center[0];
                float cdy = carpos[1] - active_resident->center[1];
                float cdist = sqrtf(cdx*cdx + cdy*cdy);
                printf("RDA f%ld pos=(%.1f,%.1f,%.1f) speed=%.1f km/h "
                       "dist-from-center=%.1f node=%d/%d\n",
                       rda_frame, carpos[0], carpos[1], carpos[2],
                       PHYS_KMH(speed), cdist, rda_nav_at, rda_nav_n);
            }
        } else if (resident_drive_audit && rda_control_mode) {
            /* Control run: drive in a gentle circle inside the cell */
            throttle = 0.8f;
            steer = 0.15f;
            handbrake = 0;
        }
        /* L holds high beam (short beam is the default); J flashes both lamps
           for the open-world racer invitation signal. Nitrous uses the bound
           control for the visual pass below. */
        nitro_active = !stage1_active && race_nos_allowed && race_state == 1 &&
                           cx_action_down(&g_cx, ks, CB_ACT_NITROUS) && throttle > 0.1f && speed > 0.02f;
        float nitro_target = nitro_active ? 1.0f : 0.0f;
        nitro_fx += (nitro_target - nitro_fx) * 0.18f;
        /* Surface-aware handling (M114): query the selected centre contact layer,
           then EASE the active profile toward that surface's
           profile over ~0.15 s. Blending the profile (not the velocity) means
           crossing a road edge cannot snap speed, heading or camera; nothing
           here moves the car or invents a height. WSURF_NONE keeps the road
           profile, so an unsupported XY is never penalised. */
        static PhysSurface surf_now = { 1.00f, 1.00f, 0.99886f, 0.86f, 1.00f };
        static int surf_id = WSURF_ROAD, surf_prev = WSURF_ROAD;
        {
            float surface_z=carpos[2];
            int sid=world_ground_at(&scene,carpos[0],carpos[1],carpos[2],&surface_z);
            surf_prev = surf_id;
            if (sid != WSURF_NONE) surf_id = sid;
            const PhysSurface *tgt = (surf_id == WSURF_TERRAIN) ? &PHYS_SURF_TERRAIN
                                                                : &PHYS_SURF_ROAD;
            const float SURF_BLEND = 1.0f / 9.0f;   /* ~0.15 s at 60 Hz */
            float *d = (float *)&surf_now; const float *t = (const float *)tgt;
            for (int c = 0; c < 5; c++) d[c] += (t[c] - d[c]) * SURF_BLEND;
        }
        int drag_active=world.city.race.active && world.city.race.kind==N2_RACE_DRAG;
        if(drag_active)steer=0; /* held keys cannot steer freely during drag */
        if(drag_active && race_state==1 && !g_dbg.freecam && drag_line.path==&aipath && !drag_line.failed) {
            drag_line.stalled=0;ai_drive_step(&drag_line,carpos,heading,speed);
            AiCar body={.pos={carpos[0],carpos[1],carpos[2]},.head=heading,.spd=speed,
                .half_length=(carbb[3]-carbb[0])*.5f,.half_width=(carbb[4]-carbb[1])*.5f,.height=carbb[5]-carbb[2]};
            drag_lane=ai_drag_lane_target(&traffic_world,&body,&drag_line,drag_lane,drag_lanes,drag_lanen,drag_change);
            if(!drag_line.failed && !drag_line.finished) {
                float h=drag_line.target_heading;
                float x=drag_line.target[0]-sinf(h)*drag_line.direction*drag_lane;
                float y=drag_line.target[1]+cosf(h)*drag_line.direction*drag_lane;
                float error=atan2f(y-carpos[1],x-carpos[0])-heading;
                steer=fmaxf(-1,fminf(1,atan2f(sinf(error),cosf(error))/.5f));
            }
        }
        steer_filtered=stage1_active?steer:phys_steer_response(steer_filtered,steer);
        /* push the ImGui handling sliders into the physics tune (stock when untouched) */
        g_phys_tune.accel = g_dbg.tune_accel; g_phys_tune.brake = g_dbg.tune_brake;
        g_phys_tune.turn = g_dbg.tune_turn;   g_phys_tune.top_kmh = g_dbg.tune_top;
        if (ai_race && !world.city.race.active && shot && !sstatic && !capture_policy.freeze_motion && !daudit && aipath.n > 0) {   /* screenshot autopilot: follow the racing
               line (chasing an AI used to drift off small proxy regions into
               the empty void — black screenshots) */
            int nearest = 0; float bd = 1e30f;
            for (int i = 0; i < aipath.n; i++) {
                float dx = aipath.xy[i*2]-carpos[0], dy = aipath.xy[i*2+1]-carpos[1];
                float d2 = dx*dx + dy*dy;
                if (d2 < bd) { bd = d2; nearest = i; }
            }
            int tgt = (nearest + 3) % aipath.n;      /* aim a few waypoints ahead */
            float da = atan2f(aipath.xy[tgt*2+1]-carpos[1],
                              aipath.xy[tgt*2]-carpos[0]) - heading;
            while (da> 3.14159f) da-=6.28318f;
            while (da<-3.14159f) da+=6.28318f;
            if (da> 0.06f) da= 0.06f; if (da<-0.06f) da=-0.06f;
            heading += da;
        }
        float ground_old[3]={carpos[0],carpos[1],carpos[2]}, ground_oldh=heading;
        int player_motion_allowed=player_motion_tick(&player_motion,race_state==1 &&
            (!g_p2.active || !world.city.race.finished) && lp_inside(carpos,vel),
            player_placed,throttle>0 || throttle<0);
        player_placed=0;
        int start_rev=player_countdown_rev(race_state,race_prepare_pending,g_stage1_requested,
            g_stage1.ready,stage1_active,g_vehicle_source_valid,sstatic || capture_policy.freeze_motion);
        g_stage1.start_hold=start_rev;
        if(start_rev && stage1_active)start_settle=1;
        if(player_motion_allowed || race_state>1)start_settle=0;
        int hold_settle=stage1_active && race_state==1 && start_settle && !player_motion_allowed;
        if(!player_motion_allowed) {
            throttle=start_rev && driving_keys?fmaxf(0,cx_throttle(&g_cx,ks)):0;
            steer=steer_filtered=0;handbrake=1;
            vel[0]=vel[1]=speed=0;
            if(!start_rev && !hold_settle && (g_stage1.dynamic_initialized || g_stage1.prepared))
                stage1_drive_reset(&g_stage1,vel,heading);
        }
        if(start_rev && !stage1_active) {
            float p[3]={carpos[0],carpos[1],carpos[2]},v[2]={0,0},h=heading,s=0;
            stage1_drive_step(&g_stage1,p,v,&h,&s,throttle,0,1,&surf_now,&g_vehicle,g_ride_ready?&g_ride:NULL);
        }
        float drive_trace_incoming[3];
        memcpy(drive_trace_incoming,g_stage1.body.force,sizeof drive_trace_incoming);
        float drive_trace_ground_fraction=1;
        float dmag = 0.0f, load_lat = 0.0f;
        if ((player_motion_allowed || hold_settle || (start_rev && stage1_active)) && !sstatic && !capture_policy.freeze_motion) {
            float oldvx = vel[0], oldvy = vel[1];
            if(g_vehicle_source_valid)
                g_vehicle=phys_vehicle_from_source(&g_vehicle_source,
                    stage1_active?0:g_dbg.perf_power_level,stage1_active?0:g_dbg.perf_transmission_level,
                    carbb[5]-carbb[2],
                    g_dbg.wheel.front_axle-g_dbg.wheel.rear_axle,
                    g_dbg.wheel.front_track,carprof.wheel_w);
            float drag_gain=1;
            if(drag_active && race_state==1 && g_vehicle_source_valid) {
                drag_gain=phys_manual_step(&drag_gear,&g_vehicle_source,g_dbg.perf_power_level,
                    g_dbg.perf_transmission_level,carprof.wheel_r*g_dbg.wheel_scale,
                    speed,throttle,drag_shift,1/PHYS_TICKRATE);
                if(drag_gain<=0 && throttle>0)throttle=0;
            }
            PhysVehicle driven=g_vehicle;if(drag_active)driven.accel*=drag_gain;
            /* A short top-speed headroom gives the visual trigger a real
               response while preserving the existing tune after the step. */
            float saved_top = g_phys_tune.top_kmh;
            if (nitro_active) g_phys_tune.top_kmh = saved_top * 1.18f;
            if(stage1_active) {
                /* OM-2a independent host policy, refreshed on every advancing
                 * tick. Reset/car changes initialize before the adapter resolves
                 * active status; excluded routes retain established scheduling. */
                int ordinary_session=!world.city.race.active ||
                    world.city.race.kind==N2_RACE_CIRCUIT || world.city.race.kind==N2_RACE_SPRINT;
                g_stage1.session=drive_session_local(ordinary_session&&race_state==1,
                    ordinary_session&&race_state==0&&!race_prepare_pending);
                dmag=stage1_drive_step(&g_stage1,carpos,vel,&heading,&speed,
                    throttle,steer_filtered,handbrake,&surf_now,&g_vehicle,g_ride_ready?&g_ride:NULL);
            } else dmag = phys_drive_step(carpos, vel, &heading, &speed,
                                 throttle, steer_filtered, handbrake,
                                 &surf_now, &driven,g_ride_ready?&g_ride:NULL);
            g_phys_tune.top_kmh = saved_top;
            /* vel is metres/tick. Convert its one-tick change to m/s^2,
               then project it into the final car frame for visual lean. */
            float dvx=(vel[0]-oldvx)*PHYS_TICKRATE*PHYS_TICKRATE;
            float dvy=(vel[1]-oldvy)*PHYS_TICKRATE*PHYS_TICKRATE;
            float ch=cosf(heading), sh=sinf(heading);
            load_lat=-dvx*sh+dvy*ch;
        }
        if (!stage1_active && g_ride_ready && race_state==1 && !sstatic && !capture_policy.freeze_motion) {
            WGroundHit h;
            float fraction=ground_motion_limit(&scene,&g_ride,&g_sup,ground_old,ground_oldh,
                                               carpos,&heading,vel,&h);
            drive_trace_ground_fraction=fraction;
            if(fraction<1) {
                speed=vel[0]*cosf(heading)+vel[1]*sinf(heading);
                dmag=fabsf(vel[0]*sinf(heading)-vel[1]*cosf(heading));
                if(raudit || resident_drive_audit) {
                    static unsigned logged=0;
                    if(logged++<32)
                        printf("GROUND SWEEP mesh=%d tri=%d fraction=%.6f pos=(%.3f,%.3f,%.3f)\n",
                               h.mesh,h.tri,fraction,carpos[0],carpos[1],carpos[2]);
                }
            }
        }
        float nf[2] = { cosf(heading), sinf(heading) }, nr[2] = { nf[1], -nf[0] };
        /* engine note: 6-speed virtual gearbox drives RPM + load; shifts cut
           the throttle for 150ms and let the revs sag. */
        { float sp = (speed < 0 ? -speed : speed) / PHYS_MAXSPD;
          if(stage1_active || start_rev) {
              stage1_presentation(&g_stage1,&gear,&gear_changing);
          } else if(drag_active && g_vehicle_source_valid) {
              gear=drag_gear.gear;g_engine.target_rpm=drag_gear.rpm;g_engine.load=fmaxf(0,throttle);
              gear_changing = drag_gear.shift > 0.0f;   /* drivetrain's 0.15 s shift-cut */
          } else { eng_gearbox_step(sp, throttle, 1.0f/60.0f, &gear, &shift_t);
              gear_changing = shift_t > 0.0f; }          /* ENG_SHIFT_S clutch window */
          g_engine.master_volume = (race_state==0 ? 0.16f : 0.16f + sp*0.5f);
          g_road_vol = sp*sp*0.35f; }   /* tyre/wind roar rises with speed */
        float fwd[3] = { nf[0], nf[1], 0 };
        /* building collision: push the car out of any wall footprint it entered.*/
        /* Body collision envelope at the exact gameplay contact. The renderer
           uses the same contact and body ride; wheels use car_ride unchanged so
           a per-car body drop never moves the tyre off the road. */
        float car_body_drop = car_ride-car_body_ride;
        float car_z0 = carpos[2] + car_body_ride + carbb[2];
        float car_z1 = carpos[2] + car_body_ride + carbb[5];
        if (car_z1 - car_z0 < 0.5f) car_z1 = car_z0 + 1.5f;   /* no car body loaded */
        m94_prex = carpos[0]; m94_prey = carpos[1]; m94_prez = carpos[2];
        PhysWallContact wc[8]; int nwc = 0;
        float vpre[2] = { vel[0], vel[1] };
        WRailHit rh={.mesh=-1};int rpushed=0;
        if(race_state==1 && !sstatic && !capture_policy.freeze_motion) {
            float dz=g_ride_ready && !g_ride.contact_mask
                     ?(g_ride.vz-PHYS_RIDE_G/PHYS_TICKRATE)/PHYS_TICKRATE:0;
            nwc=world_body_walls_move(&scene,ground_old,carpos,vel,heading,carbb,
                car_z0,car_z1,dz,obst,obstz,nobst,obstsrc,wc,8,
                (raudit || daudit)?&rh:NULL,&rpushed);
        }
        if(nwc>0) {
            da_walls++; ra_walls++;
            if (daudit && da_walls == 1 && nwc > 0) {
                int mi = wc[0].mesh;
                printf("DA FIRST WALL mesh=%d tri=%d name=%s normal=(%+.3f,%+.3f) "
                       "pen=%.4f span=%.3f\n", mi, wc[0].tri,
                       mi >= 0 && mi < scene.count ? scene.meshes[mi].sname : "?",
                       wc[0].nx, wc[0].ny, wc[0].pen, wc[0].span);
            }
            if (raudit) {
                /* Attribute returned production contacts, not an independent
                 * center-circle approximation of the new body footprint. */
                const float before[3]={m94_prex,m94_prey,m94_prez};
                for(int q=0;q<nwc && q<8;q++)
                    m94_wall(-1,wc[q].mesh,&scene,before,&aipath,ra_f);
                if(nwc>8)printf("RA WALL attribution truncated: %d additional contacts\n",nwc-8);
                float dx = carpos[0]-m94_prex, dy = carpos[1]-m94_prey;
                float corr = sqrtf(dx*dx+dy*dy);
                if (corr > ra_maxwallcorr) ra_maxwallcorr = corr;
                for (int q = 0; q < nwc && q < 8; q++)
                    printf("RA WALL f%-6ld mesh %5d tri %5d %-20s normal (%+.3f %+.3f) "
                           "pen %.4f dist %.4f span %6.2f  vel (%+.4f %+.4f) -> (%+.4f %+.4f)"
                           "  correction %.4f m\n", ra_f, wc[q].mesh, wc[q].tri,
                           wc[q].mesh >= 0 && wc[q].mesh < scene.count
                               ? scene.meshes[wc[q].mesh].sname : "?",
                           wc[q].nx, wc[q].ny, wc[q].pen, wc[q].dist, wc[q].span,
                           vpre[0], vpre[1], vel[0], vel[1], corr);
            } }
        float heat_world_before[3]={m94_prex,m94_prey,m94_prez};
        /* guardrail/fence collision: push out of near-vertical road/terrain faces */
        {
          if (raudit && rpushed && rh.mesh >= 0)
              m94_rail(&rh, &scene, m94_prex, m94_prey, m94_prez, &aipath, ra_f);
          if (rpushed) {
            da_rails++; ra_rails++;
            if (daudit && da_rails == 1 && rh.mesh >= 0)
                printf("DA FIRST RAIL mesh=%d tri=%d name=%s at=(%.3f,%.3f,%.3f) "
                       "nz=%+.3f z=[%.3f,%.3f] span=%.3f edge=%.3f\n",
                       rh.mesh, rh.tri, scene.meshes[rh.mesh].sname,
                       m94_prex, m94_prey, m94_prez, rh.nz, rh.zlo, rh.zhi,
                       rh.zhi-rh.zlo, rh.edged);
          }
        }
        float wall_impulse=phys_ride_wall_response(&g_ride,vpre,vel);
        audio_wall_contact(wall_impulse,hypotf(vel[0],vel[1])*PHYS_TICKRATE,1.0f/60);
        if(wall_impulse>0)speed=vel[0]*cosf(heading)+vel[1]*sinf(heading);
        if(heat_active && !follow_roam_ai)
            traffic_heat_contact(heat_world_before,carpos,HEAT_WORLD);
        /* Stable contact pose: select ONE triangle using the same reference-Z
           rule for height, surface class and normal. The previous four-wheel
           experiment could combine four different stacked layers, making the
           body float, sink or invent a ramp. Suspension remains a later,
           visual/per-wheel system; the gameplay collision reference stays
           exactly on the selected road/terrain layer. */
        float pre_vert_z=carpos[2], gz=carpos[2];
        WGroundHit ground_hit;
        int ground_cat=world_ground_hit(&scene,carpos[0],carpos[1],carpos[2],
                                        &ground_hit);
        if (ground_cat != WSURF_NONE) {
            gz = ground_hit.z;
        }
        float da_dz=gz-pre_vert_z;
        /* M130: the centre query above still classifies the surface and feeds
           the audit, but it no longer sets height. Four wheel footprints ask for
           REACHABLE support; the sprung integrator owns carpos[2], pitch and
           roll. Reach is a CONTACT window in centimetres, not a search band:
           measured on L4RB at f840 the deck 7.53 m overhead is refused outright
           and the car keeps falling, where the 10 m reach used to accept it and
           climb toward it at 0.5 m per frame. */
        static WGroundHit ride_hit[4], ride_cand[4]; static int ride_reason[4];
        int ride_nsup = 0;
        if (stage1_active && g_stage1.dynamic_initialized) {
            stage5_export_ride(&g_stage1,carpos,&g_ride);g_ride_ready=1;
        } else if (!sstatic && !capture_policy.freeze_motion) {
            ride_nsup = ride_gather(&scene, carpos, heading, vel, ground_oldh, &g_dbg.wheel,
                                    &g_sup, ride_hit, ride_cand, ride_reason);
            if (!g_ride_ready) { phys_ride_init(&g_ride, &g_sup); g_ride_ready = 1; }
            float zprev = g_ride.z;
            phys_ride_lean(&g_ride, &g_vehicle, load_lat, 1.0f/60.0f);
            phys_ride_step(&g_ride, &g_sup, 1.0f/60.0f);
            carpos[2] = g_ride.z;
            float dzf = g_ride.z - zprev; if (dzf < 0) dzf = -dzf;
            if (dzf > g_ride_maxdz) g_ride_maxdz = dzf;
            if (!g_ride.contact_mask) g_ride_air++;
            if (g_ride.impact > g_ride_maximpact) g_ride_maximpact = g_ride.impact;
        } else if (ground_cat != WSURF_NONE) carpos[2] = gz;
        (void)ride_nsup;
        if (raudit) {   /* observe the production state, after every push */
            float adz = da_dz < 0 ? -da_dz : da_dz;
            if (ground_cat != WSURF_NONE && adz > 0.10f && ra_ground_spikes < 80) {
                const N2Mesh *gm = ground_hit.mesh >= 0 && ground_hit.mesh < scene.count
                                 ? &scene.meshes[ground_hit.mesh] : NULL;
                const N2Mesh *pm = ra_have_ground && ra_prev_ground.mesh >= 0 &&
                                   ra_prev_ground.mesh < scene.count
                                 ? &scene.meshes[ra_prev_ground.mesh] : NULL;
                printf("RA GROUND STEP f%-6ld dz=%+.4f at (%.3f %.3f) "
                       "prev mesh=%d tri=%d %-28s z=%.3f -> "
                       "mesh=%d tri=%d %-28s z=%.3f cat=%s\n",
                       ra_f, da_dz, carpos[0], carpos[1],
                       ra_have_ground ? ra_prev_ground.mesh : -1,
                       ra_have_ground ? ra_prev_ground.tri : -1,
                       pm && pm->sname[0] ? pm->sname : "(none)",
                       ra_have_ground ? ra_prev_ground.z : pre_vert_z,
                       ground_hit.mesh, ground_hit.tri,
                       gm && gm->sname[0] ? gm->sname : "(unnamed)",
                       ground_hit.z,
                       ground_hit.cat == WSURF_ROAD ? "ROAD" : "TERRAIN");
                ra_ground_spikes++;
            }
            if (ground_cat != WSURF_NONE) { ra_prev_ground = ground_hit; ra_have_ground = 1; }
            if (race_state == 1 && ra_start < 0) {
                ra_start = (int)ra_f; ra_cd = (int)ra_f - 60;
                printf("RA countdown complete at frame %ld (%.2f s after Enter); "
                       "race_state=1  start-line pos(%.3f %.3f %.3f) hdg %+.4f gz %.3f\n",
                       ra_f, ra_cd/60.0, carpos[0], carpos[1], carpos[2], heading, gz);
            }
            float d = da_dz < 0 ? -da_dz : da_dz;   /* pre-projection, not post */
            if (d > 0.01f) { ra_clamp++; ra_clampsum += d; }
            float sk = speed < 0 ? -speed : speed;
            if (race_state == 1) {
                if (sk > ra_peak) ra_peak = sk;
                if (ra_start >= 0 && ra_f > ra_start) {
                    float ddx = carpos[0]-ra_px, ddy = carpos[1]-ra_py;
                    ra_dist += sqrtf(ddx*ddx + ddy*ddy);
                }
                if (throttle != 0.0f && PHYS_KMH(sk) < 1.0f && ra_stall < 0) ra_stall = (int)ra_f;
            }
            ra_px = carpos[0]; ra_py = carpos[1];
            if (isnan(carpos[0])||isnan(carpos[1])||isnan(carpos[2])||isnan(speed)||
                isnan(heading)||isnan(vel[0])||isnan(vel[1])) ra_bad |= 1;
            if (carpos[2] < -500.0f || carpos[2] > 500.0f) ra_bad |= 2;
            if (carpos[0]<-8000||carpos[0]>8000||carpos[1]<-8000||carpos[1]>8000) ra_bad |= 4;
            if (ra_start >= 0 && ra_f == ra_start)
                printf("RA ENVELOPE contact_z %.4f  body_ride %.4f "
                       "(wheel ride %.4f, stock drop %.4f)  body local Z [%.4f %.4f]"
                       "  ->  world collision Z [%.4f %.4f]  (= contact + ride + local)\n",
                       carpos[2], car_body_ride, car_ride, car_body_drop,
                       carbb[2], carbb[5], car_z0, car_z1);
            float check_z=carpos[2], check_n[3];
            int check_cat=world_ground_pose(&scene,carpos[0],carpos[1],carpos[2],
                                            &check_z,check_n);
            float resid=check_cat==WSURF_NONE ? 0.0f : check_z-carpos[2];
            { float ar = resid < 0 ? -resid : resid;
              if (ar > ra_maxresid) ra_maxresid = ar;
              float ad = da_dz < 0 ? -da_dz : da_dz;
              if (ad > ra_maxpre) ra_maxpre = ad; }
            if (g_ride_ready && (ra_f % 30 == 0 || g_ride.impact > 0.0f ||
                                 (unsigned)ra_prev_mask != g_ride.contact_mask)) {
                printf("RA RIDE f%-6ld z %9.4f vz %+7.3f  pitch %+6.4f/%+6.3f "
                       "roll %+6.4f/%+6.3f  mask 0x%x air %d impact %5.3f  "
                       "sup[%9.3f %9.3f %9.3f %9.3f] comp[%+.3f %+.3f %+.3f %+.3f] "
                       "cat[%d %d %d %d] mesh[%d %d %d %d] tri[%d %d %d %d]\n",
                       ra_f, g_ride.z, g_ride.vz, g_ride.pitch, g_ride.pitch_rate,
                       g_ride.roll, g_ride.roll_rate, g_ride.contact_mask,
                       g_ride.air_frames, g_ride.impact,
                       g_sup.z[0],g_sup.z[1],g_sup.z[2],g_sup.z[3],
                       g_ride.compression[0],g_ride.compression[1],
                       g_ride.compression[2],g_ride.compression[3],
                       ride_hit[0].cat,ride_hit[1].cat,ride_hit[2].cat,ride_hit[3].cat,
                       ride_hit[0].mesh,ride_hit[1].mesh,ride_hit[2].mesh,ride_hit[3].mesh,
                       ride_hit[0].tri,ride_hit[1].tri,ride_hit[2].tri,ride_hit[3].tri);
                for (int k = 0; k < 4; k++) {
                    float pz = phys_ride_wheel_z(&g_ride, &g_sup, k);
                    static const char *WHY[4] = {"contact","above","below","nocover"};
                    printf("RA WHEEL f%-6ld w%d predicted %9.3f candidate %9.3f "
                           "delta %+8.3f mesh %5d tri %5d cat %d  %-7s contact %d "
                           "body_z %9.3f vz %+7.3f lift %+.4f\n",
                           ra_f, k, pz,
                           ride_cand[k].mesh >= 0 ? ride_cand[k].z : pz,
                           ride_cand[k].mesh >= 0 ? ride_cand[k].z - pz : 0.0f,
                           ride_cand[k].mesh, ride_cand[k].tri, ride_cand[k].cat,
                           WHY[ride_reason[k] & 3],
                           (g_ride.contact_mask >> k) & 1,
                           g_ride.z, g_ride.vz, g_ride.lift);
                }
                ra_prev_mask = (int)g_ride.contact_mask;
            }
            if (g_ride.lift > g_ride_maxlift) g_ride_maxlift = g_ride.lift;
            if (surf_id != surf_prev)
                printf("RA %-6ld t=%6.2fs SURFACE %s -> %s at (%.3f %.3f %.3f) "
                       "spd %.2f km/h\n", ra_f, ra_f/60.0,
                       surf_prev == WSURF_TERRAIN ? "TERRAIN" : "ROAD",
                       surf_id  == WSURF_TERRAIN ? "TERRAIN" : "ROAD",
                       carpos[0], carpos[1], carpos[2], PHYS_KMH(sk));
            if (ra_f % 30 == 0 || (ra_start >= 0 && ra_f == ra_start))
                printf("RA %-6ld t=%6.2fs st=%d thr=%+.0f str=%+.0f pos(%9.3f %9.3f %8.3f) "
                       "hdg %+7.4f spd %7.2f km/h gz %8.3f pre_dz %+8.3f resid %+8.4f "
                       "walls %d rails %d surf %-7s a%.2f v%.2f g%.2f\n",
                       ra_f, ra_f/60.0, race_state, throttle, steer,
                       carpos[0], carpos[1], carpos[2], heading, PHYS_KMH(sk), gz, da_dz, resid,
                       ra_walls, ra_rails,
                       surf_id == WSURF_TERRAIN ? "TERRAIN" : "ROAD",
                       surf_now.accel, surf_now.topfrac, surf_now.lat);
            if (ai_drive_audit && (ra_bad || g_ride.air_frames>120)) ai_drive.failed=1;
            if (ra_start >= 0 && (ra_f-ra_start >= (ai_drive_audit ?
                    (shotframes_set ? shotframes : 18000) : 2100) ||
                    (ai_drive_audit && (ai_drive.failed || ai_drive.finished)))) {
                if (ai_drive_audit) {
                    ai_audit_complete=1;
                    printf("AI SUMMARY result=%s covered=%.2f/%.2f m segment=%d "
                           "error=%.3f m stalled=%d race_finished=%d next_gate=%d/%d "
                           "resident_gen=%lu wheel_mask=0x%x\n",
                           ai_drive.failed ? "FAILED" : ai_drive.finished ? "ROUTE_END" : "TIMEOUT",
                           ai_drive.progress-ai_drive.start,ai_drive.length-ai_drive.start,
                           ai_drive.segment,ai_drive.error,ai_drive.stalled,
                           world.city.race.finished,world.city.race.next,world.city.race.ngate,
                           active_resident ? active_resident->generation : 0ul,g_ride.contact_mask);
                    final_status=ai_drive.failed || !ai_drive.finished ? 1 : 0;
                }
                printf("RA SUMMARY track=%s showcase-spawn=(%.3f %.3f %.3f)\n",
                       trackname, spawn[0], spawn[1], spawn[2]);
                printf("RA SUMMARY peak=%.2f km/h final=%.2f km/h travelled=%.2f m\n",
                       PHYS_KMH(ra_peak), PHYS_KMH(sk), ra_dist);
                printf("RA SUMMARY vertical-target delta frames=%d (sum |pre_dz| %.2f m) "
                       "wall=%d rail=%d\n",
                       ra_clamp, ra_clampsum, ra_walls, ra_rails);
                printf("RA SUMMARY max wall correction=%.4f m (face-local; the AABB "
                       "least-penetration path is broad phase only)\n", ra_maxwallcorr);
                printf("RA SUMMARY ride: max body dZ/frame=%.4f m  airborne frames=%ld  "
                       "max landing impact=%.3f m/s\n", g_ride_maxdz, g_ride_air, g_ride_maximpact);
                printf("RA SUMMARY ride rejects: too-high layer=%ld too-low(air)=%ld "
                       "no-cover=%ld\n", g_ride_rejhigh, g_ride_rejlow, g_ride_nocover);
                printf("RA SUMMARY ride: max positional correction=%.4f m "
                       "(bound %.4f m)  max accepted contact delta=%.4f m "
                       "(window +%.2f/-%.2f m + swept fall)  worst window "
                       "overshoot=%+.6f m\n", g_ride_maxlift, PHYS_RIDE_PEN_MAX,
                       g_ride_maxdelta, PHYS_RIDE_REACH_UP, PHYS_RIDE_REACH_DOWN,
                       g_ride_maxover);
                printf("RA SUMMARY max |support delta|=%.4f m  "
                       "max |post-contact residual|=%.4f m\n", ra_maxpre, ra_maxresid);
                printf("RA SUMMARY first throttle-active <1km/h frame=%d (%.2f s after start) "
                       "status: nan=%d oob_z=%d oob_xy=%d\n", ra_stall,
                       ra_stall < 0 ? -1.0 : (ra_stall - ra_start)/60.0,
                       !!(ra_bad&1), !!(ra_bad&2), !!(ra_bad&4));
                for (int sc=WSURF_ROAD; sc<=WSURF_TERRAIN; sc++) if (ca_frames[sc]) {
                    printf("CONTACT %-7s frames=%ld patch-ok=%ld patch-held=%ld "
                           "missing-probes=%ld mixed-layer-probes=%ld\n",
                           sc==WSURF_ROAD?"ROAD":"TERRAIN",ca_frames[sc],
                           ca_patch_ok[sc],ca_patch_bad[sc],ca_missing[sc],ca_mixed[sc]);
                    if (ca_fmin[sc]<1e20f)
                        printf("CONTACT %-7s rendered tyre-bottom residual: "
                               "front[%+.3f..%+.3f] rear[%+.3f..%+.3f] "
                               "max axle mismatch %.3f m  (negative=sunk)\n",
                               sc==WSURF_ROAD?"ROAD":"TERRAIN",
                               ca_fmin[sc],ca_fmax[sc],ca_rmin[sc],ca_rmax[sc],
                               ca_axlemax[sc]);
                }
                if (world_rail_census) {
                    static const char *bn[8] = { "<0.5","0.5-1","1-1.5","1.5-2",
                                                 "2-3","3-5","5-10",">=10" };
                    printf("\nM113 RAIL CANDIDATE CENSUS (triangles passing |nz|<0.30 and the "
                           "car-height test)\n  %-8s %-8s", "source", "");
                    for (int b = 0; b < 8; b++) printf(" %9s", bn[b]);
                    printf("   (triangle Z span, m)\n");
                    for (int c = 0; c < 2; c++) {
                        printf("  %-8s %-8s", c ? "TERRAIN" : "ROAD", "candidates");
                        for (int b = 0; b < 8; b++) printf(" %9ld", world_rc_cand[c][b]);
                        printf("\n  %-8s %-8s", "", "pushed");
                        for (int b = 0; b < 8; b++) printf(" %9ld", world_rc_push[c][b]);
                        printf("     Zspan min %.3f max %.3f\n",
                               world_rc_min[c] > 1e29f ? 0.0f : world_rc_min[c],
                               world_rc_max[c] < -1e29f ? 0.0f : world_rc_max[c]);
                    }
                }
                /* ---- M94 attribution report ---- */
                printf("\nM94 COLLISION ATTRIBUTION  (%d distinct sources, %d recorded events)\n",
                       m94n, m94nev);
                printf("dominant groups (up to 12, by response count):\n");
                for (int k = 0; k < 12; k++) {
                    int b = -1, bc = 0;
                    for (int i = 0; i < m94n; i++)
                        if (m94g[i].count > bc) { bc = m94g[i].count; b = i; }
                    if (b < 0) break;
                    M94Grp *g = &m94g[b];
                    if (g->kind == 0)
                        printf("  BUILDING x%-5d gen%lu mesh %-6d %-30s %-8s "
                               "AABB XY[%.1f %.1f][%.1f %.1f] Z[%.1f %.1f] "
                               "car(%.2f %.2f %.2f) wp %d d %.2f m first f%ld\n",
                               g->count, g->generation, g->mesh, g->name[0]?g->name:"(unnamed)",
                               n2_scen_name(g->scen), g->bb[0],g->bb[2], g->bb[1],g->bb[3],
                               g->bb[4],g->bb[5], g->cx,g->cy,g->cz, g->wp, g->segd, g->first);
                    else
                        printf("  RAIL     x%-5d gen%lu mesh %-6d %-30s %-8s tri %-6d "
                               "nz %+.3f triZ[%.2f %.2f] edge %.3f m "
                               "car(%.2f %.2f %.2f) wp %d d %.2f m first f%ld\n",
                               g->count, g->generation, g->mesh, g->name[0]?g->name:"(unnamed)",
                               bc_cat(g->cat), g->tri, g->nz, g->zlo, g->zhi, g->edged,
                               g->cx,g->cy,g->cz, g->wp, g->segd, g->first);
                    g->count = -g->count;   /* mark printed */
                }
                for (int i = 0; i < m94n; i++) if (m94g[i].count < 0) m94g[i].count = -m94g[i].count;
                printf("first 20 chronological responses:\n");
                for (int k = 0; k < 20 && k < m94nev; k++) {
                    M94Grp *g = &m94g[m94ev[k].grp];
                    printf("  f%-6ld %-8s gen%lu mesh %-6d %-30s tri %-6d wp %d\n",
                           m94ev[k].f, g->kind ? "RAIL" : "BUILDING", g->generation, g->mesh,
                           g->name[0]?g->name:"(unnamed)", g->tri, g->wp);
                }
                /* M91 wall-rejected waypoints: what actually sits there? */
                printf("\nM91 wall-rejected waypoints, classified:\n");
                { float hl = (carbb[3]-carbb[0])*0.5f, hw = (carbb[4]-carbb[1])*0.5f;
                  if (hl < 0.5f) hl = 2.20f; if (hw < 0.5f) hw = 0.90f; (void)hl; (void)hw;
                  int nb=0, nr=0, nboth=0, nnone=0;
                  for (int i = 0; i < aipath.n; i++) {
                    float x = aipath.xy[i*2], y = aipath.xy[i*2+1];
                    if (!ss_in_wall(obst, nobst, x, y, 1.3f)) continue;
                    float rz = 0;
                    int hasroad = ss_road_z(&scene, (const float (*)[4])world.neighborhood.mbb, x, y,
                                            carpos[2], &rz);
                    /* probe the production rail test on a COPY: no side effects */
                    WRailHit rh; rh.mesh = -1;
                    float tmp[3] = { x, y, hasroad ? rz : carpos[2] };
                    int rail = world_wall_push(&scene, tmp, 1.3f, &rh);
                    int hitduring = 0;
                    for (int g = 0; g < m94n; g++) if (m94g[g].wp == i) hitduring = 1;
                    const char *cls = rail ? "BOTH (AABB proxy + exact rail face)"
                                           : "building AABB proxy only";
                    if (rail) nboth++; else nb++;
                    if (!hitduring) nnone++;
                    printf("  wp %-4d (%9.3f %9.3f) road %s  %-38s  hit during trace: %s",
                           i, x, y, hasroad ? "yes" : "NO ", cls, hitduring ? "yes" : "no");
                    if (rail) printf("  [rail mesh %d tri %d nz %+.3f]", rh.mesh, rh.tri, rh.nz);
                    printf("\n");
                    if (rail) nr++;
                  }
                  printf("  totals: AABB-proxy-only %d, both %d, rail-bearing %d, "
                         "never hit during the trace %d\n", nb, nboth, nr, nnone);
                }
                ra_done = 1;
            }
            ra_f++;
        }
        if (daudit) {   /* observe the production state, after every push */
            float d = da_dz < 0 ? -da_dz : da_dz;
            if (d > 0.01f) { da_clamp++; da_clampsum += d; }
            float sk = speed < 0 ? -speed : speed;
            if (sk > da_peak) da_peak = sk;
            if (da_f) { float ddx = carpos[0]-da_prevx, ddy = carpos[1]-da_prevy;
                        da_dist += sqrtf(ddx*ddx + ddy*ddy); }
            da_prevx = carpos[0]; da_prevy = carpos[1];
            if (isnan(carpos[0])||isnan(carpos[1])||isnan(carpos[2])||
                isnan(speed)||isnan(heading)||isnan(vel[0])||isnan(vel[1])) da_bad |= 1;
            if (carpos[2] < -500.0f || carpos[2] > 500.0f) da_bad |= 2;
            if (carpos[0] < -8000 || carpos[0] > 8000 ||
                carpos[1] < -8000 || carpos[1] > 8000) da_bad |= 4;
            if (throttle != 0.0f && PHYS_KMH(sk) < 1.0f && da_stall < 0) da_stall = (int)da_f;
            if (da_f % 30 == 0 || da_f == 119 || da_f == 120 || da_f == 719 ||
                da_f == 720 || da_f == 1919 || da_f == 1920 || da_f == 2219)
                printf("DA %-6ld t=%6.2fs thr=%+.0f str=%+.0f  pos(%9.3f %9.3f %8.3f) "
                       "hdg %+7.4f  spd %7.2f km/h  vel(%8.3f %8.3f)  gz %8.3f dz %+7.3f  "
                       "walls %d rails %d\n", da_f, da_f/60.0, throttle, steer,
                       carpos[0], carpos[1], carpos[2], heading, PHYS_KMH(sk),
                       vel[0], vel[1], gz, da_dz, da_walls, da_rails);
            if(stage1_active && da_f%30==0) {
                printf("STAGE1 tick=%ld gear=%d target=%d rpm=%.1f clutch=%d engagement=%.4f feedback=%.6f contacts=%x speed=%.3f m/s\n",
                       da_f,stage1_drive_gear(&g_stage1),g_stage1.drivetrain.target_gear-1,
                       stage1_drive_rpm(&g_stage1),g_stage1.drivetrain.mode,
                       g_stage1.drivetrain.engage,g_stage1.drivetrain.feedback,
                       g_ride_ready?g_ride.contact_mask:0,speed*PHYS_TICKRATE);
                printf("STAGE2 tick=%ld drag=(%.6f,%.6f) prepared=(%.6f,%.6f) z=%.6f aeroLoad=%.6f limitMph=%.3f scale=%.3f reduction=%.3f\n",
                       da_f,g_stage1.aero.drag[0],g_stage1.aero.drag[1],
                       g_stage1.body.force[0],g_stage1.body.force[1],g_stage1.body.z,
                       g_stage1.aero.load,g_stage1.resistance_car.limit_mph,
                       g_stage1.resistance_input.scale,g_stage1.resistance_input.reduction);
                const Drivetrain *drive=&g_stage1.drivetrain;
                printf("STAGE4 tick=%ld command=%u angles=(%.6f,%.6f) contact=(%.4f,%.4f) slip=%.6f lateral=(%.6f,%.6f) yawRate=%.6f moment=%.6f heading=%.6f velocity=(%.4f,%.4f) walls=%d rails=%d\n",
                    da_f,(unsigned)g_stage1.steering.command,g_stage1.wheel_angle[0],g_stage1.wheel_angle[1],
                    drive->env.wheel[0].vx,drive->env.wheel[0].vy,drive->env.wheel[0].slip_angle,
                    drive->force_lat[0],drive->force_lat[2],g_stage1.yaw_rate,g_stage1.body.moment[2],
                    heading,vel[0]*PHYS_TICKRATE,vel[1]*PHYS_TICKRATE,da_walls,da_rails);
                printf("STAGE3 tick=%ld brake=%.3f strength=%.6f rearShare=%.3f reliefDisabled=%d locks=%d%d%d%d requested=(%.6f,%.6f) force=(%.6f,%.6f) spin=(%.3f,%.3f)\n",
                       da_f,drive->brake,drive->brakes.car.service,drive->brakes.car.rear_share,
                       drive->brakes.relief_disabled,drive->brakes.locked[0],drive->brakes.locked[1],
                       drive->brakes.locked[2],drive->brakes.locked[3],
                       drive->brakes.frame.service[0],drive->brakes.frame.service[2],
                       drive->force_long[0],drive->force_long[2],drive->wheel[0].omega,drive->wheel[2].omega);
            }
            if(stage1_active && (da_f%15==0 || (da_f>=169 && da_f<=187))) {
                const CtState *c=&g_stage1.contacts;const Drivetrain *d=&g_stage1.drivetrain;
                printf("STAGE5 tick=%ld hb=%.3f H=(%.4f,%.4f) blend=%.6f grip=(%.6f,%.6f) mask=%x travel=(%.5f,%.5f,%.5f,%.5f) N=(%.5f,%.5f,%.5f,%.5f) pose=(%.5f,%.5f,%.5f) force=(%.5f,%.5f,%.5f) moment=(%.5f,%.5f,%.5f) speed=%.5f walls=%d rails=%d\n",
                    da_f,d->handbrake,d->brakes.handbrake[0],d->brakes.handbrake[2],c->blend,c->grip_front,c->grip_rear,c->exported_mask,
                    c->wheel[0].travel,c->wheel[1].travel,c->wheel[2].travel,c->wheel[3].travel,
                    c->wheel[0].load,c->wheel[1].load,c->wheel[2].load,c->wheel[3].load,
                    g_ride.z,g_ride.pitch,g_ride.roll,g_stage1.body.force[0],g_stage1.body.force[1],g_stage1.body.force[2],
                    g_stage1.body.moment[0],g_stage1.body.moment[1],g_stage1.body.moment[2],c->exported_forward,da_walls,da_rails);
            }
            if (da_f == shotframes - 1) {
                float sk2 = speed < 0 ? -speed : speed;
                printf("DA SUMMARY track=%s spawn=(%.3f %.3f %.3f) hdg0=%.4f\n",
                       trackname, spawn[0], spawn[1], spawn[2], heading0);
                printf("DA SUMMARY peak=%.2f km/h final=%.2f km/h travelled=%.2f m\n",
                       PHYS_KMH(da_peak), PHYS_KMH(sk2), da_dist);
                printf("DA SUMMARY vertical-target delta frames=%d (sum |dz| %.2f m) "
                       "wall-response=%d rail-response=%d\n",
                       da_clamp, da_clampsum, da_walls, da_rails);
                printf("DA SUMMARY first throttle-active <1km/h frame=%d (%.2f s)  "
                       "status: nan=%d oob_z=%d oob_xy=%d\n", da_stall,
                       da_stall < 0 ? -1.0 : da_stall/60.0,
                       !!(da_bad&1), !!(da_bad&2), !!(da_bad&4));
            }
            da_f++;
        }
        /* Gameplay contact stays the exact centre triangle, but the chassis is
           wider than one triangle. Derive its visual plane from supported
           front/rear/left/right footprint probes on the SAME layer. If the
           patch straddles a deck edge or has a missing probe, keep the last
           stable pose instead of snapping to whichever tiny triangle happens
           to cover the centre this frame. This is rigid-body road alignment,
           not the later per-wheel suspension system. */
        int chassis_patch_ok=0;
        if (!sstatic && !capture_policy.freeze_motion && g_ride_ready) {
            /* Body tilt IS the ride pitch/roll -- no second smoothing filter.
               up = world Z tilted back by pitch and toward the low side by roll. */
            if(stage1_active&&g_stage1.dynamic_initialized)memcpy(car_up,g_stage1.motion.axes.up,sizeof car_up);
            else phys_ride_up(&g_ride,heading,car_up);
            chassis_patch_ok = g_ride.contact_mask == 0xF;
        } else
        { float gn[3] = {car_up[0],car_up[1],car_up[2]};
          float k = 0.040f;
          float halftrack=0.25f*(g_dbg.wheel.front_track+g_dbg.wheel.rear_track);
          int patch_ok = ground_cat != WSURF_NONE &&
              world_ground_patch_normal(&scene,carpos[0],carpos[1],heading,
                                        g_dbg.wheel.front_axle,
                                        g_dbg.wheel.rear_axle,halftrack,
                                        &ground_hit,gn);
          chassis_patch_ok=patch_ok;
          if (!patch_ok && ground_cat == WSURF_NONE) {
              gn[0]=0; gn[1]=0; gn[2]=1; k=0.015f;
          }
          if (patch_ok) {
              float gh=sqrtf(gn[0]*gn[0]+gn[1]*gn[1]);
              float maxgrade=(ground_cat==WSURF_TERRAIN ? 0.4663f : 0.2679f)
                            * (gn[2] > 0.1f ? gn[2] : 0.1f); /* tan(25/15 deg) */
              if (gh > maxgrade && gh > 1e-6f) {
                  float q=maxgrade/gh; gn[0]*=q; gn[1]*=q;
                  float gl=sqrtf(gn[0]*gn[0]+gn[1]*gn[1]+gn[2]*gn[2]);
                  gn[0]/=gl; gn[1]/=gl; gn[2]/=gl;
              }
          }
          for (int a = 0; a < 3; a++) car_up[a] += (gn[a] - car_up[a]) * k;
          float l = sqrtf(car_up[0]*car_up[0]+car_up[1]*car_up[1]+car_up[2]*car_up[2]);
          if (l > 1e-6f) { car_up[0]/=l; car_up[1]/=l; car_up[2]/=l; } }

        if ((raudit || daudit) && (ground_cat==WSURF_ROAD || ground_cat==WSURF_TERRAIN)) {
            float wr=carprof.wheel_r*(g_dbg.wheel_scale>0.05f?g_dbg.wheel_scale:1.0f);
            float res[4]; int wcat[4]; int coherent=1;
            wheel_contact_residuals(&scene,carpos,heading,car_up,&g_dbg.wheel,
                                    car_ride,wr,res,wcat);
            ca_frames[ground_cat]++;
            if (chassis_patch_ok) ca_patch_ok[ground_cat]++;
            else ca_patch_bad[ground_cat]++;
            for (int i=0;i<4;i++) {
                if (wcat[i]==WSURF_NONE) { ca_missing[ground_cat]++; coherent=0; }
                else if (wcat[i]!=ground_cat) { ca_mixed[ground_cat]++; coherent=0; }
            }
            if (coherent) {
                float fr=.5f*(res[0]+res[1]), rr=.5f*(res[2]+res[3]);
                if (fr<ca_fmin[ground_cat]) ca_fmin[ground_cat]=fr;
                if (fr>ca_fmax[ground_cat]) ca_fmax[ground_cat]=fr;
                if (rr<ca_rmin[ground_cat]) ca_rmin[ground_cat]=rr;
                if (rr>ca_rmax[ground_cat]) ca_rmax[ground_cat]=rr;
                float ad=fabsf(fr-rr); if(ad>ca_axlemax[ground_cat])ca_axlemax[ground_cat]=ad;
            }
        }

        tyre_fx_tick(&tyre_fx,dataroot,&g_stage1,stage1_active && player_motion_allowed &&
            race_state==1 && driving_keys && !sstatic && !capture_policy.freeze_motion);

        /* drifting? extend the tyre ribbons + puff smoke at the rear wheels */
        int drifting = (dmag > PHYS_MAXSPD*0.2f && speed > PHYS_MAXSPD*0.22f);
        /* tyre screech scales with how hard the back is sliding */
        g_skid = (race_state==1 && drifting)
               ? (0.12f + 0.45f*(dmag - PHYS_MAXSPD*0.2f)/PHYS_MAXSPD) : 0.0f;
        if (g_skid > 0.35f) g_skid = 0.35f;
        /* Tire marks (TM-2): once per vehicle update, after the frame's final
           integration, for wheels 0..3, only while gate G holds. */
        g_tm_frame++;tm_set_frame(&g_tm,g_tm_frame);
        if(stage1_active && g_stage1.contact_ready) {
            /* TM-2 clause 3: the current venue id (event route id; free roam 4000). */
            int tm_venue = world.city.race.active && world.city.race.ev >= 0
                         ? world.city.ev[world.city.race.ev].id : 4000;
            if(player_motion_allowed && tm_drive_gate(&g_stage1,tm_venue) && !sstatic && !capture_policy.freeze_motion) {
                TmWheelIn tm_in[4];float tm_origin[3];
                tm_drive_inputs(&g_stage1,g_tm_width,0,tm_in,tm_origin);
                TmGround tm_ground={tm_world_ground,&scene,0};
                tm_vehicle_update(&g_tm,&g_tm_player,tm_in,tm_origin,0,&tm_ground);
            }
        } else tm_vehicle_destroy(&g_tm_player);
        if (drifting) {
            float rx = carpos[0]-nf[0]*1.6f, ry = carpos[1]-nf[1]*1.6f;
            float rz = carpos[2]+0.05f;
            float curL[3]={rx+nr[0], ry+nr[1], rz}, curR[3]={rx-nr[0], ry-nr[1], rz};
            if (!stage1_active && skidpen) {   /* connect last frame's wheel points into ribbon segments */
                float *seg;
                seg=skid[skidhead]; seg[0]=prevL[0];seg[1]=prevL[1];seg[2]=prevL[2];
                seg[3]=curL[0];seg[4]=curL[1];seg[5]=curL[2];seg[6]=1.0f;
                skidhead=(skidhead+1)%MAXSKID; if(skidn<MAXSKID)skidn++;
                seg=skid[skidhead]; seg[0]=prevR[0];seg[1]=prevR[1];seg[2]=prevR[2];
                seg[3]=curR[0];seg[4]=curR[1];seg[5]=curR[2];seg[6]=1.0f;
                skidhead=(skidhead+1)%MAXSKID; if(skidn<MAXSKID)skidn++;
            }
            memcpy(prevL,curL,sizeof curL); memcpy(prevR,curR,sizeof curR); skidpen=!stage1_active;
            /* dense puffs at both wheels every frame; soft = many low-alpha billboards */
            float wheels[2][2] = {{curL[0],curL[1]},{curR[0],curR[1]}};
            for (int wi = 0; !(stage1_active && tyre_fx.texture.id) && wi < 2; wi++)
                for (int pc = 0; pc < 3 && smoken < MAXSMOKE; pc++) {
                    int si = smoken++;
                    smoke[si].p[0]=wheels[wi][0]+(rand()%100-50)*0.012f;
                    smoke[si].p[1]=wheels[wi][1]+(rand()%100-50)*0.012f;
                    smoke[si].p[2]=rz+0.2f+(rand()%30)*0.01f;
                    smoke[si].v[0]=(rand()%100-50)*0.0025f; smoke[si].v[1]=(rand()%100-50)*0.0025f;
                    smoke[si].v[2]=0.045f+(rand()%40)*0.0015f;
                    smoke[si].life=1.0f; smoke[si].size=0.55f+(rand()%40)*0.01f;
                }
        } else skidpen = 0;   /* lift the pen so the next drift starts a fresh ribbon */
        /* advance smoke particles (rise, expand, fade) */
        for (int i = 0; i < smoken; i++) {
            smoke[i].p[0]+=smoke[i].v[0]; smoke[i].p[1]+=smoke[i].v[1]; smoke[i].p[2]+=smoke[i].v[2];
            smoke[i].v[2]*=0.98f; smoke[i].size+=0.05f; smoke[i].life-=0.012f;
            if (smoke[i].life <= 0) smoke[i]=smoke[--smoken], i--;
        }

        {
            const float *eye=cam;
            memcpy(traffic_world.eye,eye,sizeof traffic_world.eye);
            traffic_world.view[0]=carpos[0]-cam[0];
            traffic_world.view[1]=carpos[1]-cam[1];
            if(hypotf(traffic_world.view[0],traffic_world.view[1])<0.5f) {
                traffic_world.view[0]=cosf(heading);
                traffic_world.view[1]=sinf(heading);
            }
        }
        pf_mark(PF_PLAYER_SIM);
        /* Take all speed decisions from the same frame, then apply driver
           inputs through the shared tyre/suspension/collision simulation. */
        int offer=-1;
        if(!ai_race && race_state==1) {
            AiCar player={.pos={carpos[0],carpos[1],carpos[2]},.head=heading,.spd=speed,
                .half_length=(carbb[3]-carbb[0])*.5f,.half_width=(carbb[4]-carbb[1])*.5f,
                .height=carbb[5]-carbb[2]};
            if(outrun_challenge && outrun_offer>=0 && !follow_roam_ai)
                ai_outrun_begin(ais,traffic_routes,outrun_offer,&player);
            for(int k=0;k<nai;k++)ai_traffic_follow(ais,traffic_routes,&roam_roads,k,nai,
                                                  follow_roam_ai?NULL:&player);
            if(!follow_roam_ai)offer=ai_outrun_challengeable(ais,traffic_routes,nai,&player);
            static int encounter_shown[N_OPENWORLD_AI],leads_shown[N_OPENWORLD_AI];
            for(int k=0;k<nai;k++)if(traffic_routes[k].racer) {
                const AiTraffic *r=&traffic_routes[k];
                if(r->encounter==AI_ENCOUNTER_RACING && r->lead_changes!=leads_shown[k]) {
                    leads_shown[k]=r->lead_changes;
                    outrun_notice=r->player_leads?"YOU TOOK THE LEAD":"LEAD LOST";
                    outrun_notice_until=SDL_GetTicks()+2000;
                    printf("OUTRUN: %s\n",r->player_leads?"player takes the lead":"rival takes the lead");
                }
                if(r->encounter==encounter_shown[k])continue;
                int e=encounter_shown[k]=r->encounter;
                if(e==AI_ENCOUNTER_RACING) {
                    outrun_slot=k;leads_shown[k]=r->lead_changes;
                    outrun_notice=r->player_leads?"OUTRUN: YOU LEAD":"OUTRUN: TAKE THE LEAD";
                    outrun_notice_until=SDL_GetTicks()+2500;
                    printf("OUTRUN: racer %d challenged, player %s; the leader wins %.0f m clear\n",
                           k,r->player_leads?"leads":"trails",AI_OUTRUN_LEAD_M);
                } else if(e!=AI_ENCOUNTER_CRUISE) {
                    outrun_until=outrun_notice_until=SDL_GetTicks()+4000;
                    outrun_notice=e==AI_ENCOUNTER_WON?"OUTRUN WON":"OUTRUN LOST";
                    printf("OUTRUN: %s after %.1f s, %d lead changes\n",e==AI_ENCOUNTER_WON?"won":"lost",
                           r->outrun_ticks/PHYS_TICKRATE,r->lead_changes);
                    if(career_on && g_career_data_ok) {
                        static char banked[48];int bank=career_outrun_result(&career,e==AI_ENCOUNTER_WON);
                        snprintf(banked,sizeof banked,"%s  %c$%d",outrun_notice,bank<0?'-':'+',abs(bank));outrun_notice=banked;
                        if(career_writable){cam_mkdir_parents(career_file);career_save(&career,career_file);}
                    }
                }
            }
        }
        lp_step(&ais[0],&race_drivers[0],&traffic_world,&g_cx,ks,driving_keys,race_state);
        outrun_offer=offer;outrun_challenge=0;
        pf_mark(PF_AI_FOLLOW);
        for (int k = 0; race_state == 1 && k < nai; k++) {
            if(ai_race && world.city.race.active && aipath.n>1) {
                AiCar player={.pos={carpos[0],carpos[1],carpos[2]},.head=heading,.spd=speed,
                    .half_length=(carbb[3]-carbb[0])*.5f,.half_width=(carbb[4]-carbb[1])*.5f,
                    .height=carbb[5]-carbb[2]};
                if(g_p2.active && k==0)continue;
                ai_race_step(ais,race_drivers,k,nai,
                    world.city.ev[world.city.race.ev].circuit,&traffic_world,&player);
                g_dbg.race_ai_target[k]=ai_race_pace(ais+k,race_drivers+k,k,&traffic_world,&player);
            }
            else if (ai_race && aipath.n > 1 && !(g_p2.active && k==0))
                ai_step(&ais[k], k, &aipath, &scene, start_idx,
                        p_lap*aipath.n + p_prev);
            else if (!ai_race && traffic_routes[k].present && !(g_p2.active && k==0)) {
                float oldx=ais[k].pos[0],oldy=ais[k].pos[1];
                ai_traffic_step(&ais[k],&traffic_routes[k],&roam_roads,&traffic_world);
                if(ais[k].target_speed>.02f && ais[k].ride.contact_mask &&
                   hypotf(ais[k].pos[0]-oldx,ais[k].pos[1]-oldy)<.001f) {
                    if(++traffic_routes[k].wait_ticks>180) {
                        traffic_routes[k].to=-1;traffic_routes[k].stop_reason=6;
                    }
                } else traffic_routes[k].wait_ticks=0;
            }
        }
        if(race_state==1 && race_traffic_count) {
            AiCar player={.pos={carpos[0],carpos[1],carpos[2]},.head=heading,.spd=speed,
                .half_length=(carbb[3]-carbb[0])*.5f,.half_width=(carbb[4]-carbb[1])*.5f,.height=carbb[5]-carbb[2]};
            for(int k=0;k<race_traffic_count;k++)if(traffic_routes[k].present)
                ai_traffic_follow(ais+N_RACE_AI,traffic_routes,&roam_roads,k,race_traffic_count,&player);
            for(int k=0;k<race_traffic_count;k++)if(traffic_routes[k].present) {
                AiCar *car=ais+N_RACE_AI+k;float oldx=car->pos[0],oldy=car->pos[1];
                ai_traffic_step(car,traffic_routes+k,&roam_roads,&traffic_world);
                if(car->target_speed>.02f && car->ride.contact_mask && hypotf(car->pos[0]-oldx,car->pos[1]-oldy)<.001f) {
                    if(++traffic_routes[k].wait_ticks>180){traffic_routes[k].to=-1;traffic_routes[k].stop_reason=6;}
                } else traffic_routes[k].wait_ticks=0;
            }
        }
        pf_mark(PF_AI_STEP);
        /* Solve player and traffic together: a later pair can re-open an earlier
           contact. Stopped cars in view remain solid. */
        float race_contact=0;
        if(race_state==1) {
          AiCar player={.pos={carpos[0],carpos[1],carpos[2]},.vel={vel[0],vel[1]},
              .spd=speed,.head=heading,.half_length=(carbb[3]-carbb[0])*.5f,
              .half_width=(carbb[4]-carbb[1])*.5f,.height=carbb[5]-carbb[2],
              .mass=g_vehicle_source_valid?g_vehicle_source.mass_tonnes:0,
              .ride=g_ride,.support=g_sup,.ride_ready=g_ride_ready};
          AiCar *contacts[N_WORLD_AI+1];int count=0;
          if(!follow_roam_ai)contacts[count++]=&player;
          for(int k=0;k<nai;k++)
              if(lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes))contacts[count++]=&ais[k];
          for(int k=0;k<race_traffic_count;k++)if(traffic_routes[k].present)
              contacts[count++]=ais+N_RACE_AI+k;
          float thud=ai_car_contacts(contacts,count,&traffic_world,
                                    follow_roam_ai?NULL:&player);
          race_contact=thud;
          if(thud>g_hit)g_hit=thud;
          memcpy(carpos,player.pos,sizeof player.pos);memcpy(vel,player.vel,sizeof player.vel);
          speed=player.spd;g_ride=player.ride;g_sup=player.support;
          if(g_p2.active)stage5_body_host_correction(&g_p2.drive,ais[0].pos,ais[0].vel);
        }
        if(drive_trace_file) {
            DriveTraceSample sample={.tick=drive_trace_tick++,.active=stage1_active,
                .race_state=race_state,.pedal=throttle,.steer=steer_filtered,.handbrake=handbrake,
                .heading=heading,.ground_fraction=drive_trace_ground_fraction,
                .walls=nwc,.rails=rpushed,.vehicle_contact=race_contact,
                .ride=g_ride_ready?&g_ride:NULL};
            memcpy(sample.position,carpos,sizeof sample.position);
            memcpy(sample.velocity,vel,sizeof sample.velocity);
            memcpy(sample.prepared_force,drive_trace_incoming,sizeof sample.prepared_force);
            if(!drive_trace_row(drive_trace_file,&g_stage1,&sample) ||
               (drive_trace_tick%60==0 && fflush(drive_trace_file))) {
                fprintf(stderr,"Driving trace write failed: %s\n",drive_trace_path);
                fclose(drive_trace_file);drive_trace_file=NULL;
            }
        }
        if(stage1_active && g_stage1.dynamic_initialized && (nwc || rpushed || race_contact>0))
            stage5_body_host_correction(&g_stage1,carpos,vel);
        /* Score and gates see the final pose, including vehicle contacts. */
        if(race_state==1 && !sstatic && !capture_policy.freeze_motion) {
            if(world.city.race.active && world.city.race.kind==N2_RACE_DRIFT)
                race_drift_step(&world.city.race.drift,vel,heading,
                    hypotf(carpos[0]-ground_old[0],carpos[1]-ground_old[1]),
                    g_ride_ready && g_ride.contact_mask!=0,nwc || rpushed || race_contact>0,1/PHYS_TICKRATE);
            world_race_update(&world,carpos[0],carpos[1]);
        }

        lp_progress(&world,ais,race_drivers,nai,race_state,racetimer+1);
        pf_mark(PF_AI_CONTACT);
        if(race_state==1 && !sstatic && !capture_policy.freeze_motion)
            world_props_step_collisions(1/PHYS_TICKRATE,&scene,obst,obstz,obstsrc,nobst);
        if(!ai_race && race_state==1 && racetimer%30==0) {
            nai=ai_traffic_update(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
            pf_spawns=1;
        }
        if(ai_race && world.city.race.active && race_state==1 && racetimer%30==0 &&
           race_has_traffic(world.city.race.kind,world.city.ev[world.city.race.ev].info.downhill)) {
            race_traffic_count=ai_traffic_update(&roam_roads,&traffic_world,ais+N_RACE_AI,
                traffic_routes,carpos,heading);pf_spawns=1;
        }
        draw_nai=race_traffic_count?N_RACE_AI+race_traffic_count:nai;
        traffic_world.ambient_count=race_traffic_count;
        if(g_ai_audit_hook && !ai_race && race_state==1) {
            AiCar audit_player={.pos={carpos[0],carpos[1],carpos[2]},.vel={vel[0],vel[1]},
                .spd=speed,.head=heading,.half_length=(carbb[3]-carbb[0])*.5f,
                .half_width=(carbb[4]-carbb[1])*.5f,.height=carbb[5]-carbb[2]};
            g_ai_audit_hook(ais,traffic_routes,nai,&roam_roads,&traffic_world,
                            follow_roam_ai?NULL:&audit_player,racetimer);
        }
        if(heat_active && ++heat_ticks>=15) {
            heat_ticks=0;heatmap_begin(&g_dbg.heatmap,.25f);
            for(int k=0;k<draw_nai;k++)if(lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes)) {
                int slot=ai_actor_slot(k,ai_race);
                int from=slot<0?-1:traffic_routes[slot].from;
                int to=slot<0?-1:traffic_routes[slot].to;
                if(from<0 || from>=roam_roads.n || to<0 || to>=roam_roads.n)from=to=-1;
                const float *a=from>=0?roam_roads.xy+2*from:ais[k].pos;
                const float *b=to>=0?roam_roads.xy+2*to:ais[k].pos;
                heatmap_car(&g_dbg.heatmap,k,slot<0?0:traffic_routes[slot].respawns,
                    from,to,a,b,ais[k].pos,hypotf(ais[k].vel[0],ais[k].vel[1])*PHYS_TICKRATE,
                    slot<0 || (!ai_race && ai_traffic_is_racer(slot)),.25f);
            }
            heatmap_end(&g_dbg.heatmap);
        }
        pf_mark(PF_AI_SPAWN);
        g_dbg.traffic_active=g_dbg.traffic_racers=0;
        g_dbg.traffic_available=roam_roads.n>0 && race_state==1 && (!ai_race || (world.city.race.active &&
            race_has_traffic(world.city.race.kind,world.city.ev[world.city.race.ev].info.downhill)));
        for(int k=0;k<draw_nai;k++)if(lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes)) {
            if(ai_race?k<nai:ai_traffic_is_racer(k))g_dbg.traffic_racers++;
            else g_dbg.traffic_active++;
        }
        if (follow_roam_ai && !ai_race && race_state == 1 && nai>0 &&
            traffic_routes[0].present) {
            memcpy(carpos,ais[0].pos,sizeof ais[0].pos);
            heading=ais[0].head;speed=ais[0].spd;
            g_ride=ais[0].ride;g_sup=ais[0].support;g_ride_ready=ais[0].ride_ready;
            phys_ride_up(&g_ride,heading,car_up);steer_filtered=ais[0].steer;
            nf[0]=fwd[0]=cosf(heading);nf[1]=fwd[1]=sinf(heading);
            nr[0]=nf[1];nr[1]=-nf[0];
            vel[0]=nf[0]*speed;vel[1]=nf[1]*speed;
        }
        if (ai_race && !world.city.race.active && race_state == 1 && aipath.n > 1) { /* player lap */
            int prel = (n2_nearest_wp(&aipath, carpos[0], carpos[1]) - start_idx
                        + aipath.n) % aipath.n;
            if (p_prev > aipath.n*3/4 && prel < aipath.n/4) p_lap++;
            p_prev = prel;
        }

        /* The display clock follows simulation time and freezes at the finish. */
        hud_race_clock_step(&hud_race_clock,
            world.city.race.active?world.city.race.ev:ai_race?world.city.nev:-1,
            race_prepare_pending?0:race_state,1.0/PHYS_TICKRATE);
        int early_drag_failure=race_drag_failure(drag_gear.failed,wall_impulse,race_contact);
        if(drag_active && race_state==1 && early_drag_failure) {
            world.city.race.failed=early_drag_failure;world.city.race.finished=1;
            race_state=2;finish_place=nai+1;
        }
        drag_failure_checked=1;
        {   /* the player's lap records; drifting is scored instead */
            const WRace *R = &world.city.race; int timed = ai_race && R->active && race_state == 1 && !R->failed && R->kind != N2_RACE_DRIFT;
            double lap = lap_timer_step(&lap_timer, timed, R->lap, R->finished, timed && world.city.ev[R->ev].circuit, hud_race_clock.elapsed);
            int record = lap > 0 ? world.city.ev[R->ev].id + (world.city.ev[R->ev].backward ? LAP_BACKWARD : 0) : 0;
            if (lap > 0 && lap_record_offer(&laps, record, lap)) {
                printf("lap record: track %d, %.2f s\n", record, lap);
                if (laps_file[0]) {
                    if (laps_writable) cam_mkdir_parents(laps_file);
                    int ok = laps_writable && lap_records_save(&laps, laps_file);
                    save_notice_report(ok, 1);
                    if (!ok) fprintf(stderr, "Laps: could not write %s\n", laps_file);
                }
            }
        }
        /* race state machine: countdown -> racing -> finished */
        racetimer++;
        if (race_state == 0 && !race_prepare_pending && racetimer >= COUNTDOWN) {
            race_state = 1; racetimer = 0;
            world_race_begin(&world.city.race,carpos[0],carpos[1]);
        }
        host_finish_step(&finish_policy);
        int drag_failure=drag_failure_checked ? 0 : race_drag_failure(drag_gear.failed,wall_impulse,race_contact);
        if(drag_active && race_state==1 && drag_failure) {
            world.city.race.failed=drag_failure;world.city.race.finished=1;
            race_state=2;finish_place=nai+1;
        }
        if(ai_race && race_state==1 && world.city.race.active && world.city.race.finished && host_finish_ready(&finish_policy)) {
            finish_place=host_finish_place(&finish_policy,&world.city.race,race_drivers,nai);
            race_state=2;
        }
        if (ai_race && !world.city.race.active && race_state == 1 && p_lap >= LAP_TARGET) {
            int ahead = 0, pp = p_lap*aipath.n + p_prev;
            for (int k = 0; k < nai; k++)
                if (ais[k].lap*aipath.n + ais[k].prevrel > pp) ahead++;
            finish_place = ahead + 1;
            race_state = 2;
        }

        /* A tournament: who crosses the line when, and the points as the player does. */
        int tour_open = 0;   /* races of it are still to come: nothing to bank yet */
        if (g_tour.races && ai_race && race_state >= 1 && !career_recorded) {
            for (int k = 0; k < nai && race_state == 1; k++) if (race_drivers[k].progress.finished) tour_crossed(&g_tour, k + 1);
            if (race_state == 2) {
                float progress[TOUR_CARS] = {0};
                g_tour.cars = nai + 1 < TOUR_CARS ? nai + 1 : TOUR_CARS;
                for (int k = 0; k < nai && k + 1 < TOUR_CARS; k++) {
                    if (race_drivers[k].progress.finished) tour_crossed(&g_tour, k + 1);   /* those already counted ahead of the player */
                    progress[k + 1] = world_race_progress_value(&race_drivers[k].progress, ais[k].pos[0], ais[k].pos[1]);
                }
                if (!world.city.race.failed) tour_crossed(&g_tour, 0);
                tour_score(&g_tour, progress);
                int place = tour_place(&g_tour, 0);
                tour_open = g_tour.done < g_tour.races;
                if (tour_open) snprintf(g_tour_notice, sizeof g_tour_notice, "Race %d of %d: %d%s, %d points", g_tour.done, g_tour.races,
                                        g_tour.last[0], tour_ordinal(g_tour.last[0]), g_tour.points[0]);
                else {
                    snprintf(g_tour_notice, sizeof g_tour_notice, "Tournament: %d%s, %d points", place, tour_ordinal(place), g_tour.points[0]);
                    finish_place = place;   /* the event is won by the standings */
                }
                printf("Career: race %d of %d, place %d; %d points, %d%s in the standings\n", g_tour.done, g_tour.races,
                       g_tour.last[0], g_tour.points[0], place, tour_ordinal(place));
            }
        }
        /* Bank an authored event's result once, on the tick it finishes. */
        if (race_state != 2) career_recorded = 0;
        else if (!career_recorded) {
            career_recorded = 1; career_pay = 0;
            if (!tour_open && career_on && world.city.race.active && !quick_ev) {
                int pay = career_race_result(&career, world.city.ev[world.city.race.ev].id,
                    world.city.race.kind, finish_place, world.city.race.failed);
                if (finish_place == 1 && !world.city.race.failed) {   /* a win counts for one career event (SHOP-03) */
                    shop_prices_load(dataroot);
                    ShopProgress g = shop_progress_of(&career);
                    int ev = g_career_race_ev >= 0 && g_career_race_ev < g_career_data.nev ? g_career_race_ev
                           : shop_career_event_for(&g_career_data, &g, world.city.ev[world.city.race.ev].id, shop_event_won, &career);
                    if (ev >= 0) {
                        char key[24]; snprintf(key, sizeof key, "CEV/%08x", g_career_data.ev[ev].hash);
                        career_grant(&career, key);
                        ShopProgress after = shop_progress_of(&career);
                        printf("Career: %s won (stage %d%s)\n", g_career_data.ev[ev].name, after.stage, after.stage > g.stage ? ", new stage" : "");
                        if (g.signed_on[g.stage] && (after.stage > g.stage || g_career_data.ev[ev].hash == g_career_data.last[g.stage])) {   /* the contract is filled */
                            char car_key[24]; snprintf(car_key, sizeof car_key, "FREECAR/%d", g.stage); career_grant(&career, car_key);
                            snprintf(g_mail_notice, sizeof g_mail_notice, "Free sponsor car at the car lot"); g_mail_notice_until = SDL_GetTicks() + 20000;
                        }
                        g_sponsor_ask = 1;
                        if (pay < 0) pay = 0;
                        { int prize = g_career_data.ev[ev].prize + career_sponsor_pay(&career, &g_career_data.ev[ev]); career.money += prize - pay; pay = prize; }   /* the event's own (CAR-02) */
                        g_offer_dirty = 1;
                    }
                }
                g_career_race_ev = -1;
                if (pay > 0) career_pay = pay;
                if (pay >= 0 && career_writable) cam_mkdir_parents(career_file);
                if (pay >= 0) {
                    int ok = career_writable && career_save(&career, career_file);
                    save_notice_report(ok, 1);
                    if (!ok) fprintf(stderr, "Career: could not write %s\n", career_file);
                }
            }
        }

        if (ai_race && world.city.race.active) {
            PostRaceSample sample = { .phase=race_state, .timed=world.city.race.kind!=N2_RACE_DRIFT,
                .place=finish_place, .failed=world.city.race.failed, .count=nai,
                .seconds=hud_race_clock.elapsed, .car=carname, .points={world.city.race.drift.bank} };
            for (int k=0; k<nai && k<PR_MAX_CARS-1; k++) {
                sample.points[k+1]=race_drivers[k].progress.drift.bank + race_drivers[k].progress.drift.chain;
                sample.finished[k]=race_drivers[k].progress.finished;
                sample.out[k]=race_drivers[k].progress.failed || race_drivers[k].drive.failed;
            }
            pr_sample(&results_info, &sample);
        }

        if(race_log.file) {
            race_log.tick++;
            if(nwc || race_contact>0)race_log_write(&race_log,"CONTACT,%ld,%d,%.3f,%.3f,%.3f,%.3f,%.3f\n",
                race_log.tick,nwc,wall_impulse,race_contact,carpos[0],carpos[1],carpos[2]);
            for(int q=0;q<nwc && q<8;q++) {
                const PhysWallContact *hit=wc+q;
                race_log_write(&race_log,"WALL,%ld,%d,%d,%.3f,%.3f,%.4f,%.4f,%.4f,%.3f,",
                    race_log.tick,hit->mesh,hit->tri,hit->cx,hit->cy,hit->nx,hit->ny,hit->pen,hit->span);
                race_log_text(&race_log,hit->mesh>=0 && hit->mesh<scene.count?scene.meshes[hit->mesh].sname:"");
                race_log_write(&race_log,"\n");
            }
            if(race_log.tick%6==0 || race_state==2) {
                WGroundHit hit={0};int cat=world_ground_hit(&scene,carpos[0],carpos[1],carpos[2],&hit);
                int event=world.city.race.active?world.city.ev[world.city.race.ev].id:0;
                race_log_write(&race_log,"PLAYER,%ld,%.3f,%d,%d,%d,%d,%.3f,%.3f,%.3f,%.5f,%.2f,%.3f,%.3f,%d,%.3f,%d,%d,%.3f,%.3f,%.3f,%d,%.1f,%d,",
                    race_log.tick,race_log.tick/PHYS_TICKRATE,event,race_state,world.city.race.next,world.city.race.lap,
                    carpos[0],carpos[1],carpos[2],heading,PHYS_KMH(speed),throttle,steer,g_ride.contact_mask,
                    hit.z,cat,nwc,race_contact,frame_seconds*1000,drag_lane,drag_gear.gear,drag_gear.rpm,world.city.race.failed);
                race_log_text(&race_log,cat!=WSURF_NONE && hit.mesh>=0 && hit.mesh<scene.count?scene.meshes[hit.mesh].sname:"");
                race_log_write(&race_log,"\n");
                for(int k=0;k<draw_nai;k++)if(lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes)) {
                    int slot=ai_actor_slot(k,ai_race),racer=ai_race && k<nai;
                    const AiRace *driver=racer?race_drivers+k:NULL;
                    race_log_write(&race_log,"CAR,%ld,%d,%s,%.3f,%.3f,%.3f,%.5f,%.2f,%.2f,%d,%d,%d,%.3f,%d,%d,%d,%u,%d\n",
                        race_log.tick,k,racer?"opponent":"traffic",ais[k].pos[0],ais[k].pos[1],ais[k].pos[2],
                        ais[k].head,PHYS_KMH(ais[k].spd),PHYS_KMH(ais[k].target_speed),ais[k].ride.contact_mask,
                        ais[k].render_visible,driver?driver->drive.segment:traffic_routes[slot].from,
                        driver?driver->drive.error:traffic_routes[slot].lane_offset,driver?driver->blocked:0,
                        driver?driver->drive.failed:0,driver?driver->progress.next:0,
                        slot>=0?traffic_routes[slot].respawns:0,slot>=0?traffic_routes[slot].stop_reason:0);
                }
                race_log.samples++;
            }
            if(race_log.tick%60==0)race_log_flush(&race_log);
            if(race_state==2){race_log_write(&race_log,"RESULT,%ld,%d,%d\n",race_log.tick,finish_place,world.city.race.failed);race_log_stop(&race_log);}
        }

        /* M132-R capture freeze: latch the position production placed at the
           start line and hold it. Zeroing throttle and velocity is not enough --
           the ride settles and the wall push nudges over the following frames --
           and the requirement is a capture AT the placed pose, not near it.
           Capture mode only; nothing here runs in play. */
        if (poseshot && race_state != 3) {
            /* pinned at the PLACEMENT frame -- the frame the start-line snap /
               grid slot put the car down -- not at the countdown end 180 frames
               later, by which point it has already drifted (2.27 m on L4RA). */
            static float posepin[3]; static int pinned = 0;
            if (!pinned) { posepin[0]=carpos[0]; posepin[1]=carpos[1]; posepin[2]=carpos[2]; pinned=1;
                           g_pose_t0 = SDL_GetTicks(); g_pose_f0 = ra_f;
                           printf("POSE pinned at placement frame %ld -> "
                                  "(%.3f, %.3f, %.3f)\n",
                                  ra_f, carpos[0], carpos[1], carpos[2]); }
            carpos[0]=posepin[0]; carpos[1]=posepin[1]; carpos[2]=posepin[2];
        }
        phys_landing_camera(&landing_offset,&landing_velocity,
            g_ride_ready && !sstatic && !capture_policy.freeze_motion
            ? g_ride.impact:0,1/PHYS_TICKRATE);
        if(stage1_active) {
            float mean=0;for(int k=0;k<4;k++)mean+=g_stage1.drivetrain.wheel[k].phi*.25f;
            player_wheel_angle=fmodf(mean,6.2831853f);
        } else player_wheel_angle=fmodf(player_wheel_angle+speed/
            fmaxf(carprof.wheel_r*sim_wheel_scale,.05f),6.2831853f);
        for(int k=0;k<draw_nai;k++)if(lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes)) {
            float radius=ais[k].tyre_radius>0?ais[k].tyre_radius:opponent_profile.wheel_r;
            ais[k].wheel_angle=fmodf(ais[k].wheel_angle+ais[k].spd/
                fmaxf(radius*sim_wheel_scale,.05f),6.2831853f);
        }
        if(race_state!=3)for(int i=0;i<skidn;i++)skid[i][6]-=.0018f;
        /* Consume edge inputs once, including after zero-tick render frames. */
        drag_shift=drag_change=0;
        pose_now=(AiCar){.pos={carpos[0],carpos[1],carpos[2]},.vel={vel[0],vel[1]},.head=heading,.spd=speed,
            .wheel_angle=player_wheel_angle,.steer=steer_filtered,.ride=g_ride,.ride_ready=g_ride_ready};
        if(stage1_active)memcpy(pose_now.wheel_steer,g_stage1.wheel_angle,sizeof pose_now.wheel_steer);
        dynamic_now=drive_presentation_capture(&g_stage1);
        if(!dynamic_before.valid)dynamic_before=dynamic_now;
        else for(int k=0;k<4;k++)dynamic_now.phase[k]=dynamic_before.phase[k]+g_stage1.wheel_angular_travel[k];
        /* Use the actual angular travel, even when a fast wheel turns > pi
           or its bounded phase wraps through zero during this tick. */
        pose_before.wheel_angle=player_wheel_angle-(stage1_active?g_stage1.wheel_travel:
            speed/fmaxf(carprof.wheel_r*sim_wheel_scale,.05f));
        {   /* gameplay camera: one update per simulation tick (SPEC 6) */
            char gpresent[N_WORLD_AI];
            GameCamProbe gprobe={&scene,(const float (*)[4])world.neighborhood.mbb,ais,gpresent,draw_nai};
            for(int k=0;k<draw_nai;k++)gpresent[k]=lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes);
            int incar=gc.cam.requested==CAM_BUMPER || gc.cam.requested==CAM_HOOD;
            gamecam_tick(&gc,carpos,vel,heading,g_ride_ready?&g_ride:NULL,car_body_ride,gc_drift,
                         incar?&gprobe:NULL,sim_tick==0 && pose_snap);
        }
        lp_camera(&ais[0],&g_cx,ks,driving_keys,sim_tick==0 && pose_snap);
        shake_now=landing_offset;
        for(int k=0;k<draw_nai;k++) {
            ai_pose_now[k]=ais[k];
            float radius=ais[k].tyre_radius>0?ais[k].tyre_radius:opponent_profile.wheel_r;
            ai_pose_before[k].wheel_angle=ais[k].wheel_angle-ais[k].spd/fmaxf(radius*sim_wheel_scale,.05f);
            int slot=ai_actor_slot(k,ai_race);
            if(k>=pose_nai || !ai_pose_present[k] || (slot>=0 &&
                (!traffic_routes[slot].present || ai_pose_generation[k]!=traffic_routes[slot].respawns)))
                ai_pose_before[k]=ai_pose_now[k]; /* births/respawns snap, never sweep through the world */
        }
        }
        /* A reset/car swap may render before another simulation tick. */
        if(stage1_active)stage1_presentation(&g_stage1,&gear,&gear_changing);
        float render_alpha=pause_frame || pose_snap || deterministic_sim || sstatic || capture_policy.freeze_motion
            ?1:(float)(sim_clock.remainder*PHYS_TICKRATE);
        AiCar render_player,render_ais[N_WORLD_AI];
        ai_render_pose(&render_player,&pose_before,&pose_now,render_alpha);
        for(int k=0;k<draw_nai;k++)ai_render_pose(&render_ais[k],&ai_pose_before[k],&ai_pose_now[k],render_alpha);
        if(follow_roam_ai && !ai_race && nai>0 && traffic_routes[0].present)render_player=render_ais[0];
        int render_dynamic_body=stage1_active && g_stage1.dynamic_initialized && !follow_roam_ai;
        DrivePresentation dynamic_render=drive_presentation_mix(&dynamic_before,&dynamic_now,render_alpha);
        float render_up[3]={car_up[0],car_up[1],car_up[2]};
        if(!deterministic_sim && render_player.ride_ready && !sstatic && !capture_policy.freeze_motion)
            phys_ride_up(&render_player.ride,render_player.head,render_up);
        if(render_dynamic_body){
            memcpy(render_up,dynamic_render.axes.up,sizeof render_up);
            float bottom=0;for(int k=0;k<4;k++)bottom+=(g_stage1.contacts.car.mount[k][2]-g_stage1.contacts.car.radius[k])*.25f;
            for(int k=0;k<3;k++)render_player.pos[k]=dynamic_render.origin[k]+dynamic_render.axes.up[k]*bottom;
            render_player.head=atan2f(dynamic_render.axes.forward[1],dynamic_render.axes.forward[0]);
        }
        float render_landing=shake_before+render_alpha*(shake_now-shake_before);

        /* Inside a shop the car stands in the shop's own interior: the platform scene
           replaces the street, as the original moves the car into the shop. */
        int menu_room = main_menu_is_open(main_menu) && main_menu_screen(main_menu) != MM_SPLASH;
        int showroom = menu_room ? shop_platform_load(&shop_room, dataroot, SHOP_PLATFORM_SHOWROOM)
                                 : shop_ui_inside(shop_ui) && shop_platform_load(&shop_room, dataroot, shop_menu.kind);
        if (pose_snap || main_menu_is_open(main_menu) || shop_ui_is_open(shop_ui))
            exhaust_flame_reset(&exhaust_flame);
        if (showroom) {   /* the turntable is level: the slope and the springs of the street outside stay there */
            render_dynamic_body = 0;
            render_up[0] = render_up[1] = 0.0f; render_up[2] = 1.0f;
        }
        /* camera: menu = slow orbit around the parked car; else chase cam */
        float want[3];
        float chase=car_chase_distance(carbb,g_dbg.chase_distance);
        if (showroom) {   /* inside the shop: the retail preview camera of the part in focus (SHOP-12); the
                             room faces it, so the car turns on its turntable as the presets turn it */
            /* the category carousel and the front end show the whole car (a choice, SHOP-12); a category's
               part preset once its items are open */
            int fc = menu_room ? -1 : shop_ui_open_cat(shop_ui);
            int row = fc >= 0 && shop_menu.kind != SHOP_PERFORMANCE ? shop_menu.cat[fc].cam : SCAM_STATIC;
            const ShopCamPreset *to = shop_cam_preset(row, g_dbg.car_name);
            if (!shop_cam_live || pose_snap || shot) shop_cam_cur = *to;
            else shop_cam_ease(&shop_cam_cur, to, 1.0f - powf(0.93f, frame_scale));   /* about half a second */
            shop_cam_live = 1;
            shop_cam_pose(&shop_cam_cur, render_player.pos, render_player.head, want, shop_cam_aim, &shop_cam_view);
        } else if (race_state == 3) {              /* orbit the parked car, framing the city around it */
            menuspin += 0.006f*frame_scale;
            want[0] = render_player.pos[0] + cosf(menuspin)*16.0f;
            want[1] = render_player.pos[1] + sinf(menuspin)*16.0f;
            want[2] = render_player.pos[2] + 8.0f;
        } else if (shotyaw < 1e8f) {        /* --shot-yaw/pitch: fixed camera */
            float horizontal = chase * cosf(shotpitch);
            want[0] = render_player.pos[0]-cosf(shotyaw)*horizontal;
            want[1] = render_player.pos[1]-sinf(shotyaw)*horizontal;
            want[2] = render_player.pos[2]+g_dbg.chase_height +
                      sinf(shotpitch)*chase;
        } else {                            /* chase: behind + above, tunable */
            float view_heading=render_player.head;
            if(world.city.race.active && world.city.race.kind==N2_RACE_DRIFT && hypotf(render_player.vel[0],render_player.vel[1])>.03f) {
                float angle=atan2f(render_player.vel[1],render_player.vel[0])-render_player.head;
                view_heading+=.6f*atan2f(sinf(angle),cosf(angle));
            }
            want[0] = render_player.pos[0]-cosf(view_heading)*chase;
            want[1] = render_player.pos[1]-sinf(view_heading)*chase;
            want[2] = render_player.pos[2]+g_dbg.chase_height;
        }
        int free_active=g_dbg.freecam && race_state!=3 && shotyaw>=1e8f;
        int cover_view=shop_ui_cover_open(shop_ui);   /* the photographer's view, from the front and low down (CAR-08) */
        int orbit_active=!free_active && (perf_orbit!=0.0f || cover_view) && race_state!=3 && shotyaw>=1e8f;
        if(orbit_active && orbit_was_active && perf_orbit!=0.0f && !pause_frame)orbit_yaw+=perf_orbit;
        if(orbit_active) {
            if(!orbit_was_active) {
                orbit_yaw=atan2f(render_player.pos[1]-cam[1],render_player.pos[0]-cam[0])-render_player.head;
                orbit_pitch=.2f;
            }
            float yaw=render_player.head+orbit_yaw;
            want[0]=render_player.pos[0]-cosf(yaw)*chase*cosf(orbit_pitch);
            want[1]=render_player.pos[1]-sinf(yaw)*chase*cosf(orbit_pitch);
            want[2]=render_player.pos[2]+g_dbg.chase_height+chase*sinf(orbit_pitch);
            if(cover_view) {
                yaw=render_player.head+(float)M_PI-.55f;orbit_yaw=yaw-render_player.head;orbit_pitch=.2f;
                want[0]=render_player.pos[0]-cosf(yaw)*6.4f;want[1]=render_player.pos[1]-sinf(yaw)*6.4f;want[2]=render_player.pos[2]+1.15f;
            }
        }
        orbit_was_active=orbit_active;
        /* Normalize the chase spring to elapsed time, independently of FPS. */
        float k = g_dbg.chase_stiffness; if (k < 0.02f) k = 0.02f; if (k > 1.0f) k = 1.0f;
        k=1-powf(1-k,frame_scale);
        if (orbit_active || shotyaw < 1e8f || showroom) k = 1.0f;   /* capture pose must be exact, not eased */
        static float camtgt[3]; static int camtgt_init = 0;
        if (!showroom) shop_cam_live = 0;
        float idealtgt[3] = { render_player.pos[0], render_player.pos[1], render_player.pos[2]+1.5f };  /* car centre, slightly up */
        if (showroom) memcpy(idealtgt, shop_cam_aim, sizeof idealtgt);
        if (cover_view) idealtgt[2] = render_player.pos[2] + .75f;
        if (!camtgt_init) { camtgt[0]=idealtgt[0]; camtgt[1]=idealtgt[1]; camtgt[2]=idealtgt[2]; camtgt_init=1; }
        int camera_mode=free_active?3:orbit_active?2:race_state==3?1:0;
        if(pose_snap || camera_history_mode!=camera_mode) {
            memcpy(camera_want_before,want,sizeof want);
            memcpy(camera_target_before,idealtgt,sizeof idealtgt);
        }
        /* Escape can be queued during loading, before the first chase frame. */
        if (pause_frame && camera_history_mode < 0 && !free_active) {
            memcpy(cam, want, sizeof want);
            memcpy(camtgt, idealtgt, sizeof idealtgt);
        }
        if(deterministic_sim) { /* Keep existing fixed-tick captures/audits exact. */
            if(!free_active)for(int c=0;c<3;c++)cam[c]+=(want[c]-cam[c])*k;
            for(int c=0;c<3;c++)camtgt[c]+=(idealtgt[c]-camtgt[c])*k;
        } else {
            float stiffness=orbit_active || shotyaw<1e8f?1:g_dbg.chase_stiffness;
            if(!free_active)render_camera_ease(cam,camera_want_before,want,stiffness,frame_scale);
            render_camera_ease(camtgt,camera_target_before,idealtgt,stiffness,frame_scale);
        }
        memcpy(camera_want_before,want,sizeof want);
        memcpy(camera_target_before,idealtgt,sizeof idealtgt);
        camera_history_mode=camera_mode;
        float look[3] = { camtgt[0]-cam[0], camtgt[1]-cam[1], camtgt[2]-cam[2] };
        /* Gameplay camera (docs/CAMERA.md) replaces the chase spring whenever the
           player is driving and no capture/debug camera owns the view. The menu
           orbit, --shot-yaw captures and the F free camera keep
           their own paths above. */
        int gcam_on=race_state!=3 && shotyaw>=1e8f && !free_active && !orbit_active && !showroom;   /* the shop keeps its own view */
        CamPose gcam_pose; memset(&gcam_pose,0,sizeof gcam_pose);
        CamCarFrame camera_frame={0};
        if(gcam_on) {
            if(!gc.cam.started)
                gamecam_tick(&gc,carpos,vel,heading,g_ride_ready?&g_ride:NULL,car_body_ride,gc_drift,NULL,1);
            float gup[3]={render_up[0],render_up[1],render_up[2]};
            if(render_player.ride_ready && !sstatic && !capture_policy.freeze_motion)
                phys_ride_body_up(&render_player.ride,render_player.head,gup);
            CamCarFrame gframe; cam_car_axes(render_player.head,gup,&gframe);
            if(render_dynamic_body){memcpy(gframe.fwd,dynamic_render.axes.forward,sizeof gframe.fwd);memcpy(gframe.left,dynamic_render.axes.lateral,sizeof gframe.left);memcpy(gframe.up,dynamic_render.axes.up,sizeof gframe.up);}
            for(int c=0;c<3;c++)gframe.pos[c]=render_player.pos[c]+gframe.up[c]*car_body_ride;
            camera_frame=gframe;
            cam_render_pose(&gc.render_before,&gc.cam,&gframe,render_alpha,&gcam_pose);
            for(int c=0;c<3;c++) {
                cam[c]=gcam_pose.eye[c];camtgt[c]=gcam_pose.look[c];
                look[c]=gcam_pose.look[c]-gcam_pose.eye[c];
            }
            g_dbg.cam_option=gc.settings.opt[0];g_dbg.cam_view=gcam_pose.view;g_dbg.cam_look_back=gc.look_back;
        }
        if(mlook && (!gcam_on || !gc.settings.mouse_look || mouse_look.local.view!=gcam_pose.view ||
                     mouse_look_back!=gc.look_back || pose_snap)){
            mlook=0;SDL_SetRelativeMouseMode(SDL_FALSE);
        }
        if(mlook){
            cam_mouse_look_pose(&mouse_look,&camera_frame,&gcam_pose);
            for(int c=0;c<3;c++){
                cam[c]=gcam_pose.eye[c];camtgt[c]=gcam_pose.look[c];
                look[c]=gcam_pose.look[c]-gcam_pose.eye[c];
            }
        }
        displayed_camera_ready=gcam_on;
        int player_hidden=follow_roam_ai || (gcam_on && gcam_pose.hide_car);
        if(free_active!=free_was_active) {
            if(free_active) {
                free_yaw=atan2f(look[1],look[0]);
                free_pitch=atan2f(look[2],hypotf(look[0],look[1]));
            }
            SDL_SetRelativeMouseMode(free_active || mlook?SDL_TRUE:SDL_FALSE);
            free_was_active=free_active;
        }
        if(free_active) {
            float move[3]={ (ks[SDL_SCANCODE_W]?1.f:0)-(ks[SDL_SCANCODE_S]?1.f:0),
                           (ks[SDL_SCANCODE_D]?1.f:0)-(ks[SDL_SCANCODE_A]?1.f:0),
                           (ks[SDL_SCANCODE_E]?1.f:0)-(ks[SDL_SCANCODE_Q]?1.f:0) };
#ifdef DEBUG_UI
            if(g_devui && dbgui_want_keyboard())memset(move,0,sizeof move);
#endif
            render_free_camera(cam,free_yaw,free_pitch,move,
                g_dbg.speed*frame_scale*(ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_RSHIFT]?3:1),look);
        }



        RhiFrameInfo frame;
        RhiResult frame_result = rhi_frame_begin(&frame);
        if (frame_result == RHI_ERR_SKIP_FRAME) {
            /* minimised or zero-sized window: nothing can be presented; keep pumping events */
            SDL_Delay(20);
            continue;
        }
        if (frame_result != RHI_OK) {   /* e.g. the main target could not be recreated after a resize */
            fprintf(stderr, "rhi_frame_begin failed (%d)\n", (int)frame_result);
            running = 0;
            continue;
        }
        int W = frame.width, H = frame.height;
        pf_mark(PF_CAMERA); pf_gpu(pf_frame,0);
        LocalView local_view;
        lp_view_begin(&local_view,W,&H,player_hidden,cam,camtgt,look,&gcam_pose,&camera_frame,
                      g_p2.active && gcam_on && !showroom);
    draw_local_view:;
        const float *view_car=g_p2.view?render_ais[0].pos:render_player.pos;
        /* the sky is cleared to the fog colour: distant geometry dissolves
           into exactly what the horizon shows */
        if (!g_p2.view) {
            rhi_cmd_clear_main((const float[4]){g_dbg.fog_r, g_dbg.fog_g, g_dbg.fog_b, 1}, 1.0f);
            if(local_view.count==2)rhi_cmd_set_viewport(0,local_view.height-H,W,H);
        }
        ug2_vec3(rp.p->uFogColor, g_dbg.fog_r, g_dbg.fog_g, g_dbg.fog_b);
        rp.p->uFogDensity = showroom ? 0.0f : g_dbg.fog_density;
        int room_saved_track = g_dbg.show_track, room_saved_nai = draw_nai;
        if (showroom) { g_dbg.show_track = 0; draw_nai = 0; }
        rp.p->uUVCheck = (float)g_dbg.show_uv_checker;
        float weather_time = shot ? (float)pf_frame/60.0f : (SDL_GetTicks()-t0)*0.001f;
        rp.p->uWeatherTime = weather_time;
        rp.p->uRainIntensity = g_dbg.rain_intensity;
        rp.p->uWetness = 0;
        rp.p->uPaintLights = 0;

        float P[16], V[16], MVP[16];
        /* Keep the near plane inside the camera collision sphere so nearby
           walls cannot be cut open even after the eye retracts. */
        float znear = gcam_on ? gcam_pose.znear : 0.1f;
        /* Far plane from the same fog policy: nothing beyond the 1%-contribution
           distance is drawn, so the depth range only has to cover it (plus 20%
           headroom for batches straddling the gate). Vistas get their own deep
           frustum in the background pass below, exactly as the sky does. */
        float zfar = g_dbg.fog_density > 1e-5f
                   ? 1.2f * sqrtf(-logf(0.01f)) / g_dbg.fog_density : 2000.0f;
        if (zfar < 500.0f) zfar = 500.0f;
        if(gcam_on)cam_projection(arg_cam_projection,gcam_pose.fov_bau,W,H,GAMECAM_MAIN_VIEW_SCALING,znear,zfar,P);
        else if(showroom)cam_projection(arg_cam_projection,(int)(shop_cam_cur.fov*(65536.0f/360.0f)),W,H,GAMECAM_MAIN_VIEW_SCALING,znear,zfar,P);   /* SHOP-12: the shop is drawn in the main view */
        else mat_persp(0.9f, (float)W/H, znear, zfar, P);
        float view_cam[3]={cam[0],cam[1],cam[2]};
        if(!gcam_on && !free_active && !orbit_active && race_state==1 && !sstatic && !capture_policy.freeze_motion && !showroom) {
            view_cam[2]+=render_landing;
            look[2]-=render_landing;
        }
        if(!gcam_on && !free_active && race_state!=3 && shotyaw>=1e8f && !sstatic && !poseshot && !showroom) {   /* the shop view is not clipped by the street */
            /* Above-roof anchor lets a wall pull the eye in without putting it
               inside the vehicle. Test after easing/shake, before projection. */
            float anchor[3]={render_player.pos[0],render_player.pos[1],render_player.pos[2]+car_body_ride+carbb[5]+.3f};
            float shake=view_cam[2]-cam[2];
            view_cam[2]=fmaxf(view_cam[2],anchor[2]);
            world_camera_clip(&scene,(const float (*)[4])world.neighborhood.mbb,
                              anchor,view_cam,.25f);
            for(int c=0;c<3;c++) {
                cam[c]=view_cam[c];look[c]=(orbit_active?idealtgt[c]:camtgt[c])-view_cam[c];
            }
            cam[2]-=shake; /* do not feed landing shake back into the spring */
        }
        if(gcam_on) {
            if(!sstatic && !poseshot && cam_is_chase(gcam_pose.view)) {
                /* SPEC 9: world pass, then lift the eye over cars close to it. */
                float roof=g_p2.view?g_p2.body_ride+render_ais[0].height:car_body_ride+carbb[5];
                float anchor[3]={view_car[0],view_car[1],view_car[2]+roof+.3f};
                if(mlook && !g_p2.view)memcpy(anchor,gcam_pose.look,sizeof anchor); /* keep the clear orbit pivot, even when the eye points below the road */
                else if(view_cam[2]<anchor[2])anchor[2]=view_cam[2];
                world_camera_clip(&scene,(const float (*)[4])world.neighborhood.mbb,
                                  anchor,view_cam,GAMECAM_CHASE_CLIP_RADIUS);
                int camera_lifted=0;
                for(int pass=0;pass<4;pass++) {
                    int moved=lp_camera_peer(view_cam,&render_player,carbb);
                    for(int k=0;k<draw_nai;k++) {
                        if(!host_draw_actor_present(&actor_presence,k,ai_race,nai,traffic_routes))continue;
                        float ex=render_ais[k].pos[0]-view_cam[0],ey=render_ais[k].pos[1]-view_cam[1],
                              ez=render_ais[k].pos[2]-view_cam[2];
                        if(g_p2.view && k==0)continue;
                        if(ex*ex+ey*ey+ez*ez>GAMECAM_CAR_RANGE*GAMECAM_CAR_RANGE)continue;
                        int visual=ai_actor_visual(k,ai_race,nai,world.city.race.active);
                        const CarSwitchCandidate *vv=(!ai_race || world.city.race.active) && traffic[visual].gpu?&traffic[visual]:NULL;
                        float vbb[6];
                        if(vv)memcpy(vbb,vv->bb,sizeof vbb);
                        else for(int a=0;a<3;a++){vbb[a]=opponent_profile.body[a*2];vbb[a+3]=opponent_profile.body[a*2+1];}
                        float vc[3],vr=car_view_sphere(vbb,render_ais[k].pos,render_ais[k].head,vc)-GAMECAM_CAR_SPHERE_PAD;
                        moved|=cam_raise_over_sphere(view_cam,vc,vr,GAMECAM_CAR_MARGIN);
                    }
                    if(!moved)break;
                    camera_lifted=1;
                }
                if(camera_lifted)world_camera_clip(&scene,(const float (*)[4])world.neighborhood.mbb,
                    anchor,view_cam,GAMECAM_CHASE_CLIP_RADIUS);
                for(int c=0;c<3;c++)cam[c]=view_cam[c];
            }
            memcpy(cam,view_cam,sizeof view_cam);
            memcpy(camtgt,gcam_pose.look,sizeof camtgt);
            if(!g_p2.view) {
                displayed_camera=gcam_pose;
                memcpy(displayed_camera.eye,view_cam,sizeof view_cam);
                displayed_camera_frame=camera_frame;
            }
            cam_view_matrix(view_cam,gcam_pose.look,gcam_pose.up,V);
            for(int c=0;c<3;c++)look[c]=gcam_pose.look[c]-view_cam[c];
            if(!g_p2.view && !sstatic && !capture_policy.freeze_motion && GAMECAM_SHAKE) {
                /* SPEC 8. Road type is the ground under the car for every wheel in
                   contact (docs/CAMERA.md D7); wheels in the air count as NONE. */
                WGroundHit sg;int cat=world_ground_hit(&scene,render_player.pos[0],render_player.pos[1],
                                                       render_player.pos[2],&sg);
                int base=cat==WSURF_ROAD?CAM_SURF_ROAD:cat==WSURF_TERRAIN?CAM_SURF_GRASS:CAM_SURF_NONE;
                int surf[4];
                for(int w=0;w<4;w++)
                    surf[w]=!render_player.ride_ready || ((render_player.ride.contact_mask>>w)&1u)?base:CAM_SURF_NONE;
                float mps=fabsf(speed)*PHYS_TICKRATE;
                CamShakeParams sp;
                cam_shake_params(mps,GAMECAM_SHAKE_VMAX,surf,
                    world.city.race.active && world.city.race.kind==N2_RACE_DRAG,nitro_active,
                    mps<GAMECAM_STOPPED_MPS,&sp);
                float sc[4];cam_shake_values(&sp,gc.clock+render_alpha/PHYS_TICKRATE,sc);
                cam_shake_apply(sc,gcam_pose.fov_bau,V);
            }
        } else
        mat_lookat(view_cam, look, V);
        mat_mul(P, V, MVP);
        if(world2) {
            int updates=render_world_prop_updates(&scene,wbatch,nbatch,world_prop_update_mesh);
            int glows=render_world_prop_updates(&scene,glowbatch,nglow,world_prop_update_mesh);
            static int reported=0;
            if((updates<0 || glows<0) && !reported) {
                fprintf(stderr,"prop rendering: pending panel update failed; will retry\n");reported=1;
            }
        }
        ug2_copy(rp.p->uMVP, MVP, 16);
        /* One conservative whole-vehicle visibility decision per car for this
           final camera, shared by the shadow, body, wheel, glass and lamp
           passes. Render-only: simulation, contacts and spawn never read it. */
        g_dbg.traffic_visible=0;
        for (int k = 0; k < draw_nai; k++) {
            int visual=ai_actor_visual(k,ai_race,nai,world.city.race.active);
            const CarSwitchCandidate *vv=(!ai_race || world.city.race.active) && traffic[visual].gpu?&traffic[visual]:NULL;
            float vbb[6];
            if(vv)memcpy(vbb,vv->bb,sizeof vbb);
            else for(int a=0;a<3;a++){vbb[a]=opponent_profile.body[a*2];vbb[a+3]=opponent_profile.body[a*2+1];}
            float vc[3],vr=car_view_sphere(vbb,render_ais[k].pos,render_ais[k].head,vc);
            render_ais[k].render_visible=g_dbg.traffic_cull_off || sphere_in_view(MVP,vc,vr);
            if(!actor_presence.freeze_live_visibility)ais[k].render_visible=render_ais[k].render_visible;
            if((host_draw_actor_present(&actor_presence,k,ai_race,nai,traffic_routes)) && sphere_in_view(MVP,vc,vr))g_dbg.traffic_visible++;
        }
        rp.p->uUnlit = 0.0f; rp.p->uSpec = 0.0f;   /* world is matte */
        rp.p->uAmbient = g_dbg.ambient; rp.p->uDiffuse = g_dbg.diffuse;
        ug2_vec3(rp.p->uLight, N2_SUN_X, N2_SUN_Y, N2_SUN_Z);
        if (showroom) {   /* the room's light comes over the camera's left shoulder, whichever way the car faces in the street */
            float vx = cosf(shop_cam_view), vy = sinf(shop_cam_view), n = 1.0f / sqrtf(0.55f*0.55f + 0.35f*0.35f + 0.75f*0.75f);
            ug2_vec3(rp.p->uLight, (-0.55f*vx - 0.35f*vy)*n, (-0.55f*vy + 0.35f*vx)*n, 0.75f*n);
        }
        ug2_copy(rp.p->uCamPos, view_cam, 3);
        render_wet_lights(&rp,world.neighborhood.lights,world.neighborhood.nlights,view_cam,
            g_dbg.night_mode && g_dbg.road_wetness>0 ? g_dbg.light_gain : 0,g_dbg.weather_quality);
        render_model(&rp,NULL);
        float probe_pos[3]={render_player.pos[0],render_player.pos[1],render_player.pos[2]+car_body_ride+(carbb[2]+carbb[5])*.5f};
        int environment_draws=g_p2.view?0:render_car_environment_rate(&rp,&car_environment,wbatch,
            g_dbg.show_track && !g_debug_mode && !g_dbg.show_uv_checker?nbatch:0,
            skybatch,nsky,probe_pos,g_dbg.car_reflection_detail,g_dbg.car_reflection_rate);

        rear_mirror_reset(&rear_mirror);
        if (rear_mirror_supported(rhi_caps()->backend) && hud &&
            (hud_opt || world.city.race.active || ai_race) && gcam_on &&
            !shot && !sshot && !sstatic && !poseshot && !raudit && !daudit &&
            !resident_route_audit && !resident_drive_audit && !drive_trace_path && !pause_shot &&
            rear_mirror_visible(g_cx.profile ? &g_cx.profile->gameplay : NULL, gc.settings.opt[0],
                pause_frame || pause_menu_is_open(pause_menu) || shop_ui_is_open(shop_ui) || main_menu_is_open(main_menu),
                race_state==2 || race_state==3, free_active || orbit_active || mlook || follow_roam_ai,
                passmode!=0 || g_debug_mode || g_dbg.show_uv_checker)) {
            RearMirrorActor actors[N_WORLD_AI]; int na=0;
            for(int k=0;k<draw_nai && na<N_WORLD_AI;k++) {
                if(!ai_actor_present(k,ai_race,nai,traffic_routes))continue;
                int visual=ai_actor_visual(k,ai_race,nai,world.city.race.active);
                const CarSwitchCandidate *tv=(!ai_race || world.city.race.active) && traffic[visual].gpu?&traffic[visual]:NULL;
                RearMirrorActor *a=&actors[na++];
                memset(a,0,sizeof *a);
                a->scene=tv?&tv->scene:&opponent_car; a->gpu=tv?tv->gpu:opponent_cgm;
                memcpy(a->pos,render_ais[k].pos,sizeof a->pos);memcpy(a->color,render_ais[k].col,sizeof a->color);
                a->heading=render_ais[k].head;
                if(tv)memcpy(a->bounds,tv->bb,sizeof a->bounds);
                else for(int axis=0;axis<3;axis++) {
                    a->bounds[axis]=opponent_profile.body[axis*2];
                    a->bounds[axis+3]=opponent_profile.body[axis*2+1];
                }
                a->ride=tv?ai_body_ride(&tv->profile,tv->body_floor,&tv->wheel,1):
                    ai_body_ride(&opponent_profile,opponent_floor,&opponent_wheel,1);
                a->tex_keys=tv?tv->tex_keys:opponent_mapkey;
                a->textures=tv?tv->textures:opponent_maptex;
                a->alpha=tv?tv->alpha:opponent_mapalpha;
                a->mode=tv?tv->mode:opponent_mapmode;
                a->ntextures=tv?tv->ntextures:opponent_nmap;
                a->stock_wheel=tv?tv->stock_wheel:opponent_stock_wheel;
                a->wheels=g_dbg.show_tires;a->night=g_dbg.night_mode;a->braking=render_ais[k].braking;
                a->body_spec=g_dbg.body_spec;
                const N2CarConfig *config=tv?&tv->config:&opponent_config;
                a->head_gain=light_variant_gain(config->parts[N2_PART_HEADLIGHT]);
                a->tail_gain=light_variant_gain(config->parts[N2_PART_TAILLIGHT]);
                const VehicleWheelConfig *wheel=tv?&tv->wheel:&opponent_wheel;
                const N2CarProfile *profile=tv?&tv->profile:&opponent_profile;
                float scale=g_dbg.wheel_scale>.05f?g_dbg.wheel_scale:1.f;
                float wt[4][16],bt[4][16],wm[16],up[3]={0,0,1};
                ai_wheel_matrices(wheel,scale,render_ais[k].wheel_angle,render_ais[k].steer*.5f,
                    render_ais[k].ride_ready?&render_ais[k].ride:NULL,wt,bt);
                if(render_ais[k].ride_ready)phys_ride_up(&render_ais[k].ride,render_ais[k].head,up);
                mat_car(render_ais[k].pos,render_ais[k].head,up,profile->ride*scale,wm);
                for(int w=0;w<4;w++)mat_mul(wm,wt[w],a->wheel_world[w]);
                GpuMesh *fallback=tv?&traffic_wheelmesh[visual]:&opponent_wheelmesh;
                a->fallback_wheel=have_wheel?(fallback->vbo.id?fallback:&wheelmesh):NULL;
                a->fallback_texture=texWheel;
            }
            rear_mirror_render(&rear_mirror,&rp,&wpipe,&cpipe,wbatch,g_dbg.show_track?nbatch:0,
                skybatch,nsky,actors,na,render_player.pos,render_player.head,car_body_ride+carbb[5],
                g_dbg.vcolor,g_dbg.night_mode && g_dbg.world_prelit?g_dbg.world_gain:0);
        }

        float lamp_model[16],body_up[3]={render_up[0],render_up[1],render_up[2]};
        if(render_player.ride_ready && !showroom && (follow_roam_ai || (!sstatic && !capture_policy.freeze_motion)))
            phys_ride_body_up(&render_player.ride,render_player.head,body_up);
        mat_car(render_player.pos,render_player.head,body_up,car_body_ride,lamp_model);
        if(render_dynamic_body){memcpy(body_up,dynamic_render.axes.up,sizeof body_up);drive_presentation_model(&dynamic_render,dynamic_body_drop,lamp_model);}
        int long_beam=beam_high || beam_flash;
        float beam_gain = ncar && !follow_roam_ai && race_state!=3 && g_dbg.show_lights && headlights_on
                          ? g_dbg.headlight_gain*light_variant_gain(carcfg.parts[N2_PART_HEADLIGHT]) : 0.0f;
        int original_lights = lighting_opt >= 0 ? lighting_opt : lighting.original;
        if (!lighting.headlight) beam_gain = 0.0f;   /* lenses still glow */
        render_headlights(&rp,lamp_model,bloomc,long_beam,
                          long_beam?g_dbg.high_beam_pitch:g_dbg.low_beam_pitch,
                          long_beam?g_dbg.high_beam_range:g_dbg.low_beam_range,
                          original_lights ? 0.0f : beam_gain);
        g_dbg.headlight_shadow_draws = local_view.count<2 && g_dbg.headlight_shadows && !original_lights
            ? render_headlight_shadows(&rp,&headlight_shadows,wbatch,nbatch) : 0;

        /* M132-R: ONE reset for the whole frame, before any pass. The old reset
           sat between the vista and world passes and silently discarded every
           sky and vista draw from the total. */
        g_dbg.drawn = (environment_draws>0?environment_draws:0) + rear_mirror.scene_draws;
        int skydraws = 0, vistadraws = 0, districtdraws = 0;
        /* Authored sky: SKYDOME is a world-space shell split by its proven
           0x134B02 material ranges into an opaque dome and alpha cap. Draw it
           first with a deep frustum and no depth writes; the ordinary world
           then overwrites it normally. Missing textures leave the fog clear
           colour as the conservative fallback. */
        if (nsky && (passmode == 0 || passmode == 3 || passbatch >= 0)) {   /* M78/M79 */
            float MVPsky[16], Psky[16];
            if(gcam_on)cam_projection(arg_cam_projection,gcam_pose.fov_bau,W,H,GAMECAM_MAIN_VIEW_SCALING,znear,30000.0f,Psky);
            else mat_persp(0.9f, (float)W/H, znear, 30000.0f, Psky);
            mat_mul(Psky, V, MVPsky);
            ug2_copy(rp.p->uMVP, MVPsky, 16);
            rp.p->uUnlit = 0.0f;
            rp.p->uEmissiveTex = 1.0f;
            rp.p->uUseTex = 1.0f;
            rp.p->uAlpha = 1.0f;
            ug2_vec3(rp.p->uColor, 1.0f, 1.0f, 1.0f);
            rp.p->uFogDensity = 0.0f;
            float saved_sky_soft = rp.p->uSoft;
            int saved_sky_sampler = rp.p->uHeadShadowMap[0];
            if (sky_ready && sky_morph.moving) {
                rp.p->uEmissiveTex = 2.0f;
                rp.p->uSoft = sky_morph.elapsed / 15.0f;
                rp.p->uHeadShadowMap[0] = 1;
            }
            rhi_cmd_bind_pipeline(wpipe.sky_dome);
            /* Dome first. Exact classification means ordinary assets such as
               XB_SKYDOMEB and XB_FACTORYSKYLIGHT never enter this list. */
            for (int k = 0; k < nsky; k++) {
                if (skybatch[k].texkey != sky_dome_key || !skybatch[k].tex.id) continue;
                rhi_cmd_bind_texture(0, sky_ready ? sky_textures[sky_morph.current][0] : skybatch[k].tex);
                if (sky_ready && sky_morph.moving) rhi_cmd_bind_texture(1, sky_textures[sky_morph.previous][0]);
                render_draw_batch(&skybatch[k]);
                g_dbg.drawn++; skydraws++;
            }
            /* The DXT3 cap carries its own authored gradient alpha. */
            rhi_cmd_bind_pipeline(wpipe.sky_cap);
            for (int k = 0; k < nsky; k++) {
                if (skybatch[k].texkey != sky_cap_key || !skybatch[k].tex.id) continue;
                rhi_cmd_bind_texture(0, sky_ready ? sky_textures[sky_morph.current][1] : skybatch[k].tex);
                if (sky_ready && sky_morph.moving) rhi_cmd_bind_texture(1, sky_textures[sky_morph.previous][1]);
                render_draw_batch(&skybatch[k]);
                g_dbg.drawn++; skydraws++;
            }
            rp.p->uEmissiveTex = 0.0f;
            rp.p->uSoft = saved_sky_soft;
            rp.p->uHeadShadowMap[0] = saved_sky_sampler;
            if (sky_ready && sky_morph.moving && headlight_shadows.map[0].id)
                rhi_cmd_bind_texture(1, headlight_shadows.map[0]);
            rp.p->uFogDensity = g_dbg.fog_density;
            rp.p->uUseTex = 0.0f;
            ug2_copy(rp.p->uMVP, MVP, 16);   /* restore the real camera */
        }

        /* M132: the ordinary-world cutoff is DERIVED from the active exp^2 fog
           rather than a hard 700 m. fog = exp(-(d*density)^2), so a batch can
           still contribute VIEW_MINCONTRIB of its own colour out to
              d = sqrt(-ln(contrib)) / density
           At the default density 0.0023 that is 933 m; the old 700 m gate threw
           away everything from 700 m out to where the fog itself had not yet
           reached 1%. Density 0 (fog off) has no such distance, so it falls back
           to the world far plane. The test still uses batch AABBs, never
           centres, so a long batch is kept while any part of it is in range. */
        #define VIEW_MINCONTRIB 0.01f
        float view_dist = g_dbg.fog_density > 1e-5f
                        ? sqrtf(-logf(VIEW_MINCONTRIB)) / g_dbg.fog_density
                        : zfar;
        if (view_dist > zfar) view_dist = zfar;
        if (tier == 0) view_dist = 700.0f;      /* --tier baseline: the old gate */
        #define VIEW_DIST view_dist
        int vistadrawn = 0, vistanear = 0;      /* batches */
        int vistamesh = 0, vistanearmesh = 0;   /* their ACTUAL mesh counts */
        float vistamind = 1e30f, vistakeptmin = 1e30f;  /* measured surface distances */
        int vistaburied = 0;
        #define VISTA_BURIED_M 300.0f
        static int vlist = -1;
        if (vlist < 0) vlist = getenv("OPENUG2_VISTA_LIST") ? 1 : 0;
        /* M132 vista pass: authored backdrop impostors, drawn after the sky and
           before any ordinary geometry.
             - world space, authored transforms, nothing re-placed;
             - its own deep frustum, because the backdrops span kilometres and
               the ordinary far plane is derived from fog;
             - depth TEST on, depth WRITE off, so every real road, building and
               car drawn afterwards overwrites them unconditionally -- a
               backdrop can never occlude the city or cut through the road;
             - textured through the normal lit path (uUnlit would discard the
               texture and flat-fill them with the fog colour);
             - its own fog density, because ordinary fog reaches 1% at 933 m and
               would erase a backdrop standing kilometres out. Derived, not
               chosen: the density that leaves the FURTHEST vista vertex at
               VISTA_MINCONTRIB of its own colour, so the backdrop fades into
               the same horizon haze instead of being deleted by it. */
        if (nvista && tier == 2 && g_dbg.show_track && (passmode == 0 || passmode == 1)) {
            const float VISTA_MINCONTRIB = 0.35f;
            float Pv[16], MVPv[16];
            mat_persp(0.9f, (float)W/H, znear, vista_far, Pv);
            mat_mul(Pv, V, MVPv);
            ug2_copy(rp.p->uMVP, MVPv, 16);
            float vd = vista_far > 1.0f
                     ? sqrtf(-logf(VISTA_MINCONTRIB)) / vista_far : 0.0f;
            rp.p->uFogDensity = vd;
            rp.p->uVista = 1.0f;
            rp.p->uVColor = 1.0f;   /* source vertex alpha is the fade */
            rhi_cmd_bind_pipeline(wpipe.vista);
            RhiTexture vlast = {UINT32_MAX};
            for (int k = 0; k < nvista; k++) {
                N2Batch *b = &vbatch[k];
                /* A backdrop is by definition BEHIND the ordinary world, and
                   whether it is depends on where its SURFACE is, not where its
                   bounding box is. A hollow panorama ring legitimately encloses
                   the camera while every one of its vertices stands kilometres
                   away, so the old AABB test refused an entire valid family.
                   Measure the real thing: the closest vertex of this mesh, in
                   3D, to the camera. Cheap enough to do per frame at this scale
                   (188 meshes / ~20k vertices), and it discards only geometry
                   that genuinely comes nearer than the ordinary horizon. */
                const N2Mesh *vm = &world.neighborhood.vista.meshes[vmesh[k]];
                /* A second measured rejection: a backdrop buried far below the
                   ground the player is standing on can only ever be seen from
                   beneath, and is never a horizon. The drawn set splits cleanly
                   into a surface cluster (top z +13 .. +1441 m) and a buried
                   cluster (top z -551 .. -895 m, the retail _Z duplicates); the
                   564 m gap between them is what this threshold sits in, with
                   over 250 m of margin on both sides at both audited poses. */
                /* diagnostic only (M132-R2): the below-world _Z duplicates are
                   still counted, but height relative to the player no longer
                   decides anything -- it was never safe for a high viewpoint. */
                { float vtop = -1e30f;
                  for (int q = 0; q < vm->nverts; q++)
                      if (vm->verts[q*5+2] > vtop) vtop = vm->verts[q*5+2];
                  if (vtop < view_car[2] - VISTA_BURIED_M) vistaburied++; }
                /* TRUE surface distance: closest point on any triangle of this
                   mesh to the camera. The vertex-only test this replaces could
                   not reject a sheet whose corners are far away but whose
                   middle sweeps the foreground. AABB and vertex distance are
                   kept only as the cheap pre-pass. */
                float near2 = 1e30f;
                { float vdx = cam[0] < b->bbox_min[0] ? b->bbox_min[0]-cam[0]
                            : (cam[0] > b->bbox_max[0] ? cam[0]-b->bbox_max[0] : 0);
                  float vdy = cam[1] < b->bbox_min[1] ? b->bbox_min[1]-cam[1]
                            : (cam[1] > b->bbox_max[1] ? cam[1]-b->bbox_max[1] : 0);
                  float vdz = cam[2] < b->bbox_min[2] ? b->bbox_min[2]-cam[2]
                            : (cam[2] > b->bbox_max[2] ? cam[2]-b->bbox_max[2] : 0);
                  float box2 = vdx*vdx+vdy*vdy+vdz*vdz;
                  if (box2 >= VIEW_DIST*VIEW_DIST) near2 = box2;   /* whole box is far */
                  else for (int t = 0; t + 2 < vm->nidx; t += 3) {
                      const float *A = vm->verts + vm->idx[t]*5;
                      const float *B = vm->verts + vm->idx[t+1]*5;
                      const float *C = vm->verts + vm->idx[t+2]*5;
                      float d2 = pt_tri_d2(cam, A, B, C);
                      if (d2 < near2) { near2 = d2; if (near2 < 1.0f) break; }
                  } }
                if (near2 < VIEW_DIST*VIEW_DIST) {
                    vistanear++; vistanearmesh += b->nmesh;
                    if (vistamind > sqrtf(near2)) vistamind = sqrtf(near2);
                    /* diagnostic escape hatch: OPENUG2_VISTA_NOCLIP=1 draws the
                       rejected batches so a family can be photographed and
                       attributed instead of merely counted. Never set in play. */
                    static int noclip = -1;   /* only reachable under --tier full */
                    if (noclip < 0) noclip = getenv("OPENUG2_VISTA_NOCLIP") ? 1 : 0;
                    if (!noclip) continue;
                }
                if (near2 < vistakeptmin*vistakeptmin) vistakeptmin = sqrtf(near2);
                if (vlist) {
                    float hi = -1e30f;
                    for (int q = 0; q < vm->nverts; q++)
                        if (vm->verts[q*5+2] > hi) hi = vm->verts[q*5+2];
                    printf("VDRAW %-28s tris %5d  nearest %8.1f m  top z %8.1f "
                           "(camera z %.1f)\n", vm->sname[0]?vm->sname:"?",
                           b->index_count/3, sqrtf(near2), hi, cam[2]);
                }
                if (b->tex.id != vlast.id) {
                    if (b->tex.id) { rp.p->uUseTex = 1.0f; rhi_cmd_bind_texture(0, b->tex); }
                    else { rp.p->uUseTex = 0.0f; ug2_vec3(rp.p->uColor, 0.30f, 0.32f, 0.38f); }
                    vlast = b->tex;
                }
                render_draw_batch(b);
                g_dbg.drawn++; vistadraws++; vistadrawn++; vistamesh += b->nmesh;
            }
            /* restore every piece of state the pass touched */
            rp.p->uVista = 0.0f;
            rp.p->uVColor = 0.0f;
            rp.p->uFogDensity = g_dbg.fog_density;
            ug2_copy(rp.p->uMVP, MVP, 16);
        }

        /* track: one draw per visible (cell,texture) batch, texture-sorted so
           binds are rare; terrain fallback + untextured-gray are baked into
           the batch key at build time.
           cull: XY distance plus the shared conservative frustum bounds test.
           Headlight casters retain their independent light-view test. */
        int ndrawn = 0;
        int wbdrawn = 0;   /* world batches only (g_dbg.drawn also counts car/HUD) */
        int vis_scen[8] = {0};
        int far_scen[8] = {0}, far_meshes = 0, far_batches = 0;
        /* M132 band census: every world batch by AABB distance, whether drawn
           or not, so the visibility policy can be judged against the source. */
        static const float BAND[6] = {250,700,1000,1500,2000,1e9f};
        static long band_b[6], band_m[6], band_sc[6][8];
        if (ra_f == 0) { memset(band_b,0,sizeof band_b); memset(band_m,0,sizeof band_m);
                         memset(band_sc,0,sizeof band_sc); }
        static int viskept[4096]; int nviskept = 0;   /* M78: opaque batches drawn */
        /* M135/M135-R: N2_DRAW_BLEND/ADD batches are deferred out of this pass
           -- they need depth-write off and real blending, neither of which the
           ordinary opaque/cutout loop below sets up. Collected separately
           (blend needs back-to-front distance sort; additive draws after,
           in stable texture-sorted order) and drawn afterward. Sized to
           `nbatch` -- every batch could theoretically be translucent -- and
           grown, never silently capped; a growth failure is reported and the
           translucent pass is skipped for that frame rather than dropping
           batches or overrunning a fixed array. */
        static int *defblend = NULL, *defadd = NULL; static float *defdist = NULL;
        static int defcap = 0;
        if (nbatch > defcap) {
            int *nb2 = (int *)realloc(defblend, (size_t)nbatch * sizeof *defblend);
            int *na2 = (int *)realloc(defadd,   (size_t)nbatch * sizeof *defadd);
            float *nd2 = (float *)realloc(defdist, (size_t)nbatch * sizeof *defdist);
            if (!nb2 || !na2 || !nd2) {
                fprintf(stderr, "world render: OOM growing deferred blend/add "
                        "buffers to %d batches -- skipping translucent pass "
                        "this frame\n", nbatch);
                free(nb2 ? nb2 : defblend); free(na2 ? na2 : defadd); free(nd2 ? nd2 : defdist);
                defblend = defadd = NULL; defdist = NULL; defcap = 0;
            } else { defblend = nb2; defadd = na2; defdist = nd2; defcap = nbatch; }
        }
        int ndefblend = 0, ndefadd = 0;
        int world_pool = 0;
        float po[3]={0}, pf[3]={0}, pr[3], ps[4];
        float pool_mode = (g_dbg.night_mode && g_dbg.world_prelit &&
                           g_dbg.vcolor > 0.001f && g_dbg.vcolor <= 1.5f) ? 2.0f : 1.0f;
        rp.p->uPoolOn=0.0f;

        if (g_debug_mode == 0 || !dbgshader.id) {   /* --- default textured world pass --- */
        RhiTexture lasttex = {UINT32_MAX};
        int lastmode = -1;
        rp.p->uVColor = g_dbg.vcolor;   /* apply source prelight to world geom */
        /* Night world is its baked vertex light alone, as the original's world
           shaders start from it: no sun term, and 1/1.35 cancels the shader's
           exposure. Cars keep the shared pair, restored after the world. */
        if (g_dbg.night_mode && g_dbg.world_prelit && g_dbg.vcolor > 0.001f) {
            rp.p->uAmbient = g_dbg.world_gain / 1.35f; rp.p->uDiffuse = 0.0f;
        }
        world_pool=original_lights && beam_gain>0 && world_headlight_tex.id;
        if (world_pool) {
            int hl=g_dbg.spec[SPEC_HEADLIGHT]>0 && g_dbg.spec[SPEC_HEADLIGHT]<9 ? g_dbg.spec[SPEC_HEADLIGHT] : 0;
            float gain=2.0f*beam_gain*g_dbg.pool_strength;   /* the setting was tuned for the flat sheet */
            render_headlight_projector(render_player.pos,lamp_model,po,pf,pr,ps);
            ug2_vec4(rp.p->uPoolOrigin,po[0],po[1],po[2],0);
            ug2_vec4(rp.p->uPoolFwd,pf[0],pf[1],pf[2],0);
            ug2_vec4(rp.p->uPoolRight,pr[0],pr[1],pr[2],0);
            ug2_vec4(rp.p->uPoolShape,ps[0],ps[1],ps[2],ps[3]);
            ug2_vec4(rp.p->uPoolColor,gain*g_dbg.pool_tint[0]*spec_headlight_rgb[hl][0],
                     gain*g_dbg.pool_tint[1]*spec_headlight_rgb[hl][1],
                     gain*g_dbg.pool_tint[2]*spec_headlight_rgb[hl][2],0);
            rp.p->uHeadPool=6;
            rhi_cmd_bind_texture(6,world_headlight_tex);
        }
        rhi_cmd_bind_pipeline(wpipe.opaque);
        for (int k = 0; g_dbg.show_track && (passmode == 0 || passmode == 1) && k < nbatch; k++) {
            if (passbatch >= 0 && (k < passbatch || k > passbatch2)) continue;   /* M79 */
            N2Batch *b = &wbatch[k];
            /* A batch whose meshes named a texture the resolver could not
               supply has nothing to draw. Untextured it falls back to a flat
               grey, and under night ambient that is a solid dark slab: it is
               how every spotlight cone whose SFX_LIGHT_BEAMA decode was
               rejected rendered -- the black wedges hanging off the buildings.
               Skipping it also drops their fill cost. Terrain still gets the
               baked grass fallback, and a batch that never named a texture
               keeps the existing flat-colour treatment. */
            if (b->unresolved) continue;
            float dx = cam[0] < b->bbox_min[0] ? b->bbox_min[0]-cam[0]
                     : (cam[0] > b->bbox_max[0] ? cam[0]-b->bbox_max[0] : 0);
            float dy = cam[1] < b->bbox_min[1] ? b->bbox_min[1]-cam[1]
                     : (cam[1] > b->bbox_max[1] ? cam[1]-b->bbox_max[1] : 0);
            { float dd = sqrtf(dx*dx+dy*dy); int bd = 0;
              while (bd < 5 && dd >= BAND[bd]) bd++;
              band_b[bd]++; band_m[bd] += b->nmesh;
              for (int sc=0;sc<8;sc++) band_sc[bd][sc] += b->scen_count[sc]; }
            if (dx*dx + dy*dy > VIEW_DIST*VIEW_DIST) {
                far_meshes += b->nmesh; far_batches++;
                for (int sc=0;sc<8;sc++) far_scen[sc] += b->scen_count[sc];
                continue;
            }
            if(!world_cull_off && passbatch<0 && !render_batch_in_view(b,MVP))continue;
            if (b->drawmode == N2_DRAW_BLEND || b->drawmode == N2_DRAW_ADD) {
                if (defcap > 0) {
                    if (b->drawmode == N2_DRAW_BLEND) {
                        /* bbox-centre distance to camera, squared (only the
                           ORDER matters, so skip the sqrt): documented choice
                           for the back-to-front sort below -- true per-vertex
                           depth would need a second batching pass, which no
                           observed defect currently justifies. */
                        float bx = 0.5f*(b->bbox_min[0]+b->bbox_max[0]);
                        float by = 0.5f*(b->bbox_min[1]+b->bbox_max[1]);
                        float bz = 0.5f*(b->bbox_min[2]+b->bbox_max[2]);
                        float ddx = bx-cam[0], ddy = by-cam[1], ddz = bz-cam[2];
                        defdist[k] = ddx*ddx + ddy*ddy + ddz*ddz;
                        defblend[ndefblend++] = k;
                    } else {
                        defadd[ndefadd++] = k;   /* additive: stable texture-sorted order */
                    }
                }
                continue;   /* drawn in the deferred pass below, not here */
            }
            ndrawn += b->nmesh;
            if (b->tex.id != lasttex.id) {
                if (b->tex.id) { rp.p->uUseTex = 1.0f; rhi_cmd_bind_texture(0, b->tex); }
                else { rp.p->uUseTex = 0.0f; ug2_vec3(rp.p->uColor, 0.28f, 0.29f, 0.31f); }
                lasttex = b->tex;
            }
            if (b->drawmode != lastmode) {
                rp.p->uAlphaTest = b->drawmode == N2_DRAW_CUTOUT ? 1.0f : 0.0f;
                lastmode = b->drawmode;
            }
            rp.p->uWetness = b->wettable ? g_dbg.road_wetness : 0;
            rp.p->uPoolOn=world_pool && render_headlight_pool_batch(b,po,pf) ? pool_mode : 0.0f;
            render_draw_batch(b);
            for (int sc=0; sc<8; sc++) vis_scen[sc] += b->scen_count[sc];
            g_dbg.drawn++; wbdrawn++;
            if (nviskept < 4096) viskept[nviskept++] = k;
        }
        rp.p->uWetness = 0;
        if (lastmode == N2_DRAW_CUTOUT) rp.p->uAlphaTest = 0.0f;
        /* Deferred pass: authored blended/additive world batches. Depth test
           stays on (correct occlusion by real opaque geometry) but depth
           write is off (a translucent/glow surface must not occlude what's
           behind it), exactly the same shape as the existing car-glass and
           vista passes elsewhere in this function. Blended batches are
           sorted back-to-front (n2_sort_back_to_front, GL-free and unit-
           tested) so nearer glass/glow correctly draws over farther glass
           instead of blend order depending on incidental texture-sort
           position; additive batches draw after, in their original stable
           (texture-sorted) order -- order among additive-over-additive only
           affects rounding in an associative sum, not correctness, so no
           per-frame sort is needed there. uTextureAlpha is enabled for the
           whole bracket: every batch reaching this pass is BLEND or ADD, and
           both must honour their own texture's alpha (M135-R item 1) rather
           than drawing at flat uAlpha strength. */
        if (ndefblend || ndefadd) {
            n2_sort_back_to_front(defblend, ndefblend, defdist);
            rp.p->uTextureAlpha = 1.0f;
            RhiTexture lasttex2 = {UINT32_MAX}; int lastmode2 = -1;
            for (int pass = 0; pass < 2; pass++) {
                int *list = pass == 0 ? defblend : defadd;
                int cnt   = pass == 0 ? ndefblend : ndefadd;
                for (int q = 0; q < cnt; q++) {
                    N2Batch *b = &wbatch[list[q]];
                    if (b->tex.id != lasttex2.id) {
                        if (b->tex.id) { rp.p->uUseTex = 1.0f; rhi_cmd_bind_texture(0, b->tex); }
                        else { rp.p->uUseTex = 0.0f; ug2_vec3(rp.p->uColor, 0.28f, 0.29f, 0.31f); }
                        lasttex2 = b->tex;
                    }
                    if (b->drawmode != lastmode2) {
                        rhi_cmd_bind_pipeline(b->drawmode == N2_DRAW_ADD ? wpipe.add : wpipe.blend);
                        lastmode2 = b->drawmode;
                    }
                    rp.p->uPoolOn=world_pool && render_headlight_pool_batch(b,po,pf) ? pool_mode : 0.0f;
                    render_draw_batch(b);
                    for (int sc=0; sc<8; sc++) vis_scen[sc] += b->scen_count[sc];
                    ndrawn += b->nmesh; g_dbg.drawn++; wbdrawn++;
                    if (nviskept < 4096) viskept[nviskept++] = list[q];
                }
            }
            rp.p->uTextureAlpha = 0.0f;
        }
        rp.p->uPoolOn=0.0f;
        if (nrep) {   /* diagnostic overlay: where the restored geometry is */
            rp.p->uUseTex = 0.0f;
            rp.p->uUnlit = 1.0f;
            ug2_vec3(rp.p->uColor, 1.0f, 0.15f, 0.85f);
            rhi_cmd_bind_pipeline(wpipe.overlay);
            for (int k = 0; k < nrep; k++) { render_draw_batch(&rbatch[k]); g_dbg.drawn++; }
            rp.p->uUnlit = 0.0f;
        }
        rp.p->uVColor = 0.0f;   /* per-car prelight is set by each car mesh */
        rp.p->uAmbient = g_dbg.ambient; rp.p->uDiffuse = g_dbg.diffuse;
        } else if (g_dbg.show_track) {   /* --- F3 debug view: prelight/normals/wire --- */
            /* draw every world batch with the debug shader (no distance cull),
               then restore the main program for the car/glow/HUD passes below. */
            render_world_map(wmbatch, (uint32_t)nbatch, dbgshader, MVP, g_debug_mode - 1);
            rp.p->uVColor = 0.0f;
            ndrawn += nbatch; g_dbg.drawn += nbatch; wbdrawn += nbatch;
        }

        if (!world_pool && original_lights && beam_gain > 0 && g_dbg.show_track && (passmode == 0 || passmode == 1)) {
            float origin[3], fwd[3], right[3], size[2];
            float corners[(RENDER_POOL_ROWS+1)*(RENDER_POOL_COLS+1)*3];
            int hl = g_dbg.spec[SPEC_HEADLIGHT] > 0 && g_dbg.spec[SPEC_HEADLIGHT] < 9 ? g_dbg.spec[SPEC_HEADLIGHT] : 0;   /* bulbs (SHOP-09) */
            render_pool = (RenderPool){ g_dbg.pool_length, g_dbg.pool_width, g_dbg.pool_lead,
                { g_dbg.pool_tint[0]*spec_headlight_rgb[hl][0], g_dbg.pool_tint[1]*spec_headlight_rgb[hl][1], g_dbg.pool_tint[2]*spec_headlight_rgb[hl][2] },
                g_dbg.pool_strength };
            render_headlight_pool_frame(lamp_model, long_beam, origin, fwd, right, size);
            for (int a = 0; a <= RENDER_POOL_ROWS; a++)
                for (int b = 0; b <= RENDER_POOL_COLS; b++) {
                    float *c = corners + (a*(RENDER_POOL_COLS+1)+b)*3;
                    float f = size[0]*a/RENDER_POOL_ROWS, s = size[1]*((float)b/RENDER_POOL_COLS-0.5f);
                    c[0] = origin[0]+fwd[0]*f+right[0]*s; c[1] = origin[1]+fwd[1]*f+right[1]*s;
                    c[2] = world_ground_z(&scene, c[0], c[1], origin[2]) + RENDER_POOL_LIFT;
                }
            g_dbg.drawn += render_headlight_pool(&rp, lamp_model, MVP, headlight_pool_tex,
                                                 beam_gain, long_beam, corners);
        }
        rp.p->uHeadGain = 0.0f; /* player beams illuminate the world; vehicle receivers are separate work */

        /* Inferred route closures are visual guides only. Their approximate
           positions/widths must not create collision across the real course.
           Authored meshes still use the ordinary body collision solver. */
        if (world.city.mode == MODE_RACE_EVENT && world.city.nbar > 0 && race_state != 3 &&
            !(world.city.active_ev >= 0 && world.city.active_ev < world.city.nev &&
              event_has_authored_barriers(troot, trackname, world.city.ev[world.city.active_ev].id))) {
            rhi_cmd_bind_pipeline(cpipe.halo);   /* additive, depth tested, no write */
            rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 0.0f;
            ug2_vec3(rp.p->uColor, 1.0f, 0.10f, 0.03f); rp.p->uAlpha = 0.78f;
            for (int bi=0; bi<world.city.nbar; bi++) {
                const WBarrier *b=&world.city.bar[bi];
                float qx=b->x-view_car[0], qy=b->y-view_car[1];
                if (qx*qx+qy*qy > 180.0f*180.0f) continue;
                float px=-b->dy, py=b->dx;
                float bz=world_ground_z(&scene,b->x,b->y,view_car[2]);
                /* two luminous cross-bars, 18 m wide */
                for (int h=0; h<2; h++) {
                    float z=bz+(h?1.05f:0.35f), H=0.18f, Wb=18.0f;
                    float M[16]={px*Wb,py*Wb,0,0, 0,0,H,0, 0,0,1,0,
                                 b->x-px*Wb*0.5f,b->y-py*Wb*0.5f,z,1};
                    float MV[16]; mat_mul(MVP,M,MV);
                    ug2_copy(rp.p->uMVP, MV, 16); render_draw_gpumesh(&quad); g_dbg.drawn++;
                }
                /* five posts make the closure readable from oblique angles */
                for (int p=-2; p<=2; p++) {
                    float off=p*4.0f, Wp=0.18f, Hp=1.45f;
                    float M[16]={px*Wp,py*Wp,0,0, 0,0,Hp,0, 0,0,1,0,
                                 b->x+px*off-px*Wp*0.5f,
                                 b->y+py*off-py*Wp*0.5f,bz,1};
                    float MV[16]; mat_mul(MVP,M,MV);
                    ug2_copy(rp.p->uMVP, MV, 16); render_draw_gpumesh(&quad); g_dbg.drawn++;
                }
            }
            rp.p->uAlpha = 1.0f; rp.p->uUnlit = 0.0f;
            ug2_copy(rp.p->uMVP, MVP, 16);
        }

        if (showroom) {   /* the shop interior, the car on its turntable (DISC01, centre 0,5.4) */
            /* the turntables turn with the car (platform +y = car front); the room stays square to the
               camera, its display end (+y) ahead of it, as the presets turn the car (SHOP-12) */
            float c = cosf(render_player.head - 1.5707963f), sn = sinf(render_player.head - 1.5707963f);
            float M[16] = { c, sn, 0, 0,  -sn, c, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
            M[12] = render_player.pos[0] + sn*SHOP_TURNTABLE_Y;
            M[13] = render_player.pos[1] - c*SHOP_TURNTABLE_Y;
            M[14] = render_player.pos[2] - SHOP_TURNTABLE_TOP;
            float room_a = shop_cam_view - 1.5707963f;
            float cr = cosf(room_a), sr = sinf(room_a);
            /* the room where its own data puts it, round the turntable the car stands on */
            float Mr[16] = { cr, sr, 0, 0,  -sr, cr, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
            Mr[12] = render_player.pos[0] + sr*SHOP_TURNTABLE_Y;
            Mr[13] = render_player.pos[1] - cr*SHOP_TURNTABLE_Y;
            Mr[14] = M[14];
            float MV[16], MVr[16]; mat_mul(MVP, M, MV); mat_mul(MVP, Mr, MVr);
            UG2Params saved = *rp.p;
            rp.p->uUnlit = 0; rp.p->uSpec = 0; rp.p->uEnv = 0; rp.p->uClearcoat = 0; rp.p->uEmissiveTex = 0;
            rp.p->uAmbient = 2.0f/1.35f; rp.p->uDiffuse = 0; rp.p->uHeadGain = 0; rp.p->uAlphaTest = 0.0f;   /* SHOP-07: prelight at twice the street gain */
            /* blended layers back to front from the floor up: floor, then the turntable tops */
            int order[256], no = 0;
            for (int i = 0; i < shop_room.scene.count && no < 256; i++) order[no++] = i;
            for (int a = 1; a < no; a++) for (int b = a; b > 0; b--) {
                const N2Mesh *x = &shop_room.scene.meshes[order[b-1]], *y = &shop_room.scene.meshes[order[b]];
                int xf = !strncmp(x->sname, "BACKDROP_FLOOR", 14), yf = !strncmp(y->sname, "BACKDROP_FLOOR", 14);
                if (yf && !xf) { int s = order[b]; order[b] = order[b-1]; order[b-1] = s; } else break;
            }
            /* the reflection: the room mirrored in the floor plane, drawn first; the floor's glaze then
               goes over it with its authored alpha */
            float floor_z = M[14], Mm[16], Mrm[16], MVm[16], MVrm[16];
            const float R[16] = { 1,0,0,0, 0,1,0,0, 0,0,-1,0, 0,0,2*floor_z,1 };
            mat_mul(R, M, Mm); mat_mul(R, Mr, Mrm); mat_mul(MVP, Mm, MVm); mat_mul(MVP, Mrm, MVrm);
            /* with Road Reflection Detail off the floor is drawn solid, without the mirrored room */
            int room_mirror = g_dbg.room_reflections;
            for (int mirror = room_mirror; mirror >= 0; mirror--)
            for (int pass = 0; pass < 2; pass++) {   /* opaque and cutout first, then the blended layers */
                if (pass) { rhi_cmd_bind_pipeline(cpipe.glass); rp.p->uTextureAlpha = 1.0f; }
                else rhi_cmd_bind_pipeline(cpipe.opaque[RHI_CULL_NONE]);
                for (int q = 0; q < no; q++) {
                    int i = order[q];
                    const char *nm = shop_room.scene.meshes[i].sname;
                    int blended = shop_room.mode[i] == 2 && (room_mirror || strncmp(nm, "BACKDROP_FLOOR", 14));
                    if (blended != pass) continue;
                    if (mirror && !strncmp(nm, "BACKDROP_FLOOR", 14)) continue;
                    int platform = !strncmp(nm, "DISC", 4) || !strncmp(nm, "PLATFORMBASE", 12);
                    if (mirror) { ug2_copy(rp.p->uMVP, platform ? MVm : MVrm, 16); render_model(&rp, platform ? Mm : Mrm); }
                    else { ug2_copy(rp.p->uMVP, platform ? MV : MVr, 16); render_model(&rp, platform ? M : Mr); }
                    rp.p->uAlphaTest = shop_room.mode[i] == 1 ? 1.0f : 0.0f;
                    rp.p->uAmbient = shop_room.mode[i] == 3 ? 1.0f/1.35f : 2.0f/1.35f;
                    rp.p->uUseTex = shop_room.tex[i].id ? 1.0f : 0.0f;
                    rp.p->uVColor = shop_room.scene.meshes[i].vcol ? 1.0f : 0.0f;
                    ug2_vec3(rp.p->uColor, 1.0f, 1.0f, 1.0f);
                    rhi_cmd_bind_texture(0, shop_room.tex[i]);
                    render_draw_gpumesh(&shop_room.gpu[i]); g_dbg.drawn++;
                }
            }
            *rp.p = saved;
        }
        /* Speed blur affects the street; cars and interface are drawn after it.
           Capture and audit command lines retain their existing pictures. */
        speed_blur_draw(&speed_blur, W, H, caps->backend,
                        opt_gfx.v[ST_GFX_MOTION_BLUR] && !g_debug_mode && !deterministic_sim && !sshot &&
                        !showroom && !main_menu_is_open(main_menu) && !shop_ui_is_open(shop_ui),
                        hypotf(render_player.vel[0], render_player.vel[1]) * PHYS_TICKRATE);
        pf_mark(PF_WORLD_DRAW);
        /* Low detail uses a cheap square footprint. Medium/High draw actual
           model silhouettes with the current body/wheel transforms below. */
        if (ncar) {
            rhi_cmd_bind_pipeline(cpipe.glass);   /* alpha blend, depth tested, no write */
            rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 0.0f;
            ug2_vec3(rp.p->uColor, 0.0f, 0.0f, 0.0f); rp.p->uAlpha = 0.5f;
            for (int c=0; g_dbg.car_shadow_quality<=0 && c<=draw_nai; c++) {
                if((c==0 && player_hidden) ||
                   (c>0 && !host_draw_actor_present(&actor_presence,c-1,ai_race,nai,traffic_routes)) ||
                   (c>0 && !render_ais[c-1].render_visible))continue;
                float *cp = c==0 ? render_player.pos : render_ais[c-1].pos;
                WGroundHit ground;
                if(world_ground_hit(&scene,cp[0],cp[1],cp[2],&ground)==WSURF_NONE)continue;
                const float *bb=carbb;
                float opponent_bb[6];
                if(c>0) {
                    int visual=ai_race && world.city.race.active?ai_event_visual(c-1):ai_traffic_visual(c-1);
                    if((!ai_race || world.city.race.active) && traffic[visual].gpu)bb=traffic[visual].bb;
                    else {
                        for(int a=0;a<3;a++) {
                            opponent_bb[a]=opponent_profile.body[a*2];
                            opponent_bb[a+3]=opponent_profile.body[a*2+1];
                        }
                        bb=opponent_bb;
                    }
                }
                float gp[3]={cp[0],cp[1],ground.z},M[16];
                mat_car_footprint(gp,c==0?render_player.head:render_ais[c-1].head,ground.normal,
                                  bb,1.10f,1.35f,.03f,M);
                float MV[16]; mat_mul(MVP,M,MV);
                ug2_copy(rp.p->uMVP, MV, 16); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            rp.p->uAlpha = 1.0f; rp.p->uSoft = 0.0f;

            /* neon underglow: an additive coloured pool on the asphalt under
               the chassis. Additive (not alpha) so it reads as emitted light
               on dark tarmac rather than paint, uSoft so it falls off round
               the edges, and sized from the same body AABB the shadow uses so
               it tracks the car's real footprint. Drawn after the shadow so it
               lights the ground the shadow just darkened. */
            if (!player_hidden && g_dbg.neon_on && g_dbg.neon_str > 0.001f) {
                rhi_cmd_bind_pipeline(cpipe.halo);   /* additive, depth tested, no write */
                rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 1.0f;
                ug2_vec3(rp.p->uColor, g_dbg.neon_col[0], g_dbg.neon_col[1], g_dbg.neon_col[2]);
                float gp[3]={render_player.pos[0],render_player.pos[1],render_player.pos[2]},up[3],M[16];
                world_ground_pose(&scene,gp[0],gp[1],gp[2],&gp[2],up);
                /* on a shop turntable the glow spreads over most of the disc, as the retail Car
                   Specialties frame shows it (SHOP-07); on the street it stays under the chassis */
                mat_car_footprint(gp,render_player.head,up,carbb,showroom?2.6f:1.45f,showroom?2.4f:1.9f,showroom?.05f:.02f,M);
                float MV[16]; mat_mul(MVP,M,MV);
                ug2_copy(rp.p->uMVP, MV, 16);
                rp.p->uAlpha = showroom ? fminf(1.0f, g_dbg.neon_str * 2.0f) : g_dbg.neon_str;
                render_draw_gpumesh(&quad); g_dbg.drawn++;
                rp.p->uAlpha = 1.0f; rp.p->uSoft = 0.0f;
                ug2_copy(rp.p->uMVP, MVP, 16);
            }
            /* Tail lights on the road: a soft red pool behind and under the rear
               bumper, as the retail night capture shows, brighter under braking.
               Night only; an additive pool in daylight reads as a bug. */
            if (!player_hidden && g_dbg.night_mode && g_dbg.show_lights && lighting.glow &&
                g_dbg.tail_glow > 0.001f && !showroom) {
                int braking = stage1_active ? g_stage1.drivetrain.brake>.1f || handbrake
                                            : (throttle < -0.1f && speed > 0.01f) || handbrake;
                float rear[6] = { carbb[0]-1.1f, carbb[1], carbb[2], carbb[0]+1.7f, carbb[4], carbb[5] };
                rhi_cmd_bind_pipeline(cpipe.halo);   /* additive, depth tested, no write */
                rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 1.0f;
                ug2_vec3(rp.p->uColor, 1.0f, 0.07f, 0.04f);
                float gp[3]={render_player.pos[0],render_player.pos[1],render_player.pos[2]},up[3],M[16];
                world_ground_pose(&scene,gp[0],gp[1],gp[2],&gp[2],up);
                mat_car_footprint(gp,render_player.head,up,rear,1.0f,1.3f,.025f,M);
                float MV[16]; mat_mul(MVP,M,MV);
                ug2_copy(rp.p->uMVP, MV, 16);
                rp.p->uAlpha = g_dbg.tail_glow * (braking ? 1.0f : 0.45f);
                render_draw_gpumesh(&quad); g_dbg.drawn++;
                rp.p->uAlpha = 1.0f; rp.p->uSoft = 0.0f;
                ug2_copy(rp.p->uMVP, MVP, 16);
            }
        }

        pf_mark(PF_CAR_SHADOW);
        /* Tire marks (TM-11): textured strip quads on the ground. Textureless or
           unloaded surfaces store strips but draw nothing. */
        {
            static TmVertex tm_vertices[TM_MAX_VERTICES];
            static float tm_pos[TM_MAX_VERTICES*5];static unsigned char tm_col[TM_MAX_VERTICES*4];
            TmView tv;memset(&tv,0,sizeof tv);
            memcpy(tv.cam,view_cam,sizeof tv.cam);
            float tl=sqrtf(look[0]*look[0]+look[1]*look[1]+look[2]*look[2]);
            for(int k=0;k<3;k++)tv.fwd[k]=tl>1e-6f?look[k]/tl:0;
            /* K = 256/tan(phi/2); the projection's [1][1] term is 1/tan(phi/2) (TM-U6). */
            tv.K=P[5]>1e-6f?256.0*P[5]:10.0;
            tv.frustum=tm_mvp_frustum;tv.user=MVP;
            for(int t=TM_TEX_ROAD;t<TM_TEX_COUNT;t++)if(g_tm_tex[t].id)tv.texture_mask|=1u<<t;
            int first[TM_TEX_COUNT],count[TM_TEX_COUNT];
            int nv=tm_view_build(&g_tm,&tv,tm_vertices,first,count);
            if(nv>0) {
                for(int i=0;i<nv;i++) {
                    float *p5=tm_pos+i*5;
                    p5[0]=tm_vertices[i].x;p5[1]=tm_vertices[i].y;p5[2]=tm_vertices[i].z;
                    p5[3]=tm_vertices[i].u;p5[4]=tm_vertices[i].v;
                    memcpy(tm_col+i*4,tm_vertices[i].rgba,4);
                }
                rhi_buffer_replace(g_tm_mesh.vbo,(size_t)nv*5*sizeof(float),tm_pos);
                rhi_buffer_replace(g_tm_mesh.cbo,(size_t)nv*4,tm_col);
                RMarkSaved tm_saved;
                render_mark_begin(&rp,&tm_saved);   /* TM-15 mark pass state */
                ug2_copy(rp.p->uMVP,MVP,16);
                rhi_cmd_bind_vertex_buffer(0,g_tm_mesh.vbo,0);rhi_cmd_bind_vertex_buffer(1,g_tm_mesh.nbo,0);
                rhi_cmd_bind_vertex_buffer(2,g_tm_mesh.cbo,0);rhi_cmd_bind_index_buffer(g_tm_mesh.ibo);
                for(int t=TM_TEX_ROAD;t<TM_TEX_COUNT;t++) {
                    if(!count[t])continue;
                    rhi_cmd_bind_texture(0,g_tm_tex[t]);
                    rhi_cmd_draw_indexed((uint32_t)(count[t]/4*6),(uint32_t)(first[t]/4*6));
                    g_dbg.drawn++;
                }
                render_mark_end(&rp,&tm_saved);
            }
        }
        /* legacy path only: arcade skid ribbons, flat dark quads on the ground, alpha-blended */
        if (skidn > 0) {
            rhi_cmd_bind_pipeline(cpipe.glass);   /* alpha blend, depth tested, no write */
            rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f;
            ug2_vec3(rp.p->uColor, 0.04f, 0.04f, 0.05f);
            for (int i = 0; i < skidn; i++) {
                float *s = skid[i];                          /* ax,ay,az, bx,by,bz, life */
                if (s[6] <= 0.0f) continue;
                float dx=s[3]-s[0], dy=s[4]-s[1];            /* segment direction */
                float len2=sqrtf(dx*dx+dy*dy); if(len2<1e-4f) continue;
                rp.p->uAlpha = 0.4f*s[6];              /* fade with age */
                float ux=dx, uy=dy;                          /* along-travel axis (u) */
                const float SW=0.45f; float px=-dy/len2*SW, py=dx/len2*SW;  /* width axis (v) */
                /* unit quad (u,v) -> A + u*(B-A) + v*perp*W, centred across width */
                float M[16]={ ux,uy,0,0,  px,py,0,0,  0,0,1,0,
                              s[0]-px*0.5f, s[1]-py*0.5f, s[2], 1 };
                float MV[16]; mat_mul(MVP, M, MV);
                ug2_copy(rp.p->uMVP, MV, 16); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            rp.p->uAlpha = 1.0f;
        }

        /* car: solid-shaded, positioned + banked to the road (up = render_up) */
        if (ncar) {
            float Model[16], MVPc[16], WheelModel[16], MVPwheel[16];
            /* Wheel contact ride is this car's own measured tyre radius. Body
               ride may sit slightly lower for a per-car stock suspension tune;
               both use the same interpolated contact and suspension snapshot. */
            float ride = car_body_ride;   /* body collision envelope uses this ride */
            if (showroom && g_dbg.spec[SPEC_HYDRAULICS] > 0)   /* the shop shows the hydraulics working (SHOP-09) */
                ride += 0.05f * (float)g_dbg.spec[SPEC_HYDRAULICS] * fabsf(sinf(weather_time * 2.2f));
            float bodypos[3] = { render_player.pos[0], render_player.pos[1], render_player.pos[2] };
            mat_car(bodypos, render_player.head, body_up, ride, Model);
            if(render_dynamic_body)drive_presentation_model(&dynamic_render,dynamic_body_drop,Model);
            mat_mul(MVP, Model, MVPc);
            /* Wheels never inherit the body spring/drop: their hub stays one
               scaled tyre radius above the displayed contact plane. */
            mat_car(render_player.pos, render_player.head, render_up, car_ride, WheelModel);
            if(render_dynamic_body)drive_presentation_model(&dynamic_render,0,WheelModel);
            mat_mul(MVP, WheelModel, MVPwheel);
            ug2_copy(rp.p->uMVP, MVPc, 16);
            render_model(&rp,Model);
            /* rebuild the 4 wheel placements from the (live-tunable) fractions;
               the discs spin with road speed (visible via the radial rim tex) */
            { static float wang = 0.0f;
              /* rolling radius = this car's profile radius times the user scale,
                 so w=v/r and the RPM readout are correct per vehicle (a Hummer
                 rolls slower than a compact at the same speed). */
              float wR = carprof.wheel_r
                       * (g_dbg.wheel_scale > 0.05f ? g_dbg.wheel_scale : 1.0f);
              /* Normal wheel rotation is integrated with the simulation. */
              static float vsteer = 0.0f;
              /* Visual steer uses the already filtered/interpolated pose with
                 a ~28 degree wheel lock. Rotation is
                 about the wheel's own centre (the mesh is modelled at the origin and
                 the arch position lives in the translation column), so steering and
                 spin can't swing it out of the arch. Demo mode drives both from a
                 clock (free spin + sine steer) so the matrices can be verified with
                 the car parked. */
              if (g_dbg.wheel_demo) {
                  static float dt = 0.0f; dt += g_p2.view?0:0.03f*frame_scale;
                  wang += g_p2.view?0:0.18f*frame_scale;                                   /* free continuous spin */
                  vsteer += g_p2.view?0:(sinf(dt) * 0.5f - vsteer) * (1-powf(.75f,frame_scale));    /* +/-0.5 rad oscillation */
              } else {
                  wang = render_player.wheel_angle;
                  vsteer = stage1_active?.5f*(render_player.wheel_steer[0]+render_player.wheel_steer[1]):render_player.steer*0.50f;
              }
              wang = fmodf(wang, 6.2831853f);

              /* telemetry: wheel RPM from w=v/r (rad/s -> RPM) and steer angle */
              g_dbg.wheel_rpm = fabsf(speed / wR) * 60.0f * 9.5493f;
              if(stage1_active) {
                  float mean=0;for(int k=0;k<4;k++)mean+=fabsf(g_stage1.drivetrain.wheel[k].omega)*.25f;
                  g_dbg.wheel_rpm=mean*DRV_KR;
              }
              g_dbg.steer_deg = vsteer * 57.2958f;
              g_dbg.wheel_radius = wR;
              /* Explicit per-car stance (g_dbg.wheel): absolute axle X, per-axle
                 track and hub height, set at load from the table/fallback and
                 live-edited by the ImGui stance sliders. No fraction math here. */
              if(nwheelgm>0 && (wheel_brand!=0 || wheel_style!=1))wheel_config_mount(&g_dbg.wheel,&wheellib,0);
              else wheel_config_mount(&g_dbg.wheel,&car,stock_wheel);
              float fht = wheel_lateral(&g_dbg.wheel,0), rht = wheel_lateral(&g_dbg.wheel,1),
                    s=g_dbg.wheel_scale, wz=g_dbg.wheel.ride_y;
              float wp[4][2]={{g_dbg.wheel.front_axle, fht},{g_dbg.wheel.front_axle,-fht},
                              {g_dbg.wheel.rear_axle,  rht},{g_dbg.wheel.rear_axle, -rht}};
              for(int k=0;k<4;k++){ float sy=render_dynamic_body?s*drive_presentation_side(&dynamic_render,k):((k&1)?-s:s);
                  float angle=render_dynamic_body&&!g_dbg.wheel_demo?dynamic_render.steer[k]:(stage1_active&&!g_dbg.wheel_demo?(k<2?render_player.wheel_steer[k]:0):vsteer);
                  if(showroom)angle=k<2?shop_cam_cur.wheel*0.017453293f:0.0f;   /* the preset's steer (SHOP-12) */
                  float sc=cosf(angle),ss=sinf(angle);
                  /* M130: each wheel carries its OWN suspension travel, so a
                     grounded wheel stays on its contact while the sprung body
                     heaves, pitches and rolls above it. A single shared height
                     would float or sink tyres on every bump. */
                  float wzk = wz + (render_player.ride_ready && !showroom && !sstatic && !capture_policy.freeze_motion ? render_player.ride.compression[k] : 0.0f);
                  if(render_dynamic_body){wp[k][0]=dynamic_render.hub[k][0];wp[k][1]=wheel_lateral(&g_dbg.wheel,k/2)*(sy<0?-1:1);wzk=dynamic_render.hub[k][2];}
                  float c=cosf(wang),sn=sinf(wang);
                  if(render_dynamic_body&&!g_dbg.wheel_demo){c=(float)cos(dynamic_render.phase[k]);sn=(float)sin(dynamic_render.phase[k]);}
                  /* Disc + caliper are one authored part. Keep the assembly at
                     its axle, steering with the front hub without spinning the
                     caliper. Independent disc rotation needs a material/part split. */
                  float B[16]={s,0,0,0, 0,-sy,0,0, 0,0,s,0, wp[k][0],wp[k][1]+(sy<0?-1:1)*g_dbg.wheel.wheel_brake,wzk,1};
                  if (k<2) { B[0]=s*sc; B[1]=s*ss; B[4]=sy*ss; B[5]=-sy*sc; }
                  memcpy(brakeT[k],B,sizeof B);
                  /* rear axle: plain scale * rotY(wang) */
                  float M[16]={s*c,0,-s*sn,0, 0,sy,0,0, s*sn,0,s*c,0,
                               wp[k][0],wp[k][1],wzk,1};
                  if (k < 2) {   /* front axle: rotZ(steer) * that, per column */
                      float m2[16]={ s*c*sc,  s*c*ss,  -s*sn, 0,
                                     -sy*ss,  sy*sc,    0,    0,
                                     s*sn*sc, s*sn*ss,  s*c,  0,
                                     wp[k][0], wp[k][1], wzk, 1 };
                      memcpy(M, m2, sizeof M);
                  }
                  wheel_side_turn(sy,M);
                  wheel_visual_fit(&g_dbg.wheel,k,M);
                  memcpy(wheelT[k],M,sizeof(M)); } }
            float wheelWorld[4][16],brakeWorld[4][16];
            for(int k=0;k<4;k++) {
                mat_mul(WheelModel,wheelT[k],wheelWorld[k]);
                mat_mul(WheelModel,brakeT[k],brakeWorld[k]);
            }
            WGroundHit shadow_ground;
            int neon_lit_turntable = showroom && g_dbg.neon_on && g_dbg.neon_str > 0.001f;   /* the neon fills the shadow (SHOP-07) */
            int shadow_on=world_ground_hit(&scene,render_player.pos[0],render_player.pos[1],render_player.pos[2],&shadow_ground)!=WSURF_NONE;
            if(showroom){shadow_on=1;shadow_ground.z=render_player.pos[2];shadow_ground.normal[0]=shadow_ground.normal[1]=0;shadow_ground.normal[2]=1;}
            if(!player_hidden && !neon_lit_turntable && shadow_on) {
                float gp[3]={render_player.pos[0],render_player.pos[1],shadow_ground.z};
                const N2Scene *rims=nwheelgm>0 && (wheel_brand!=0 || wheel_style!=1)?&wheellib:NULL;
                int casts=render_car_shadow(&rp,&player_shadow,&car,cgm,stock_wheel,rims,wheelgm,
                    Model,(const float (*)[16])wheelWorld,MVP,gp,shadow_ground.normal,g_dbg.car_shadow_quality);
                if(casts>0)g_dbg.drawn+=casts;
                ug2_copy(rp.p->uMVP, MVPc, 16);render_model(&rp,Model);
            }
            if (strcmp(paint_of, g_dbg.car_name)) {
                ShopColour own;
                shop_prices_load(dataroot);
                snprintf(paint_of, sizeof paint_of, "%s", g_dbg.car_name);
                paint[0] = paint[1] = .70f; paint[2] = .75f;
                if (car_factory_colour(paint_of, &own)) for (int k = 0; k < 3; k++) paint[k] = (float)own.rgb[k] / 255.0f;
            }
            const float *worn = g_dbg.paint_override ? g_dbg.paint : paint;
            float pnt[3] = { worn[0]*PAINT_GAIN, worn[1]*PAINT_GAIN, worn[2]*PAINT_GAIN };
            int brake_lights=stage1_active
                ? g_stage1.drivetrain.brake>.1f || handbrake
                : (throttle < -0.1f && speed > 0.01f) || handbrake;
            int tail_on=g_dbg.night_mode || brake_lights;
            int vq=g_dbg.vehicle_quality<0?0:g_dbg.vehicle_quality>2?2:g_dbg.vehicle_quality;
            static const float qspec[3]={.55f,1.0f,1.10f};
            static const float qenv[3]={.20f,1.0f,1.35f};
            static const float qcoat[3]={.15f,1.0f,1.25f};
            static const float qglass[3]={.45f,1.0f,1.15f};
            static const float qgloss[3]={10.0f,20.0f,32.0f};
            int paint_lights=g_dbg.paint_shine && vq>0 && g_dbg.night_mode && g_dbg.show_track;
            rp.p->uPaintLights = (float)paint_lights;
            /* Reuse the bounded authored-lamp selection for the whole vehicle
               pass. Road highlights above retain their own weather quality. */
            render_wet_lights(&rp,world.neighborhood.lights,world.neighborhood.nlights,
                view_cam,paint_lights?g_dbg.light_gain:0,vq);
            /* uUnlit/uSoft were left ON (1.0) by the shadow/headlight-glow/
               skid-mark billboards drawn just above (all three intentionally
               use the unlit flat-colour shader path for those FX quads) —
               without this reset every car mesh below hits the shader's
               unlit early-return and skips texture sampling, decal blending,
               specular AND environment mapping entirely. This one leaked
               uniform is the actual root cause behind "the potato car" seen
               since Phase 6: none of the lit-path work (gloss, badges,
               reflections) was ever reaching the screen. */
            rp.p->uUnlit = 0.0f; rp.p->uSoft = 0.0f;
            /* Fitted Scissor / Suicide doors open on the shop turntable (SHOP-09): each door's parts
               turn about a hinge at its front (scissor: up about the car's width axis) or rear edge
               (suicide: out about the vertical). The hinge comes from the door parts' own box. */
            static float door_open = 0.0f;
            int door_style = g_dbg.spec[SPEC_DOORS];
            if(!g_p2.view)door_open += ((showroom && door_style > 0 ? 1.0f : 0.0f) - door_open) * fminf(1.0f, 0.05f * frame_scale);
            float DoorModel[2][16], DoorMVP[2][16]; int door_live = door_open > 0.002f && door_style > 0;
            if (door_live) {
                float lo[2][3], hi[2][3], fx = 0; int have[2] = {0, 0}, nl = 0;
                for (int s = 0; s < 2; s++) for (int a = 0; a < 3; a++) { lo[s][a] = 1e9f; hi[s][a] = -1e9f; }
                for (int i = 0; i < ncar; i++) {
                    const N2Mesh *m = &car.meshes[i];
                    if (m->cat == N2_CAR_LIGHT) for (int v = 0; v < m->nverts; v++, nl++) fx += m->verts[v*5];
                    int s = m->car_door - 1; if (s < 0 || s > 1) continue;
                    for (int v = 0; v < m->nverts; v++) for (int a = 0; a < 3; a++) {
                        float x = m->verts[v*5+a]; if (x < lo[s][a]) lo[s][a] = x; if (x > hi[s][a]) hi[s][a] = x; }
                    have[s] = 1;
                }
                float fs = nl && fx < 0 ? -1.0f : 1.0f;   /* the headlights' side is the front */
                for (int s = 0; s < 2; s++) {
                    float D[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
                    if (have[s]) {
                        float out = 0.5f * (lo[s][1] + hi[s][1]) >= 0 ? 1.0f : -1.0f, p[3], ang;
                        if (door_style == 1) {   /* scissor */
                            p[0] = fs > 0 ? hi[s][0] : lo[s][0]; p[1] = 0.5f * (lo[s][1] + hi[s][1]);
                            p[2] = lo[s][2] + 0.55f * (hi[s][2] - lo[s][2]);
                            ang = fs * 1.25f * door_open;
                            float c = cosf(ang), sn = sinf(ang);
                            D[0] = c; D[2] = -sn; D[8] = sn; D[10] = c;
                        } else {                 /* suicide */
                            p[0] = fs > 0 ? lo[s][0] : hi[s][0]; p[1] = out > 0 ? hi[s][1] : lo[s][1];
                            p[2] = 0.5f * (lo[s][2] + hi[s][2]);
                            ang = out * fs * 1.15f * door_open;
                            float c = cosf(ang), sn = sinf(ang);
                            D[0] = c; D[1] = sn; D[4] = -sn; D[5] = c;
                        }
                        for (int a = 0; a < 3; a++) D[12+a] = p[a] - (D[a]*p[0] + D[4+a]*p[1] + D[8+a]*p[2]);
                    }
                    mat_mul(Model, D, DoorModel[s]); mat_mul(MVP, DoorModel[s], DoorMVP[s]);
                }
            }
            /* per-mesh: each part wears its own bound texture (body/wheel/...);
               parts with no in-TPK texture get a sensible flat colour by class. */
            for (int step = 0; !player_hidden && step < 2*ncar; step++) {   /* the body, then the decals blended over it */
                int i = step < ncar ? step : step - ncar;
                if (n2_car_blended_decal(cgm[i].cat, cgm[i].car_material) != (step >= ncar)) continue;
                int c = cgm[i].cat;
                int mount = car.meshes[i].car_mount;
                if (mount == N2_MOUNT_WHEEL) continue; /* complete tier drawn below */
                int is_light = (c==N2_CAR_LIGHT || c==N2_CAR_BRAKELIGHT);
                if(n2_lamp_clear_cover(c, cgm[i].car_material))
                    continue; /* clear cover is drawn after the opaque housing */
                if ((c==N2_CAR_BODY && !g_dbg.show_body) ||
                    (is_light       && !g_dbg.show_lights)|| (c==N2_CAR_TIRE && !g_dbg.show_tires) ||
                    ((c==N2_CAR_MISC||c==N2_CAR_MECH||c==N2_CAR_INTERIOR) && !g_dbg.show_misc)) continue;
                if (c == N2_CAR_GLASS) continue;   /* translucent: blended pass below */
                rp.p->uVColor = car.meshes[i].vcol ? 2.0f : 0.0f;
                /* A tail light is an assembly, not a lamp: only its lens slices
                   emit. The trim, chrome and clear cover around them are the
                   same object and used to glow with it. */
                int emitting = c==N2_CAR_LIGHT ? n2_headlight_emitter(&car,i) && headlights_on
                                              : c==N2_CAR_BRAKELIGHT && tail_on
                                                && n2_car_tail_lens(&car,i);
                /* A lamp that is ON stays on the LIT path. uUnlit returns a
                   flat uColor and throws away the specular, the fresnel rim
                   sheen and the environment reflection -- everything that
                   reads as a curved moulded lens -- which is exactly why every
                   taillight looked like a flat red sticker. The lamp's own
                   output is added after lighting through uEmissive instead. */
                rp.p->uUnlit = 0.0f;
                ug2_vec3(rp.p->uEmissive, 0.0f, 0.0f, 0.0f);
                /* plastic trim (bumpers/skirts, real per-part name tokens —
                   see n2_car_is_trim): duller and broader than the metallic
                   paint around it, so it doesn't read as the same "sticker"
                   material as the door/hood/fender panels. */
                /* Interior: cabin trim, seats and the inner faces of the shell.
                   It is NOT painted -- until this class existed it fell back to
                   BODY and wore the metallic body colour, gloss, clear coat and
                   environment reflection, so a lit body-coloured surface filled
                   the whole cabin behind the windows. Matte, unlit-ish, no
                   reflection: it has to read as a dark space you look INTO.
                   A small non-zero spec keeps it on the shader's car lighting
                   branch (uSpec>0 gates it) rather than the world's. */
                float specv = (c==N2_CAR_BODY||c==N2_CAR_MISC)?g_dbg.body_spec*qspec[vq]
                            : is_light?0.45f : c==N2_CAR_MECH?0.05f
                            : c==N2_CAR_INTERIOR?0.04f : 0.0f;
                if (cgm[i].trim) specv *= 0.4f;
                rp.p->uSpec = specv;
                rp.p->uGloss = cgm[i].trim?6.0f:
                    (c==N2_CAR_BODY||c==N2_CAR_MISC)?qgloss[vq]:20.0f;
                /* clear coat only over painted panels: moulded trim, lenses,
                   tyres and the engine bay have no lacquer on them. */
                rp.p->uClearcoat = (c==N2_CAR_BODY||c==N2_CAR_MISC) && !cgm[i].trim
                            ? fminf(1.0f,g_dbg.body_clearcoat*qcoat[vq]) : 0.0f;
                /* Chrome lamp housings reflect; mechanical and interior parts
                   keep their unpainted material response. */
                rp.p->uEnv = (c==N2_CAR_BODY||c==N2_CAR_MISC)?.85f*g_dbg.body_env*qenv[vq]
                                   : is_light?0.55f
                                   : (c==N2_CAR_MECH||c==N2_CAR_INTERIOR)?0.0f : 0.15f;
                rp.p->uDecal = 0.0f;   /* body branch may re-enable */
                RhiTexture tex = {0}; int hasalpha = 0, texmode = N2_DRAW_OPAQUE;
                for (int j = 0; j < nmap; j++) if (mapkey[j]==cgm[i].texkey) {
                    tex = maptex[j]; hasalpha = mapalpha[j]; texmode = mapmode[j]; break; }
                uint32_t material=cgm[i].car_material;
                int dark_trim=n2_car_dark_trim(material),metal_trim=n2_car_metal_trim(material);
                /* Trim wearing the car's skin atlas carries authored art, such as
                   the ECLIPSE tail panel: it is lit as a textured surface. */
                if(tex.id && cgm[i].texkey==g_car_skin_atlas)dark_trim=metal_trim=0;
                if((dark_trim || metal_trim) &&
                   (c==N2_CAR_BODY || c==N2_CAR_MISC || (is_light && !emitting))) {
                    /* Authored plastic/metal stays unpainted, including lamp
                       housings. Only painted panels receive the selected vinyl. */
                    int chrome=material==N2_MAT_CHROME || material==N2_MAT_MAGCHROME;
                    if(dark_trim)ug2_vec3(rp.p->uColor, .030f, .032f, .035f);
                    else ug2_vec3(rp.p->uColor, .38f, .40f, .42f);
                    rp.p->uSpec = dark_trim?.06f:chrome?.80f:.35f;
                    rp.p->uGloss = dark_trim?12.0f:chrome?90.0f:25.0f;
                    rp.p->uEnv = dark_trim?.04f:chrome?.85f:.30f;
                    rp.p->uClearcoat = 0.0f;
                    rp.p->uUseTex = tex.id?1.0f:0.0f;
                    if(tex.id)rhi_cmd_bind_texture(0, tex);
                } else if (c == N2_CAR_LIGHT) {
                    float gain=light_variant_gain(carcfg.parts[N2_PART_HEADLIGHT])*g_dbg.headlight_gain;
                    float level=emitting?gain*((beam_high || beam_flash)?1.0f:0.78f):0.65f;
                    if (emitting && level > 0.1f) {
                        /* dim glass base, beam output on top */
                        ug2_vec3(rp.p->uColor, 0.10f, 0.098f, 0.090f);
                        ug2_vec3(rp.p->uEmissive, level, level*0.94f, level*0.82f);
                    } else
                        ug2_vec3(rp.p->uColor, level, level, level);
                    rp.p->uUseTex = tex.id?1.0f:0.0f;
                    if(tex.id)rhi_cmd_bind_texture(0, tex);
                } else if (c == N2_CAR_BRAKELIGHT && n2_car_tail_lens(&car,i)) {
                    render_tail_lamp(&rp,tex,g_dbg.night_mode,brake_lights,nitro_active,
                                     light_variant_gain(carcfg.parts[N2_PART_TAILLIGHT]));
                } else if (c == N2_CAR_BODY || c == N2_CAR_MISC) {
                    /* glossy paint; a mesh that references the badge/vinyl
                       atlas in its OWN 0x134012 slot list (a real per-mesh
                       data reference, e.g. GOLF's BASE_A) still decal-blends
                       it — that's verified correct (renders the actual VW
                       roundel). Panels with NO texture reference of their
                       own render as pure metallic paint, full stop: no
                       vinyl/badge fallback. (Removed: substituting the
                       shared composite onto any texture-less panel "because
                       it probably shares the same UV sheet" — false for
                       most of them; on the Miata almost every body/misc
                       mesh has no texkey at all, so the fallback painted
                       the composite's stretched hook-shape/checker pattern
                       across large panels like the engine bay. Material slices
                       now keep their individual texture bindings.) */
                    /* Roof panels are ordinary painted body: the data carries
                       no soft-top marker (M111), so they take the same paint and
                       their own texture like every other body mesh. */
                    ug2_vec3(rp.p->uColor, pnt[0], pnt[1], pnt[2]);
                    if (tex.id && (!hasalpha || material==N2_MAT_DECAL)) {
                        rp.p->uUseTex = 1.0f;
                        rhi_cmd_bind_texture(0, tex);
                    } else {
                        if (tex.id) {
                            rp.p->uUseTex = 1.0f; rp.p->uDecal = 1.0f;
                            rhi_cmd_bind_texture(0, tex);
                        } else if (g_car_vinyl_tex.id) {
                            /* vinyl over paint: uDecal mixes uColor with the
                               texture by its own alpha, so the paint shows
                               everywhere the design is cut away. */
                            rp.p->uUseTex = 1.0f; rp.p->uDecal = PAINT_GAIN;
                            rhi_cmd_bind_texture(0, g_car_vinyl_tex);
                        } else rp.p->uUseTex = 0.0f;
                    }
                } else if (tex.id) {
                    rp.p->uUseTex = 1.0f; rhi_cmd_bind_texture(0, tex);  /* wheel/brake */
                } else {
                    rp.p->uUseTex = 0.0f;
                    if (c == N2_CAR_BRAKELIGHT && !n2_car_tail_lens(&car,i)) {
                        /* Unresolved non-lens material: conservative dark housing.
                           Known plastic and metal were handled above. */
                        ug2_vec3(rp.p->uColor, .055f, .055f, .058f);
                    }
                    else if (c == N2_CAR_TIRE)       ug2_vec3(rp.p->uColor, 0.05f, 0.05f, 0.06f);
                    else if (c == N2_CAR_MECH)       ug2_vec3(rp.p->uColor, 0.05f, 0.05f, 0.05f);  /* unpainted metal/plastic */
                    else if (c == N2_CAR_INTERIOR)   ug2_vec3(rp.p->uColor, 0.055f, 0.052f, 0.050f);  /* cabin trim */
                    else                              ug2_vec3(rp.p->uColor, pnt[0], pnt[1], pnt[2]);
                }
#ifdef DEBUG_UI
                /* Mesh Inspector overlay: purely a draw-state override on the
                   selected mesh -- no asset, parser or transform is touched. */
                int insp_on = (g_dbg.insp_sel == i);
                if (insp_on && g_dbg.insp_highlight) {
                    rp.p->uUseTex = 0.0f; rp.p->uDecal = 0.0f;
                    rp.p->uSpec = 0.0f; rp.p->uEnv = 0.0f;
                    rp.p->uUnlit = 1.0f;
                    ug2_vec3(rp.p->uColor, 1.0f, 0.08f, 0.85f);   /* neon magenta */
                }
                if (insp_on && g_dbg.insp_wire)
                    rhi_cmd_set_wireframe(1);
                if (insp_on && g_dbg.insp_flipn) rp.p->uFlipN = 1.0f;
#endif
                if (mount == N2_MOUNT_FRONT_BRAKE || mount == N2_MOUNT_REAR_BRAKE) {
                    int first = mount == N2_MOUNT_FRONT_BRAKE ? 0 : 2;
                    for (int k=first;k<first+2;k++) {
                        float MB[16]; mat_mul(MVPwheel,brakeT[k],MB);
                        ug2_copy(rp.p->uMVP, MB, 16);
                        render_model(&rp,brakeWorld[k]);
                        render_wheel_mesh(&rp, &cgm[i], tex, texmode); g_dbg.drawn++;
                    }
                    ug2_copy(rp.p->uMVP, MVPc, 16);
                    render_model(&rp,Model);
                } else {
                    RhiCullMode cull = g_dbg.car_cull ? RHI_CULL_BACK : RHI_CULL_NONE;
#ifdef DEBUG_UI
                    if (insp_on && g_dbg.insp_cull)
                        cull = g_dbg.insp_cull == 1 ? RHI_CULL_BACK : RHI_CULL_FRONT;
#endif
                    float alpha_test=rp.p->uAlphaTest;
                    int blended = step >= ncar && tex.id;
                    if (blended) rp.p->uTextureAlpha = 1.0f;
                    else if (tex.id && n2_car_cutout(c, texmode,material)) rp.p->uAlphaTest = 1.0f;
                    rhi_cmd_bind_pipeline(blended ? cpipe.glass : cpipe.opaque[cull]);
                    int door = door_live ? car.meshes[i].car_door : 0;
                    if (door) { ug2_copy(rp.p->uMVP, DoorMVP[door-1], 16); render_model(&rp, DoorModel[door-1]); }
                    render_draw_gpumesh(&cgm[i]); g_dbg.drawn++;
                    if (door) { ug2_copy(rp.p->uMVP, MVPc, 16); render_model(&rp, Model); }
                    rp.p->uAlphaTest = alpha_test; rp.p->uTextureAlpha = 0.0f;
                }
#ifdef DEBUG_UI
                if (insp_on && g_dbg.insp_wire) rhi_cmd_set_wireframe(0);
                if (insp_on && g_dbg.insp_highlight) rp.p->uUnlit = 0.0f;
                if (insp_on && g_dbg.insp_flipn) rp.p->uFlipN = 0.0f;
#endif
            }
            rp.p->uUnlit = 0.0f;
            ug2_vec3(rp.p->uEmissive, 0.0f, 0.0f, 0.0f);
            rp.p->uVColor = 0.0f;
            /* Finish opaque opponents before player glass/blended wheels: the
               latter do not write depth and cannot occlude a later opaque draw. */
            pf_mark(PF_PLAYER_DRAW); pf_gpu(pf_frame,1);
            /* AI rivals use the same parsed material categories as the player.
               Their geometry is the initial car snapshot, so its stance and
               wheel tier must stay paired with it after an in-process switch. */
            for (int k = 0; k < draw_nai; k++) {
                if(!host_draw_actor_present(&actor_presence,k,ai_race,nai,traffic_routes))continue;
                int visual=ai_actor_visual(k,ai_race,nai,world.city.race.active);
                const CarSwitchCandidate *tv=(!ai_race || world.city.race.active) && traffic[visual].gpu?&traffic[visual]:NULL;
                const N2Scene *draw_scene=tv?&tv->scene:&opponent_car;
                GpuMesh *draw_gpu=tv?tv->gpu:opponent_cgm;
                int draw_nmesh=tv?tv->nmesh:opponent_ncar;
                int draw_stock_wheel=tv?tv->stock_wheel:opponent_stock_wheel;
                N2CarProfile draw_profile=tv?tv->profile:opponent_profile;
                float draw_floor=tv?tv->body_floor:opponent_floor;
                VehicleWheelConfig draw_wheel=tv?tv->wheel:opponent_wheel;
                N2CarConfig draw_config=tv?tv->config:opponent_config;
                const uint32_t *draw_mapkey=tv?tv->tex_keys:opponent_mapkey;
                const RhiTexture *draw_maptex=tv?tv->textures:opponent_maptex;
                const char *draw_mapalpha=tv?tv->alpha:opponent_mapalpha;
                const char *draw_mapmode=tv?tv->mode:opponent_mapmode;
                int draw_nmap=tv?tv->ntextures:opponent_nmap;
                GpuMesh *draw_wheelmesh=tv?&traffic_wheelmesh[visual]:&opponent_wheelmesh;
                float aup[3], aiz=render_ais[k].pos[2];
                float AIModel[16], AIMVPc[16], AIWheelModel[16], AIWheelMVP[16];
                float aiWheelT[4][16],aiBrakeT[4][16],aiWheelWorld[4][16],aiBrakeWorld[4][16];
                float oscale=g_dbg.wheel_scale>0.05f?g_dbg.wheel_scale:1.0f;
                float owheelride=draw_profile.ride*oscale;
                float obodyride=ai_body_ride(&draw_profile,draw_floor,&draw_wheel,oscale);
                if(!render_ais[k].render_visible)continue;   /* wheel spin kept current above */
                float steer=render_ais[k].steer*.5f;
                ai_wheel_matrices(&draw_wheel,oscale,render_ais[k].wheel_angle,steer,
                                  render_ais[k].ride_ready?&render_ais[k].ride:NULL,
                                  aiWheelT,aiBrakeT);
                if(render_ais[k].ride_ready)phys_ride_up(&render_ais[k].ride,render_ais[k].head,aup);
                else world_ground_pose(&scene,render_ais[k].pos[0],render_ais[k].pos[1],render_ais[k].pos[2],&aiz,aup);
                mat_car(render_ais[k].pos, render_ais[k].head, aup, owheelride, AIWheelModel);
                mat_mul(MVP, AIWheelModel, AIWheelMVP);
                if(render_ais[k].ride_ready)phys_ride_body_up(&render_ais[k].ride,render_ais[k].head,aup);
                mat_car(render_ais[k].pos, render_ais[k].head, aup, obodyride, AIModel);
                mat_mul(MVP, AIModel, AIMVPc);
                for(int w=0;w<4;w++){
                    mat_mul(AIWheelModel,aiWheelT[w],aiWheelWorld[w]);
                    mat_mul(AIWheelModel,aiBrakeT[w],aiBrakeWorld[w]);
                }
                WGroundHit shadow_ground;
                if(world_ground_hit(&scene,render_ais[k].pos[0],render_ais[k].pos[1],render_ais[k].pos[2],&shadow_ground)!=WSURF_NONE) {
                    float gp[3]={render_ais[k].pos[0],render_ais[k].pos[1],shadow_ground.z};
                    CarShadow *cache=tv?&traffic[visual].shadow:&opponent_shadow;
                    int casts=render_car_shadow(&rp,cache,draw_scene,draw_gpu,draw_stock_wheel,tv&&tv->nrim?&tv->rims:NULL,tv?tv->rim_gpu:NULL,
                        AIModel,(const float (*)[16])aiWheelWorld,MVP,gp,shadow_ground.normal,g_dbg.car_shadow_quality);
                    if(casts>0)g_dbg.drawn+=casts;
                }
                ug2_copy(rp.p->uMVP, AIMVPc, 16);
                render_model(&rp,AIModel);
                for (int step = 0; step < 2*draw_nmesh; step++) {   /* the body, then its decals */
                    int i=step<draw_nmesh?step:step-draw_nmesh;
                    int c=draw_gpu[i].cat;
                    if(n2_car_blended_decal(c,draw_gpu[i].car_material)!=(step>=draw_nmesh))continue;
                    int mount=draw_scene->meshes[i].car_mount;
                    int islight=c==N2_CAR_LIGHT||c==N2_CAR_BRAKELIGHT;
                    if(mount==N2_MOUNT_WHEEL||c==N2_CAR_GLASS||
                       n2_lamp_clear_cover(c,draw_gpu[i].car_material))continue;
                    if((c==N2_CAR_BODY&&!g_dbg.show_body)||(islight&&!g_dbg.show_lights)||
                       (c==N2_CAR_TIRE&&!g_dbg.show_tires)||
                       ((c==N2_CAR_MISC||c==N2_CAR_MECH||c==N2_CAR_INTERIOR)&&!g_dbg.show_misc))continue;
                    rp.p->uVColor = draw_scene->meshes[i].vcol?2.0f:0.0f;
                    RhiTexture tex={0};int hasalpha=0,texmode=N2_DRAW_OPAQUE;
                    for(int j=0;j<draw_nmap;j++)if(draw_mapkey[j]==draw_gpu[i].texkey){
                        tex=draw_maptex[j];hasalpha=draw_mapalpha[j];texmode=draw_mapmode[j];break;
                    }
                    uint32_t material=draw_gpu[i].car_material;
                    int dark=n2_car_dark_trim(material),metal=n2_car_metal_trim(material);
                    int heademit=c==N2_CAR_LIGHT&&g_dbg.night_mode&&
                                 n2_headlight_emitter(draw_scene,i);
                    rp.p->uUnlit = 0.0f;rp.p->uDecal = 0.0f;
                    rp.p->uSpec = g_dbg.body_spec*qspec[vq];rp.p->uGloss = qgloss[vq];
                    rp.p->uEnv = .15f;rp.p->uClearcoat = 0.0f;
                    ug2_vec3(rp.p->uEmissive, 0, 0, 0);
                    ug2_copy(rp.p->uColor, render_ais[k].col, 3);
                    if((dark||metal)&&(c==N2_CAR_BODY||c==N2_CAR_MISC||(islight&&!heademit))){
                        int chrome=material==N2_MAT_CHROME||material==N2_MAT_MAGCHROME;
                        ug2_vec3(rp.p->uColor, dark?.030f:.38f, dark?.032f:.40f, dark?.035f:.42f);
                        rp.p->uSpec = dark?.06f:chrome?.80f:.35f;
                        rp.p->uGloss = dark?12.0f:chrome?90.0f:25.0f;
                        rp.p->uEnv = dark?.04f:chrome?.85f:.30f;
                    }else if(c==N2_CAR_LIGHT){
                        float gain=light_variant_gain(draw_config.parts[N2_PART_HEADLIGHT]);
                        ug2_vec3(rp.p->uColor, heademit?.10f:.65f, heademit?.098f:.65f, heademit?.09f:.65f);
                        if(heademit)ug2_vec3(rp.p->uEmissive, gain, gain*.94f, gain*.82f);
                        rp.p->uEnv = .55f;
                    }else if(c==N2_CAR_BRAKELIGHT&&n2_car_tail_lens(draw_scene,i)){
                        render_tail_lamp(&rp,tex,g_dbg.night_mode,render_ais[k].braking,0,
                            light_variant_gain(draw_config.parts[N2_PART_TAILLIGHT]));
                    }else if(c==N2_CAR_BODY||c==N2_CAR_MISC){
                        rp.p->uSpec = g_dbg.body_spec*qspec[vq]*(draw_gpu[i].trim?.4f:1.0f);
                        rp.p->uGloss = draw_gpu[i].trim?6.0f:qgloss[vq];
                        rp.p->uEnv = .85f*g_dbg.body_env*qenv[vq];
                        rp.p->uClearcoat = draw_gpu[i].trim?0.0f:
                            fminf(1.0f,g_dbg.body_clearcoat*qcoat[vq]);
                        if(tex.id&&hasalpha&&material!=N2_MAT_DECAL)rp.p->uDecal = 1.0f;
                        else if(!tex.id&&tv&&tv->vinyl.id){tex=tv->vinyl;rp.p->uDecal = PAINT_GAIN;}   /* as on the player's body */
                    }else if(!tex.id){
                        if(c==N2_CAR_TIRE)ug2_vec3(rp.p->uColor, .05f, .05f, .06f);
                        else if(c==N2_CAR_MECH)ug2_vec3(rp.p->uColor, .05f, .05f, .05f);
                        else if(c==N2_CAR_INTERIOR)ug2_vec3(rp.p->uColor, .055f, .052f, .050f);
                        else ug2_vec3(rp.p->uColor, .055f, .055f, .058f);
                    }
                    rp.p->uUseTex = tex.id?1.0f:0.0f;if(tex.id)rhi_cmd_bind_texture(0, tex);
                    if (mount==N2_MOUNT_FRONT_BRAKE || mount==N2_MOUNT_REAR_BRAKE) {
                        int first=mount==N2_MOUNT_FRONT_BRAKE?0:2;
                        for(int w=first;w<first+2;w++){float MB[16];mat_mul(AIWheelMVP,aiBrakeT[w],MB);
                            ug2_copy(rp.p->uMVP, MB, 16);
                            render_model(&rp,aiBrakeWorld[w]);
                            render_wheel_mesh(&rp,&draw_gpu[i],tex,texmode);g_dbg.drawn++;}
                        ug2_copy(rp.p->uMVP, AIMVPc, 16);
                        render_model(&rp,AIModel);
                    } else {
                        float alpha_test=rp.p->uAlphaTest;
                        int blended=step>=draw_nmesh&&tex.id;
                        if(blended)rp.p->uTextureAlpha = 1.0f;
                        else if(tex.id&&n2_car_cutout(c,texmode,material))rp.p->uAlphaTest = 1.0f;
                        rhi_cmd_bind_pipeline(blended?cpipe.glass:cpipe.opaque[RHI_CULL_NONE]);
                        render_draw_gpumesh(&draw_gpu[i]); g_dbg.drawn++;
                        rp.p->uAlphaTest = alpha_test;rp.p->uTextureAlpha = 0.0f;
                    }
                }
                if(g_dbg.show_tires){
                    rp.p->uVColor = 0.0f;
                    int nrim=tv?tv->nrim:0,authored=!nrim&&draw_stock_wheel>=0;
                    if(nrim) {   /* bought wheels: complete, with their own tyres; seen through when their sheet says so */
                        float wmvp[4][16];int order[4*nrim];
                        for(int w=0;w<4;w++)mat_mul(AIWheelMVP,aiWheelT[w],wmvp[w]);
                        for(int i=0;i<4*nrim;i++)order[i]=i;
                        if(tv->rim_mode==N2_DRAW_BLEND)render_wheel_order(&tv->rims,wmvp,order);
                        rp.p->uUseTex = 1.0f;rp.p->uEnv = 0.0f;rp.p->uSpec = .85f;ug2_vec3(rp.p->uColor, 1, 1, 1);
                        rhi_cmd_bind_texture(0, tv->rim_tex);
                        for(int j=0;j<4*nrim;j++) {
                            int w=order[j]/nrim;ug2_copy(rp.p->uMVP, wmvp[w], 16);render_model(&rp,aiWheelWorld[w]);
                            render_wheel_mesh(&rp,&tv->rim_gpu[order[j]%nrim],tv->rim_tex,tv->rim_mode);g_dbg.drawn++;
                        }
                    }
                    for(int i=0;authored&&i<draw_nmesh;i++){
                        if(draw_scene->meshes[i].car_mount!=N2_MOUNT_WHEEL||
                           draw_scene->meshes[i].tierid!=draw_scene->meshes[draw_stock_wheel].tierid)continue;
                        RhiTexture tex={0};int mode=N2_DRAW_OPAQUE;
                        for(int j=0;j<draw_nmap;j++)if(draw_mapkey[j]==draw_gpu[i].texkey){tex=draw_maptex[j];mode=draw_mapmode[j];break;}
                        if(draw_gpu[i].cbo.id)ug2_vec3(rp.p->uColor, 1, 1, 1);
                        else ug2_vec3(rp.p->uColor, .05f, .05f, .06f);
                        for(int w=0;w<4;w++){float MW[16];mat_mul(AIWheelMVP,aiWheelT[w],MW);
                            ug2_copy(rp.p->uMVP, MW, 16);render_model(&rp,aiWheelWorld[w]);
                            render_wheel_mesh(&rp,&draw_gpu[i],tex,mode);g_dbg.drawn++;}
                    }
                    if(!authored&&!nrim&&have_wheel){
                        rp.p->uUseTex = 1.0f;rhi_cmd_bind_texture(0, texWheel);
                        for(int w=0;w<4;w++){float MW[16];mat_mul(AIWheelMVP,aiWheelT[w],MW);
                            ug2_copy(rp.p->uMVP, MW, 16);render_model(&rp,aiWheelWorld[w]);
                            rhi_cmd_bind_pipeline(cpipe.opaque[RHI_CULL_NONE]);
                            render_draw_gpumesh(draw_wheelmesh->vbo.id?draw_wheelmesh:&wheelmesh);
                            g_dbg.drawn++;}
                    }
                }
                /* Wheels leave their own transform bound; glass belongs to the body. */
                ug2_copy(rp.p->uMVP, AIMVPc, 16);
                render_model(&rp,AIModel);
                if(g_dbg.show_glass||g_dbg.show_lights){
                    int order[draw_nmesh];int count=render_car_glass_order(draw_scene,AIMVPc,order);
                    rhi_cmd_bind_pipeline(cpipe.glass);
                    rp.p->uUseTex = 0.0f;rp.p->uDecal = 0.0f;
                    rp.p->uFresnel = 1.0f;rp.p->uGloss = 90.0f;
                    for(int q=0;q<count;q++){
                        int i=order[q],window=draw_gpu[i].cat==N2_CAR_GLASS;
                        if(window?!g_dbg.show_glass:!g_dbg.show_lights)continue;
                        rp.p->uSpec = window?.85f*qglass[vq]:.70f;
                        rp.p->uEnv = window?.95f*qglass[vq]:.65f;
                        rp.p->uAlpha = window?.46f:g_dbg.headlight_lens_alpha;
                        if(window)ug2_vec3(rp.p->uColor, .020f, .024f, .032f);else ug2_vec3(rp.p->uColor, .30f, .32f, .34f);
                        render_draw_gpumesh(&draw_gpu[i]);g_dbg.drawn++;
                    }
                    rp.p->uAlpha = 1.0f;rp.p->uFresnel = 0.0f;
                }
                ug2_vec3(rp.p->uEmissive, 0, 0, 0);
                rp.p->uVColor = 0.0f;
            }
            pf_mark(PF_AI_DRAW); pf_gpu(pf_frame,2);
            /* Opponents use their own matrices; restore player shader space. */
            ug2_copy(rp.p->uMVP, MVPc, 16);
            render_model(&rp,Model);
            /* Windows and lamp covers share one back-to-front pass. Drawing
               in archive order let a far pane overwrite a nearer pane's tint. */
            if(!player_hidden && ncar>0 && (g_dbg.show_glass || g_dbg.show_lights)) {
                int order[ncar];int count=render_car_glass_order(&car,MVPc,order);
                rhi_cmd_bind_pipeline(cpipe.glass);
                rp.p->uDecal = 0.0f;rp.p->uUseTex = 0.0f;
                rp.p->uClearcoat = 0.0f;rp.p->uFresnel = 1.0f;
                rp.p->uGloss = 90.0f;
                for(int k=0;k<count;k++) {
                    int i=order[k],window=cgm[i].cat==N2_CAR_GLASS;
                    if(window?!g_dbg.show_glass:!g_dbg.show_lights)continue;
                    rp.p->uUnlit = 0.0f;
                    rp.p->uSpec = window?.85f*qglass[vq]:.70f;
                    rp.p->uEnv = window?.95f*qglass[vq]:.65f;
                    rp.p->uAlpha = window?.46f:g_dbg.headlight_lens_alpha;
                    if(window)ug2_vec3(rp.p->uColor, .020f, .024f, .032f);
                    else ug2_vec3(rp.p->uColor, .30f, .32f, .34f);
                    if(window && g_dbg.tint_dark > 0.0f) {   /* window tint (SHOP-09): the record's colour, deeper with its level */
                        float k = .10f + .18f * (1.0f - g_dbg.tint_dark);
                        ug2_vec3(rp.p->uColor, g_dbg.tint_rgb[0]*k, g_dbg.tint_rgb[1]*k, g_dbg.tint_rgb[2]*k);
                        rp.p->uAlpha = .46f + .48f * g_dbg.tint_dark;
                    }
#ifdef DEBUG_UI
                    rhi_cmd_bind_pipeline(window && g_dbg.insp_glass_depth ? cpipe.glass_depth : cpipe.glass);
                    int selected=g_dbg.insp_sel==i;
                    if(selected && g_dbg.insp_highlight) {
                        rp.p->uUnlit = 1.0f;rp.p->uAlpha = 1.0f;
                        ug2_vec3(rp.p->uColor, 1.0f, .08f, .85f);
                    }
                    if(selected && g_dbg.insp_wire)rhi_cmd_set_wireframe(1);
#endif
                    int door = door_live ? car.meshes[i].car_door : 0;
                    if(door){ug2_copy(rp.p->uMVP, DoorMVP[door-1], 16);render_model(&rp, DoorModel[door-1]);}
                    render_draw_gpumesh(cgm+i);g_dbg.drawn++;
                    if(door){ug2_copy(rp.p->uMVP, MVPc, 16);render_model(&rp, Model);}
#ifdef DEBUG_UI
                    if(selected && g_dbg.insp_wire)rhi_cmd_set_wireframe(0);
#endif
                }
                rp.p->uUnlit = 0.0f;rp.p->uAlpha = 1.0f;
                rp.p->uFresnel = 0.0f;
            }
            /* The neon tubes themselves: thin lit bars round the underbody, front, rear and both sides, in the
               neon's colour (the retail Car Specialties frame shows the rear one under the bumper, SHOP-08). */
            if (!player_hidden && g_dbg.neon_on && g_dbg.neon_str > 0.001f) {
                rhi_cmd_bind_pipeline(cpipe.halo);
                rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 0.0f; rp.p->uAlpha = 1.0f;
                ug2_vec3(rp.p->uColor, fminf(1, g_dbg.neon_col[0]*1.4f), fminf(1, g_dbg.neon_col[1]*1.4f), fminf(1, g_dbg.neon_col[2]*1.4f));
                /* each tube a vertical strip (along, then up) just under the sills and bumpers */
                float z = carbb[2] + 0.30f, th = 0.05f, in = 0.30f,   /* at the body's lower edge, above the tyre bottoms */ wy = carbb[4]-carbb[1]-2*in, lx = carbb[3]-carbb[0]-2*in;
                const float tube[4][9] = {
                    { carbb[0]+in, carbb[1]+in, z,   0, wy, 0,   0, 0, th },   /* rear */
                    { carbb[3]-in, carbb[1]+in, z,   0, wy, 0,   0, 0, th },   /* front */
                    { carbb[0]+in, carbb[1]+in, z,   lx, 0, 0,   0, 0, th },   /* right */
                    { carbb[0]+in, carbb[4]-in, z,   lx, 0, 0,   0, 0, th } };  /* left */
                for (int k = 0; k < 4; k++) {
                    const float *q = tube[k]; float M[16] = {0}, MV[16];
                    for (int a = 0; a < 3; a++) {
                        M[a]    = Model[a]*q[3] + Model[4+a]*q[4] + Model[8+a]*q[5];
                        M[4+a]  = Model[a]*q[6] + Model[4+a]*q[7] + Model[8+a]*q[8];
                        M[8+a]  = Model[8+a];
                        M[12+a] = Model[a]*q[0] + Model[4+a]*q[1] + Model[8+a]*q[2] + Model[12+a];
                    }
                    M[15] = 1;
                    mat_mul(MVP, M, MV); ug2_copy(rp.p->uMVP, MV, 16);
                    render_draw_gpumesh(&quad); g_dbg.drawn++;
                }
                rp.p->uUnlit = 0.0f;
                ug2_copy(rp.p->uMVP, MVPc, 16); render_model(&rp, Model);
            }
            g_dbg.drawn += exhaust_flame_frame(&exhaust_flame, &rp, dataroot, cdata, clen,
                &car, Model,
                (!pause_menu || opt_gfx.v[ST_GFX_PARTICLES]) && (dev_flame >= 0 ? dev_flame :
                    !main_menu_is_open(main_menu) && !shop_ui_is_open(shop_ui) &&
                    !sstatic && !capture_policy.freeze_motion &&
                    nitro_active),
                pause_frame ? 0 : (dev_flame >= 0 || (!sstatic && !capture_policy.freeze_motion) ? sim_steps : 0),
                cam, V, MVP, !player_hidden);
            /* Nitrous purge: in the shop the fitted nozzles fire a short burst every few seconds (SHOP-09). */
            int purge = g_dbg.spec[SPEC_PURGE];
            if (!player_hidden && showroom && purge > 0 && purge < (int)(sizeof spec_purge / sizeof *spec_purge) && shop_fx_tex[1].id) {
                float cyc = fmodf(weather_time, 3.0f);
                if (cyc < 1.1f) {
                    static RenderSprite jet[4 * 24]; int nj = 0;
                    float lz=sqrtf(look[0]*look[0]+look[1]*look[1]+look[2]*look[2]); if(lz<1e-4f)lz=1;
                    float ld[3]={look[0]/lz,look[1]/lz,look[2]/lz}, rt[3]={ld[1],-ld[0],0};
                    float rl=sqrtf(rt[0]*rt[0]+rt[1]*rt[1]); if(rl<1e-4f)rl=1; rt[0]/=rl; rt[1]/=rl;
                    float up[3]={rt[1]*ld[2], -rt[0]*ld[2], rt[0]*ld[1]-rt[1]*ld[0]};
                    float fx = carbb[3] - 0.35f, hw = 0.5f * (carbb[4] - carbb[1]);
                    for (int n = 0; n < 4; n++) {
                        if (!(spec_purge[purge].mask & (1 << n))) continue;
                        int wheel = n >= 2; float side = (n & 1) ? -1.0f : 1.0f;   /* left is +y */
                        float o[3] = { wheel ? carbb[3] - 0.9f : fx - 0.6f, side * (wheel ? hw : hw * 0.45f), wheel ? carbb[2] + 0.35f : carbb[5] - 0.05f };
                        float d[3] = { wheel ? 0.2f : 0.5f, side * (wheel ? 1.0f : 0.15f), wheel ? 0.25f : 1.0f };
                        for (int k = 0; k < 24; k++) {
                            float u = fmodf(cyc * 2.6f + k / 24.0f, 1.0f), len = (1.8f + 0.6f * spec_purge[purge].type) * u;
                            float lp[3] = { o[0] + d[0]*len, o[1] + d[1]*len, o[2] + d[2]*len }, w[3];
                            for (int a = 0; a < 3; a++) w[a] = Model[a]*lp[0] + Model[4+a]*lp[1] + Model[8+a]*lp[2] + Model[12+a];
                            RenderSprite *s = &jet[nj++]; float size = 0.25f + 1.1f * u;
                            for (int a = 0; a < 3; a++) { s->c[a] = w[a]; s->ax[a] = rt[a]*size*.5f; s->ay[a] = up[a]*size*.5f; }
                            static const float cell[4][4] = { {0,0,.5f,.5f}, {.5f,0,1,.5f}, {0,.5f,.5f,1}, {.5f,.5f,1,1} };
                            memcpy(s->uv, cell[k & 3], sizeof s->uv);
                            s->rgba[0] = s->rgba[1] = s->rgba[2] = 245;
                            s->rgba[3] = (unsigned char)(255 * (1.0f - u) * fminf(1.0f, (1.1f - cyc) * 4.0f));
                        }
                    }
                    if (nj) g_dbg.drawn += render_sprites(&rp, shop_fx_tex[1], jet, nj, MVP, 0);
                    ug2_copy(rp.p->uMVP, MVPc, 16); render_model(&rp, Model);
                }
            }
            rp.p->uClearcoat = 0.0f;
            /* Headlight/taillight bloom: a soft camera-facing additive halo over
               each lens cluster -- night-time light diffusion the flat lens mesh
               can't give on its own. Front clusters glow warm, rear red. Blend is
               SRC_ALPHA/ONE (additive but alpha-shaped by uSoft's radial falloff,
               so the halo has a soft edge; plain ONE/ONE would be a hard disc).
               Depth-tested (occluded by nearer body) but no depth write; nudged
               slightly toward the camera so it sits over its own lens. */
            if (!player_hidden && g_dbg.show_lights && lighting.glow && (tail_on || headlights_on)) {
                rhi_cmd_bind_pipeline(cpipe.halo);
                rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 1.0f;
                for (int b=0;b<4;b++){ if (bloomc[b][3]<0.5f || (b<2?!headlights_on:!tail_on)) continue;
                    float lx=bloomc[b][0], ly=bloomc[b][1], lz=bloomc[b][2];
                    float wx=Model[0]*lx+Model[4]*ly+Model[8]*lz+Model[12];
                    float wy=Model[1]*lx+Model[5]*ly+Model[9]*lz+Model[13];
                    float wz=Model[2]*lx+Model[6]*ly+Model[10]*lz+Model[14];
                    float vd[3]={wx-cam[0],wy-cam[1],wz-cam[2]};
                    float vl=sqrtf(vd[0]*vd[0]+vd[1]*vd[1]+vd[2]*vd[2]); if (vl<1e-3f) continue;
                    vd[0]/=vl; vd[1]/=vl; vd[2]/=vl;
                    /* Direction test on the GROUND plane only. A lamp does not
                       dim because the camera is higher than it, but the full 3D
                       dot does exactly that: the ordinary chase pose (3 m back,
                       4 m up) scores 0.23, and alpha*facing^2 then left 0.03 --
                       an invisible halo. That is what the always-on overlay pass
                       further down was compensating for, at the cost of showing
                       the rear glow from in front of the car. */
                    float hx=vd[0], hy=vd[1];
                    float hl=sqrtf(hx*hx+hy*hy);
                    float fl=sqrtf(Model[0]*Model[0]+Model[1]*Model[1]);
                    if (hl<1e-3f || fl<1e-3f) continue;
                    float facing=-((hx*Model[0]+hy*Model[1])/(hl*fl))*(b<2?1.0f:-1.0f);
                    if(facing<=0.0f)continue;
                    /* Stand the halo clear of its own recess. The lens sits
                       behind the boot-lid lip / headlight surround, so an 8 cm
                       nudge left the depth test eating everything except the
                       few pixels directly over the (already saturated) lens --
                       an additive halo that added nothing. A third of a metre
                       clears the surround while still leaving the whole cluster
                       far behind the body when the camera is at the other end
                       of the car, so the rear glow stays invisible from ahead. */
                    wx-=vd[0]*0.33f; wy-=vd[1]*0.33f; wz-=vd[2]*0.33f;
                    float rt[3]={vd[1],-vd[0],0};                        /* = vd x worldUp(0,0,1) */
                    float rl=sqrtf(rt[0]*rt[0]+rt[1]*rt[1]); if (rl<1e-3f) continue;
                    rt[0]/=rl; rt[1]/=rl;
                    float u2[3]={rt[1]*vd[2]-rt[2]*vd[1], rt[2]*vd[0]-rt[0]*vd[2], rt[0]*vd[1]-rt[1]*vd[0]};
                    float head_gain = light_variant_gain(carcfg.parts[N2_PART_HEADLIGHT]);
                    float tail_gain = light_variant_gain(carcfg.parts[N2_PART_TAILLIGHT]);
                    float gain = b < 2 ? head_gain*g_dbg.headlight_gain * ((beam_flash || beam_high) ? 1.0f : 0.72f)
                                      : tail_gain * (nitro_active ? 1.35f : 1.0f);
                    /* The rear halo is the wider one: its lens is already a
                       saturated emissive disc, so everything the glow adds has
                       to happen OUTSIDE the lens. uSoft's falloff is squared,
                       which leaves useful alpha only over the inner third of
                       the quad. */
                    float sz=(b < 2 ? 0.5f : 0.85f * (1.0f + 0.35f*nitro_fx));
                    float M[16]={ rt[0]*sz,rt[1]*sz,rt[2]*sz,0,  u2[0]*sz,u2[1]*sz,u2[2]*sz,0,  0,0,1,0,
                                  wx-(rt[0]+u2[0])*sz*0.5f, wy-(rt[1]+u2[1])*sz*0.5f, wz-(rt[2]+u2[2])*sz*0.5f, 1 };
                    float MV[16]; mat_mul(MVP,M,MV); ug2_copy(rp.p->uMVP, MV, 16);
                    if (b<2) ug2_vec3(rp.p->uColor, 0.90f*gain, 0.82f*gain, 0.55f*gain); /* front */
                    else     ug2_vec3(rp.p->uColor, 0.90f*gain, 0.08f*gain, 0.05f*gain); /* rear */
                    rp.p->uAlpha = 0.55f*facing*facing * (b < 2 ? 1.0f : 1.0f + 0.35f*nitro_fx);
                    render_draw_gpumesh(&quad); g_dbg.drawn++;
                }
                rp.p->uAlpha = 1.0f; rp.p->uSoft = 0.0f; rp.p->uUnlit = 0.0f;
                ug2_copy(rp.p->uMVP, MVPc, 16);
            }
            /* Keep authored wheels and material routing at every speed.
               ponytail: no motion blur until it preserves the selected wheel;
               a generic disc loses its geometry, alpha and rubber materials. */
            if (!player_hidden && have_wheel && g_dbg.show_tires) {
                rp.p->uVColor = 0.0f;
                rp.p->uDecal = 0.0f;
                /* Draw every material slice of the selected source wheel tier,
                   including slices whose material is INTERIOR rather than TIRE. */
                /* STYLE01 of the NFSU library is the car's factory wheel. Keep
                   that authored mesh (and its real tire texture) as the stock
                   view; any other brand/style is an explicit modification and
                   must reach the rim-library path below. Previously this branch
                   ran for every style, so F6/ImGui changes were invisible. */
                if (stock_wheel >= 0 &&
                    wheel_brand == 0 && wheel_style == 1) {
                    for (int i=0;i<ncar;i++) {
                        if (car.meshes[i].car_mount != N2_MOUNT_WHEEL ||
                            car.meshes[i].tierid != car.meshes[stock_wheel].tierid) continue;
                        RhiTexture stex={0};int smode=N2_DRAW_OPAQUE;
                        for(int j=0;j<nmap;j++) if(mapkey[j]==cgm[i].texkey){stex=maptex[j];smode=mapmode[j];break;}
                        int inner = cgm[i].cat == N2_CAR_INTERIOR;
                        rp.p->uUseTex = stex.id?1.0f:0.0f;
                        rp.p->uEnv = inner?0.0f:0.25f;
                        rp.p->uSpec = inner?0.04f:0.5f;
                        if(cgm[i].cbo.id)ug2_vec3(rp.p->uColor, 1, 1, 1);
                        else ug2_vec3(rp.p->uColor, 0.05f, 0.05f, 0.06f);
                        if(stex.id) rhi_cmd_bind_texture(0, stex);
                        for(int k=0;k<4;k++){float MW[16];mat_mul(MVPwheel,wheelT[k],MW);
                            ug2_copy(rp.p->uMVP, MW, 16);render_model(&rp,wheelWorld[k]);render_wheel_mesh(&rp,&cgm[i],stex,smode);}
                        g_dbg.drawn+=4;
                    }
                    ug2_copy(rp.p->uMVP, MVPc, 16);
                    goto wheels_drawn;
                }
                /* Use the selected library geometry whenever it is available.
                   The WHEELS/TEXTURES.BIN rim diffuse is AUTHENTIC (blue spans
                   the full 0..255; the low average is just a gold/bronze rim,
                   not a decode bug), so it is bound directly and shows the real
                   manufacturer colour. uEnv=0 keeps the warm env sphere off it
                   (that, not the texture, was the old green cast) and a strong
                   specular adds the chrome highlight over the diffuse.
                   uColor is ignored on the textured path (base = t.rgb). */
                int geo = nwheelgm > 0;
                if (geo) {
                    /* Wheel archives are complete assemblies: every selected
                       tier in the shipped libraries carries its own TIRE,
                       INTERIOR and rim slices. Drawing the car's authored tyre
                       underneath as well double-renders the sidewall/barrel
                       and produces the black faceted cavity. Keep the old
                       authored fallback only for an incomplete/corrupt library. */
                    int library_tire = 0, library_interior = 0;
                    for (int li = 0; li < nwheelgm; li++) {
                        if (wheelgm[li].cat == N2_CAR_TIRE) library_tire = 1;
                        if (wheelgm[li].cat == N2_CAR_INTERIOR) library_interior = 1;
                    }
                    if (stock_wheel >= 0 && !(library_tire && library_interior)) {
                        /* Draw rubber first, then the authored annular INTERIOR
                           backing produced by n2_open_wheel_backing(). */
                        for (int pass = 0; pass < 2; pass++) {
                            int wanted = pass == 0 ? N2_CAR_TIRE : N2_CAR_INTERIOR;
                            for (int i = 0; i < ncar; i++) {
                                if (car.meshes[i].car_mount != N2_MOUNT_WHEEL ||
                                    car.meshes[i].tierid != car.meshes[stock_wheel].tierid ||
                                    cgm[i].cat != wanted) continue;
                                RhiTexture stex={0}; int smode=N2_DRAW_OPAQUE;
                                for (int j=0; j<nmap; j++)
                                    if (mapkey[j] == cgm[i].texkey) {
                                        stex=maptex[j]; smode=mapmode[j]; break;
                                    }
                                ug2_vec3(rp.p->uColor, 0.045f, 0.045f, 0.05f);
                                rp.p->uEnv = 0.0f;
                                rp.p->uSpec = wanted == N2_CAR_INTERIOR ? 0.02f : 0.08f;
                                rp.p->uRimTint = 0.0f;
                                for (int k=0; k<4; k++) {
                                    float MW[16]; mat_mul(MVPwheel, wheelT[k], MW);
                                    ug2_copy(rp.p->uMVP, MW, 16);
                                    render_model(&rp,wheelWorld[k]);
                                    render_wheel_mesh(&rp, &cgm[i], stex, smode);
                                }
                                g_dbg.drawn += 4;
                            }
                        }
                    }
                    /* Rim paint: bind the authentic OEM diffuse and recolor it
                       toward the chosen rim colour (silver default) via uRimTint,
                       keeping the spoke detail. rim_paint=0 shows the raw gold. */
                    rp.p->uUseTex = rimtex.id ? 1.0f : 0.0f;
                    rp.p->uEnv = 0.0f; rp.p->uSpec = 0.85f;
                    ug2_copy(rp.p->uColor, g_dbg.rim_color, 3);
                    rp.p->uRimTint = rimtex.id && g_dbg.rim_paint ? 1.0f : 0.0f;
                    if (rimtex.id) rhi_cmd_bind_texture(0, rimtex);
                } else {
                    rp.p->uUseTex = 1.0f; rp.p->uEnv = 0.3f;
                    rp.p->uSpec = 0.4f;
                    rhi_cmd_bind_texture(0, texWheel);
                }
                float wmvp[4][16];for(int k=0;k<4;k++)mat_mul(MVPwheel,wheelT[k],wmvp[k]);
                if(geo) {
                    int order[4*nwheelgm];
                    for(int i=0;i<4*nwheelgm;i++)order[i]=i;
                    if(rimtex.id && rimmode==N2_DRAW_BLEND)render_wheel_order(&wheellib,wmvp,order);
                    for(int j=0;j<4*nwheelgm;j++) {
                        int k=order[j]/nwheelgm,i=order[j]%nwheelgm;
                        ug2_copy(rp.p->uMVP, wmvp[k], 16);
                        render_model(&rp,wheelWorld[k]);
                        render_wheel_mesh(&rp,&wheelgm[i],rimtex,rimmode);
                    }
                } else for(int k=0;k<4;k++) {
                    ug2_copy(rp.p->uMVP, wmvp[k], 16);render_model(&rp,wheelWorld[k]);
                    rhi_cmd_bind_pipeline(cpipe.opaque[RHI_CULL_NONE]);
                    render_draw_gpumesh(&wheelmesh);
                }
                g_dbg.drawn += 4 * (geo ? nwheelgm : 1);
                rp.p->uRimTint = 0.0f;   /* rim paint is rim-only */
                ug2_copy(rp.p->uMVP, MVPc, 16);
                wheels_drawn: ;
            }
            rp.p->uUseTex = 0.0f;
            rp.p->uSpec = 0.3f;
            ug2_copy(rp.p->uMVP, MVP, 16);
            render_model(&rp,NULL);   /* back to world */
            rp.p->uEnv = 0.0f;   /* reflections are cars-only */
            rp.p->uPaintLights = 0;
            ug2_vec3(rp.p->uEmissive, 0.0f, 0.0f, 0.0f);   /* lamps-only */
        }

        /* Rival lamp halos use the decoded model anchors too. Rear lamps also
           appear while braking in daylight; front lamps remain night-only. */
        pf_mark(PF_MID_DRAW);
        if (race_state != 3 && draw_nai > 0 && g_dbg.show_lights) {
            float lz=sqrtf(look[0]*look[0]+look[1]*look[1]+look[2]*look[2]); if(lz<1e-4f)lz=1;
            float ld[3]={look[0]/lz,look[1]/lz,look[2]/lz};
            float rt[3]={ld[1],-ld[0],0}; float rl=sqrtf(rt[0]*rt[0]+rt[1]*rt[1]); if(rl<1e-4f)rl=1;
            rt[0]/=rl; rt[1]/=rl;
            float up[3]={rt[1]*ld[2], -rt[0]*ld[2], rt[0]*ld[1]-rt[1]*ld[0]};
            rhi_cmd_bind_pipeline(cpipe.halo);   /* over its own lens, but still occluded */
            rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 1.0f;
            for (int c=0; c<draw_nai; c++) {
                if((!host_draw_actor_present(&actor_presence,c,ai_race,nai,traffic_routes)) || !render_ais[c].render_visible)continue;
                int visual=ai_actor_visual(c,ai_race,nai,world.city.race.active);
                const CarSwitchCandidate *tv=(!ai_race || world.city.race.active) && traffic[visual].gpu?&traffic[visual]:NULL;
                const float (*lamps)[4]=tv?tv->bloom:opponent_bloom;
                const N2CarProfile *profile=tv?&tv->profile:&opponent_profile;
                float floor=tv?tv->body_floor:opponent_floor;
                float aup[3],z=render_ais[c].pos[2],model[16];
                if(render_ais[c].ride_ready)phys_ride_body_up(&render_ais[c].ride,render_ais[c].head,aup);
                else world_ground_pose(&scene,render_ais[c].pos[0],render_ais[c].pos[1],z,&z,aup);
                float oscale=g_dbg.wheel_scale>0.05f?g_dbg.wheel_scale:1.0f;
                mat_car(render_ais[c].pos,render_ais[c].head,aup,
                    ai_body_ride(profile,floor,tv?&tv->wheel:&opponent_wheel,oscale),model);
                for (int b=0;b<4;b++) {
                    if(lamps[b][3]<.5f||(b<2?!g_dbg.night_mode:(!g_dbg.night_mode&&!render_ais[c].braking)))continue;
                    float bx=model[0]*lamps[b][0]+model[4]*lamps[b][1]+
                             model[8]*lamps[b][2]+model[12];
                    float by=model[1]*lamps[b][0]+model[5]*lamps[b][1]+
                             model[9]*lamps[b][2]+model[13];
                    float bz=model[2]*lamps[b][0]+model[6]*lamps[b][1]+
                             model[10]*lamps[b][2]+model[14];
                    float vd[3]={bx-cam[0], by-cam[1], bz-cam[2]};
                    float vl=sqrtf(vd[0]*vd[0]+vd[1]*vd[1]+vd[2]*vd[2]); if(vl<1e-3f) continue;
                    float hl=sqrtf(vd[0]*vd[0]+vd[1]*vd[1]); if(hl<1e-3f) continue;
                    float facing=-(vd[0]*model[0]+vd[1]*model[1])/hl*(b<2?1.0f:-1.0f);
                    if (facing<=0.0f) continue;
                    bx-=vd[0]/vl*.33f;by-=vd[1]/vl*.33f;bz-=vd[2]/vl*.33f;
                    float s=b<2?.5f:.85f;
                    float cxp=bx-(rt[0]+up[0])*s*0.5f,
                          cyp=by-(rt[1]+up[1])*s*0.5f,
                          czp=bz-(rt[2]+up[2])*s*0.5f;
                    float M[16]={rt[0]*s,rt[1]*s,rt[2]*s,0,
                                 up[0]*s,up[1]*s,up[2]*s,0, 0,0,1,0,
                                 cxp,cyp,czp,1};
                    float MV[16]; mat_mul(MVP,M,MV);
                    ug2_copy(rp.p->uMVP, MV, 16);
                    if(b<2)ug2_vec3(rp.p->uColor, .90f, .82f, .55f);
                    else ug2_vec3(rp.p->uColor, .90f, .08f, .05f);
                    rp.p->uAlpha = (b<2?.55f:.70f)*facing*facing;
                    render_draw_gpumesh(&quad);
                    g_dbg.drawn++;
                }
            }
            rp.p->uAlpha = 1.0f; rp.p->uSoft = 0.0f;
            /* restore EVERYTHING this pass set: uUnlit and uColor leaking out of
               here is what painted the neon pass red (see the glow pass below). */
            rp.p->uUnlit = 0.0f; ug2_vec3(rp.p->uColor, 1.0f, 1.0f, 1.0f);
        }

        pf_mark(PF_AI_LAMPS);
        /* Nitro screen stress: a few soft corner layers keep the centre clear
           while suggesting speed without adding a post-process dependency. */
        if (nitro_fx > 0.01f) {
            rhi_cmd_bind_pipeline(ovp->screen_blend);
            rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 1.0f;
            ug2_vec3(rp.p->uColor, 0.58f, 0.72f, 0.92f);
            for (int corner=0; corner<4; corner++) {
                float x = (corner&1) ? 1.0f : -1.0f;
                float y = (corner&2) ? 1.0f : -1.0f;
                for (int layer=0; layer<2; layer++) {
                    float sz = 0.28f + layer*0.18f;
                    float px = x > 0 ? 1.0f-sz : -1.0f;
                    float py = y > 0 ? 1.0f-sz : -1.0f;
                    float M[16]={sz,0,0,0, 0,sz,0,0, 0,0,1,0, px,py,0,1};
                    ug2_copy(rp.p->uMVP, M, 16);
                    rp.p->uAlpha = nitro_fx * (0.055f - layer*0.018f);
                    render_draw_gpumesh(&quad); g_dbg.drawn++;
                }
            }
            rp.p->uAlpha = 1.0f; rp.p->uSoft = 0.0f;
            rp.p->uUnlit = 0.0f; ug2_copy(rp.p->uMVP, MVP, 16);
        }

        /* Short metal-on-ground streaks from the movable roadside panels. */
        if (world2 && g_dbg.show_track && (!pause_menu || opt_gfx.v[ST_GFX_PARTICLES]) &&
            (passmode==0 || passmode==2)) {
            WorldPropSpark sparks[64];
            int count=world_prop_sparks(sparks,64);
            if(count) {
                UG2Params saved=*rp.p;
                rhi_cmd_bind_pipeline(cpipe.halo);
                rp.p->uUnlit=1;rp.p->uUseTex=0;rp.p->uVColor=0;
                rp.p->uSoft=0;rp.p->uEmissiveTex=0;rp.p->uVista=0;
                rp.p->uUVCheck=0;rp.p->uAlphaTest=0;
                ug2_vec3(rp.p->uColor,1,.65f,.18f);
                for(int i=0;i<count;i++) {
                    float axis[3],view[3],side[3];
                    for(int a=0;a<3;a++) {
                        axis[a]=sparks[i].pos[a]-sparks[i].tail[a];
                        view[a]=cam[a]-sparks[i].pos[a];
                    }
                    float length=sqrtf(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);
                    if(length<1e-5f)continue;
                    if(length>.08f)for(int a=0;a<3;a++)axis[a]*=.08f/length;
                    side[0]=axis[1]*view[2]-axis[2]*view[1];
                    side[1]=axis[2]*view[0]-axis[0]*view[2];
                    side[2]=axis[0]*view[1]-axis[1]*view[0];
                    float width=sqrtf(side[0]*side[0]+side[1]*side[1]+side[2]*side[2]);
                    if(width<1e-6f)continue;
                    for(int a=0;a<3;a++)side[a]*=.018f/width;
                    float M[16]={axis[0],axis[1],axis[2],0,side[0],side[1],side[2],0,
                        0,0,1,0,sparks[i].pos[0]-axis[0]-side[0]*.5f,
                        sparks[i].pos[1]-axis[1]-side[1]*.5f,
                        sparks[i].pos[2]-axis[2]-side[2]*.5f,1},MV[16];
                    mat_mul(MVP,M,MV);ug2_copy(rp.p->uMVP,MV,16);
                    rp.p->uAlpha=sparks[i].alpha*.8f;
                    render_draw_gpumesh(&quad);g_dbg.drawn++;
                }
                *rp.p=saved;
            }
        }

        frame_policy.legacy_smoke &= !(stage1_active && tyre_fx.texture.id);
        if(stage1_active && !showroom && g_dbg.show_track && (passmode==0 || passmode==2))
            g_dbg.drawn += tyre_fx_draw(&tyre_fx,&rp,cam,V,MVP);

        /* drift smoke: camera-facing billboards, light + fading, additive-ish */
        if (frame_policy.legacy_smoke && smoken > 0) {
            float lz = sqrtf(look[0]*look[0]+look[1]*look[1]+look[2]*look[2]); if(lz<1e-4f)lz=1;
            float ld[3]={look[0]/lz,look[1]/lz,look[2]/lz};
            float rt[3];                                   /* look x up(0,0,1) */
            rt[0]=ld[1]; rt[1]=-ld[0]; rt[2]=0;
            float rl=sqrtf(rt[0]*rt[0]+rt[1]*rt[1]); if(rl<1e-4f)rl=1; rt[0]/=rl;rt[1]/=rl;
            float up[3]={rt[1]*ld[2]-0, 0-rt[0]*ld[2], rt[0]*ld[1]-rt[1]*ld[0]}; /* right x look */
            rhi_cmd_bind_pipeline(cpipe.glass);   /* alpha blend, depth tested, no write */
            rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f; rp.p->uSoft = 1.0f;
            ug2_vec3(rp.p->uColor, 0.78f, 0.78f, 0.80f);
            for (int i = 0; i < smoken; i++) {
                float s = smoke[i].size, *p = smoke[i].p;
                float cxp = p[0]-(rt[0]+up[0])*s*0.5f, cyp = p[1]-(rt[1]+up[1])*s*0.5f,
                      czp = p[2]-(rt[2]+up[2])*s*0.5f;
                float M[16]={ rt[0]*s,rt[1]*s,rt[2]*s,0,  up[0]*s,up[1]*s,up[2]*s,0,
                              0,0,1,0,  cxp,cyp,czp,1 };
                float MV[16]; mat_mul(MVP, M, MV);
                ug2_copy(rp.p->uMVP, MV, 16);
                rp.p->uAlpha = smoke[i].life*smoke[i].life*0.22f;
                render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            rp.p->uAlpha = 1.0f; rp.p->uSoft = 0.0f;
        }

        /* Authored point lights are render-only; gameplay owns no part of this pass. */
        if (world.neighborhood.nlights && district_light_tex.id && g_dbg.show_track &&
            g_dbg.night_mode && lighting.glow && (passmode == 0 || passmode == 2)) {
            districtdraws = render_district_lights(&rp, &quad, district_light_tex,
                world.neighborhood.lights, world.neighborhood.nlights, cam, look, MVP,
                fminf(VIEW_DIST, g_dbg.flare_range), g_dbg.light_halo, g_dbg.light_gain);
            g_dbg.drawn += districtdraws;
        }

        if(nglow && g_dbg.show_track && (passmode==0 || passmode==2))
            g_dbg.drawn+=render_world_glows(&rp,glowbatch,nglow,MVP);

        /* Shop markers, as the authored XEE_Event_<KIND> effects place them: the
           white SHOP_ICON over a ring wave on the ground, inside the shop-coloured
           smoke. Each part follows its region definition (shop.h ShopFxDef): rate x
           lifetime particles alive, leaving along the placement's z axis at the
           authored speed and spread, coloured and sized by the four keys. Stateless:
           a particle's age comes from the clock and its index. */
        if (shop_nsites && g_dbg.show_track && !ai_race && !world.city.race.active && (passmode==0 || passmode==2)) {
            enum { SMOKE_CAP = SHOP_MAX_SITES*64, RING_CAP = SHOP_MAX_SITES*8 };
            static RenderSprite smoke[SMOKE_CAP], ring[RING_CAP], icon[SHOP_MAX_SITES];
            int nsmoke = 0, nring = 0, nicon[SHOP_KINDS] = {0}, first[SHOP_KINDS];
            float lz=sqrtf(look[0]*look[0]+look[1]*look[1]+look[2]*look[2]); if(lz<1e-4f)lz=1;
            float ld[3]={look[0]/lz,look[1]/lz,look[2]/lz}, rt[3]={ld[1],-ld[0],0};
            float rl=sqrtf(rt[0]*rt[0]+rt[1]*rt[1]); if(rl<1e-4f)rl=1; rt[0]/=rl; rt[1]/=rl;
            float up[3]={rt[1]*ld[2], -rt[0]*ld[2], rt[0]*ld[1]-rt[1]*ld[0]};
            float t = weather_time;
            static const float atlas[4][4] = { {0,0,.5f,.5f}, {.5f,0,1,.5f}, {0,.5f,.5f,1}, {.5f,.5f,1,1} };
            /* used when the region bundle has no definition: the L4RA values */
            static const ShopFxDef fallback_ring = { 1, 1, 3, 0.4f, 0, 0, {{.5f,.5f,.5f,.16f},{.5f,.5f,.5f,.24f},{.5f,.5f,.5f,.06f},{.5f,.5f,.5f,0}}, {1,10,10,9} };
            static const ShopFxDef fallback_smoke[2] = {
                { 1, 5, 2, 8, 0.2f, 0, {{.8f,.8f,.8f,0},{.6f,.6f,.6f,.59f},{.4f,.4f,.4f,.39f},{.2f,.2f,.2f,.2f}}, {1,3,8,10} },
                { 1, 30, 1.25f, 7, 0.3f, -2, {{.6f,.6f,.6f,0},{.4f,.4f,.4f,0},{.3f,.3f,.3f,.59f},{.2f,.2f,.2f,0}}, {1.5f,3,4,6} } };
            /* icons are drawn per texture: order the sites by kind */
            int order[SHOP_MAX_SITES], no = 0;
            for (int k = 0; k < SHOP_KINDS; k++) { first[k] = no; for (int i = 0; i < shop_nsites; i++) if (shop_sites[i].kind == k) order[no++] = i; }
            for (int q = 0; q < no; q++) {
                const ShopSite *site = &shop_sites[order[q]];
                float d = hypotf(site->pos[0]-cam[0], site->pos[1]-cam[1]);
                if (d > 300.0f) continue;
                float fade = d > 240.0f ? (300.0f - d) / 60.0f : 1.0f;
                const float *ip = site->have[SHOP_FX_ICON] ? site->fx[SHOP_FX_ICON] : site->pos;
                const float *rp0 = site->have[SHOP_FX_RING] ? site->fx[SHOP_FX_RING] : site->pos;
                /* icon: 128x64 texel art, 4.5 m wide (its size key), white */
                RenderSprite *ic = &icon[first[site->kind] + nicon[site->kind]++];
                for (int a = 0; a < 3; a++) { ic->c[a] = ip[a]; ic->ax[a] = rt[a]*2.25f; ic->ay[a] = up[a]*1.125f; }
                ic->uv[0]=0; ic->uv[1]=0; ic->uv[2]=1; ic->uv[3]=1;
                ic->rgba[0]=ic->rgba[1]=ic->rgba[2]=255; ic->rgba[3]=(unsigned char)(230*fade);
                /* ring waves: flat on the ground, growing by the size keys */
                const ShopFxDef *rd = shop_fx_def[site->kind][SHOP_FX_RING].have ? &shop_fx_def[site->kind][SHOP_FX_RING] : &fallback_ring;
                int nr = (int)lroundf(rd->rate * rd->life); if (nr < 1) nr = 1; if (nr > 8) nr = 8;
                for (int w = 0; w < nr && nring < RING_CAP; w++) {
                    float u = fmodf(t / rd->life + (float)w / (float)nr, 1.0f), r = 0.5f * shop_fx_key(rd->size, u);
                    RenderSprite *g = &ring[nring++];
                    for (int a = 0; a < 3; a++) { g->c[a] = rp0[a] + (a == 2 ? 0.08f : 0); g->ax[a] = a == 0 ? r : 0; g->ay[a] = a == 1 ? r : 0; }
                    memcpy(g->uv, atlas[(int)(u * 4) & 3], sizeof g->uv);
                    float col[4]; for (int c = 0; c < 4; c++) col[c] = shop_fx_key((const float[4]){rd->rgba[0][c],rd->rgba[1][c],rd->rgba[2][c],rd->rgba[3][c]}, u);
                    for (int a = 0; a < 3; a++) g->rgba[a] = (unsigned char)(255 * fminf(1, col[a]));
                    g->rgba[3] = (unsigned char)(255 * fminf(1, col[3] * (255.0f / 128.0f)) * fade);   /* alpha keys: 128 opaque */
                }
                /* smoke: SmokeA streams from above the door down onto the ring, SmokeB rises from the ring */
                for (int part = SHOP_FX_SMOKEA; part <= SHOP_FX_SMOKEB; part++) {
                    const ShopFxDef *sd = shop_fx_def[site->kind][part].have ? &shop_fx_def[site->kind][part] : &fallback_smoke[part - SHOP_FX_SMOKEA];
                    const float *o = site->have[part] ? site->fx[part] : rp0;
                    float ax[3] = { site->axis[part][0], site->axis[part][1], site->axis[part][2] };
                    if (!site->have[part]) { ax[0] = ax[1] = 0; ax[2] = 1; }
                    /* two directions across the axis */
                    float p1[3] = { -ax[1], ax[0], 0 }; float pl = hypotf(p1[0], p1[1]);
                    if (pl < 1e-3f) { p1[0] = 1; p1[1] = 0; pl = 1; }
                    p1[0] /= pl; p1[1] /= pl;
                    float p2[3] = { ax[1]*p1[2]-ax[2]*p1[1], ax[2]*p1[0]-ax[0]*p1[2], ax[0]*p1[1]-ax[1]*p1[0] };
                    int np = (int)lroundf(sd->rate * sd->life); if (np < 1) np = 1; if (np > 48) np = 48;
                    for (int k = 0; k < np && nsmoke < SMOKE_CAP; k++) {
                        float cyc = t / sd->life + (float)k / (float)np, u = fmodf(cyc, 1.0f), age = u * sd->life;
                        float seed = (float)(order[q] * 97 + part * 53 + k) + 131.0f * floorf(cyc);
                        float j1 = fabsf(fmodf(sinf(seed * 12.9898f) * 43758.5453f, 1.0f));
                        float j2 = fabsf(fmodf(sinf(seed * 78.233f) * 12345.678f, 1.0f));
                        float ang = 6.2831853f * j1, sp = sd->spread * sqrtf(j2);
                        float v[3]; for (int a = 0; a < 3; a++) v[a] = sd->speed * (ax[a] + sp * (cosf(ang) * p1[a] + sinf(ang) * p2[a]));
                        float size = shop_fx_key(sd->size, u);
                        RenderSprite *p = &smoke[nsmoke++];
                        for (int a = 0; a < 3; a++) p->c[a] = o[a] + v[a] * age;
                        p->c[2] -= 0.5f * sd->accel * age * age;      /* negative acceleration: the smoke lifts */
                        float floor_z = rp0[2] + 0.35f * size;           /* the stream spreads over the ground */
                        if (p->c[2] < floor_z) p->c[2] = floor_z;
                        for (int a = 0; a < 3; a++) { p->ax[a] = rt[a] * size * .5f; p->ay[a] = up[a] * size * .5f; }
                        memcpy(p->uv, atlas[k & 3], sizeof p->uv);
                        float col[4]; for (int c = 0; c < 4; c++) col[c] = shop_fx_key((const float[4]){sd->rgba[0][c],sd->rgba[1][c],sd->rgba[2][c],sd->rgba[3][c]}, u);
                        for (int a = 0; a < 3; a++) p->rgba[a] = (unsigned char)(255 * fminf(1, col[a]));
                        p->rgba[3] = (unsigned char)(255 * fminf(1, col[3] * (255.0f / 128.0f)) * fade);
                    }
                }
            }
            if (nsmoke && shop_fx_tex[1].id) g_dbg.drawn += render_sprites(&rp, shop_fx_tex[1], smoke, nsmoke, MVP, 0);   /* SFX_SMOKE_A_CS is authored for ordinary blending (TPK blend 1); XE_RINGWAVEA additive (blend 2) */
            if (nring && shop_fx_tex[0].id) g_dbg.drawn += render_sprites(&rp, shop_fx_tex[0], ring, nring, MVP, 1);
            for (int k = 0; k < SHOP_KINDS; k++)
                if (nicon[k] && shop_icon_tex[k].id) g_dbg.drawn += render_sprites(&rp, shop_icon_tex[k], icon + first[k], nicon[k], MVP, 1);
        }
        if (career_on && !g_customizing && !main_menu_is_open(main_menu) &&
            g_dbg.show_track && !pause_frame && !ai_race && !world.city.race.active && !quick_ev && g_run < 0 &&
            race_state == 1 && (passmode==0 || passmode==2)) {
            static TipDraw tip_draw;
            int tip_near = world_tip_nearest(&tips, &g_chal, &career, carpos);
            float pos[3] = {0, 0, 0};
            if (tip_near >= 0) {
                pos[0] = tips.zone[tip_near].cx; pos[1] = tips.zone[tip_near].cy;
                pos[2] = world_ground_z(&scene, pos[0], pos[1], carpos[2]);
            }
            g_dbg.drawn += tip_draw_frame(&tip_draw, tip_near, pos, &rp, dataroot,
                (float)fmin(frame_seconds, .1), view_cam, V, P, MVP, W);
        }
        /* Career race markers (SHOP-11): the XEE_Event_<mode> look, a MODE_ICON over a ring wave on the
           start line, as the global effect definitions name them; placed by OpenUG2 (no placements ship). */
        if (career_on && g_offer_n && g_dbg.show_track && !ai_race && !world.city.race.active && (passmode==0 || passmode==2)) {
            static RenderSprite rring[CAREER_OFFERS*3], ricon[CAREER_OFFERS];
            int nr = 0;
            float lz=sqrtf(look[0]*look[0]+look[1]*look[1]+look[2]*look[2]); if(lz<1e-4f)lz=1;
            float ld[3]={look[0]/lz,look[1]/lz,look[2]/lz}, rt[3]={ld[1],-ld[0],0};
            float rl=sqrtf(rt[0]*rt[0]+rt[1]*rt[1]); if(rl<1e-4f)rl=1; rt[0]/=rl; rt[1]/=rl;
            float up[3]={rt[1]*ld[2], -rt[0]*ld[2], rt[0]*ld[1]-rt[1]*ld[0]};
            static const float cell[4][4] = { {0,0,.5f,.5f}, {.5f,0,1,.5f}, {0,.5f,.5f,1}, {.5f,.5f,1,1} };
            for (int k = 0; k < 7; k++) {
                int ni = 0;
                for (int i = 0; i < g_offer_n; i++) {
                    const ShopCareerEvent *x = &g_career_data.ev[g_offer_ev[i]];
                    const char *nm = career_mode_icon(x);
                    if (!nm || strcmp(nm, race_icon_name[k])) continue;
                    const float *p = g_offer_pos[i];
                    float d = hypotf(p[0]-cam[0], p[1]-cam[1]);
                    if (d > 300.0f) continue;
                    float fade = d > 240.0f ? (300.0f - d) / 60.0f : 1.0f;
                    RenderSprite *ic = &ricon[ni++];
                    for (int a = 0; a < 3; a++) { ic->c[a] = p[a] + (a == 2 ? 2.6f : 0); ic->ax[a] = rt[a]*2.25f; ic->ay[a] = up[a]*1.125f; }
                    ic->uv[0]=0; ic->uv[1]=0; ic->uv[2]=1; ic->uv[3]=1;
                    ic->rgba[0]=ic->rgba[1]=ic->rgba[2]=255; ic->rgba[3]=(unsigned char)(230*fade);
                }
                if (ni && race_icon_tex[k].id) g_dbg.drawn += render_sprites(&rp, race_icon_tex[k], ricon, ni, MVP, 1);
            }
            float tt = weather_time;
            for (int i = 0; i < g_offer_n && nr + 3 <= CAREER_OFFERS*3; i++) {
                const float *p = g_offer_pos[i];
                float d = hypotf(p[0]-cam[0], p[1]-cam[1]);
                if (d > 300.0f) continue;
                for (int w = 0; w < 3; w++) {
                    float u = fmodf(tt / 1.5f + w / 3.0f, 1.0f), r = 1.0f + 9.0f * u;
                    RenderSprite *g = &rring[nr++];
                    for (int a = 0; a < 3; a++) { g->c[a] = p[a] + (a == 2 ? 0.08f : 0); g->ax[a] = a == 0 ? r : 0; g->ay[a] = a == 1 ? r : 0; }
                    memcpy(g->uv, cell[(int)(u * 4) & 3], sizeof g->uv);
                    g->rgba[0] = 255; g->rgba[1] = 200; g->rgba[2] = 60; g->rgba[3] = (unsigned char)(160 * (1.0f - u));
                }
            }
            if (nr && shop_fx_tex[0].id) g_dbg.drawn += render_sprites(&rp, shop_fx_tex[0], rring, nr, MVP, 1);
        }

        /* the timed drives (CAR-08): a camera or a globe over the same rings at each star, or at the place being driven to */
        if (career_on && (g_star_n || g_run >= 0) && g_dbg.show_track && !ai_race && !world.city.race.active && (passmode==0 || passmode==2)) {
            float rl = hypotf(look[0], look[1]); if (rl < 1e-4f) rl = 1;
            float lz = sqrtf(look[0]*look[0]+look[1]*look[1]+look[2]*look[2]); if (lz < 1e-4f) lz = 1;
            float rt[3] = { look[1]/rl, -look[0]/rl, 0 }, ld[3] = { look[0]/lz, look[1]/lz, look[2]/lz };
            float up[3] = { rt[1]*ld[2], -rt[0]*ld[2], rt[0]*ld[1]-rt[1]*ld[0] };
            static const float cell[4][4] = { {0,0,.5f,.5f}, {.5f,0,1,.5f}, {0,.5f,.5f,1}, {.5f,.5f,1,1} };
            for (int i = 0; i < (g_run >= 0 ? 1 : g_star_n); i++) {
                const float *p = g_run >= 0 ? g_run_goal : g_star_pos[i]; const Challenge *c = &g_chal.c[g_run >= 0 ? g_run : g_star[i]];
                float d = hypotf(p[0]-cam[0], p[1]-cam[1]); if (d > 300.0f) continue;
                float fade = d > 240.0f ? (300.0f - d) / 60.0f : 1.0f; RhiTexture art = star_icon_tex[c->type != CHALLENGE_SHOWCASE];
                RenderSprite ic, ring[3];
                for (int a = 0; a < 3; a++) { ic.c[a] = p[a] + (a == 2 ? 2.6f : 0); ic.ax[a] = rt[a]*2.25f; ic.ay[a] = up[a]*1.125f; }
                ic.uv[0]=0; ic.uv[1]=0; ic.uv[2]=1; ic.uv[3]=1;
                ic.rgba[0]=255; ic.rgba[1]=225; ic.rgba[2]=90; ic.rgba[3]=(unsigned char)(230*fade);
                if (art.id) g_dbg.drawn += render_sprites(&rp, art, &ic, 1, MVP, 1);
                for (int w = 0; w < 3; w++) {
                    float u = fmodf(weather_time / 1.5f + w / 3.0f, 1.0f), r = 1.0f + 9.0f * u;
                    for (int a = 0; a < 3; a++) { ring[w].c[a] = p[a] + (a == 2 ? 0.08f : 0); ring[w].ax[a] = a == 0 ? r : 0; ring[w].ay[a] = a == 1 ? r : 0; }
                    memcpy(ring[w].uv, cell[(int)(u * 4) & 3], sizeof ring[w].uv);
                    ring[w].rgba[0] = 255; ring[w].rgba[1] = 225; ring[w].rgba[2] = 40; ring[w].rgba[3] = (unsigned char)(160 * (1.0f - u));
                }
                if (shop_fx_tex[0].id) g_dbg.drawn += render_sprites(&rp, shop_fx_tex[0], ring, 3, MVP, 1);
            }
        }

        g_dbg.road_reflection_draws=0;
        if(local_view.count<2 && g_dbg.show_track && passmode==0 && !g_debug_mode && !g_dbg.show_uv_checker && g_dbg.road_reflections) {
            g_dbg.road_reflection_draws=render_road_reflections(&rp,&road_reflections,wbatch,nbatch,
                view_cam,MVP,P,g_dbg.road_wetness,
                g_dbg.road_reflection_quality>0?g_dbg.road_reflection_quality:g_dbg.weather_quality);
            if(g_dbg.road_reflection_draws>0)g_dbg.drawn+=g_dbg.road_reflection_draws;
        }

        if(g_dbg.show_track && passmode==0 && !g_debug_mode && g_dbg.rain_intensity>0) {
            static int cover_tick=-1,exposed=1;
            static const N2Mesh *cover_scene=NULL;
            static float cover_cam[3],lens=0,last_time=0;
            float *view_lens=g_p2.view?&g_p2.rain_lens:&lens;
            float *view_time=g_p2.view?&g_p2.rain_time:&last_time;
            int tick=(int)(weather_time*4);
            float moved=0;for(int a=0;a<3;a++)moved+=fabsf(view_cam[a]-cover_cam[a]);
            if(tick!=cover_tick || cover_scene!=scene.meshes || moved>4) {
                exposed=render_rain_exposed(&scene,(const float (*)[4])world.neighborhood.mbb,view_cam);
                cover_tick=tick;cover_scene=scene.meshes;memcpy(cover_cam,view_cam,sizeof cover_cam);
            }
            float dt=fminf(.1f,fmaxf(0,weather_time-*view_time));*view_time=weather_time;
            *view_lens+=(exposed-*view_lens)*(1-expf(-dt*3));
            g_dbg.drawn+=render_rain(&rp,&rain_vbo,weather_time,
                g_dbg.rain_intensity * *view_lens,g_dbg.weather_quality,(float)W/fmaxf(H,1));
        }

        frame_policy.hud_blocked |= pr_is_open(postrace);
        collision_debug_draw(&rp,&wall_debug_vbo,&scene,
            (const float (*)[4])world.neighborhood.mbb,obstsrc,nobst,
            g_dbg.freecam?cam:render_player.pos,render_player.pos,MVP);

        if(lp_view_next(&local_view,W,&H,&player_hidden,cam,camtgt,look,&gcam_pose,&camera_frame,
                        &render_ais[0],render_alpha,P,V,MVP))goto draw_local_view;
        if(!hud && (world.city.race.active || (ai_race && race_state!=3))) {
            hud=hud_init(dataroot);
            if(hud){
                hud_configure(hud,&hud_settings);hud_set_preview(hud,hud_preview_opt);
                city_map_size=map_detail_opt;
                hud_set_map_sync(hud,shot!=NULL);
                hud_set_map_cache(hud,map_cache_opt);
                city_map_apply(hud,&scene,&world.city,trackname,city_map_size);
            }
        }
        int hud_active=hud && race_state!=3 && (hud_opt || world.city.race.active || ai_race);
        /* HUD: race-position leaderboard — one colour bar per car, ordered by
           progress along the racing line (leader on top); player bar wider. */
        /* race telemetry (position/lap/speed) always mirrored to g_dbg for
           the ImGui panel; the viewport HUD drawing itself is additionally
           gated so debug builds can hide it (same pattern as the menu HUD
           above — plain builds have no ImGui, so they always draw it). */
        if (ai_race && nai > 0 && race_state != 3) {
            float myprog=world.city.race.active?world_race_progress_value(&world.city.race,carpos[0],carpos[1]):p_lap*aipath.n+p_prev;
            int ppos_mirror=1;
            for (int k = 0; k < nai; k++) {
                if(world.city.race.active && world.city.race.kind==N2_RACE_DRIFT) {
                    const RaceDrift *other=&race_drivers[k].progress.drift,*mine=&world.city.race.drift;
                    if(other->bank+other->chain>mine->bank+mine->chain)ppos_mirror++;
                } else if ((world.city.race.active?world_race_progress_value(&race_drivers[k].progress,ais[k].pos[0],ais[k].pos[1]):ais[k].lap*aipath.n+ais[k].prevrel)>myprog) ppos_mirror++;
            }
            if(world.city.race.active && knockout.count) {
                float progress[LAP_KNOCKOUT_MAX_CARS];
                lap_knockout_sample(&knockout,&world.city.race,carpos,ais,race_drivers,progress);
                ppos_mirror=lap_knockout_place(&knockout,0,progress);
            }
            g_dbg.race_pos = race_state==2?finish_place:ppos_mirror;
            g_dbg.race_cars = world.city.race.active && knockout.count && race_state!=2?knockout.remaining:nai+1;
            g_dbg.race_lap=world.city.race.active?(world.city.race.lap>0?world.city.race.lap:1):(p_lap<LAP_TARGET?p_lap+1:LAP_TARGET);
            g_dbg.race_laps=world.city.race.active?world.city.race.maxlaps:LAP_TARGET;
        } else g_dbg.race_cars = 0;   /* not racing: ImGui readout hides itself */
#ifdef DEBUG_UI
        int draw_race_hud = g_devui && !g_dbg.hud_hide_menu;
#else
        int draw_race_hud = g_devui;
#endif
        /* the stage-8 HUD REPLACES the diagnostic overlay; never both at once */
        if (hud_active || frame_policy.hud_blocked) draw_race_hud = 0;
        if (ai_race && nai > 0 && race_state != 3 && draw_race_hud) {
            rhi_cmd_bind_pipeline(ovp->screen);   /* screen space, no depth test */
            rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f;
            /* rank by monotonic progress = lap*loop + progress-along-loop */
            int nc = nai + 1, ord[N_RACE_AI+1], prog[N_RACE_AI+1], pl[N_RACE_AI+1];
            float col[N_RACE_AI+1][3];
            prog[0] = world.city.race.active?1000*world_race_progress_value(&world.city.race,carpos[0],carpos[1]):p_lap*aipath.n+p_prev; pl[0]=1;
            col[0][0]=0.85f; col[0][1]=0.12f; col[0][2]=0.12f;
            for (int k=0;k<nai;k++){
                prog[k+1]=world.city.race.active?1000*world_race_progress_value(&race_drivers[k].progress,ais[k].pos[0],ais[k].pos[1]):ais[k].lap*aipath.n+ais[k].prevrel;
                memcpy(col[k+1], ais[k].col, sizeof col[0]); pl[k+1]=0;
            }
            for (int i=0;i<nc;i++) ord[i]=i;
            for (int i=0;i<nc;i++) for (int j=i+1;j<nc;j++)
                if (prog[ord[j]] > prog[ord[i]]) { int t=ord[i]; ord[i]=ord[j]; ord[j]=t; }
            for (int i=0;i<nc;i++){
                int c=ord[i];
                float w = pl[c]?0.10f:0.06f, x=-0.97f, y=0.90f-i*0.10f, h=0.075f;
                float M[16]={ w,0,0,0, 0,h,0,0, 0,0,1,0, x,y,0,1 };
                ug2_copy(rp.p->uMVP, M, 16);
                ug2_vec3(rp.p->uColor, col[c][0], col[c][1], col[c][2]);
                render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            /* lap counter (green pips, one per completed lap) + lap-progress bar */
            for (int i=0;i<p_lap && i<8;i++){
                float x=-0.97f+i*0.05f, y=-0.93f;
                float M[16]={0.035f,0,0,0, 0,0.05f,0,0, 0,0,1,0, x,y,0,1};
                ug2_copy(rp.p->uMVP, M, 16);
                ug2_vec3(rp.p->uColor, 0.2f, 0.9f, 0.3f); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            {   /* thin bar: fraction of the current lap completed */
                float frac = (float)p_prev / (float)aipath.n;
                float bg[16]={1.5f,0,0,0, 0,0.03f,0,0, 0,0,1,0, -0.75f,-0.9f,0,1};
                ug2_copy(rp.p->uMVP, bg, 16);
                ug2_vec3(rp.p->uColor, 0.15f, 0.15f, 0.18f); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
                float fg[16]={1.5f*frac,0,0,0, 0,0.03f,0,0, 0,0,1,0, -0.75f,-0.9f,0,1};
                ug2_copy(rp.p->uMVP, fg, 16);
                ug2_vec3(rp.p->uColor, 0.9f, 0.8f, 0.2f); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            {   /* speedometer: fraction of top speed (bottom-right) */
                float sf = speed / PHYS_MAXSPD; if (sf < 0) sf = -sf; if (sf > 1) sf = 1;
                float bg[16]={0.35f,0,0,0, 0,0.03f,0,0, 0,0,1,0, 0.58f,-0.9f,0,1};
                ug2_copy(rp.p->uMVP, bg, 16);
                ug2_vec3(rp.p->uColor, 0.15f, 0.15f, 0.18f); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
                float fg[16]={0.35f*sf,0,0,0, 0,0.03f,0,0, 0,0,1,0, 0.58f,-0.9f,0,1};
                ug2_copy(rp.p->uMVP, fg, 16);
                ug2_vec3(rp.p->uColor, 0.3f, 0.85f, 1.0f); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            {   /* text labels: position (top-right), lap (bottom-left), speed (kph) */
                char buf[32];
                int ppos = 1; for (int i=0;i<nc;i++) if (ord[i]==0) { ppos=i+1; break; }
                snprintf(buf,sizeof buf,"P%d/%d", ppos, nc);
                ug2_vec3(rp.p->uColor, 1, 1, 1);
                draw_text(&quad, &rp, buf, -text_width(buf,0.024f)/2, 0.96f, 0.024f, 0.036f);
                snprintf(buf,sizeof buf,"LAP %d/%d", p_lap<LAP_TARGET?p_lap+1:LAP_TARGET, LAP_TARGET);
                draw_text(&quad, &rp, buf, -0.97f, -0.80f, 0.018f, 0.028f);
                int kph = (int)PHYS_KMH(speed<0?-speed:speed);
                snprintf(buf,sizeof buf,"%d", kph);
                ug2_vec3(rp.p->uColor, 0.3f, 0.85f, 1.0f);
                draw_text(&quad, &rp, buf, 0.58f, -0.80f, 0.02f, 0.03f);
            }
            if (aipath.n > 1) {   /* minimap (top-right): racing line + car dots */
                float bx0=0.66f, by0=0.52f, bw=0.30f, bh=0.36f;
                float px0=1e30f,py0=1e30f,px1=-1e30f,py1=-1e30f;
                for (int i=0;i<aipath.n;i++){ float x=aipath.xy[i*2],y=aipath.xy[i*2+1];
                    if(x<px0)px0=x; if(x>px1)px1=x; if(y<py0)py0=y; if(y>py1)py1=y; }
                float asp=(float)W/H, span=(px1-px0)>(py1-py0)?(px1-px0):(py1-py0);
                if (span < 1e-3f) span = 1e-3f;
                float scy = bh*0.9f/span, scx = scy/asp;   /* uniform on screen */
                float ccx=(px0+px1)*0.5f, cyw=(py0+py1)*0.5f;
                float mmx0 = bx0+bw*0.5f, mmy0 = by0+bh*0.5f;
                /* dark panel */
                float PM[16]={bw,0,0,0, 0,bh,0,0, 0,0,1,0, bx0,by0,0,1};
                ug2_copy(rp.p->uMVP, PM, 16); ug2_vec3(rp.p->uColor, 0.04f, 0.05f, 0.08f); render_draw_gpumesh(&quad);
                g_dbg.drawn++;
                /* draw a centred dot of half-size hs at world (wx,wy) */
                #define MMDOT(wx,wy,hs,r,g,b) do{ \
                    float mmx=mmx0+((wx)-ccx)*scx, mmy=mmy0+((wy)-cyw)*scy; \
                    float M[16]={(hs)*2/asp,0,0,0, 0,(hs)*2,0,0, 0,0,1,0, mmx-(hs)/asp,mmy-(hs),0,1}; \
                    ug2_copy(rp.p->uMVP, M, 16); ug2_vec3(rp.p->uColor, r, g, b); render_draw_gpumesh(&quad); \
                    g_dbg.drawn++; }while(0)
                for (int i=0;i<aipath.n;i++) MMDOT(aipath.xy[i*2],aipath.xy[i*2+1], 0.004f, 0.4f,0.4f,0.46f);
                for (int k=0;k<draw_nai;k++)if(lap_knockout_actor_present(&knockout,k,ai_race,nai,traffic_routes))
                    MMDOT(ais[k].pos[0],ais[k].pos[1], 0.010f,
                           ais[k].col[0],ais[k].col[1],ais[k].col[2]);
                MMDOT(carpos[0],carpos[1], 0.013f, 0.95f,0.15f,0.15f);
                #undef MMDOT
            }
        }

        /* race banners: 3-2-1 countdown, then a finish banner + place pips */
        rhi_cmd_bind_pipeline(ovp->screen);   /* screen space, no depth test */
        rp.p->uUnlit = 1.0f; rp.p->uUseTex = 0.0f;
#ifdef DEBUG_UI
        /* the retro pixel-font menu overlay is off by default under the debug
           build (session info lives in the ImGui panel instead, see below) —
           re-enable it live with the panel's "show 3D menu HUD" checkbox.
           Plain (non-debug) builds always draw it: it is their ONLY UI. */
        int draw_menu_hud = g_devui && !g_dbg.hud_hide_menu;
#else
        int draw_menu_hud = g_devui;
#endif
        if (hud_active || frame_policy.hud_blocked) draw_menu_hud=0;
        if (race_state == 3 && draw_menu_hud) {
            /* car selector (Left/Right): a tight row of pips, chosen lit white */
            float cw = 0.02f, cx0 = -((ncars-1)*cw)/2.0f;
            for (int i = 0; i < ncars; i++) {
                int s = (i == selcar);
                float M[16]={0.014f,0,0,0, 0,s?0.05f:0.028f,0,0, 0,0,1,0, cx0+i*cw,0.44f,0,1};
                ug2_copy(rp.p->uMVP, M, 16);
                if (s) ug2_vec3(rp.p->uColor, 0.95f, 0.95f, 0.98f);
                else   ug2_vec3(rp.p->uColor, 0.30f, 0.32f, 0.38f);
                render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            /* track selector (Up/Down): one blue pip per STREAM*.BUN found */
            float tx0 = -((ntrack-1)*0.05f)/2.0f;
            for (int i = 0; i < ntrack; i++) {
                int s = (i == seltrack);
                float M[16]={0.035f,0,0,0, 0,s?0.05f:0.03f,0,0, 0,0,1,0, tx0+i*0.05f,0.36f,0,1};
                ug2_copy(rp.p->uMVP, M, 16);
                if (s) ug2_vec3(rp.p->uColor, 0.3f, 0.7f, 1.0f);
                else   ug2_vec3(rp.p->uColor, 0.25f, 0.3f, 0.4f);
                render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            /* circuit selector ([ / ]): one yellow pip per circuit, chosen lit + tall */
            float x0 = -((ncirc-1)*0.05f)/2.0f;
            for (int i = 0; i < ncirc; i++) {
                int s = (i == selcirc);
                float h = s?0.05f:0.03f, y = 0.29f - (s?0.01f:0);
                float M[16]={0.035f,0,0,0, 0,h,0,0, 0,0,1,0, x0+i*0.05f,y,0,1};
                ug2_copy(rp.p->uMVP, M, 16);
                if (s) ug2_vec3(rp.p->uColor, 0.95f, 0.8f, 0.2f);
                else   ug2_vec3(rp.p->uColor, 0.3f, 0.3f, 0.35f);
                render_draw_gpumesh(&quad);
                g_dbg.drawn++;
            }
            /* labels: car name (big, white) above its pips; track name below */
            ug2_vec3(rp.p->uColor, 0.95f, 0.95f, 0.98f);
            draw_text(&quad, &rp, carname, -text_width(carname,0.017f)/2, 0.56f, 0.017f, 0.026f);
            ug2_vec3(rp.p->uColor, 0.45f, 0.7f, 1.0f);
            draw_text(&quad, &rp, trackname, -text_width(trackname,0.012f)/2, 0.23f, 0.012f, 0.02f);
            /* "press ENTER" prompt: a gently pulsing green bar */
            float pulse = 0.55f + 0.45f*sinf(menuspin*6.0f);
            float M[16]={0.5f,0,0,0, 0,0.06f,0,0, 0,0,1,0, -0.25f,-0.25f,0,1};
            ug2_copy(rp.p->uMVP, M, 16);
            ug2_vec3(rp.p->uColor, 0.15f*pulse, 0.85f*pulse, 0.3f*pulse);
            render_draw_gpumesh(&quad);
            g_dbg.drawn++;
        } else if (draw_menu_hud && race_state == 0) {  /* 3-2-1 / GO, big and centred */
            char b[4]; snprintf(b,sizeof b,"%d", 3 - racetimer/60);
            ug2_vec3(rp.p->uColor, 0.95f, 0.25f, 0.15f);
            draw_text(&quad, &rp, b, -text_width(b,0.026f)/2, 0.35f, 0.026f, 0.038f);
        } else if(draw_menu_hud && ai_race && race_state==1 && racetimer<24) {
            ug2_vec3(rp.p->uColor, 0.2f, 0.95f, 0.3f);
            draw_text(&quad,&rp,"GO",-text_width("GO",0.026f)/2,0.35f,0.026f,0.038f);
        } else if (draw_menu_hud && race_state == 2) {  /* finished: FINISH + place */
            ug2_vec3(rp.p->uColor, 0.95f, 0.8f, 0.2f);
            draw_text(&quad, &rp, "FINISH", -text_width("FINISH",0.07f)/2, 0.36f, 0.07f, 0.10f);
            char b[64];
            host_result_caption(b,sizeof b,world.city.race.failed,finish_place,nai+1);
            ug2_vec3(rp.p->uColor, 1, 1, 1);
            draw_text(&quad, &rp, b, -text_width(b,0.05f)/2, 0.14f, 0.05f, 0.075f);
            if (career_pay > 0) {
                snprintf(b, sizeof b, "PRIZE %d", career_pay);   /* the 3x5 font has no $ or + */
                ug2_vec3(rp.p->uColor, 0.3f, 0.95f, 0.4f);
                draw_text(&quad, &rp, b, -text_width(b,0.035f)/2, 0.0f, 0.035f, 0.052f);
            }
        }
        if (career_pay > 0 && race_state == 2 && !draw_menu_hud && !pr_is_open(postrace)) {   /* the HUD has no prize line */
            char b[32]; snprintf(b, sizeof b, "PRIZE %d", career_pay);
            ug2_vec3(rp.p->uColor, 0.3f, 0.95f, 0.4f);
            draw_text(&quad, &rp, b, -text_width(b,0.03f)/2, 0.30f, 0.03f, 0.045f);
        }

        g_dbg.nav = world.city.nav; g_dbg.nnav = world.city.nnav;
        g_dbg.navedge = world.city.navedge; g_dbg.nnavedge = world.city.nnavedge;
        g_dbg.navcomp = world.city.navcomp; g_dbg.ndist = world.city.ndist;
        for (int i = 0; i < world.city.ndist && i < 8; i++) {
            snprintf(g_dbg.dist_tok[i], 4, "%s", world.city.dist[i].tok);
            snprintf(g_dbg.dist_name[i], 24, "%s", world_district_name(world.city.dist[i].tok));
        }
        /* Race & Track Manager: mirror the catalog, apply panel mode switches */
        g_dbg.ev = world.city.ev;  g_dbg.ev_count  = world.city.nev;
        g_dbg.bar = world.city.bar; g_dbg.bar_count = world.city.nbar;
        g_dbg.mode = world.city.mode; g_dbg.active_ev = world.city.active_ev;
        g_dbg.masked_links = world.city.nmasked;
        g_dbg.navopen = world.city.mode == MODE_RACE_EVENT ? world.city.navopen : NULL;
        g_dbg.race = &world.city.race;
        if (g_dbg.mode_request) {
            g_dbg.mode_request = 0;g_dbg.race_ai_choice=-1;
            world_race_stop(&world);
            world_set_mode(&world, g_dbg.want_mode, g_dbg.want_event);
            if(g_dbg.want_mode==MODE_FREEROAM){
                ai_race=0;race_prepare_pending=0;race_state=1;racetimer=0;
                memcpy(ais,ai_templates,sizeof ai_templates);
                if(ncirc)load_roaming_circuit(dataroot,circlist[selcirc],
                    &scene,&aipath,ais,carpos,&start_idx);
                nai=ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
            } else {
                ai_race=0;nai=0;race_prepare_pending=0;race_state=1;racetimer=0;
            }
            gps_guide_cancel(gps_guide, &g_dbg);             /* the old route may cross a new barrier */
        }
        if (g_dbg.race_start_request) {
            g_dbg.race_start_request = 0;
            if (world.city.active_ev >= 0 && world_race_start(&world,troot,
                world.city.active_ev,g_dbg.race_maxlaps_want)>0) {
                race_place_on_grid(&world,&scene,carpos,&heading);
                race_prepare_pending=1;ai_race=1;nai=0;
                race_state=0;racetimer=0;speed=vel[0]=vel[1]=0;g_ride_ready=0;
                stage1_drive_reset(&g_stage1,vel,heading);
            }
        }
        if (g_dbg.race_stop_request) {
            g_dbg.race_stop_request=0;world_race_stop(&world);
            world_set_mode(&world,MODE_FREEROAM,-1);
            ai_race=0;race_prepare_pending=0;race_state=1;racetimer=0;
            memcpy(ais,ai_templates,sizeof ai_templates);
            if(ncirc)load_roaming_circuit(dataroot,circlist[selcirc],
                &scene,&aipath,ais,carpos,&start_idx);
            nai=ai_traffic_spawn(&roam_roads,&traffic_world,ais,traffic_routes,carpos,heading);
        }
        gps_guide_tick(gps_guide, &world, &g_dbg, carpos,
                       speed*PHYS_TICKRATE, frame_scale/PHYS_TICKRATE);
        for (int i = 0; i < 4; i++) g_dbg.navbb[i] = world.city.navbb[i];
        /* live district tracking: log every boundary crossing */
        {   static int lastzone = -2;
            int zi = world_district_at(&world, carpos[0], carpos[1], 150.0f);
            static char zbuf[24];
            if (zi >= 0 && zi < world.city.ndist) snprintf(zbuf, sizeof zbuf, "%s", world.city.dist[zi].tok);
            else snprintf(zbuf, sizeof zbuf, "-");
            const char *zn = zbuf;
            if (zi != lastzone) {
                if (lastzone != -2)
                    printf("Transition: %s -> %s   at (%.0f, %.0f)\n",
                           (lastzone >= 0 && lastzone < world.city.ndist) ? world.city.dist[lastzone].tok : "-", zn,
                           carpos[0], carpos[1]);
                lastzone = zi;
            }
            snprintf(g_dbg.zone_name, sizeof g_dbg.zone_name, "%s", zn);
            g_dbg.zone_count = world.city.ndist;
        }

        GpsHudContext gps_hud = {&gps_marker, &gps_marker_tried, dataroot, MVP, passmode==0};
        hud_frame.prepare = gps_hud_frame_prepare; hud_frame.prepare_user = &gps_hud;
        if (hud && hud_dest_set) {      /* one-shot, same request a click makes */
            hud_dest_set = 0;
            g_dbg.gps_want_x = hud_dest[0]; g_dbg.gps_want_y = hud_dest[1];
            g_dbg.gps_request = 1;
        }
        /* ---- stage 8: sample the player HUD's state and draw it ----
           Every field is taken from a system that exists; the availability
           flags below are how the HUD is told which readouts have no live
           source, so it can draw an empty slot instead of a plausible lie. */
        if (hud_active) {
            HudState hs; memset(&hs, 0, sizeof hs);
            LocalHudContext local_hud = {&world.city.race, &render_player, render_ais, race_drivers, nai, racetimer};
            hud_frame.draw = lp_hud_frame_draw; hud_frame.draw_user = &local_hud;
            hs.speed_kmh = PHYS_KMH(speed);
            hs.imperial_units = hud_imperial || (g_cx.profile && !g_cx.profile->gameplay.speedo_units);
            hs.skin_index = hud_skin;
            /* Translate +X/CCW host heading to the provisional north/clockwise HUD boundary. */
            hs.map_heading_explicit = 1;
            hs.map_heading_clockwise = M_PI * .5 - render_player.head;
            if (g_cx.profile) {   /* the Gameplay and Player options */
                const StGameplay *gp = &g_cx.profile->gameplay; const StPlayer *pl = &g_cx.profile->player[0];
                int map = world.city.race.active || ai_race ? gp->race_map_mode : gp->explore_map_mode;
                hs.hide_map = map == 0; hs.map_static = map == 1;
                hs.hide_gauge = !pl->gauges; hs.hide_position = !pl->race_position; hs.hide_laps = !pl->lap_info; hs.hide_score = !pl->score;
            }
            hs.car_x = render_player.pos[0]; hs.car_y = render_player.pos[1];
            hs.car_heading = render_player.head;

            /* PROVISIONAL: the virtual gearbox exists to drive engine AUDIO.
               It is a real, deterministic source, just not a drivetrain. */
            hs.have_rpm = 1;
            hs.rpm = g_engine.target_rpm;
            hs.rpm_redline = ENG_REDLINE_RPM;   /* the gearbox's own limit */
            hs.rpm_maximum = ENG_REDLINE_RPM;   /* provisional audio bound */
            hs.have_redline_rpm = 1;
            /* host shift RPM: a lead below the automatic upshift point, which the
               gearbox acts on before the HUD could ever see it; transmission
               mode for H4 (hud_host.h) */
            int drag_hud=world.city.race.active && world.city.race.kind==N2_RACE_DRAG && g_vehicle_source_valid;
            hud_host_shift(&hs,drag_hud?g_vehicle_source.redline_rpm:ENG_UPSHIFT_RPM,drag_hud);
            hs.gear = gear;
            hs.gear_change_in_progress = (unsigned char)gear_changing;
            if(stage1_active || g_stage1.start_hold) {
                hs.rpm_redline=g_stage1.drivetrain.car.shift_rpm;
                hs.rpm_maximum=g_stage1.drivetrain.car.max_rpm;
                hud_host_shift(&hs,g_stage1.drivetrain.car.shift_rpm,g_stage1.transmission_manual);
            }

            hs.nitro_active = nitro_active;
            /* E3 host policy (the retail trigger is unknown): send the glow
               event when nitrous use begins. The HUD ignores it unless the
               opt-in setting is on, and while a sequence is running. */
            hs.clock_ms = (double)SDL_GetTicks();
            if (nitro_active && !hud_prev_nitro) hud_nos_glow_event(hud, hs.clock_ms);
            hud_prev_nitro = nitro_active;
            /* FITTED-PART state. The performance shop models four power curves
               and four transmissions from GLOBALB and nothing else -- its own
               UI says turbo mapping and nitrous "remain pending". So:
                 - nitrous IS fitted, because the engine grants every car a
                   working boost on N (it really raises top speed); it is just
                   not a purchasable part yet, and has no tank model.
                 - a turbo is NOT fitted, because no boost system exists at
                   all. The dial is removed, not greyed out. */
            hs.have_nos = !stage1_active && race_nos_allowed;
            hs.have_turbo = 0;
            if (hud_fitted_set) {     /* developer override, display only */
                hs.have_nos = (unsigned char)(hud_fitted_nos && race_nos_allowed);
                hs.have_turbo = (unsigned char)hud_fitted_turbo;
            }
            hs.have_nitro_tank = 0;   /* no capacity/depletion system exists */
            hs.have_boost = 0;        /* no turbo pressure anywhere in src/ */
            hs.have_money = (unsigned char)career_on;   /* career.h bank balance */
            hs.money = (long)(career.money > LONG_MAX ? LONG_MAX : career.money);

            /* Two independent things can mean "in a race": the authored event
               tracker (gates + laps, which needs no AI opponents at all) and
               the legacy circuit-AI mode. Reading only ai_race leaves the HUD
               in free-roam dress during a perfectly real armed event. */
            const WRace *wr = &world.city.race;
            int event_race = wr->active;
            int outrun=-1;
            if(!event_race && !ai_race && outrun_slot>=0 && outrun_slot<nai &&
               traffic_routes[outrun_slot].racer) { /* a fallen rival is no longer present */
                int e=traffic_routes[outrun_slot].encounter;
                if(e==AI_ENCOUNTER_RACING || (e>AI_ENCOUNTER_RACING && SDL_GetTicks()<outrun_until))outrun=e;
            }
            int timed = g_run >= 0 && !event_race && !ai_race && outrun < 0;
            hs.racing = (event_race || (ai_race && race_state != 3) || outrun>=0 || timed) ? 1 : 0;
            if (timed) {   /* a drive against the clock (CAR-08): the sprint HUD with the time left and how much of the way is behind */
                hs.circuit = 0; hs.race_kind = N2_RACE_SPRINT; hs.race_phase = HUD_RACE_RUNNING; hs.route_next = -1;
                hs.have_race_time = 1; hs.elapsed_seconds = fmaxf(.5f, g_run_left);
                hs.sprint_progress = g_run_far > 1 ? fmaxf(0, fminf(1, 1 - hypotf(g_run_goal[0]-carpos[0], g_run_goal[1]-carpos[1]) / g_run_far)) : 0;
            } else if (outrun>=0) {
                /* An outrun reuses the sprint HUD: progress is the player's lead. */
                const AiTraffic *r=&traffic_routes[outrun_slot];
                static float rival_xy[2];
                rival_xy[0]=render_ais[outrun_slot].pos[0];rival_xy[1]=render_ais[outrun_slot].pos[1];
                hs.circuit=0;hs.race_kind=N2_RACE_SPRINT;
                hs.sprint_progress=fmaxf(0,fminf(1,r->outrun_lead/AI_OUTRUN_LEAD_M));
                hs.position=r->outrun_lead>0?1:2;hs.cars=2;
                hs.race_phase=outrun==AI_ENCOUNTER_RACING?HUD_RACE_RUNNING:
                    outrun==AI_ENCOUNTER_WON?HUD_RACE_FINISHED:HUD_RACE_FAILED;
                hs.have_race_time=1;hs.elapsed_seconds=r->outrun_ticks/PHYS_TICKRATE;
                hs.opponent_xy=rival_xy;hs.opponent_n=1;hs.route_next=-1;
                hs.route_xy=NULL;hs.route_n=0;
            } else if (hs.racing) {
                int ev = world.city.active_ev;
                hs.circuit = (ev >= 0 && ev < world.city.nev)
                           ? world.city.ev[ev].circuit : 1;
                if(event_race) {
                    if (ev >= 0 && ev < world.city.nev) hs.race_event_id = world.city.ev[ev].id;
                    hs.race_kind=wr->kind;hs.drift_score=wr->drift.bank;hs.drift_chain=wr->drift.chain;
                    hs.drift_angle=wr->drift.angle;
                    if(wr->kind==N2_RACE_DRAG && g_vehicle_source_valid && !g_stage1.start_hold) {
                        hs.rpm=drag_gear.rpm;hs.rpm_redline=g_vehicle_source.redline_rpm;hs.gear=drag_gear.gear;
                        hs.rpm_maximum=g_vehicle_source.limiter_rpm;
                        hs.engine_heat=drag_gear.heat;hs.engine_failed=wr->failed==1;
                        hs.shift_ready=drag_gear.rpm>=g_vehicle_source.redline_rpm;
                    }
                }
                if (event_race) {
                    /* laps and gates come from the authored event */
                    hs.lap  = wr->lap < 1 ? 1 : wr->lap;
                    hs.laps = wr->maxlaps > 0 ? wr->maxlaps : 1;
                    hs.sprint_progress=wr->finished?1:(wr->ngate>1
                        ?fminf(1,world_race_progress_value(wr,carpos[0],carpos[1])/(wr->ngate-1)):0);
                } else {
                    hs.lap = p_lap < LAP_TARGET ? p_lap + 1 : LAP_TARGET;
                    hs.laps = LAP_TARGET;
                    hs.sprint_progress = aipath.n > 1
                        ? (float)p_prev / (float)(aipath.n - 1) : 0.0f;
                }
                hs.position = g_dbg.race_cars>0?g_dbg.race_pos:1;
                hs.cars = g_dbg.race_cars>0?g_dbg.race_cars:1;
                hs.race_phase=race_state==0?HUD_RACE_COUNTDOWN:race_state==1?HUD_RACE_RUNNING:
                    wr->failed?HUD_RACE_FAILED:HUD_RACE_FINISHED;
                hs.have_race_time=1;hs.elapsed_seconds=hud_race_clock.elapsed;
                hs.countdown_seconds=race_prepare_pending?3:fmax(0,(COUNTDOWN-racetimer)/PHYS_TICKRATE);
                static float opponent_xy[N_RACE_AI*2];
                int opponents=ai_race?nai:0;if(opponents>N_RACE_AI)opponents=N_RACE_AI;
                int shown_opponents=0;
                for(int i=0;i<opponents;i++)if(lap_knockout_actor_present(&knockout,i,ai_race,nai,traffic_routes)) {
                    opponent_xy[shown_opponents*2]=render_ais[i].pos[0];
                    opponent_xy[shown_opponents*2+1]=render_ais[i].pos[1];shown_opponents++;
                }
                hs.opponent_xy=opponent_xy;hs.opponent_n=shown_opponents;
                hs.lap_knockout=event_race && knockout.count;
                hs.knocked_out=hs.lap_knockout && !knockout.alive[0];
                hs.route_next = -1;
                if (event_race && wr->ngate > 1) {
                    /* Use the validated event course; gates remain the fallback
                       for events whose branch topology is not decoded. */
                    static float gatexy[WORLD_MAXGATE * 2];
                    int ng = wr->ngate < WORLD_MAXGATE ? wr->ngate : WORLD_MAXGATE;
                    for (int gi = 0; gi < ng; gi++) {
                        gatexy[gi*2]   = wr->gate[gi].x;
                        gatexy[gi*2+1] = wr->gate[gi].y;
                    }
                    hs.route_xy = aipath.n>1 && nai>0?aipath.xy:gatexy;
                    hs.route_n = aipath.n>1 && nai>0?aipath.n:ng;
                    hs.route_loop = hs.circuit;
                    if (wr->next >= 0 && wr->next < ng) hs.route_next=hs.route_xy==gatexy?wr->next
                        :n2_nearest_wp(&aipath,wr->gate[wr->next].x,wr->gate[wr->next].y);

                } else {
                    hs.route_xy = aipath.n > 1 ? aipath.xy : NULL;
                    hs.route_n  = aipath.n > 1 ? aipath.n : 0;
                }
            } else {
                hs.nav_xy = world.city.nav; hs.nav_n = world.city.nnav;
                /* Roaming rivals on the free-roam map, as the original marks them. */
                static float rival_xy[2*N_OPENWORLD_AI];int rivals=0;
                for(int k=0;!ai_race && k<nai && k<draw_nai;k++)if(traffic_routes[k].present && traffic_routes[k].racer) {
                    rival_xy[2*rivals]=render_ais[k].pos[0];rival_xy[2*rivals+1]=render_ais[k].pos[1];rivals++;
                }
                hs.opponent_xy=rival_xy;hs.opponent_n=rivals;
            }
            hs.notice=SDL_GetTicks()<outrun_notice_until?outrun_notice:
                      !hs.racing && outrun_offer>=0?"Enter Race key: Outrun":
                      hs.racing && race_state==2 && g_tour.races && g_tour_notice[0]?g_tour_notice:shop_notice;
            hs.message_waiting = career_on && g_roam_mail && g_unread > 0;
            if(event_race && hs.race_kind==N2_RACE_DRAG && race_state==1 && drag_gear.feedback_seconds>0)
                hs.notice=rr_drag_grade_text(drag_gear.shift_quality);
            static HudMapIcon shop_icons[SHOP_MAX_SITES + CAREER_OFFERS + CHALLENGES + 1];
            int shop_icon_n = 0;
            for (int i = 0; i < shop_nsites; i++) {
                HudMapIcon *ic = &shop_icons[shop_icon_n++];
                ic->xy[0] = shop_sites[i].pos[0]; ic->xy[1] = shop_sites[i].pos[1];
                ic->texture = shop_icon_tex[shop_sites[i].kind];
                memcpy(ic->rgb, shop_kinds[shop_sites[i].kind].rgb, sizeof ic->rgb);
            }
            for (int i = 0; career_on && i < g_offer_n && shop_icon_n < SHOP_MAX_SITES + CAREER_OFFERS; i++) {   /* career races not hidden (SHOP-11) */
                const ShopCareerEvent *x = &g_career_data.ev[g_offer_ev[i]];
                const char *nm = career_mode_icon(x);
                if (x->hidden || !nm) continue;
                int k = 0; while (k < 7 && strcmp(nm, race_icon_name[k])) k++;
                if (k == 7 || !race_icon_tex[k].id) continue;
                HudMapIcon *ic = &shop_icons[shop_icon_n++];
                ic->xy[0] = g_offer_pos[i][0]; ic->xy[1] = g_offer_pos[i][1];
                ic->texture = race_icon_tex[k]; ic->rgb[0] = 1; ic->rgb[1] = .8f; ic->rgb[2] = .25f;
                if (x->kind == SHOP_RACE_SPONSOR && star_icon_tex[3].id) ic->texture = star_icon_tex[3];   /* "See the X icons" */
            }
            for (int i = 0; career_on && g_run < 0 && i < g_star_n; i++) {   /* the flashing star of a drive on offer (CAR-08) */
                HudMapIcon *ic = &shop_icons[shop_icon_n++]; float blink = .65f + .35f * sinf(weather_time * 6.0f);
                ic->xy[0] = g_star_pos[i][0]; ic->xy[1] = g_star_pos[i][1]; ic->texture = star_icon_tex[2];
                ic->rgb[0] = blink; ic->rgb[1] = .85f * blink; ic->rgb[2] = .1f;
            }
            if (career_on && g_run >= 0) {   /* and where it goes */
                HudMapIcon *ic = &shop_icons[shop_icon_n++];
                ic->xy[0] = g_run_goal[0]; ic->xy[1] = g_run_goal[1]; ic->texture = star_icon_tex[2]; ic->rgb[0] = 1; ic->rgb[1] = .85f; ic->rgb[2] = .1f;
            }
            hs.map_icons = hs.racing && !timed ? NULL : shop_icons; hs.map_icon_n = hs.racing && !timed ? 0 : shop_icon_n;

            gps_guide_hud(gps_guide, &hs);
            /* Context and sample inputs (hud_host.h). Free roam supplies the
               career/free-roam context and the career.h balance; messages and the
               tank stay absent unless --hud-preview supplies labelled samples. */
            hud_host_context(&hs);
            if (hud_preview_opt && !hs.racing) {
                double now = hs.clock_ms;
                float dt = hud_preview_clock_ms > 0.0 ? (float)((now - hud_preview_clock_ms) * 0.001) : 0.0f;
                hud_preview_clock_ms = now;
                hud_preview_tank = hud_host_preview_tank_step(hud_preview_tank,
                    race_nos_allowed && cx_action_down(&g_cx, ks, CB_ACT_NITROUS), dt);
                hud_host_preview_apply(&hs, hud_preview_tank);
            }
            hud_last_state = hs;
            if (!frame_policy.hud_blocked && !shop_ui_is_open(shop_ui) && !main_menu_is_open(main_menu)) host_hud_draw(&hud_frame, hud, &rp, &quad, &hs, W, H);   /* the shop screens replace the HUD */
        }
        g_dbg.drawn += rear_mirror_draw(&rear_mirror, W, H);
        if (shop_ui_is_open(shop_ui)) shop_ui_draw(shop_ui, W, H);   /* the authored shop screens, over the HUD */
        if (main_menu_is_open(main_menu)) {   /* the front end; its option screens under the bar and the quit question */
            if (pause_menu_is_open(pause_menu)) pause_menu_draw(pause_menu, W, H);
            main_menu_draw(main_menu, W, H);
        }
        { int tw, th; SDL_GetWindowSize(win, &tw, &th);
          tc_set_window_size(&touch, tw, th);
          tc_set_frame(&touch, pause_frame || main_menu_is_open(main_menu) || shop_ui_is_open(shop_ui), touch.ctx, th > 0 ? (float)tw / th : 1.0f);
          if (touch_draw) tc_draw(&touch, touch_draw, W, H); }
        /* State the in-game shops read, in every build (the developer block below
           republishes it with the rest of its readouts). */
        g_dbg.kmh=PHYS_KMH(speed);
        snprintf(g_dbg.car_name, sizeof g_dbg.car_name, "%s", carname);
        g_dbg.sel_car=selcar; g_dbg.n_cars=ncars;
        g_dbg.wheel_brands = wheel_brands;
        g_dbg.wheel_brand_n = n_wheel_brands;
        if (g_dbg.wheel_style < 1) g_dbg.wheel_style = wheel_style;
        pr_update(postrace, (float)frame_seconds); pr_draw(postrace, W, H);
        g_dbg.car_list = (const char (*)[64])carlist;
#ifdef DEBUG_UI     /* debug readouts + ImGui overlay, drawn on top of everything */
        g_dbg.cam[0]=cam[0]; g_dbg.cam[1]=cam[1]; g_dbg.cam[2]=cam[2];
        g_dbg.car[0]=carpos[0]; g_dbg.car[1]=carpos[1]; g_dbg.car[2]=carpos[2];
        g_dbg.heading=heading; g_dbg.kmh=PHYS_KMH(speed);
        g_dbg.car_meshes=ncar; g_dbg.track_meshes=nm;
        snprintf(g_dbg.car_name, sizeof g_dbg.car_name, "%s", carname);
        snprintf(g_dbg.track_name, sizeof g_dbg.track_name, "%s", trackname);
        g_dbg.sel_car=selcar; g_dbg.n_cars=ncars;
        g_dbg.sel_track=seltrack; g_dbg.n_tracks=ntrack;
        g_dbg.sel_circuit=selcirc; g_dbg.n_circuits=ncirc;
        {   static int icat[512], ivts[512];
            int ni = ncar < 512 ? ncar : 512;
            for (int i = 0; i < ni; i++) { icat[i]=cgm[i].cat; ivts[i]=car.meshes[i].nverts; }
            g_dbg.insp_count = ni; g_dbg.insp_cat = icat; g_dbg.insp_verts = ivts;
        }
        g_dbg.scripted = sdefs; g_dbg.scripted_count = nsd;
        /* scenery semantics: class census + the named chunks nearest the car */
        {   for (int i = 0; i < 8; i++) g_dbg.scen_count[i] = 0;
            for (int i = 0; i < nm; i++) {
                int sc = scene.meshes[i].scen; if (sc < 8) g_dbg.scen_count[sc]++; }
            int nn = 0;
            for (int i = 0; i < nm && nn < 12; i++) {
                if (!scene.meshes[i].scen || !scene.meshes[i].sname[0]) continue;
                float *bb = world.neighborhood.mbb[i];
                float dx = carpos[0]<bb[0]?bb[0]-carpos[0]:(carpos[0]>bb[2]?carpos[0]-bb[2]:0);
                float dy = carpos[1]<bb[1]?bb[1]-carpos[1]:(carpos[1]>bb[3]?carpos[1]-bb[3]:0);
                float dd = sqrtf(dx*dx+dy*dy);
                if (dd > 60.0f) continue;
                snprintf(g_dbg.scen_near[nn], sizeof g_dbg.scen_near[0], "%-24s %-8s %4.0fm",
                         scene.meshes[i].sname, n2_scen_name(scene.meshes[i].scen), dd);
                nn++;
            }
            g_dbg.scen_near_n = nn;
        }
        /* placement probe: the point the Placement Marks tab would capture,
           plus whatever the production ground selector reports under it. */
        {   const float *pp = g_dbg.car; /* placement marks stay on the driven car */
            WGroundHit ghit;
            g_dbg.probe[0]=pp[0]; g_dbg.probe[1]=pp[1]; g_dbg.probe[2]=pp[2];
            g_dbg.probe_ground_cat = world_ground_hit(&scene, pp[0], pp[1],
                                                      pp[2], &ghit);
            g_dbg.probe_ground_z = g_dbg.probe_ground_cat ? ghit.z : pp[2];
            snprintf(g_dbg.probe_asset, sizeof g_dbg.probe_asset, "%s",
                     g_dbg.probe_ground_cat && ghit.mesh >= 0 && ghit.mesh < nm
                     ? scene.meshes[ghit.mesh].sname : "");
        }
        g_dbg.wheel_brands = wheel_brands;
        g_dbg.wheel_brand_n = n_wheel_brands;
        if (g_dbg.wheel_style < 1) g_dbg.wheel_style = wheel_style;
        g_dbg.car_list = (const char (*)[64])carlist;
        g_dbg.track_list = (const char (*)[64])tracklist;
        if (g_devui) { dbgui_frame(); dbgui_render(); }
        else { g_dbg.want_car = -1; g_dbg.want_track = -1;
               g_dbg.mode_request = 0; g_dbg.race_start_request = 0;
               g_dbg.race_stop_request = 0; }
        /* Session combo requests are consumed on the frame thread so the
           running SDL window/context remains valid during the transition. */
        if (g_dbg.insp_dump) {
            g_dbg.insp_dump = 0;
            int i = g_dbg.insp_sel;
            if (i >= 0 && i < ncar) {
                float bb[6]; n2_mesh_bbox(&car.meshes[i], bb);
                printf("\n[inspector] car mesh %d  cat=%d  verts=%d  tris=%d\n",
                       i, cgm[i].cat, car.meshes[i].nverts, car.meshes[i].nidx/3);
                printf("  local bbox  x[%.4f,%.4f] y[%.4f,%.4f] z[%.4f,%.4f]\n",
                       bb[0],bb[1],bb[2],bb[3],bb[4],bb[5]);
                printf("  car world pos (%.2f,%.2f,%.2f) heading %.3f rad  %.1f km/h\n",
                       carpos[0],carpos[1],carpos[2], heading, PHYS_KMH(speed));
                printf("  wheel scale %.3f  stance: axle F%+.3f R%+.3f  track F%.3f R%.3f  ride %+.3f\n",
                       g_dbg.wheel_scale, g_dbg.wheel.front_axle, g_dbg.wheel.rear_axle,
                       g_dbg.wheel.front_track, g_dbg.wheel.rear_track, g_dbg.wheel.ride_y);
                for (int w = 0; w < 4; w++) {
                    printf("  wheelT[%d] (column-major):\n", w);
                    for (int r = 0; r < 4; r++)
                        printf("    % .4f % .4f % .4f % .4f\n",
                               wheelT[w][r*4+0], wheelT[w][r*4+1],
                               wheelT[w][r*4+2], wheelT[w][r*4+3]);
                }
                if (nwheelgm > 0) {
                    float rb[6]; n2_mesh_bbox(&wheellib.meshes[0], rb);
                    printf("  active rim: %d meshes, mesh0 %d verts, bbox x[%.3f,%.3f] y[%.3f,%.3f] z[%.3f,%.3f]\n",
                           nwheelgm, wheellib.meshes[0].nverts, rb[0],rb[1],rb[2],rb[3],rb[4],rb[5]);
                }
            } else printf("[inspector] no mesh selected\n");
        }
#endif
        if (g_dbg.wheel_reload) {          /* panel or shop picked a brand/style */
            g_dbg.wheel_reload = 0;
            int brand = g_dbg.wheel_brand, style = g_dbg.wheel_style;
            long candidate_len = wllen;
            unsigned char *candidate_data = wldata;
            if (brand < 0 || brand >= n_wheel_brands) candidate_data = NULL;
            else if (brand != wheel_brand) {
                char wlp[1024];
                snprintf(wlp, sizeof wlp, "%s/CARS/WHEELS/GEOMETRY_%s.BIN",
                         dataroot, wheel_brands[brand]);
                candidate_data = n2_read_file(wlp, &candidate_len);
            }
            g_dbg.wheel_load_failed = !load_rim_style(candidate_data, candidate_len,
                               wkeys, nwkeys, style,
                               &wheellib, &wheelgm, &nwheelgm,
                               wtdata, wtlen, &rimtex, &rimmode, carWheelR);
            if (!g_dbg.wheel_load_failed) {
                if (candidate_data != wldata) free(wldata);
                wldata = candidate_data; wllen = candidate_len;
                wheel_brand = brand; wheel_style = style;
                printf("rims -> %s style %d (%d mesh(es))\n",
                       wheel_brands[wheel_brand], wheel_style, nwheelgm);
            } else if (candidate_data != wldata) free(candidate_data);
            g_dbg.wheel_brand = wheel_brand;
            g_dbg.wheel_style = wheel_style;
        }
        if (g_dbg.want_car >= 0 && g_dbg.want_car < ncars)
            pending_car = g_dbg.want_car;
        if (g_dbg.want_track >= 0 && g_dbg.want_track < ntrack)
            pending_track = g_dbg.want_track;
        if (g_shop_want_car >= 0 && g_shop_want_car < ncars) pending_car = g_shop_want_car;
        g_shop_want_car = -1;
        if (smaudit) {
            /* Four sampler variants on the TARGET TEXTURE ONLY, all captured
               during the countdown while the car is motionless, so the camera
               pose is byte-identical across variants. Sampler state is restored
               to variant 0 before the run ends; nothing else is touched. */
            static const char *vn[4] = { "0_genmips_trilinear", "1_base_linear",
                                         "2_genmips_aniso", "3_tpk_chain" };
            static int done_v = 0;
            long f = ra_f - 1;
            int v = (f == 100) ? 0 : (f == 110) ? 1 : (f == 120) ? 2 : (f == 130) ? 3 : -1;
            if (v >= 0 && v < 4 && !(done_v & (1 << v))) {
                done_v |= 1 << v;
                RhiTexture tid = {0};
                for (int j = 0; j < ntmap; j++) if (tmapkey[j] == smkey) tid = tmaptex[j];
                const RhiSamplerDesc *cur = rhi_sampler_desc(rhi_texture_sampler(tid));
                if (cur) {
                    float amax = caps->max_anisotropy;
                    RhiSamplerDesc d = *cur;   /* variant 0/3: trilinear, no anisotropy */
                    d.mip_filter = RHI_MIP_LINEAR; d.max_anisotropy = 1.0f;
                    if (v == 1) d.mip_filter = RHI_MIP_NONE;
                    else if (v == 2) { d.max_anisotropy = amax > 1.0f ? amax : 1.0f;
                                       printf("SM max anisotropy reported: %.1f\n", amax); }
                    else if (v == 3)
                        printf("SM variant 3 (original TPK mip chain): NOT CAPTURED -- "
                               "the world path never retains an encoded chain for this "
                               "key (see inventory above); repeating variant 0\n");
                    rhi_texture_set_sampler(tid, rhi_sampler_create(&d));
                }
            }
            /* capture one frame AFTER the state took effect */
            int cap = (f == 101) ? 0 : (f == 111) ? 1 : (f == 121) ? 2 : (f == 131) ? 3 : -1;
            if (cap >= 0) {
                char sp[1024]; snprintf(sp, sizeof sp, "%s_%s.png", smaudit, vn[cap]);
                unsigned char *px = malloc((size_t)W*H*3);
                if (px && render_read_rgb(W, H, px)) write_png(sp, W, H, px);
                free(px);
                printf("SM captured %s (frame %ld, car stationary during countdown)\n", sp, f);
            }
            if (f == 132) {   /* restore normal sampler state, then stop */
                RhiTexture tid = {0};
                for (int j = 0; j < ntmap; j++) if (tmapkey[j] == smkey) tid = tmaptex[j];
                const RhiSamplerDesc *cur = rhi_sampler_desc(rhi_texture_sampler(tid));
                if (cur) { RhiSamplerDesc d = *cur;
                           d.mip_filter = RHI_MIP_LINEAR; d.max_anisotropy = 1.0f;
                           rhi_texture_set_sampler(tid, rhi_sampler_create(&d)); }
                printf("SM sampler state restored to the production default\n");
                running = 0;
            }
        }
        if (raudit) {   /* deterministic evidence frames, then stop */
            static int rshot = 0; rshot++;
            const char *tag = NULL;
            if (rshot == 2)   tag = "_menu";
            else if (ra_start >= 0 && ra_f - 1 == ra_start) tag = "_startline";
            else if (ra_done) tag = "_end";
            if (g_m107) {
                /* Freeze the orbit so all three captures share one camera pose;
                   the camera FORMULA is untouched -- eye = car + (cos,sin)*16, +8,
                   target = car + 1.5z -- and it never reads heading. */
                menuspin = 0.0f;
                int v = (rshot >= 20 && rshot < 30) ? 0 : (rshot >= 30 && rshot < 40) ? 1
                      : (rshot >= 40) ? 2 : -1;
                if (v >= 0) heading = g_m107_h[v];
                static int shot107 = 0;
                if ((rshot == 29 || rshot == 39 || rshot == 49) && shot107 < 3) {
                    static const char *hn[3] = { "A_dense_centre", "B_road_tangent",
                                                 "C_tangent_reversed" };
                    char sp[1024]; snprintf(sp, sizeof sp, "%s_%s.png", shaudit, hn[shot107]);
                    unsigned char *px = malloc((size_t)W*H*3);
                    if (px && render_read_rgb(W, H, px)) write_png(sp, W, H, px);
                    free(px);
                    printf("M107 capture %s  heading %+.4f  car(%.3f %.3f %.3f) "
                           "cam(%.3f %.3f %.3f) menuspin %.4f\n", sp, heading,
                           carpos[0], carpos[1], carpos[2], cam[0], cam[1], cam[2], menuspin);
                    shot107++;
                }
                if (shot107 >= 3) { printf("M107: three headings captured at one camera pose\n");
                                    running = 0; }
                tag = NULL;   /* suppress the ordinary menu frame */
            }
            /* M132-R: four yaws from the EXACT frozen production start pose.
               The car is held by the handbrake with zero throttle from the
               moment world_race_start placed it, so every capture shares one
               position; only the camera yaw changes. Pose, support and camera
               are printed with the first capture so the frame can be verified
               against the required coordinates rather than assumed. */
            if (poseshot && ra_start >= 0) {
                long r = ra_f - ra_start;
                static const int YAW[4] = {0, 90, 180, 270};
                /* the yaw must be settled BEFORE the frame is drawn, so it is a
                   function of r alone and holds for four frames per capture */
                int idx = r < 6 ? 0 : (int)((r - 6) / 4);
                if (idx > 3) idx = 3;
                shotyaw = YAW[idx] * 3.14159265f/180.0f;
                int slot = (r >= 6 && (r - 6) % 4 == 3) ? idx : -1;
                if (slot >= 0) {
                    if (slot == 0) {
                        WGroundHit ph; int pc = world_ground_hit(&scene, carpos[0],
                                                                 carpos[1], carpos[2], &ph);
                        printf("POSE track=%s %s\n", trackname,
                               world.city.active_ev >= 0 ? "event" : "circuit");
                        printf("POSE car   (%.3f, %.3f, %.3f)  heading %+.4f  frozen %ld "
                               "frames after start\n", carpos[0], carpos[1], carpos[2],
                               heading, r);
                        printf("POSE support cat=%s mesh=%d tri=%d z=%.3f name=%s\n",
                               pc==WSURF_ROAD?"ROAD":pc==WSURF_TERRAIN?"TERRAIN":"NONE",
                               ph.mesh, ph.tri, ph.z,
                               pc!=WSURF_NONE && ph.mesh>=0 && ph.mesh<scene.count
                                   ? scene.meshes[ph.mesh].sname : "-");
                        if (pc != WSURF_ROAD)
                            printf("POSE INVALID: support is not real ROAD\n");
                    }
                    if (slot == 0) {
                        printf("TIER %s  cutoff %.1f m  far %.1f m\n",
                               tier==0?"baseline (700 m, no vista)":
                               tier==1?"ordinary (fog-derived, no vista)":
                                       "full (fog-derived + vista) EXPERIMENTAL",
                               (double)VIEW_DIST, zfar);
                        printf("COUNT sky      draws %4d\n", skydraws);
                        printf("COUNT lights   sources %4d  draws %4d\n",
                               world.neighborhood.nlights, districtdraws);
                        printf("COUNT vista    meshes %5d/%-5d batches %4d/%-4d draws %4d "
                               "(skipped %d meshes in %d batches)\n",
                               vistamesh, world.neighborhood.vista.count, vistadrawn, nvista, vistadraws,
                               vistanearmesh, vistanear);
                        printf("COUNT vista    of the skipped, %d were buried more "
                               "than %.0f m below the player's ground\n",
                               vistaburied, (double)VISTA_BURIED_M);
                        printf("COUNT vista    nearest DRAWN surface %.1f m, nearest "
                               "REJECTED surface %.1f m (cutoff %.1f m)\n",
                               vistakeptmin > 1e29f ? -1.0 : (double)vistakeptmin,
                               vistamind    > 1e29f ? -1.0 : (double)vistamind,
                               (double)VIEW_DIST);
                        printf("COUNT ordinary meshes %5d/%-5d batches %4d/%-4d draws %4d\n",
                               ndrawn, nm, wbdrawn, nbatch, wbdrawn);
                        printf("COUNT car/glow/HUD draws %4d\n",
                               g_dbg.drawn - skydraws - vistadraws -
                               districtdraws - wbdrawn);
                        /* render cost since the pose was pinned -- the old
                           figure divided total elapsed (including the scene
                           upload) by every frame and read ~17 ms for a scene
                           that renders in under 2 */
                        long pf = ra_f - g_pose_f0;
                        printf("COUNT total    draws %4d   frame %.2f ms "
                               "(wall clock, vsync-bound; see --shot for render cost)\n",
                               g_dbg.drawn,
                               pf > 0 ? (SDL_GetTicks()-g_pose_t0)/(float)pf : 0.0f);
                    }
                    if (slot == 0 && lsaudit) {
                        /* M133 source-to-screen attribution. Every source mesh
                           whose real triangle surface reaches within the radius
                           gets exactly one outcome; the outcomes are summed and
                           checked against the population so the census closes.
                           Read-only: nothing here influences a draw. */
                        static const float RAD[2] = {150.0f, 300.0f};
                        for (int rr = 0; rr < 2; rr++) {
                            float R = RAD[rr];
                            /* outcome: 0 drawn, 1 far-cull, 2 no batch (sky/glow),
                               3 unresolved texture (still drawn, grey), 4 below
                               the supporting layer */
                            long cls[8][5]; memset(cls, 0, sizeof cls);
                            long clsobj[8]; memset(clsobj, 0, sizeof clsobj);
                            long clsbat[8]; memset(clsbat, 0, sizeof clsbat);
                            static unsigned char batseen[65536];
                            memset(batseen, 0, sizeof batseen);
                            long pop = 0, acct = 0;
                            for (int i = 0; i < nm; i++) {
                                const N2Mesh *me = &scene.meshes[i];
                                const float *bb = world.neighborhood.mbb[i];
                                float bx = carpos[0] < bb[0] ? bb[0]-carpos[0]
                                         : (carpos[0] > bb[2] ? carpos[0]-bb[2] : 0);
                                float by = carpos[1] < bb[1] ? bb[1]-carpos[1]
                                         : (carpos[1] > bb[3] ? carpos[1]-bb[3] : 0);
                                if (bx*bx + by*by > R*R) continue;   /* AABB pre-pass */
                                float near2 = 1e30f;
                                for (int t = 0; t + 2 < me->nidx && near2 > 1.0f; t += 3) {
                                    const float *A = me->verts + me->idx[t]*5;
                                    const float *B = me->verts + me->idx[t+1]*5;
                                    const float *C = me->verts + me->idx[t+2]*5;
                                    float d2 = pt_tri_d2(carpos, A, B, C);
                                    if (d2 < near2) near2 = d2;
                                }
                                if (near2 > R*R) continue;
                                int sc2 = me->scen; if (sc2 < 0 || sc2 > 7) sc2 = 0;
                                pop++; clsobj[sc2]++;
                                int b = meshbatch[i];
                                int outcome;
                                if (b < 0) outcome = 2;
                                else {
                                    if (b < 65536 && !batseen[b]) { batseen[b]=1; clsbat[sc2]++; }
                                    const N2Batch *bt = &wbatch[b];
                                    float dx2 = cam[0] < bt->bbox_min[0] ? bt->bbox_min[0]-cam[0]
                                              : (cam[0] > bt->bbox_max[0] ? cam[0]-bt->bbox_max[0] : 0);
                                    float dy2 = cam[1] < bt->bbox_min[1] ? bt->bbox_min[1]-cam[1]
                                              : (cam[1] > bt->bbox_max[1] ? cam[1]-bt->bbox_max[1] : 0);
                                    if (dx2*dx2 + dy2*dy2 > VIEW_DIST*VIEW_DIST) outcome = 1;
                                    else if (!mtex[i].id && me->cat != N2_TERRAIN) outcome = 3;
                                    else outcome = 0;
                                }
                                if (outcome == 0) {
                                    /* is it under the road the car stands on? */
                                    float top = -1e30f;
                                    for (int v = 0; v < me->nverts; v++)
                                        if (me->verts[v*5+2] > top) top = me->verts[v*5+2];
                                    if (top < carpos[2] - 3.0f && me->cat != N2_ROAD
                                        && me->cat != N2_TERRAIN) outcome = 4;
                                }
                                cls[sc2][outcome]++; acct++;
                                if (rr == 1 && lsaudit > 1 &&
                                    (sc2 != N2_SC_TERRAIN || !mtex[i].id || outcome != 0)) {
                                    /* per-object detail: where does this thing sit
                                       relative to the road under its OWN extent,
                                       sampled at the AABB corners and centre, not
                                       at its centre alone (long walls span layers) */
                                    static const char *OUT[5] =
                                        {"drawn","far-cull","no-batch","no-texture","below-layer"};
                                    float lo = 1e30f, hi = -1e30f;
                                    for (int v = 0; v < me->nverts; v++) {
                                        float z = me->verts[v*5+2];
                                        if (z < lo) lo = z; if (z > hi) hi = z;
                                    }
                                    float px2[5] = {bb[0],bb[2],bb[0],bb[2],(bb[0]+bb[2])*0.5f};
                                    float py2[5] = {bb[1],bb[1],bb[3],bb[3],(bb[1]+bb[3])*0.5f};
                                    float gmin = 1e30f, gmax = -1e30f; int ghit = 0;
                                    for (int q = 0; q < 5; q++) {
                                        float gz2 = lo;
                                        if (world_ground_at(&scene, px2[q], py2[q], hi, &gz2) != WSURF_NONE) {
                                            ghit++;
                                            if (gz2 < gmin) gmin = gz2;
                                            if (gz2 > gmax) gmax = gz2;
                                        }
                                    }
                                    printf("LSAOBJ %-9s %-30s tris %5d dist %6.1f  "
                                           "xy[%9.2f %9.2f %9.2f %9.2f] "
                                           "z[%8.2f %8.2f]  ground %d/5 [%8.2f %8.2f]  "
                                           "base-vs-ground %+8.2f  tex %s  %s\n",
                                           n2_scen_name(sc2), me->sname[0]?me->sname:"?",
                                           me->nidx/3, sqrtf(near2),
                                           bb[0], bb[1], bb[2], bb[3], lo, hi,
                                           ghit, ghit?gmin:0.0f, ghit?gmax:0.0f,
                                           ghit ? lo - gmin : 0.0f,
                                           mtex[i].id ? "ok" : "MISSING", OUT[outcome]);
                                    if (!mtex[i].id)
                                        printf("LSAKEY %-30s texkey %08x cat %d "
                                               "verts %d tris %d\n", me->sname, me->texkey,
                                               me->cat, me->nverts, me->nidx/3);
                                }
                            }
                            printf("LSA r=%.0f m  pose %s\n", R, trackname);
                            printf("LSA %-9s %6s %6s %6s | %6s %6s %6s %6s %6s\n",
                                   "class","objs","meshes","batch",
                                   "drawn","farcul","nobatc","notex","below");
                            for (int c = 0; c <= N2_SC_OTHER; c++) {
                                if (!clsobj[c]) continue;
                                printf("LSA %-9s %6ld %6ld %6ld | %6ld %6ld %6ld %6ld %6ld\n",
                                       n2_scen_name(c), clsobj[c], clsobj[c], clsbat[c],
                                       cls[c][0], cls[c][1], cls[c][2], cls[c][3], cls[c][4]);
                            }
                            printf("LSA TOTAL population %ld accounted %ld %s\n",
                                   pop, acct, pop==acct ? "(closed)" : "(LEAK)");
                        }
                    }
                    printf("POSE yaw %3d cam (%.3f, %.3f, %.3f) look (%.3f, %.3f, %.3f)\n",
                           YAW[slot], cam[0], cam[1], cam[2],
                           carpos[0], carpos[1], carpos[2]+1.5f);
                    char sp[1024];
                    snprintf(sp, sizeof sp, "%s_yaw%d.png", poseshot, YAW[slot]);
                    unsigned char *px = malloc((size_t)W*H*3);
                    if (px && render_read_rgb(W, H, px)) write_png(sp, W, H, px);
                    free(px);
                    printf("POSE frame written: %s\n", sp);
                }
                if (r > 6 + 3*4 + 3) running = 0;
                tag = NULL;
            }
            if (tag && shaudit && rshot > 2) tag = NULL;   /* menu frame only */
            if (tag) {
                char sp[1024]; snprintf(sp, sizeof sp, "%s%s.png", raudit, tag);
                unsigned char *px = malloc((size_t)W*H*3);
                if (px && render_read_rgb(W, H, px)) write_png(sp, W, H, px);
                free(px);
                printf("RA frame written: %s\n", sp);
            }
            if (ra_done) running = 0;
            if (shaudit && !g_m107 && rshot >= 3) {
                printf("showcase audit: menu frame captured; Enter branch, route start "
                       "and --shot-static spawn were never invoked\n");
                running = 0;
            }
        }
        if (world_rail_census && shot && shotframe + 1 >= shotframes) {
            static const char *bn2[8] = { "<0.5","0.5-1","1-1.5","1.5-2",
                                          "2-3","3-5","5-10",">=10" };
            printf("\nM113 RAIL CANDIDATE CENSUS  %-8s", "");
            for (int b = 0; b < 8; b++) printf(" %9s", bn2[b]);
            printf("\n");
            for (int c = 0; c < 2; c++) {
                printf("  %-8s %-8s", c ? "TERRAIN" : "ROAD", "candidates");
                for (int b = 0; b < 8; b++) printf(" %9ld", world_rc_cand[c][b]);
                printf("\n  %-8s %-8s", "", "pushed");
                for (int b = 0; b < 8; b++) printf(" %9ld", world_rc_push[c][b]);
                printf("     Zspan min %.3f max %.3f\n",
                       world_rc_min[c] > 1e29f ? 0.0f : world_rc_min[c],
                       world_rc_max[c] < -1e29f ? 0.0f : world_rc_max[c]);
            }
        }
        if (daudit && shotframe == 2) {   /* one normal rendered frame at spawn */
            char sp[1024]; snprintf(sp, sizeof sp, "%s_spawn.png", daudit);
            unsigned char *px = malloc((size_t)W*H*3);
            if (px && render_read_rgb(W, H, px)) write_png(sp, W, H, px);
            free(px);
            printf("DA spawn frame written: %s\n", sp);
        }
        if (resident_route_audit) {
            static const int capture_frames[] = {0, 2, 3, 6, 7};
            static const char *capture_names[] = {
                "before", "swap1", "after1", "swap2", "after2"
            };
            for (int i = 0; i < 5; i++)
                if (resident_route_frame == capture_frames[i]) {
                    char path[1024];
                    snprintf(path, sizeof path, "%s_%s.png",
                             resident_route_audit, capture_names[i]);
                    if (!capture_frame_png(path, W, H)) resident_route_failed = 1;
                    printf("resident route capture %s\n", path);
                }
            /* M145: at frame 7 (after2, both swaps done), optionally teleport
               within the still-active resident to an exact pose and capture
               one more frame before exiting. No new resident load: the target
               is expected to stay inside the current cell's trigger radius,
               same as ordinary in-resident movement. */
            if (resident_route_hold_set && resident_route_frame == 7) {
                WGroundHit hit;
                world_ground_hit(&active_resident->world.scene,
                                 resident_route_hold[0], resident_route_hold[1],
                                 carpos[2], &hit);
                carpos[0] = resident_route_hold[0];
                carpos[1] = resident_route_hold[1];
                carpos[2] = hit.z;
                heading = resident_route_hold[2] * 3.14159265f / 180.0f;
                shotyaw = heading;
                vel[0] = vel[1] = 0.0f;
                stage1_drive_reset(&g_stage1,vel,heading);
                speed = 0.0f;
                printf("resident route hold pos=(%.3f,%.3f,%.3f) center=(%.0f,%.0f)\n",
                       carpos[0], carpos[1], carpos[2],
                       active_resident->center[0], active_resident->center[1]);
                /* M145: dump every mesh from the SAME activated resident
                   (not a re-derived load) whose XY bbox overlaps a box
                   around the hold point, with its resolved draw mode/
                   batch/texture -- draw-time attribution, not emission
                   order, and no separate loader. */
                float qx0 = carpos[0]-45.0f, qx1 = carpos[0]+45.0f;
                float qy0 = carpos[1]-45.0f, qy1 = carpos[1]+45.0f;
                const N2Scene *hs = &active_resident->world.scene;
                const WorldResidentResources *hr = &active_resident->resources;
                printf("M145 mesh dump near hold (box [%.0f..%.0f][%.0f..%.0f]):\n",
                       qx0, qx1, qy0, qy1);
                for (int mi = 0; mi < hs->count; mi++) {
                    const float *bb = active_resident->world.mbb[mi];
                    if (bb[2] < qx0 || bb[0] > qx1 || bb[3] < qy0 || bb[1] > qy1)
                        continue;
                    const N2Mesh *m = &hs->meshes[mi];
                    float z0=1e30f, z1=-1e30f;
                    for (int v = 0; v < m->nverts; v++) {
                        float z = m->verts[v*5+2];
                        if (z < z0) z0 = z; if (z > z1) z1 = z;
                    }
                    static const char *modenm[4] = {"OPAQUE","CUTOUT","BLEND","ADD"};
                    unsigned char md = (hr->mesh_modes && mi < hr->mesh_count) ?
                                       hr->mesh_modes[mi] : 0;
                    int batch = (hr->mesh_batch && mi < hr->mesh_count) ?
                               hr->mesh_batch[mi] : -1;
                    printf("  mesh[%5d] %-27s aname=%-27s cat=%d scen=%-8s "
                           "texkey=%08x exact=%d mode=%-6s batch=%d tris=%d "
                           "xy=[%.1f..%.1f][%.1f..%.1f] z=[%.2f..%.2f] inst=%d\n",
                           mi, m->sname[0] ? m->sname : "(unnamed)",
                           m->aname[0] ? m->aname : "-",
                           m->cat, n2_scen_name(m->scen), m->texkey, m->mat_exact,
                           md < 4 ? modenm[md] : "?", batch, m->nidx/3,
                           bb[0], bb[2], bb[1], bb[3], z0, z1, m->inst);
                }
            }
            int route_last_frame = resident_route_hold_set ? 9 : 7;
            if (resident_route_hold_set && resident_route_frame == route_last_frame) {
                char path[1024];
                snprintf(path, sizeof path, "%s_hold.png", resident_route_audit);
                if (!capture_frame_png(path, W, H)) resident_route_failed = 1;
                printf("resident route capture %s\n", path);
            }
            if (resident_route_frame++ >= route_last_frame) {
                if (resident_route_swaps != 2) resident_route_failed = 1;
                printf("RESIDENT ROUTE SUMMARY track=%s swaps=%d status=%s "
                       "final-gen=%lu center=(%.0f,%.0f)\n",
                       trackname, resident_route_swaps,
                       resident_route_failed ? "FAIL" : "PASS",
                       active_resident->generation,
                       active_resident->center[0], active_resident->center[1]);
                final_status = resident_route_failed ? 1 : 0;
                running = 0;
            }
        }
        /* M151: physics-driven boundary audit per-frame tracking and exit */
        if (resident_drive_audit) {
            uint32_t rda_ft0 = resident_frame_begin;
            /* track max position/Z/camera deltas per frame */
            float pdx = carpos[0] - rda_prev_pos[0];
            float pdy = carpos[1] - rda_prev_pos[1];
            float pdz = carpos[2] - rda_prev_pos[2];
            float pd = sqrtf(pdx*pdx + pdy*pdy + pdz*pdz);
            float zd = pdz < 0 ? -pdz : pdz;
            if (pd > rda_max_pos_delta) rda_max_pos_delta = pd;
            if (zd > rda_max_z_delta) rda_max_z_delta = zd;
            float cdx = cam[0] - rda_prev_cam[0];
            float cdy = cam[1] - rda_prev_cam[1];
            float cdz = cam[2] - rda_prev_cam[2];
            float cd2 = sqrtf(cdx*cdx + cdy*cdy + cdz*cdz);
            if (rda_frame > 0 && cd2 > rda_max_cam_delta) rda_max_cam_delta = cd2;
            rda_prev_pos[0] = carpos[0]; rda_prev_pos[1] = carpos[1]; rda_prev_pos[2] = carpos[2];
            rda_prev_cam[0] = cam[0]; rda_prev_cam[1] = cam[1]; rda_prev_cam[2] = cam[2];
            /* capture PNGs: one frame before each swap is detected, and one after.
               Since we can't predict before, capture at each swap frame and the
               frame after. Swap records store the frame; capture at swap frame and
               swap frame+1. */
            for (int si = 0; si < rda_nswaps; si++) {
                if (rda_frame == rda_swaps[si].frame ||
                    rda_frame == rda_swaps[si].frame + 1) {
                    char cappath[1024];
                    snprintf(cappath, sizeof cappath, "%s_swap%d_%s.png",
                             resident_drive_audit, si + 1,
                             rda_frame == rda_swaps[si].frame ? "at" : "after");
                    capture_frame_png(cappath, W, H);
                    printf("RDA capture: %s\n", cappath);
                }
            }
            /* Track frame time for longest-frame detection */
            uint32_t rda_ft1 = SDL_GetTicks();
            uint32_t frame_ms = rda_ft1 - rda_ft0;
            /* The build's peak step and aggregate work are timed separately.
               Also track the render frame for completeness. */
            if (rda_control_mode) {
                if (frame_ms > rda_control_longest_ms)
                    rda_control_longest_ms = frame_ms;
                /* track control deltas */
                if (pd > rda_control_max_pos_delta) rda_control_max_pos_delta = pd;
                if (zd > rda_control_max_z_delta) rda_control_max_z_delta = zd;
            }
            /* Drive phase: once we have ≥2 swaps (or target exhausted), start control run */
            if (!rda_control_mode && !rda_have_target && rda_nswaps >= 2) {
                rda_control_mode = 1;
                rda_control_start = rda_frame;
                rda_control_limit = rda_frame;  /* will be set based on drive frames */
                printf("RDA: entering control run at frame %ld (drive phase had %ld frames)\n",
                       rda_frame, rda_frame);
                rda_control_limit = rda_frame + rda_frame;  /* same duration as drive */
            }
            /* Timeout: if driving for too long without enough swaps, give up */
            if (!rda_control_mode && rda_frame > 18000) {  /* 5 min at 60 Hz */
                if (rda_nswaps < 2) {
                    fprintf(stderr, "RDA: timeout after %ld frames with only %d swaps\n",
                            rda_frame, rda_nswaps);
                    rda_failed = 1;
                }
                if (rda_nswaps >= 2 && rda_have_target) {
                    rda_have_target = 0;  /* stop driving, start control */
                }
                if (!rda_have_target && !rda_control_mode && rda_nswaps >= 2) {
                    rda_control_mode = 1;
                    rda_control_start = rda_frame;
                    rda_control_limit = rda_frame + rda_frame;
                    printf("RDA: timeout -> control run at frame %ld\n", rda_frame);
                }
            }
            /* Exit: control run done or failed */
            if (rda_failed || (rda_control_mode && rda_frame >= rda_control_limit)) {
                /* Record max deltas into each swap record */
                for (int si = 0; si < rda_nswaps; si++) {
                    rda_swaps[si].max_pos_delta = rda_max_pos_delta;
                    rda_swaps[si].max_z_delta = rda_max_z_delta;
                    rda_swaps[si].max_cam_delta = rda_max_cam_delta;
                }
                /* Determine root cause category */
                const char *root_cause;
                if (rda_nswaps < 2) root_cause = "(a) route/controller failed to cross trigger";
                else {
                    int any_inv = 0;
                    for (int si = 0; si < rda_nswaps; si++)
                        if (rda_swaps[si].invalid_batch || rda_swaps[si].invalid_src) any_inv = 1;
                    if (any_inv) root_cause = "(b) candidate build failure";
                    else if (rda_max_pos_delta > 5.0f || rda_max_z_delta > 3.0f)
                        root_cause = "(c) state jumps";
                    else root_cause = "(d) synchronous-loading latency";
                }
                printf("\n=== RDA SUMMARY ===\n");
                printf("MILESTONE: 151\n");
                printf("RESULT: %s\n", rda_failed ? "FAIL" : "PASS");
                printf("TRACK: %s\n", trackname);
                printf("REAL-DRIVE ROUTE: %d swaps in %ld frames (%.1f s)\n",
                       rda_nswaps, rda_frame, rda_frame / 60.0);
                printf("\nBOUNDARY TABLE:\n");
                printf("%-6s %-8s %-14s %-14s %-6s %-30s %-10s %-6s %-5s "
                       "%-6s %-6s %-6s %-6s %-6s %-6s\n",
                       "SWAP", "FRAME", "OLD_CENTER", "NEW_CENTER", "GEN",
                       "PLAYER_POS", "SPEED", "GRND", "CONT",
                       "MESH", "BATCH", "TEX", "OBST", "IBAT", "ISRC");
                for (int si = 0; si < rda_nswaps; si++) {
                    RDASwapRecord *r = &rda_swaps[si];
                    printf("%-6d %-8ld (%.0f,%.0f)     (%.0f,%.0f)     %-6lu "
                           "(%.1f,%.1f,%.1f)       %-10.1f %-6d 0x%-3x "
                           "%-6d %-6d %-6d %-6d %-6d %-6d\n",
                           si+1, r->frame,
                           r->old_center[0], r->old_center[1],
                           r->new_center[0], r->new_center[1], r->new_gen,
                           r->pos[0], r->pos[1], r->pos[2], r->speed_kmh,
                           r->grounded, r->contact_mask,
                           r->scene_meshes, r->batches, r->textures,
                           r->obstacles, r->invalid_batch, r->invalid_src);
                }
                printf("\nSTALL BREAKDOWN:\n");
                for (int si = 0; si < rda_nswaps; si++) {
                    RDASwapRecord *rs = &rda_swaps[si];
                    printf("  swap %d: peak-step=%u ms total-work=%u ms cpu-background=%u "
                           "cpu-blocking=%u validate=%u "
                           "textures=%u batches=%u collision=%u activate=%u\n",
                           si+1, rs->wall_ms, rs->t_total, rs->t_cpu_background,
                           rs->t_neighborhood - rs->t_cpu_background,
                           rs->t_validate, rs->t_textures, rs->t_batches,
                           rs->t_collision, rs->t_activate);
                }
                printf("\nSTATE CONTINUITY:\n");
                printf("  max single-frame pos delta: %.4f m\n", rda_max_pos_delta);
                printf("  max single-frame Z delta:   %.4f m\n", rda_max_z_delta);
                printf("  max single-frame cam delta: %.4f m\n", rda_max_cam_delta);
                if (rda_control_mode) {
                    printf("\nCONTROL RUN (same cell, %ld frames):\n",
                           rda_frame - rda_control_start);
                    printf("  max pos delta: %.4f m\n", rda_control_max_pos_delta);
                    printf("  max Z delta:   %.4f m\n", rda_control_max_z_delta);
                    printf("  longest frame: %u ms\n", rda_control_longest_ms);
                }
                printf("\nROOT CAUSE: %s\n", root_cause);
                printf("=== END RDA ===\n");
                final_status = rda_failed ? 1 : 0;
                running = 0;
            }
            rda_frame++;
        }
        if (shot && ++shotframe >= shotframes) {
            /* Verification-only capture: the same production pause compositor
             * over the final engine scene, before framebuffer readback. */
            if (pause_shot) {
                if (!pause_menu) pause_menu = pause_menu_build(dataroot, &opt_gfx, &opt_caps, &opt_store, &opt_store_open);
                pause_menu_set_mouse_look(pause_menu,&gc.settings.mouse_look); pause_menu_set_camera(pause_menu, &gc.settings.opt[0]); window_sizes(win); pause_menu_set_resolution(pause_menu, &g_size.row);
                pause_menu_say_where(pause_menu, world.city.race.active && ai_race, race_state == 2, quick_ev != 0);
                pause_menu_open(pause_menu);
                if (!pause_reference && !pause_menu_visual_available(pause_menu)) {
                    fprintf(stderr, "pause-shot: genuine UI resources unavailable\n");
                    final_status = 1;
                    running = 0;
                    continue;
                }
                if (pause_off && !capture_frame_png(pause_off,W,H)) {final_status=1;running=0;continue;}
                if(pause_reference) {
                    if(!pause_menu_draw_reference(pause_menu,W,H,pause_ui_ms,pause_events)) {
                        fprintf(stderr,"pause-reference: authored populated reference unavailable or replay invalid\n");
                        final_status=1;running=0;continue;
                    }
                } else {
                    if(!pause_menu_capture_replay(pause_menu,pause_events,pause_ui_ms,W,H)) {
                        fprintf(stderr,"pause-shot: invalid replay syntax/timestamps\n");final_status=1;running=0;continue;
                    }
                    pause_menu_draw(pause_menu, W, H);
                    if(!pause_menu_visual_available(pause_menu)) {final_status=1;running=0;continue;}
                    /* A replay that ends in the quit dialog must show it; never save a capture without it. */
                    if(pause_menu_dialog_open(pause_menu) && !pause_menu_dialog_visual_available(pause_menu)) {
                        fprintf(stderr,"pause-shot: %s\n",pause_menu_dialog_status(pause_menu));
                        final_status=1;running=0;continue;
                    }
                }
                if (ug_gl_errors("pause-shot")) final_status = 1;
            }
            unsigned char *px = malloc((size_t)W*H*3);
            if (px && render_read_rgb(W, H, px)) write_png(shot, W, H, px);
            free(px);
            printf("frame avg: %.1f ms (vsync on), %d/%d world meshes drawn, %d draw calls\n",
                   (SDL_GetTicks()-t0)/(float)shotframe, ndrawn, nm, g_dbg.drawn);
            printf("TIER %s  cutoff %.1f m  far %.1f m\n",
                   tier==0?"baseline (700 m, no vista)":
                   tier==1?"ordinary (fog-derived, no vista)":
                           "full (fog-derived + vista) EXPERIMENTAL",
                   (double)VIEW_DIST, zfar);
            printf("COUNT sky      draws %4d\n", skydraws);
            printf("COUNT lights   sources %4d  draws %4d\n",
                   world.neighborhood.nlights, districtdraws);
            printf("COUNT vista    meshes %5d/%-5d batches %4d/%-4d draws %4d "
                   "(skipped %d meshes in %d batches)\n",
                   vistamesh, world.neighborhood.vista.count, vistadrawn, nvista, vistadraws,
                   vistanearmesh, vistanear);
            printf("COUNT vista    nearest DRAWN surface %.1f m, nearest REJECTED "
                   "surface %.1f m (cutoff %.1f m)\n",
                   vistakeptmin > 1e29f ? -1.0 : (double)vistakeptmin,
                   vistamind    > 1e29f ? -1.0 : (double)vistamind, (double)VIEW_DIST);
            printf("COUNT ordinary meshes %5d/%-5d batches %4d/%-4d draws %4d\n",
                   ndrawn, nm, wbdrawn, nbatch, wbdrawn);
            printf("COUNT car/glow/HUD draws %4d\n",
                   g_dbg.drawn - skydraws - vistadraws - districtdraws - wbdrawn);
            printf("COUNT total    draws %4d\n", g_dbg.drawn);
            printf("visible scenery:");
            for (int sc=1; sc<=N2_SC_OTHER; sc++)
                if (vis_scen[sc]) printf("  %s=%d", n2_scen_name(sc), vis_scen[sc]);
            printf("\n");
            if (mapaudit) {
                printf("BAND policy: fog density %.5f -> ordinary cutoff %.1f m "
                       "(1%% contribution), far plane %.1f m\n",
                       g_dbg.fog_density, (double)VIEW_DIST, zfar);
                static const char *BN[6] = {"0-250","250-700","700-1000",
                                            "1000-1500","1500-2000",">2000"};
                for (int bd = 0; bd < 6; bd++) {
                    printf("BAND %-10s batches %5ld  meshes %6ld ", BN[bd],
                           band_b[bd], band_m[bd]);
                    for (int sc=1;sc<=N2_SC_OTHER;sc++)
                        if (band_sc[bd][sc]) printf(" %s=%ld",n2_scen_name(sc),band_sc[bd][sc]);
                    printf("\n");
                }
                printf("MAP rejected by %.0f m XY distance: %d meshes in %d batches",
                       (double)VIEW_DIST,far_meshes,far_batches);
                for (int sc=1;sc<=N2_SC_OTHER;sc++)
                    if (far_scen[sc]) printf("  %s=%d",n2_scen_name(sc),far_scen[sc]);
                printf("\n");
            }
            printf("camera XYZ: (%.1f, %.1f, %.1f)  looking at car (%.1f, %.1f, %.1f)\n",
                   cam[0], cam[1], cam[2], carpos[0], carpos[1], carpos[2]);
            if (sstatic) {
                static const char *pn[4] = { "full", "opaque", "glow", "sky" };
                char pbuf[32]; const char *pl = pn[passmode];
                if (passbatch >= 0) { snprintf(pbuf, sizeof pbuf, "opaque:%d-%d", passbatch, passbatch2); pl = pbuf; }
                printf("static: track=%s pass=%s car=(%.3f, %.3f, %.3f) cam=(%.3f, %.3f, %.3f) "
                       "heading=%.4f frames=%d world_batches_drawn=%d/%d sky=%d glow=%d\n",
                       trackname, pl, carpos[0], carpos[1], carpos[2],
                       cam[0], cam[1], cam[2], heading, shotframe, wbdrawn, nbatch,
                       (passmode == 0 || passmode == 3 || passbatch >= 0) ? nsky : 0,
                       (passmode == 0 || passmode == 2) ? nglow : 0);
                if (passmode == 1) {   /* M79: also lists the members of a range */
                    /* visible opaque batches at this exact camera, widest first */
                    for (int a = 0; a < nviskept; a++)      /* insertion sort: <=4096 */
                        for (int b2 = a+1; b2 < nviskept; b2++) {
                            N2Batch *A = &wbatch[viskept[a]], *B = &wbatch[viskept[b2]];
                            float sa = A->bbox_max[0]-A->bbox_min[0];
                            float ta = A->bbox_max[1]-A->bbox_min[1]; if (ta > sa) sa = ta;
                            float sb = B->bbox_max[0]-B->bbox_min[0];
                            float tb = B->bbox_max[1]-B->bbox_min[1]; if (tb > sb) sb = tb;
                            if (sb > sa) { int t = viskept[a]; viskept[a] = viskept[b2]; viskept[b2] = t; }
                        }
                    printf("visible opaque batches: %d (widest 20)\n", nviskept);
                    printf("%5s %5s %9s  %-34s %-34s %8s %8s\n",
                           "batch","nmesh","texkey","bbox min XYZ","bbox max XYZ","XYspan","Zspan");
                    for (int a = 0; a < nviskept && a < 20; a++) {
                        N2Batch *b3 = &wbatch[viskept[a]];
                        float sx = b3->bbox_max[0]-b3->bbox_min[0];
                        float sy = b3->bbox_max[1]-b3->bbox_min[1];
                        char lo[40], hi[40];
                        snprintf(lo, sizeof lo, "%10.1f %10.1f %9.1f",
                                 b3->bbox_min[0], b3->bbox_min[1], b3->bbox_min[2]);
                        snprintf(hi, sizeof hi, "%10.1f %10.1f %9.1f",
                                 b3->bbox_max[0], b3->bbox_max[1], b3->bbox_max[2]);
                        printf("%5d %5d  %08x  %-34s %-34s %8.1f %8.1f\n",
                               viskept[a], b3->nmesh, b3->texkey, lo, hi,
                               sx > sy ? sx : sy, b3->bbox_max[2]-b3->bbox_min[2]);
                    }
                }
            }
            if (raudit || daudit) {
                for (int sc=WSURF_ROAD; sc<=WSURF_TERRAIN; sc++) if (ca_frames[sc]) {
                    printf("CONTACT %-7s frames=%ld patch-ok=%ld patch-held=%ld "
                           "missing-probes=%ld mixed-layer-probes=%ld\n",
                           sc==WSURF_ROAD?"ROAD":"TERRAIN",ca_frames[sc],
                           ca_patch_ok[sc],ca_patch_bad[sc],ca_missing[sc],ca_mixed[sc]);
                    if (ca_fmin[sc]<1e20f)
                        printf("CONTACT %-7s rendered tyre-bottom residual: "
                               "front[%+.3f..%+.3f] rear[%+.3f..%+.3f] "
                               "max axle mismatch %.3f m  (negative=sunk)\n",
                               sc==WSURF_ROAD?"ROAD":"TERRAIN",
                               ca_fmin[sc],ca_fmax[sc],ca_rmin[sc],ca_rmax[sc],
                               ca_axlemax[sc]);
                }
            }
            { float f[3]={cosf(heading),sinf(heading),0};   /* pitch/roll from car_up */
              float d=f[0]*car_up[0]+f[1]*car_up[1]+f[2]*car_up[2];
              f[0]-=d*car_up[0]; f[1]-=d*car_up[1]; f[2]-=d*car_up[2];
              float fl2=sqrtf(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]); if(fl2>1e-6f){f[0]/=fl2;f[1]/=fl2;f[2]/=fl2;}
              float lft[3]={car_up[1]*f[2]-car_up[2]*f[1], car_up[2]*f[0]-car_up[0]*f[2], car_up[0]*f[1]-car_up[1]*f[0]};
              printf("chassis: up(%.3f,%.3f,%.3f) pitch=%+.1fdeg roll=%+.1fdeg  (ground grade %.1fdeg)\n",
                     car_up[0],car_up[1],car_up[2], asinf(f[2])*57.2958f, asinf(lft[2])*57.2958f,
                     acosf(car_up[2]>1?1:car_up[2])*57.2958f); }
            printf("wheels: radius %.3f m, %.0f RPM, steer %+.1f deg, %.0f km/h\n",
                   g_dbg.wheel_radius, g_dbg.wheel_rpm, g_dbg.steer_deg,
                   PHYS_KMH(speed));
            {   float sc = g_dbg.wheel_scale > 0.05f ? g_dbg.wheel_scale : 1.0f;
                float rd = carprof.ride * sc;
                printf("profile %-11s R %.3f%s  ride %.3f  hubZ %+.3f  wheelbase %.2f"
                       "  track %.2f  tyre bottom %+.3f (0=flush)  clearance %.3f\n",
                       carprof.name, carprof.wheel_r, carprof.has_tire ? "" : "*",
                       rd, carprof.hub_z, carprof.wheelbase, carprof.track_f,
                       rd + g_dbg.wheel.ride_y - g_dbg.wheel_radius,
                       rd + carprof.body[4]); }
            if(!ai_race)for(int k=0;k<nai;k++)
                printf("roaming AI %d: (%.1f, %.1f, %.1f)  %.0f km/h  travelled %.1f m  path %s (%d)  spawn attempts %u  heading %.2f wait %u  contact %x air %u impact %.2f\n",
                       k,ais[k].pos[0],ais[k].pos[1],ais[k].pos[2],
                       PHYS_KMH(ais[k].spd),traffic_routes[k].travelled,
                       traffic_routes[k].to>=0?"active":"stopped",traffic_routes[k].stop_reason,
                       traffic_routes[k].respawns,ais[k].head,traffic_routes[k].wait_ticks,
                       ais[k].ride.contact_mask,traffic_routes[k].air_ticks,traffic_routes[k].max_impact);
            if(!ai_race) {
                int overlaps=0;float min_gap=1e30f;
                for(int k=0;k<nai;k++)for(int j=k+1;j<nai;j++)
                    if(traffic_routes[k].to>=0 && traffic_routes[j].to>=0 &&
                       phys_ai_overlap(&ais[k],&ais[j]))overlaps++;
                printf("roaming AI body overlaps: %d\n",overlaps);
                for(int k=0;k<nai;k++)for(int j=0;j<nai;j++)
                    if(j!=k && traffic_routes[k].to>=0 && traffic_routes[j].to>=0 &&
                       fabsf(ais[k].pos[2]-ais[j].pos[2])<2.5f &&
                       cosf(ais[k].head-ais[j].head)>0.8f) {
                        float fx=cosf(ais[k].head),fy=sinf(ais[k].head);
                        float dx=ais[j].pos[0]-ais[k].pos[0];
                        float dy=ais[j].pos[1]-ais[k].pos[1];
                        float ahead=dx*fx+dy*fy;
                        if(ahead>0 && fabsf(dx*fy-dy*fx)<
                           ais[k].half_width+ais[j].half_width+0.5f) {
                            float gap=ahead-ais[k].half_length-ais[j].half_length;
                            if(gap<min_gap)min_gap=gap;
                        }
                    }
                if(min_gap<1e20f)printf("roaming AI closest same-lane bumper gap: %.1f m\n",min_gap);
            }
            if(follow_roam_ai && nai>0)
                printf("player AI follow: %.1f m, lane offset %.2f m\n",
                       traffic_routes[0].travelled,traffic_routes[0].lane_offset);
            printf("wrote %s (%dx%d) after driving to (%.0f,%.0f)\n", shot, W, H, carpos[0], carpos[1]);
            tex_override_stats();   /* no-op unless --tex-overrides indexed files */
            running = 0;
        }
#ifdef OPENUG2_MENU
        if (frontend_open && frontend_draw) {
            int32_t fw, fh;
            rhi_drawable_size(&fw, &fh);
            fed_draw(frontend_draw, &frontend, fw, fh);
        }
#endif
        if (pause_menu_is_open(pause_menu) && !main_menu_is_open(main_menu)) {
            int32_t pw, ph;
            rhi_drawable_size(&pw, &ph);
            pause_menu_draw(pause_menu, pw, ph);
        }
        g_dbg.show_track = room_saved_track; draw_nai = room_saved_nai;
        notice_draw_frame(&notice_cursor, frame_seconds);
        pf_mark(PF_POST_DRAW); pf_gpu(pf_frame,-1);
        rhi_frame_end();
        pf_mark(PF_SWAP);
        if (pf_csv) {
            int pf_vis=0;
            pf_vis=g_dbg.traffic_visible;
            int counts[13]={0,g_dbg.traffic_active,g_dbg.traffic_racers,g_dbg.traffic_target,pf_vis,g_dbg.drawn,
                (int)g_ai_perf.passes,(int)g_ai_perf.pairs,(int)g_ai_perf.hits,(int)g_ai_perf.world_fixes,
                (int)g_ai_perf.wall_candidates,pf_spawns,(int)g_ai_perf.spawn_checks};
            pf_row(pf_frame,counts); memset(&g_ai_perf,0,sizeof g_ai_perf);
            pf_last=SDL_GetPerformanceCounter();
        }
        pf_frame++;
        /* Raw --shot audits can simulate seconds during a few milliseconds of
           real I/O. Opt-in pacing makes worker latency comparable to interactive
           60 Hz driving. No physics inputs or integration equations change. */
        if ((resident_drive_audit || ai_drive_audit) && resident_realtime && running) {
            Uint64 freq = SDL_GetPerformanceFrequency();
            Uint64 elapsed = SDL_GetPerformanceCounter() - resident_frame_counter;
            if (elapsed < freq / 60)
                SDL_Delay((Uint32)((freq / 60 - elapsed) * 1000 / freq));
        }
    }

    race_log_stop(&race_log);g_dbg.race_log=NULL;
    if(drive_trace_file && fclose(drive_trace_file))
        fprintf(stderr,"Driving trace close failed: %s\n",drive_trace_path);
    pause_menu_destroy(pause_menu);
    pr_destroy(postrace);
    if (opt_store_open) st_reg_close(&opt_store);
    gps_guide_free(gps_guide); gps_marker_free(gps_marker);
#ifdef DEBUG_UI
    dbgui_shutdown();
#endif
    hud_free(&hud);        /* releases its textures; safe when never created */
    free_scene_gpu(wheelgm, nwheelgm);
    rhi_buffer_destroy(g_tm_mesh.vbo);rhi_buffer_destroy(g_tm_mesh.nbo);
    exhaust_flame_destroy(&exhaust_flame);
    rhi_buffer_destroy(g_tm_mesh.cbo);rhi_buffer_destroy(g_tm_mesh.ibo);
    shop_settle(&shop_menu, shop_ui, &career, career_writable, career_file);
    shop_cancel();
    for(int t=TM_TEX_ROAD;t<TM_TEX_COUNT;t++)if(g_tm_tex[t].id)rhi_texture_destroy(g_tm_tex[t]);
    for (int p = 0; p < 3; p++) for (int part = 0; part < 2; part++)
        if (sky_textures[p][part].id) rhi_texture_destroy(sky_textures[p][part]);
    free(race_ai_source);g_dbg.race_ai_source=NULL;
    lp_stop(&g_cx);
    if(opponent_wheelmesh.vbo.id) {
        rhi_buffer_destroy(opponent_wheelmesh.vbo);
        rhi_buffer_destroy(opponent_wheelmesh.nbo);
        rhi_buffer_destroy(opponent_wheelmesh.ibo);
    }
    for(int k=0;k<N_CAR_VISUALS;k++) {
        if(traffic_wheelmesh[k].vbo.id) {
            rhi_buffer_destroy(traffic_wheelmesh[k].vbo);
            rhi_buffer_destroy(traffic_wheelmesh[k].nbo);
            rhi_buffer_destroy(traffic_wheelmesh[k].ibo);
        }
        car_switch_release(&traffic[k]);
    }
    if((shot || raudit) && ai_race && world.city.race.active) {
        for(int k=0;k<nai;k++)printf("EVENT AI %d pos=(%.2f %.2f %.2f) speed=%.2f "
            "gate=%d/%d error=%.3f finished=%d failed=%d\n",k,ais[k].pos[0],ais[k].pos[1],ais[k].pos[2],
            PHYS_KMH(ais[k].spd),race_drivers[k].progress.next,race_drivers[k].progress.ngate,
            race_drivers[k].drive.error,race_drivers[k].progress.finished,race_drivers[k].drive.failed);
    }
    g_ai_contact_hook=NULL;
    ai_roads_free(&roam_roads);
    n2_free_scene(&wheellib);
    if (world_headlight_tex.id) rhi_texture_destroy(world_headlight_tex);
    if (rimtex.id) rhi_texture_destroy(rimtex);
    free(wldata); free(wtdata);
    if(cgm!=opponent_cgm){free_scene_gpu(cgm,ncar);n2_free_scene(&car);}
    free_scene_gpu(opponent_cgm,opponent_ncar);n2_free_scene(&opponent_car);
    for(int i=0;i<nmap;i++)rhi_texture_destroy(maptex[i]);
    if(opponent_map_separate)
        for(int i=0;i<opponent_nmap;i++)rhi_texture_destroy(opponent_maptex[i]);
    free(cdata);free(ctdata);
    world_resident_job_cancel(&resident_job); /* join before active-grid/GL teardown */
    world_resident_free(retired_resident);
    if (world2) {
        world_resident_free(candidate_resident);
        world_resident_free(active_resident);
        active_resident = candidate_resident = NULL;
        memset(&world.neighborhood, 0, sizeof world.neighborhood);
    } else {
        n2_free_scene(&scene);   /* region buffers already freed after texture upload */
        free(world.neighborhood.lights);
        free(wmbatch);           /* wraps wbatch's GL handles; frees the array only */
    }
    if (ai_drive_audit && !ai_audit_complete) {
        fprintf(stderr,"AI SUMMARY result=ABORTED covered=%.2f/%.2f m (no completed audit)\n",
                ai_drive.progress-ai_drive.start,ai_drive.length-ai_drive.start);
        final_status=1;
    }
    world_city_free(&world.city);
    world_props_reset();
    free(aipath.xy);
    save_notice_destroy();
    free(ai_drive_path.xy);
    rhi_shader_destroy(dbgshader);
    audio_menu_stop();
    if (adev) SDL_CloseAudioDevice(adev);
#ifdef OPENUG2_MENU
    fed_free(frontend_draw);
#endif
    tc_draw_destroy(touch_draw);
    cx_shutdown(&g_cx);
    if (controller) SDL_GameControllerClose(controller);
    world_texture_cache_clear();
    rear_mirror_destroy(&rear_mirror);
    free_road_reflections(&road_reflections);
    free_car_environment(&car_environment);
    free_car_shadow(&player_shadow);free_car_shadow(&opponent_shadow);
    rhi_buffer_destroy(rain_vbo);
    rhi_buffer_destroy(wall_debug_vbo);
    free_headlight_shadows(&headlight_shadows);
    shop_ui_destroy(shop_ui);
    shop_platform_free(&shop_room);
    clear_car_vinyl();
    tyre_fx_destroy(&tyre_fx);
    tex_override_shutdown();   /* frees the index only; no-op when off */
    speed_blur_destroy(&speed_blur);
    rhi_device_destroy(); SDL_DestroyWindow(win); SDL_Quit();
    return final_status;
}
