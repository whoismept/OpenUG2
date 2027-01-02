/* See sfx_game.h. Sample scheduling and levels are choices of this module. */
#include "sfx_game.h"
#include "data_path.h"
#include "sfx_play.h"
#include "mix_levels.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define SFG_BANK_IMPACT "SOUND/IG_GLOBAL/MB_Stich_Collision.abk"
#define SFG_BANK_SKID   "SOUND/SKIDS/SKID_PAV_MB.abk"
#define SFG_BANK_ROAD   "SOUND/IG_GLOBAL/ROADNOISE_00_MB.abk"
#define SFG_BANK_SCRAPE "SOUND/IG_GLOBAL/FX_Misc_MB.abk"
#define SFG_BANK_SHIFT  "SOUND/SHIFTING/GEAR_MED_Base.abk"
#define SFG_MAX_IMPACTS 128
#define SFG_EVENTS 289
#define SFG_PENDING 96
#define SFG_PAIRS 128
#define SFG_EVENT_LAYERS 15

typedef struct { uint8_t sample, bank; uint16_t gain, pitch, delay, angle, gain_variance; int16_t pitch_variance; uint8_t flags[2]; } SfgLayer;
typedef struct { uint32_t name_hash; uint16_t volume; uint8_t count, valid; SfgLayer layer[SFG_EVENT_LAYERS]; } SfgEvent;
typedef struct { uint32_t frames; float gain, pitch; uint8_t sample, used; } SfgPending;
typedef struct { uint64_t key; float age; int used; } SfgPair;
typedef struct { int count; float lo,hi,scale,value[256]; } TrsCurve;
typedef struct { uint32_t elapsed,ramp_elapsed,period,ramp; float from,target; uint8_t bag[10],remaining; } SfgWander;

struct SfxGame {
    SfxPlayer *effects, *tires;
    SfxClip impact[SFG_MAX_IMPACTS], skid, road, up, down;
    int count, next, have_skid, have_road, have_shift;
    int vskid, vroad, skid_quiet, last_gear;
    int sample_map[SFG_MAX_IMPACTS]; float sample_gain[SFG_MAX_IMPACTS];
    SfgEvent event[SFG_EVENTS]; SfgPending pending[SFG_PENDING]; SfgPair pair[SFG_PAIRS];
    unsigned variant[9]; uint32_t seed, rate; int have_events, landing_event[4][4];
    SfxClip scrape; int have_scrape, vscrape; float scrape_level, scrape_gain, scrape_static_gain;
    TrsCurve scrape_volume, scrape_pitch, scrape_wander_pitch, scrape_wander_gain;
    SfgWander wander_pitch, wander_gain; uint32_t scrape_seed;
};

static int open_bank(SfxBank *bank, const char *root, const char *rel)
{
    char path[1024];
    int len = snprintf(path, sizeof path, "%s/%s", root, rel);
    return len >= 0 && len < (int)sizeof path && sfx_bank_open_file(bank, path);
}

static int trs_curve_parse(const unsigned char *d, size_t n, size_t at, TrsCurve *c) {
    if (at>n || n-at<16) return 0;
    const unsigned char *p=d+at; int width=p[0]==1?1:p[0]==2?2:4;
    uint32_t bits=mix_u32(p+12); c->count=p[2]|p[3]<<8;
    c->lo=(float)(int32_t)mix_u32(p+4); c->hi=(float)(int32_t)mix_u32(p+8);
    memcpy(&c->scale,&bits,4);
    if (c->count<1 || c->count>256 || (size_t)c->count*(size_t)width>n-at-16 ||
        !(c->hi>c->lo) || !(c->scale>0) || !((c->hi-c->lo)*c->scale<(float)c->count)) return 0;
    for (int i=0;i<c->count;i++) { const unsigned char *v=p+16+i*width;
        c->value[i]=width==1?(float)(int8_t)v[0]:width==2?(float)(int16_t)(v[0]|v[1]<<8):(float)(int32_t)mix_u32(v); }
    return 1;
}
static float trs_curve(const TrsCurve *c,float x) {
    x=(fminf(c->hi,fmaxf(c->lo,x))-c->lo)*c->scale;
    int i=(int)x, next=i+1<c->count?i+1:c->count-1;
    return c->value[i]+(c->value[next]-c->value[i])*(x-i);
}
static inline const unsigned char *scrape_section(const unsigned char *d, size_t n, unsigned map, unsigned slot,
                                               uint32_t *items, size_t *words) {
    if (!d || !items || !words || map > 5 || slot >= 8 || n < 0x34) return NULL;
    size_t base = mix_u32(d + 0x10 + 4 * map);
    if (base > n || n - base < 32 || (mix_u32(d + base) & 0xffff) != map) return NULL;
    size_t at = mix_u32(d + base + 4 * slot);
    if (at > n - base || n - base - at < 16) return NULL;
    *items = mix_u32(d + base + at); *words = (n - base - at - 16) / 4;
    return d + base + at + 16;
}

static inline int scrape_output_db(const unsigned char *d, size_t n, unsigned map, unsigned out, float *db) {
    uint32_t items, buses = 0; size_t left, bleft = 0;
    const unsigned char *p = scrape_section(d, n, map, 4, &items, &left);
    for (uint32_t i = 0; p && i < items; i++) {
        if (left < 3) return 0;
        uint32_t id = mix_u32(p), refs = id >> 16 & 0xff, words = 3 + refs;
        if (id >> 28 != 0xc || words > left) return 0;
        if ((id & 0xff) != out) { p += words * 4; left -= words; continue; }
        float sum = -(float)(mix_u32(p + 4) >> 16) / 100;
        for (uint32_t r = 0; r < refs; r++) {
            uint32_t ref = mix_u32(p + 12 + 4 * r);
            if (ref >> 28 != 3) continue;           /* the others are modifiers and distance laws */
            if ((ref >> 16 & 0xff) != map) return 0;
            const unsigned char *b = scrape_section(d, n, map, 3, &buses, &bleft);
            int found = 0;
            for (uint32_t k = 0; b && k < buses; k++) {
                if (bleft < 2) return 0;
                uint32_t bid = mix_u32(b), bw = 2 + (bid >> 16 & 0xff);
                if (bid >> 28 != 0xd || bw > bleft) return 0;
                if ((bid & 0xff) == (ref & 0xff)) { sum -= (float)(mix_u32(b + 4) >> 16) / 100; found = 1; break; }
                b += bw * 4; bleft -= bw;
            }
            if (!found) return 0;
        }
        *db = sum;
        return sum >= -100 && sum <= 0;
    }
    return 0;
}
static int scrape_graph(SfxGame *g, SfxBank *bank)
{
    const unsigned char *d=bank->file;size_t n=bank->file_len;
    if (!d || n<0x40 || memcmp(d,"ABKC",4)) return 0;
    size_t list=mix_u32(d+0x34);
    if (list>n || n-list<32 || mix_u32(d+list)!=7) return 0;
    size_t target[7], slots[7];
    for (int i=0;i<7;i++) {
        size_t slot=mix_u32(d+list+4+4*i);
        if (slot>n || n-slot<4) return 0;
        slots[i]=slot;target[i]=mix_u32(d+slot);
    }
    TrsCurve volume,pitch,wp,wg;
    if (!trs_curve_parse(d,n,target[2],&volume) || !trs_curve_parse(d,n,target[3],&pitch) ||
        !trs_curve_parse(d,n,target[4],&wp) || !trs_curve_parse(d,n,target[5],&wg) ||
        wp.count!=10 || wg.count!=10 || slots[4]<0x40 || slots[5]<0x40 ||
        slots[4]>n-0x24 || slots[5]>n-0x24 ||
        target[6]>n || n-target[6]<12 || mix_u32(d+target[6])!=1) return 0;
    uint32_t pp=mix_u32(d+slots[4]-0x40), pr=mix_u32(d+slots[4]+0x20);
    uint32_t gp=mix_u32(d+slots[5]-0x40), gr=mix_u32(d+slots[5]+0x20);
    if (!pp || !pr || !gp || !gr || pp>10000 || pr>10000 || gp>10000 || gr>10000 ||
        g->rate>384000) return 0;
    unsigned id=mix_u32(d+target[6]+8);
    if (!id || id>(unsigned)bank->count ||
        !sfx_clip_from_bank(&g->scrape,bank,(int)id-1)) return 0;
    g->scrape_volume=volume;g->scrape_pitch=pitch;
    g->scrape_wander_pitch=wp;g->scrape_wander_gain=wg;
    g->wander_pitch.period=(uint32_t)((uint64_t)g->rate*pp/1000);
    g->wander_pitch.ramp=(uint32_t)((uint64_t)g->rate*pr/1000);
    g->wander_gain.period=(uint32_t)((uint64_t)g->rate*gp/1000);
    g->wander_gain.ramp=(uint32_t)((uint64_t)g->rate*gr/1000);
    return g->wander_pitch.period && g->wander_pitch.ramp && g->wander_gain.period && g->wander_gain.ramp;
}

/* Map 5, output 1 binds controller port 9 to a voice-slot attenuation.
 * Invalid/missing maps leave the synthetic fallback available. */
static int scrape_mix_parse(const unsigned char *d, size_t n, float *gain)
{
    float db;
    if (!d || n<0x28 || !scrape_output_db(d,n,5,1,&db)) return 0;
    size_t base=mix_u32(d+0x24);
    if (base>n || n-base<24) return 0;
    size_t at=mix_u32(d+base+20);
    if (at>n-base) return 0;
    size_t pos=base+at;
    while (pos<=n && n-pos>=4) {
        uint32_t record=mix_u32(d+pos), count=record&15u;
        if (record>>28!=0xe || (record>>16&255)!=5 || (size_t)count>(n-pos-4)/4) return 0;
        if ((record>>8&15)==1) {
            for (unsigned i=0;i<count;i++) {
                uint32_t slot=mix_u32(d+pos+4+i*4);
                if (slot>>28!=0xe) return 0;
                if ((slot>>16&255)==9) {
                    float value=powf(10.0f,db/20.0f+(float)(int16_t)slot/2000.0f);
                    if (!isfinite(value) || value<0 || value>1) return 0;
                    *gain=value;return 1;
                }
            }
            return 0;
        }
        pos+=4*(count+1);
    }
    return 0;
}
static int load_scrape_mix(SfxGame *g, const char *root)
{
    char path[1024];
    if (snprintf(path,sizeof path,"%s/SOUND/MIXMAPS/MAPOUTPUT.mxb",root)>=(int)sizeof path) return 0;
    FILE *f=n2_data_fopen(path,"rb");if (!f) return 0;
    if (fseek(f,0,SEEK_END)) { fclose(f);return 0; }
    long len=ftell(f);
    if (len<64 || len>1024*1024 || fseek(f,0,SEEK_SET)) { fclose(f);return 0; }
    unsigned char *data=malloc((size_t)len);
    if (!data) { fclose(f);return 0; }
    int ok=fread(data,1,(size_t)len,f)==(size_t)len && scrape_mix_parse(data,(size_t)len,&g->scrape_static_gain);
    free(data);fclose(f);return ok;
}

static unsigned le16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t le32(const unsigned char *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }

/* Read event definitions from the installed game data. */
static int load_events(SfxGame *g, const char *root)
{
    char path[1024]; unsigned char header[8], event[20], layer[16];
    if (snprintf(path, sizeof path, "%s/GLOBAL/InGameCommon.bun", root) >= (int)sizeof path) return 0;
    FILE *f = n2_data_fopen(path, "rb");
    if (!f) return 0;
    if (fseek(f,0,SEEK_END)) { fclose(f); return 0; }
    long end=ftell(f);
    if (end<0 || fseek(f,0,SEEK_SET)) { fclose(f); return 0; }
    int count = 0, ok = 1; size_t got;
    while ((got=fread(header, 1, 8, f)) == 8) {
        uint32_t type = le32(header), size = le32(header + 4);
        long at=ftell(f);
        if (at<0 || at>end || size>(uint64_t)(end-at) || size>64u*1024u*1024u) { ok=0; break; }
        if (type != 0x8003b500u) {
            if (fseek(f, (long)size, SEEK_CUR)) { ok = 0; break; }
            continue;
        }
        uint32_t remain = size;
        while (remain) {
            if (remain < 36 || fread(header, 1, 8, f) != 8 || le32(header) != 0x3b502u || le32(header + 4) != 20 ||
                fread(event, 1, 20, f) != 20 || fread(header, 1, 8, f) != 8) { ok = 0; break; }
            remain -= 36;
            unsigned id = le16(event + 6), kind = event[8], n = event[9];
            uint32_t bytes = le32(header + 4);
            if (le32(header) != 0x3b503u || n > SFG_EVENT_LAYERS || bytes != n * 16u || bytes > remain ||
                (kind == 0 && (id >= SFG_EVENTS || g->event[id].valid))) { ok = 0; break; }
            SfgEvent parsed = {0}; parsed.name_hash=le32(event); parsed.volume = le16(event + 4); parsed.count = (uint8_t)n; parsed.valid = 1;
            for (unsigned i = 0; i < n; i++) {
                if (fread(layer, 1, 16, f) != 16) { ok = 0; break; }
                SfgLayer *l = &parsed.layer[i];
                l->sample = layer[0]; l->bank = layer[1]; l->gain = (uint16_t)le16(layer + 2);
                l->pitch = (uint16_t)le16(layer + 4); l->delay = (uint16_t)le16(layer + 6);
                l->angle = (uint16_t)le16(layer + 8); l->gain_variance = (uint16_t)le16(layer + 10);
                l->pitch_variance = (int16_t)le16(layer + 12); l->flags[0] = layer[14]; l->flags[1] = layer[15];
            }
            if (!ok) break;
            remain -= bytes;
            if (kind == 0) { g->event[id] = parsed; count++; }
        }
        if (!ok) break;
    }
    if (ferror(f) || (got!=0 && got!=8)) ok = 0;
    fclose(f);
    if (!ok || count != SFG_EVENTS) { memset(g->event, 0, sizeof g->event); return 0; }
    return 1;
}

static void builtin_rules(SfxGame *g)
{
    for (int t=0;t<4;t++) for (int v=0;v<4;v++)
        g->landing_event[t][v]=-1;
    for (int first=0;first+32<=SFG_EVENTS;first++) {
        int good=1;
        for (int f=0;f<2 && good;f++) {
            int previous=0;
            for (int t=0;t<4 && good;t++) {
                int start=first+f*16+t*4, layers=0;
                for (int v=0;v<4;v++) {
                    const SfgEvent *e=&g->event[start+v];
                    if (!e->valid || !e->count || (v && e->name_hash!=g->event[start].name_hash+(unsigned)v)) {
                        good=0;break;
                    }
                    layers+=e->count;
                }
                if (!good || (t && layers<previous)) { good=0;break; }
                previous=layers;
                if (start>0 && g->event[start-1].valid &&
                    g->event[start-1].name_hash+1u==g->event[start].name_hash) good=0;
                if (start+4<SFG_EVENTS && g->event[start+4].valid &&
                    g->event[start+3].name_hash+1u==g->event[start+4].name_hash) good=0;
            }
        }
        if (good) {
            for (int t=0;t<4;t++) for (int v=0;v<4;v++)
                g->landing_event[t][v]=first+t*4+v;
            return;
        }
    }
    /* A differently authored or incomplete bundle still gets a bounded
     * general impact, rather than inventing a specialised object mapping. */
    for (int i=0;i<SFG_EVENTS;i++) if (g->event[i].valid && g->event[i].count) {
        for (int t=0;t<4;t++) for (int v=0;v<4;v++)
            g->landing_event[t][v]=i;
        break;
    }
}

SfxGame *sfg_create(const char *dataroot, uint32_t out_rate)
{
    SfxBank bank = {0};
    if (!dataroot || !out_rate) return NULL;
    SfxGame *g = (SfxGame *)calloc(1, sizeof *g);
    if (!g) return NULL;
    g->rate=out_rate; g->seed=0x5f3759dfu; g->scrape_seed=0x638d672fu;
    for (int i=0;i<SFG_MAX_IMPACTS;i++) g->sample_map[i]=-1;
    if (open_bank(&bank, dataroot, SFG_BANK_IMPACT)) {
        for (int i = 0; i < bank.count && i < SFG_MAX_IMPACTS; i++)
            if (sfx_clip_from_bank(&g->impact[g->count], &bank, i)) {
                g->sample_map[i]=g->count++;
                g->sample_gain[i]=fminf(1,bank.samples[i].sample_volume/127.0f);
            }
        sfx_bank_close(&bank);
    }
    if (open_bank(&bank,dataroot,SFG_BANK_SCRAPE)) {
        g->have_scrape=scrape_graph(g,&bank) && load_scrape_mix(g,dataroot);
        sfx_bank_close(&bank);
    }
    g->have_events=load_events(g,dataroot);
    builtin_rules(g);
    /* Clip assignments are inferred from the banks' lengths and loop shapes. */
    if (open_bank(&bank, dataroot, SFG_BANK_SKID)) {
        g->have_skid = sfx_clip_from_bank(&g->skid, &bank, 0);
        sfx_bank_close(&bank);
    }
    if (open_bank(&bank, dataroot, SFG_BANK_ROAD)) {
        g->have_road = sfx_clip_from_bank(&g->road, &bank, 4);
        sfx_bank_close(&bank);
    }
    if (open_bank(&bank, dataroot, SFG_BANK_SHIFT)) {
        g->have_shift = sfx_clip_from_bank(&g->up, &bank, 0) &&
                        sfx_clip_from_bank(&g->down, &bank, 1);
        sfx_bank_close(&bank);
    }
    if (sfg_groups(g)) {
        g->effects = sfx_player_create(out_rate);
        g->tires = sfx_player_create(out_rate);
    }
    if (!g->effects || !g->tires) { sfg_destroy(g); return NULL; }
    return g;
}

void sfg_destroy(SfxGame *g)
{
    if (!g) return;
    sfx_player_destroy(g->effects);  /* voices borrow the clips */
    sfx_player_destroy(g->tires);
    for (int i = 0; i < g->count; i++) sfx_clip_free(&g->impact[i]);
    sfx_clip_free(&g->skid); sfx_clip_free(&g->road);
    sfx_clip_free(&g->up); sfx_clip_free(&g->down); sfx_clip_free(&g->scrape);
    free(g);
}

unsigned sfg_groups(const SfxGame *g) {
    return g ? (g->count ? SFG_HAS_IMPACT : 0u) | (g->have_skid ? SFG_HAS_SKID : 0u) |
               (g->have_road ? SFG_HAS_ROAD : 0u) | (g->have_shift ? SFG_HAS_SHIFT : 0u) | (g->have_scrape ? SFG_HAS_SCRAPE : 0u) : 0u;
}
int sfg_clip_count(const SfxGame *g) { return g ? g->count : 0; }

static float clamp01(float x)
{
    return !(x > 0) ? 0 : x > 1 ? 1 : x;
}

void sfg_scrape(SfxGame *g, float level, float gain) {
    if (g) { g->scrape_level=(int)(127*clamp01(level))/127.0f; g->scrape_gain=clamp01(gain); }
}

int sfg_wall_class(float dot) { return fabsf(dot) > .707f ? 4 : 5; }

static unsigned collision_random(SfxGame *g, unsigned limit)
{
    if (!limit) return 0;
    unsigned r=g->seed%limit, x=g->seed^0x1d872b41u, y=(x>>5)^x;
    g->seed=(y<<27)^y^x;
    return r;
}

int sfg_collision(SfxGame *g, int cls, float momentum)
{
    if (!g || !g->have_events || !isfinite(momentum) || momentum<=0 || cls<0 || cls>5 || cls==2) return 0;
    unsigned v=g->variant[cls]%4; int id=-1;
    if (cls==3) {
        float m=momentum*.5f;
        int tier=m<2?0:m<8?1:m<16?2:3;
        id=g->landing_event[tier][v];
    } else {
        int base=cls==0?6:cls==1?22:cls==4?38:54;
        float full=cls==0?54:cls==1?7.5f:cls==4?60:24;
        int tier=(int)(4*sqrtf(fminf(1,momentum/full)));
        if (tier>3) tier=3;
        id=base+4*tier+(int)v;
    }
    if (id<0 || id>=SFG_EVENTS || !g->event[id].valid || !g->event[id].count) return 0;
    SfgEvent *ev=&g->event[id]; unsigned free_count=0;
    for (int i=0;i<SFG_PENDING;i++) free_count+=!g->pending[i].used;
    if (free_count<ev->count) return 0;
    for (int i=0;i<ev->count;i++) {
        SfgLayer *l=&ev->layer[i];
        if (l->bank || l->sample>=SFG_MAX_IMPACTS || g->sample_map[l->sample]<0) return 0;
    }
    g->variant[cls]++;
    int parent_gain=(17000*(int)ev->volume)>>15;
    for (int i=0;i<ev->count;i++) {
        SfgLayer *l=&ev->layer[i];
        int gain=(int)l->gain-(int)collision_random(g,l->gain_variance);
        int pv=l->pitch_variance; if (pv<0) pv=-pv;
        int pitch=(int)l->pitch-(int)collision_random(g,(unsigned)pv);
        gain=(int)(((int64_t)parent_gain*gain)>>15);
        if (gain<0) gain=0;
        if (gain>32767) gain=32767;
        if (pitch<0) pitch=0;
        if (pitch>8192) pitch=8192;
        unsigned delay=l->delay>4000?4000:l->delay;
        for (int j=0;j<SFG_PENDING;j++) if (!g->pending[j].used) {
            SfgPending *p=&g->pending[j];
            p->frames=(uint32_t)((uint64_t)(delay+30u)*g->rate/1000u);
            p->sample=(uint8_t)g->sample_map[l->sample];
            p->gain=(gain/32767.0f)*g->sample_gain[l->sample];
            p->pitch=pitch/4096.0f; p->used=1; break;
        }
    }
    return 1;
}

void sfg_contacts_begin(SfxGame *g, float dt)
{
    if (!g || !isfinite(dt) || dt<0) return;
    for (int i=0;i<SFG_PAIRS;i++) if (g->pair[i].used) {
        g->pair[i].age+=dt;
        if (g->pair[i].age>.25f) g->pair[i].used=0;
    }
}

int sfg_contact(SfxGame *g, uint64_t key, int cls, float momentum)
{
    if (!g || !g->have_events) return -1;
    int free_slot=-1;
    for (int i=0;i<SFG_PAIRS;i++) {
        if (g->pair[i].used && g->pair[i].key==key) { g->pair[i].age=0; return 0; }
        if (!g->pair[i].used && free_slot<0) free_slot=i;
    }
    if (!(momentum>0)) return 0;
    if (free_slot<0 || !sfg_collision(g,cls,momentum)) return -1;
    g->pair[free_slot]=(SfgPair){key,0,1};
    return 1;
}

static unsigned scrape_rand(SfxGame *g)
{
    uint32_t x=g->scrape_seed;x^=x<<13;x^=x>>17;x^=x<<5;g->scrape_seed=x;return x;
}
static float wander_pick(SfxGame *g, SfgWander *w, const TrsCurve *curve)
{
    if (!w->remaining) {
        for (int i=0;i<10;i++) w->bag[i]=(uint8_t)i;
        for (int i=9;i>0;i--) {
            unsigned j=scrape_rand(g)%(unsigned)(i+1);
            uint8_t t=w->bag[i];w->bag[i]=w->bag[j];w->bag[j]=t;
        }
        w->remaining=10;
    }
    return trs_curve(curve,(float)w->bag[--w->remaining]);
}
static float wander_value(const SfgWander *w)
{
    float t=fminf(1.0f,(float)w->ramp_elapsed/(float)w->ramp);
    return w->from+(w->target-w->from)*t;
}
static void wander_start(SfxGame *g, SfgWander *w, const TrsCurve *curve)
{
    w->elapsed=w->ramp_elapsed=w->remaining=0;
    w->from=wander_pick(g,w,curve);w->target=wander_pick(g,w,curve);
}
static void wander_advance(SfxGame *g, SfgWander *w, const TrsCurve *curve, unsigned frames)
{
    w->elapsed+=frames;
    if (w->ramp_elapsed<w->ramp) {
        uint32_t left=w->ramp-w->ramp_elapsed;
        w->ramp_elapsed+=frames<left?frames:left;
    }
    if (w->elapsed>=w->period) {
        w->elapsed-=w->period;w->from=wander_value(w);
        w->target=wander_pick(g,w,curve);w->ramp_elapsed=0;
    }
}

void sfg_render(SfxGame *g, const SfgInput *in, int16_t *out, int n)
{
    if (!g || !in || !out || n <= 0) return;
    float master = clamp01(in->master);
    float sfx_volume = clamp01(in->sfx_volume), tire_volume = clamp01(in->tire_volume);
    if (!master) {
        sfx_stop_all(g->effects); sfx_stop_all(g->tires); g->last_gear = in->gear;
        g->vskid = g->vroad = g->skid_quiet = 0;
        memset(g->pending,0,sizeof g->pending); return;
    }
    if (!sfx_volume) { sfx_stop_all(g->effects); memset(g->pending,0,sizeof g->pending); }
    if (sfx_volume && g->count && in->hit > 0) {
        /* Cycle through decodable clips without inventing material or severity
         * assignments. Preserve recorded pitch; cap peak gain at .4. */
        sfx_play(g->effects, &g->impact[g->next],
                 .4f * clamp01(in->hit / .45f), 1.0f, 0);
        g->next = (g->next + 1) % g->count;
    }
    if (g->have_scrape && sfx_volume) {
        if (g->scrape_gain>0 && !sfx_active(g->effects,g->vscrape)) {
            g->vscrape=sfx_play(g->effects,&g->scrape,0,1,1);
            if (g->vscrape) { wander_start(g,&g->wander_pitch,&g->scrape_wander_pitch); wander_start(g,&g->wander_gain,&g->scrape_wander_gain); }
        } else if (g->scrape_gain<=0 && sfx_active(g->effects,g->vscrape)) {
            sfx_stop(g->effects,g->vscrape); g->vscrape=0;
        }
    }
    if (g->have_skid) {
        float s = clamp01(in->skid / .35f);
        if (s > .02f) {
            if (!sfx_active(g->tires, g->vskid)) g->vskid = sfx_play(g->tires, &g->skid, 0, 1, 1);
            sfx_set(g->tires, g->vskid, in->skid_gain * .707f * s, .9f + .2f * s);
            g->skid_quiet = 0;
        } else if (sfx_active(g->tires, g->vskid)) {
            if (g->skid_quiet++ == 0) sfx_set(g->tires, g->vskid, 0, 1);
            else { sfx_stop(g->tires, g->vskid); g->vskid = g->skid_quiet = 0; }
        }
    }
    if (g->have_road) {
        float r = clamp01(in->road / .35f);
        if (!sfx_active(g->tires, g->vroad)) g->vroad = sfx_play(g->tires, &g->road, 0, 1, 1);
        sfx_set(g->tires, g->vroad, in->road_gain * .707f * r,
                .75f + .5f * clamp01(in->speed / 78.0f));
    }
    if (sfx_volume && g->have_shift && in->gear > 0 && g->last_gear > 0 && in->gear != g->last_gear)
        sfx_play(g->effects, in->gear > g->last_gear ? &g->up : &g->down,
                 (.45f * 11000.0f / 32768.0f), 1, 0);
    g->last_gear = in->gear;
    sfx_mix_s16_gain(g->tires, out, n, master * tire_volume);
    int offset=0;
    while (offset<n) {
        unsigned span=(unsigned)(n-offset);
        for (int i=0;i<SFG_PENDING;i++) if (g->pending[i].used) {
            SfgPending *p=&g->pending[i];
            if (!p->frames) { sfx_play(g->effects,&g->impact[p->sample],p->gain,p->pitch,0); p->used=0; }
            else if (p->frames<span) span=p->frames;
        }
        if (sfx_active(g->effects,g->vscrape)) {
            SfgWander *wp=&g->wander_pitch,*wg=&g->wander_gain;
            if (span>64) span=64;
            if (span>wp->period-wp->elapsed) span=wp->period-wp->elapsed;
            if (span>wg->period-wg->elapsed) span=wg->period-wg->elapsed;
            float graph=g->scrape_level*127;
            float volume=clamp01(trs_curve(&g->scrape_volume,graph)/32767.0f);
            float gain=clamp01(wander_value(wg)/32767.0f);
            float pitch=(trs_curve(&g->scrape_pitch,graph)+wander_value(wp))/4096.0f;
            sfx_set(g->effects,g->vscrape,g->scrape_gain*g->scrape_static_gain*volume*gain,pitch);
        }
        sfx_mix_s16_gain(g->effects,out+offset,(int)span,master*sfx_volume);
        if (sfx_active(g->effects,g->vscrape)) {
            wander_advance(g,&g->wander_pitch,&g->scrape_wander_pitch,span);
            wander_advance(g,&g->wander_gain,&g->scrape_wander_gain,span);
        }
        for (int i=0;i<SFG_PENDING;i++) if (g->pending[i].used) g->pending[i].frames-=span;
        offset+=(int)span;
    }
}
