/* audio.c — OpenUG2 Audio module implementation. */
#include "audio.h"
#include <assert.h>
#include <math.h>
#include "music_player.h"
#include <ctype.h>
#include "sfx_game.h"
#include <dirent.h>
#include <stdio.h>
#include "mix_levels.h"
#include <stdlib.h>
#include "sfx_fe.h"
#include "gui_nav.h"
#include <string.h>
#include "engine_voice.h"
#include "car_sounds_host.h"

typedef struct { void (*fill)(void *, int16_t *, int); void *user; } AudioCallbackSlot;
static AudioCallbackSlot audio_source, audio_music, audio_menu;
static int engine_paused;


/* band center RPMs (idle / powerband / scream) */
static const float ENG_CENTER[3] = { 1500.0f, 4000.0f, 7000.0f };
/* 4-cyl 4-stroke: 2 firing events per rev -> fundamental = rpm/60*2 */
#define ENG_FIRE_HZ(rpm) ((rpm) / 60.0f * 2.0f)

EngineSynthState g_engine = {
    .current_rpm = ENG_IDLE_RPM, .target_rpm = ENG_IDLE_RPM,
    .load = 0.0f, .current_load = 0.0f, .master_volume = 0.0f,
    .bands = { { ENG_FIRE_HZ(1500.0f), 0, 0 },
               { ENG_FIRE_HZ(4000.0f), 0, 0 },
               { ENG_FIRE_HZ(7000.0f), 0, 0 } },
};
volatile float g_road_vol = 0.0f;
volatile float g_road_mps = 0.0f;
volatile int g_sfx_gear = 0;
volatile float g_vol_master = 1.0f, g_vol_engine = 1.0f, g_vol_tire = 1.0f, g_vol_sfx = 1.0f;
volatile float g_hit = 0.0f;
volatile float g_skid = 0.0f;
volatile float g_scrape = 0.0f;

/* Race clips are decoded before publication and detached before destruction. */
static SfxGame *race_sounds;
static SDL_AudioDeviceID race_device;
#ifdef AUDIO_DRIVING_SOUNDS
static unsigned race_features = 1u;
#else
static unsigned race_features;
#endif
#ifdef AUDIO_CRASH_SOUNDS
static void audio_contacts_reset(void);
#endif
static MixLevels race_levels = MIX_LEVELS_BUILTIN;

static MixLevels audio_read_mix_levels(const char *root) {
    MixLevels levels = MIX_LEVELS_BUILTIN;
    char path[1024];
    if (!root) return levels;
    int len = snprintf(path, sizeof path, "%s/SOUND/MIXMAPS/MAPOUTPUT.mxb", root);
    if (len < 0 || len >= (int)sizeof path) return levels;
    FILE *f = fopen(path, "rb");
    if (f) {
        unsigned char data[65536];
        size_t n = fread(data, 1, sizeof data, f);
        if (!ferror(f) && feof(f)) mix_levels_parse(data, n, &levels);
        fclose(f);
    }
    return levels;
}

void audio_race_start(SDL_AudioDeviceID device, const char *root) {
    car_audio_start(device, root);
    if (!device || race_device) return;
    SfxGame *sounds = sfg_create(root, 44100);
    if (!sounds) return;
    MixLevels levels = MIX_LEVELS_BUILTIN;
    if (race_features & 1u) levels = audio_read_mix_levels(root);
    SDL_LockAudioDevice(device);
#ifdef AUDIO_CRASH_SOUNDS
    race_features |= 2u;
    audio_contacts_reset();
#endif
    race_levels = levels;
    race_sounds = sounds;
    race_device = device;
    SDL_UnlockAudioDevice(device);
}

static void rival_sounds_stop(SDL_AudioDeviceID device);
void audio_race_stop(void) {
    rival_sounds_stop(car_audio_device);
    car_audio_stop();
    if (!race_device) return;
    SDL_LockAudioDevice(race_device);
    SfxGame *sounds = race_sounds;
#ifdef AUDIO_CRASH_SOUNDS
    audio_contacts_reset();
#endif
    race_sounds = NULL;
    SDL_UnlockAudioDevice(race_device);
    race_device = 0;
    sfg_destroy(sounds);
}

void audio_wall_contact(float inward_mps,float tangent_mps,float dt) {
    static float cooldown=0;
    cooldown=fmaxf(0,cooldown-fmaxf(0,dt));
    g_scrape=inward_mps>0.001f ? .06f*fminf(1,fmaxf(0,tangent_mps)/12) : 0;
    /* Small, repeated engine impulses against a wall are friction, not crashes. */
    if(inward_mps>2.5f && cooldown<=0) {
        g_hit=fmaxf(g_hit,fminf(.45f,(inward_mps-2.5f)*.025f));
        cooldown=.18f;
    }
}

typedef struct { uint64_t key; float quiet; int used, fired; } AudioContactLife;
static AudioContactLife contact_life[64];
static float contact_scrape, contact_quiet;

static void audio_contacts_reset(void) {
    memset(contact_life,0,sizeof contact_life);
    contact_scrape=contact_quiet=0;
    g_hit=g_scrape=0;
}


void audio_contacts(SDL_AudioDeviceID device, const AudioContact *contacts, int count,
                    float scrape, float dt) {
    if (!(dt>0) || !isfinite(dt) || count<0 || (count && !contacts)) return;
    if (device) SDL_LockAudioDevice(device);
    sfg_contacts_begin(race_sounds,dt);
    for (int i=0;i<64;i++) if (contact_life[i].used) {
        contact_life[i].quiet+=dt;
        if (contact_life[i].quiet>.25f) contact_life[i].used=0;
    }
    for (int i=0;i<count;i++) {
        const AudioContact *c=contacts+i; int slot=-1,empty=-1;
        for (int k=0;k<64;k++) {
            if (contact_life[k].used && contact_life[k].key==c->key) { slot=k; break; }
            if (!contact_life[k].used && empty<0) empty=k;
        }
        if (slot<0 && empty>=0) { slot=empty; contact_life[slot]=(AudioContactLife){.key=c->key,.used=1}; }
        int result=sfg_contact(race_sounds,c->key,c->kind,c->momentum);
        if (slot>=0) {
            AudioContactLife *life=&contact_life[slot]; life->quiet=0;
            if ((result>0 || (result<0 && c->fallback>0)) && !life->fired) {
                if (result<0 && c->fallback>g_hit) g_hit=c->fallback;
                life->fired=1;
            }
        } else if (result<0 && c->fallback>g_hit) g_hit=c->fallback;
    }
    if (scrape>0) { contact_scrape=scrape; contact_quiet=0; }
    else contact_quiet+=dt;
    float fade=contact_quiet<=.25f?1:fmaxf(0,1-(contact_quiet-.25f)/.1f);
    sfg_scrape(race_sounds,contact_scrape/30.0f,contact_scrape>0?fade:0);
    g_scrape=.06f*fminf(1,fmaxf(0,contact_scrape)/12)*fade;
    if (device) SDL_UnlockAudioDevice(device);
}

/* piecewise-linear crossfade: full L at/below C_L, full H at/above C_H */
void eng_band_weights(float rpm, float w[3]) {
    w[0] = w[1] = w[2] = 0.0f;
    if (rpm <= ENG_CENTER[0])      w[0] = 1.0f;
    else if (rpm < ENG_CENTER[1]) {
        float t = (rpm - ENG_CENTER[0]) / (ENG_CENTER[1] - ENG_CENTER[0]);
        w[0] = 1.0f - t; w[1] = t;
    } else if (rpm < ENG_CENTER[2]) {
        float t = (rpm - ENG_CENTER[1]) / (ENG_CENTER[2] - ENG_CENTER[1]);
        w[1] = 1.0f - t; w[2] = t;
    } else                         w[2] = 1.0f;
}

void audio_attach_sink(SDL_AudioDeviceID device, const AudioSink *sink) {
    if (!device) return;
    SDL_LockAudioDevice(device);
    audio_source.fill = sink ? sink->fill : NULL;
    audio_source.user = sink ? sink->user : NULL;
    car_audio_clear();
    SDL_UnlockAudioDevice(device);
}

/* 6-speed gearbox: rpm-per-speed ratios (index 1..6; [0] unused). Scaled so
 * 6th at full speed_frac sits just under redline (1000 + 25*272 = 7800). */
static const float ENG_GEAR_RATIO[7] = { 0, 130, 82, 56, 41, 32, 25 };
#define ENG_RATIO_SCALE (6800.0f / 25.0f)

void eng_gearbox_step(float speed_frac, float throttle, float dt,
                      int *gear, float *shift_t) {
    if (*gear < 1) *gear = 1;        /* the revving start leaves neutral, which no speed gets out of */
    if (*gear > ENG_GEARS) *gear = ENG_GEARS;
    if (*shift_t > 0.0f) {           /* clutch window: cut load, revs sag */
        *shift_t -= dt;
        g_engine.load = 0.0f;
        g_engine.target_rpm += (ENG_IDLE_RPM - g_engine.target_rpm) * 0.18f;
        return;
    }
    float rpm = ENG_IDLE_RPM + speed_frac * ENG_GEAR_RATIO[*gear] * ENG_RATIO_SCALE;
    if (rpm > ENG_UPSHIFT_RPM && *gear < ENG_GEARS) {
        (*gear)++; *shift_t = ENG_SHIFT_S; return;
    }
    if (rpm < ENG_DOWNSHIFT_RPM && *gear > 1) {
        (*gear)--; *shift_t = ENG_SHIFT_S; return;
    }
    if (rpm > ENG_REDLINE_RPM) rpm = ENG_REDLINE_RPM;
    g_engine.target_rpm = rpm;
    g_engine.load = throttle > 0.0f ? 1.0f : 0.0f;
}

/* Menu bus is independent of engine state and any future music hook. */
static SfxFe *menu_sounds;
static SDL_AudioDeviceID menu_device;
static float menu_gain = 1.0f;

static void menu_event(void *user, int event) {
    static const int map[] = { SFX_FE_MOVE, SFX_FE_ACCEPT, SFX_FE_BACK, SFX_FE_ERROR };
    (void)user;
    if (!menu_device || event < 0 || event >= (int)(sizeof map / sizeof *map)) return;
    SDL_LockAudioDevice(menu_device);
    sfx_fe_event(menu_sounds, map[event]);
    SDL_UnlockAudioDevice(menu_device);
}

#include "gps_signal_audio.h"

static void audio_render_menu(void *user, int16_t *out, int frames) {
    (void)user;
    sfx_fe_set_volume(menu_sounds, menu_gain * g_vol_master * g_vol_sfx);
    sfx_fe_render(menu_sounds, out, frames);
}

void audio_menu_start(SDL_AudioDeviceID device, const char *root) {
    if (!device || menu_device) return;
    SfxFe *sounds = sfx_fe_create(root, 44100); /* audio_init requests an exact format */
    if (!sounds) return;
    SDL_LockAudioDevice(device);
    menu_sounds = sounds;
    audio_menu = (AudioCallbackSlot){audio_render_menu, NULL};
    menu_gain = 1.0f;
    menu_device = device;
    SDL_UnlockAudioDevice(device);
    gui_nav_set_hook(menu_event, NULL);
}

void audio_menu_volume(float gain) {
    if (!menu_device) return;
    SDL_LockAudioDevice(menu_device);
    menu_gain = !(gain >= 0.0f) ? 0.0f : gain > 1.0f ? 1.0f : gain;
    SDL_UnlockAudioDevice(menu_device);
}

void audio_pause(SDL_AudioDeviceID device, int paused) {
    car_audio_pause(device, paused);
    if (!device) return;
    if (device != menu_device) { SDL_PauseAudioDevice(device, paused); return; }
    SDL_LockAudioDevice(device);
    engine_paused = paused;
    SDL_UnlockAudioDevice(device);
}

void audio_menu_stop(void) {
    if (!menu_device) return;
    gui_nav_set_hook(NULL, NULL);
    SDL_LockAudioDevice(menu_device);
    SfxFe *sounds = menu_sounds;
    audio_menu = (AudioCallbackSlot){0};
    menu_sounds = NULL;
    SDL_UnlockAudioDevice(menu_device);
    menu_device = 0;
    sfx_fe_destroy(sounds);
}

/* per-band harmonic recipe: {multiple of the fundamental, amplitude} pairs.
 * low = lumpy idle (sub + fundamental), mid = growl, high = scream. */
typedef struct { float mult, amp; } Harm;
static const Harm ENG_HARM[3][4] = {
    { {0.5f,0.35f}, {1,0.80f}, {2,0.25f}, {3,0.10f} },
    { {1,0.45f},    {2,0.65f}, {3,0.40f}, {4,0.20f} },
    { {2,0.35f},    {3,0.55f}, {4,0.45f}, {6,0.30f} },
};

static void audio_render_music(void *user, int16_t *out, int frames) {
    music_player_render(user, out, frames);
}
void audio_set_music(SDL_AudioDeviceID device, MusicPlayer *music)
{
    if (!device) return;
    SDL_LockAudioDevice(device);
    audio_music = (AudioCallbackSlot){music ? audio_render_music : NULL, music};
    SDL_UnlockAudioDevice(device);
}

static unsigned g_rng = 22222;
static float frand(void) { g_rng = g_rng*1664525u + 1013904223u; return (int)(g_rng>>9)/4194304.0f - 1.0f; }

/* auxiliary acoustics (audio-thread state): turbo whine, blow-off valve,
 * overrun exhaust pops */
typedef struct {
    float turbo_phase;
    float hiload;            /* recent-max load, ~150ms decay */
    float bov_env, bov_hp;   /* blow-off hiss envelope + highpass state */
    float pop_env, pop_lp;   /* backfire envelope + lowpass (thump) state */
    float pop_timer;
} AuxAudio;
static AuxAudio g_aux;

/* ---- Ginsu sample bank (.abk) loading ----
 * ABKC header: bank offset u32 @+0x18, bank size u32 @+0x24. The bank ("BNKl")
 * holds PT ("platform") headers: TLV of (tag u8, len u8, value big-endian) —
 * 0x84 sample rate, 0x85 sample count, 0x88 data offset (bank-relative).
 * Stream data = EA-XA mono ADPCM: 15-byte frames (header: coef index high
 * nibble, shift low nibble; 28 nibbles) mixed with 0xEE-marked frames =
 * predictor reseed (2x s16be @+1) + 28 uncompressed s16be samples @+5.
 * All of this was derived from the data and cross-validated: decode is
 * exact at every resync frame and loops come out ~perfectly periodic. */

static const int EAXA_C1[4] = { 0, 240, 460, 392 };
static const int EAXA_C2[4] = { 0, 0, -208, -220 };
static int s16be(const unsigned char *p) { int v = (p[0] << 8) | p[1]; return v > 32767 ? v - 65536 : v; }

static void eaxa_decode(const unsigned char *d, int16_t *out, uint32_t nsamp) {
    int prev = 0, prev2 = 0; uint32_t n = 0;
    while (n < nsamp) {
        if (d[0] == 0xEE) {                       /* uncompressed + reseed */
            uint32_t take = nsamp - n < 28 ? nsamp - n : 28;
            for (uint32_t k = 0; k < take; k++) out[n+k] = (int16_t)s16be(d + 5 + 2*k);
            n += take;
            prev = s16be(d + 1); prev2 = s16be(d + 3);
            d += 61;
        } else {
            int ci = d[0] >> 4, shift = 20 - (d[0] & 15);
            for (int b = 1; b < 15 && n < nsamp; b++) {
                for (int hi = 1; hi >= 0 && n < nsamp; hi--) {
                    int nib = hi ? d[b] >> 4 : d[b] & 15;
                    if (nib > 7) nib -= 16;
                    /* same signed-nibble shift UB as xas_decode: multiply by
                       2^shift instead. shift is 5..20 here, so 1<<shift and
                       the product (|nib| <= 8) both stay well inside int. */
                    int s = ((nib * (1 << shift)) + prev*EAXA_C1[ci] + prev2*EAXA_C2[ci] + 0x80) >> 8;
                    if (s > 32767) s = 32767; if (s < -32768) s = -32768;
                    prev2 = prev; prev = s;
                    out[n++] = (int16_t)s;
                }
            }
            d += 15;
        }
    }
}

/* fundamental of a loop by normalized autocorrelation (halving refinement
 * avoids locking onto a multiple of the true period) */
static float loop_base_freq(const int16_t *s, uint32_t n, float rate) {
    double mean = 0; for (uint32_t i = 0; i < n; i++) mean += s[i]; mean /= n;
    int best_lag = 0; double best_r = 0;
    for (int lag = 40; lag < 1500 && (uint32_t)lag < n/2; lag += 2) {
        double num = 0, den = 0;
        for (uint32_t k = 0; k + lag < n; k += 8) {
            double a = s[k] - mean, b = s[k+lag] - mean;
            num += a * b; den += a * a;
        }
        double r = den > 0 ? num / den : 0;
        if (r > best_r) { best_r = r; best_lag = lag; }
    }
    if (!best_lag) return 0;
    for (;;) {   /* prefer the fundamental over its multiples */
        int half = best_lag / 2;
        if (half < 40) break;
        double num = 0, den = 0;
        for (uint32_t k = 0; k + half < n; k += 8) {
            double a = s[k] - mean, b = s[k+half] - mean;
            num += a * b; den += a * a;
        }
        if (den <= 0 || num/den < 0.9 * best_r) break;
        best_lag = half;
    }
    return rate / (float)best_lag;
}

static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24; }

/* ---- Gnsu20 native sweep loading (SOUND/ENGINE/GIN_*.gin) ----
 * Header: "Gnsu20", f32 rpm_min/rpm_max @+0x08, u32 n1/n2/total/rate @+0x10.
 * Then (n1+1) u32 sample positions at evenly spaced RPMs (the rpm->position
 * curve; descending for decel recordings), (n2+1) u32 cycle-aligned grain
 * points, then EA-XAS v0 audio: 0x13-byte frames of 32 samples. Frame
 * header u32 LE packs coef index (bits 0-3), hist2 (bits 4-15, as
 * s16 & 0xFFF0), shift (16-19), hist1 (20-31, as s16 & 0xFFF0); both
 * history samples are OUTPUT, so every frame decodes independently.
 * Validated: local fundamental at each rpm marker == rpm/60 Hz.
 * (Frame layout confirmed against vgmstream's ea_xas_decoder.c, used as a
 * format reference like Nikki/OpenNFSTools — no code copied.) */

static void xas_decode(const unsigned char *d, int16_t *out, uint32_t nsamp) {
    uint32_t n = 0;
    while (n < nsamp) {
        uint32_t h = rd32(d);
        int ci = h & 15, shift = (h >> 16) & 15;
        float p2 = (int16_t)(h & 0xFFF0), p1 = (int16_t)((h >> 16) & 0xFFF0);
        out[n++] = (int16_t)p2;
        if (n < nsamp) out[n++] = (int16_t)p1;
        static const float XC1[4] = { 0.0f, 0.9375f, 1.796875f, 1.53125f };
        static const float XC2[4] = { 0.0f, 0.0f, -0.8125f, -0.859375f };
        for (int b = 4; b < 19 && n < nsamp; b++) {
            for (int hi = 1; hi >= 0 && n < nsamp; hi--) {
                int nib = hi ? d[b] >> 4 : d[b] & 15;
                if (nib > 7) nib -= 16;
                /* nib is signed (-8..7): left-shifting it is UB in C even
                   though every real target just sign-extends. Multiplying
                   by 2^12 first gives the identical bit pattern without the
                   UB; the right shift that follows stays on an already-
                   nonnegative-shifted value's implementation-defined (not
                   undefined) arithmetic shift, same as before. */
                float s = (float)((nib * 4096) >> shift) + p1*XC1[ci] + p2*XC2[ci];
                if (s > 32767.0f) s = 32767.0f; if (s < -32768.0f) s = -32768.0f;
                p2 = p1; p1 = s;
                out[n++] = (int16_t)s;
            }
        }
        d += 0x13;
    }
}

static void free_sweep(GinsuSweep *s) {
    free(s->samples); free(s->rpm_pos); free(s->grain);
    memset(s, 0, sizeof *s);
}

static int gin_load(const char *path, GinsuSweep *s) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = (unsigned char *)malloc((size_t)len);
    if (!d || fread(d, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(d); return 0; }
    fclose(f);
    if (len < 0x20 || memcmp(d, "Gnsu20", 6) != 0) { free(d); return 0; }
    memcpy(&s->rpm_min, d + 8, 4); memcpy(&s->rpm_max, d + 12, 4);
    s->n_rpm = (int)rd32(d + 0x10); s->n_grain = (int)rd32(d + 0x14);
    s->total_samples = rd32(d + 0x18); s->sample_rate = rd32(d + 0x1c);
    long data0 = 0x20 + 4L*(s->n_rpm + 1) + 4L*(s->n_grain + 1);
    long nfr = (long)((s->total_samples + 31) / 32);
    if (s->n_rpm < 2 || s->n_grain < 2 || s->total_samples < 4096 ||
        data0 + nfr*0x13 > len) { free(d); return 0; }
    s->rpm_pos = (uint32_t *)malloc(4u*(s->n_rpm + 1));
    s->grain   = (uint32_t *)malloc(4u*(s->n_grain + 1));
    s->samples = (int16_t *)malloc((size_t)s->total_samples * 2);
    if (!s->rpm_pos || !s->grain || !s->samples) { free_sweep(s); free(d); return 0; }
    for (int i = 0; i <= s->n_rpm; i++)   s->rpm_pos[i] = rd32(d + 0x20 + 4*i);
    for (int i = 0; i <= s->n_grain; i++) s->grain[i]   = rd32(d + 0x20 + 4*(s->n_rpm+1) + 4*i);
    xas_decode(d + data0, s->samples, s->total_samples);
    free(d);
    return 1;
}

/* rpm at a sample position, from the sweep's marker curve (works for the
 * descending decel curves too) */
static float gin_rpm_at(const GinsuSweep *s, float pos) {
    float step = (s->rpm_max - s->rpm_min) / (float)s->n_rpm;
    for (int i = 0; i < s->n_rpm; i++) {
        float a = (float)s->rpm_pos[i], b = (float)s->rpm_pos[i+1];
        if ((pos >= a && pos <= b) || (pos >= b && pos <= a)) {
            float t = (b != a) ? (pos - a) / (b - a) : 0.0f;
            return s->rpm_min + ((float)i + t) * step;
        }
    }
    return pos <= (float)s->rpm_pos[0] ? s->rpm_min : s->rpm_max;
}

/* sample position for an rpm (clamped to the sweep's range) */
static float gin_pos_at(const GinsuSweep *s, float rpm) {
    float t = (rpm - s->rpm_min) / (s->rpm_max - s->rpm_min);
    if (t < 0) t = 0; if (t > 1) t = 1;
    float fi = t * (float)s->n_rpm;
    int i = (int)fi; if (i >= s->n_rpm) i = s->n_rpm - 1;
    return (float)s->rpm_pos[i] + (fi - (float)i) *
           ((float)s->rpm_pos[i+1] - (float)s->rpm_pos[i]);
}

static void gin_close(Ginsu20State *g) {
    if (g->has_gin_data) {
        free_sweep(&g->accel_sweep);
        if (!g->decel_is_alias) free_sweep(&g->decel_sweep);
    }
    memset(g, 0, sizeof *g);
}
/* A car's recordings on and off the throttle; of several the shortest name. Returns how many, 0 for none. */
static int gin_open(const char *dataroot, const char *carname, Ginsu20State *g) {
    char dirp[512];
    memset(g, 0, sizeof *g);
    snprintf(dirp, sizeof dirp, "%s/SOUND/ENGINE", dataroot);
    DIR *dir = opendir(dirp);
    if (!dir) return 0;
    char best[2][256] = { "", "" };            /* [0]=accel, [1]=decel */
    struct dirent *e;
    while ((e = readdir(dir)))
        for (int dcl = 0; dcl < 2; dcl++)
            if (strlen(e->d_name) < sizeof best[0] && engine_voice_match(carname, e->d_name, dcl) &&
                (!best[dcl][0] || strlen(e->d_name) < strlen(best[dcl])))
                snprintf(best[dcl], sizeof best[dcl], "%s", e->d_name);
    closedir(dir);
    if (!best[0][0]) return 0;
    char path[800];
    snprintf(path, sizeof path, "%s/%s", dirp, best[0]);
    if (!gin_load(path, &g->accel_sweep)) return 0;
    int n = 1;
    if (best[1][0]) {
        snprintf(path, sizeof path, "%s/%s", dirp, best[1]);
        if (gin_load(path, &g->decel_sweep)) n = 2;
    }
    if (n == 1) { g->decel_sweep = g->accel_sweep; g->decel_is_alias = 1; }
    for (int a = 0; a < 2; a++) {   /* same indexing as the callback: 1=accel */
        GinsuSweep *sw = a ? &g->accel_sweep : &g->decel_sweep;
        g->play_cursor[a] = (float)sw->grain[0];
        g->grain_rpm[a] = gin_rpm_at(sw,
            0.5f*((float)sw->grain[0] + (float)sw->grain[1]));
        if (g->grain_rpm[a] < 1.0f) g->grain_rpm[a] = sw->rpm_min;
    }
    g->has_gin_data = 1;
    return n;
}
int audio_load_ginsu_sweeps(const char *dataroot, const char *carname) {
    gin_close(&g_engine.gin);
    return gin_open(dataroot, carname, &g_engine.gin);
}
void audio_player_car(SDL_AudioDeviceID device, const char *dataroot, const char *carname) {
    Ginsu20State fresh;
    int n = gin_open(dataroot, carname, &fresh);
    if (device) SDL_LockAudioDevice(device);
    Ginsu20State old = g_engine.gin;
    g_engine.gin = fresh;
    if (!n) audio_load_engine_bank(dataroot, audio_bank_for_car(carname));
    if (device) SDL_UnlockAudioDevice(device);
    gin_close(&old);
}

#define ENG_NBANKS 41   /* SOUND/ENGINE/CAR_00..CAR_40 in the retail data */

int audio_bank_for_car(const char *carname) {
    unsigned h = 5381;   /* djb2 of the car folder name -> stable per-car voice */
    for (const char *c = carname; *c; c++) h = h*33u + (unsigned char)*c;
    return (int)(h % ENG_NBANKS);
}

static void free_band(AudioSampleBand *sb) {
    free(sb->samples); memset(sb, 0, sizeof *sb);
}

int audio_load_engine_bank(const char *dataroot, int carbank) {
    for (int b = 0; b < 3; b++) { free_band(&g_engine.accel_bands[b]); free_band(&g_engine.decel_bands[b]); }
    free_band(&g_engine.idle_band);
    g_engine.sample_mode = 0;
    char path[512];
    snprintf(path, sizeof path, "%s/SOUND/ENGINE/CAR_%02d_ENG_MB_SPU.abk", dataroot, carbank);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = (unsigned char *)malloc((size_t)len);
    if (!d || fread(d, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(d); return 0; }
    fclose(f);
    if (len < 0x40 || memcmp(d, "ABKC", 4) != 0) { free(d); return 0; }
    long boff = rd32(d + 0x18), bsize = rd32(d + 0x24);
    if (boff + bsize > len || memcmp(d + boff, "BNKl", 4) != 0) { free(d); return 0; }
    /* collect the PT headers from the bank TOC */
    struct { uint32_t off, count, rate; } st[16]; int nst = 0;
    for (long p = boff; p < boff + 0x800 - 4 && nst < 16; p++) {
        if (memcmp(d + p, "PT\0\0", 4) != 0) continue;
        uint32_t off = 0, count = 0, rate = 22050;
        long q = p + 4;
        while (q < p + 0x30) {
            int tag = d[q++];
            if (tag == 0xFF || tag == 0xFE) break;
            if (tag == 0xFD) continue;
            int nlen = d[q++]; uint32_t v = 0;
            for (int k = 0; k < nlen; k++) v = v << 8 | d[q++];
            if (tag == 0x84) rate = v;
            else if (tag == 0x85) count = v;
            else if (tag == 0x88) off = v;
        }
        if (count && off) { st[nst].off = off; st[nst].count = count; st[nst].rate = rate; nst++; }
        p += 0x20;
    }
    /* Ginsu engine bank layout: [0]=idle, [1..3]=accel L/M/H, [4..6]=decel
       L/M/H, [7]=high/whine. ponytail: idle+whine unused — fold them in when
       the 3+3 blend feels thin at the extremes. */
    if (nst < 7) { free(d); return 0; }
    int loaded = 0;
    for (int b = 0; b < 7; b++) {
        /* stream 0 = idle, 1..3 = accel L/M/H, 4..6 = decel L/M/H */
        AudioSampleBand *sb = b == 0 ? &g_engine.idle_band
                            : b < 4 ? &g_engine.accel_bands[b-1]
                                    : &g_engine.decel_bands[b-4];
        uint32_t si = (uint32_t)b;
        if (boff + st[si].off >= len) continue;
        sb->samples = (int16_t *)malloc(st[si].count * sizeof(int16_t));
        if (!sb->samples) continue;
        eaxa_decode(d + boff + st[si].off, sb->samples, st[si].count);
        sb->sample_count = st[si].count;
        sb->srate = (float)st[si].rate;
        sb->base_freq = loop_base_freq(sb->samples, sb->sample_count, sb->srate);
        sb->playback_index = 0; sb->volume = 0;
        loaded++;
    }
    free(d);
    g_engine.sample_mode = (loaded == 7);
    return g_engine.sample_mode ? loaded : 0;
}

/* One sample of an engine turning at `rpm` under `load` 0..1; `pitch` shifts it as a passing car's. */
static float gin_sample(Ginsu20State *g, float rpm, float load, float pitch) {
    float eng = 0;
    /* native Gnsu20 path: loop the cycle-aligned grain matching the
       current rpm, pitch-corrected by the grain's recorded rpm.
       When rpm moves >6% off the playing grain, a secondary cursor
       sprouts at the target grain and crossfades in over ~12ms
       (dual-grain interpolation — no staircase on fast sweeps).
       Accel/decel sweeps crossfade by load. */
    for (int a = 0; a < 2; a++) {
        GinsuSweep *sw = a ? &g->accel_sweep : &g->decel_sweep;
        float rate = (float)sw->sample_rate / 44100.0f;
        int j = g->grain_idx[a];
        if (g->play_cursor[a] >= (float)sw->grain[j+1])   /* loop own grain */
            g->play_cursor[a] -= (float)(sw->grain[j+1] - sw->grain[j]);
        if (g->play_cursor[a] < (float)sw->grain[j])
            g->play_cursor[a] = (float)sw->grain[j];
        if (!g->xf_on[a] &&
            fabsf(rpm - g->grain_rpm[a]) > 0.06f * g->grain_rpm[a]) {
            float pos = gin_pos_at(sw, rpm);
            int lo = 0, hi = sw->n_grain - 1;
            while (lo < hi) {
                int mid = (lo + hi) / 2;
                if (pos >= (float)sw->grain[mid+1]) lo = mid + 1; else hi = mid;
            }
            if (lo != j) {
                g->xf_on[a] = 1; g->xf_grain[a] = lo; g->xf_t[a] = 0.0f;
                g->xf_cursor[a] = (float)sw->grain[lo];
                g->xf_rpm[a] = gin_rpm_at(sw,
                    0.5f*((float)sw->grain[lo] + (float)sw->grain[lo+1]));
                if (g->xf_rpm[a] < 1.0f) g->xf_rpm[a] = sw->rpm_min;
            }
        }
        uint32_t i0 = (uint32_t)g->play_cursor[a];
        float fr = g->play_cursor[a] - (float)i0;
        float s = (sw->samples[i0]*(1.0f-fr) + sw->samples[i0+1]*fr) / 32768.0f;
        g->play_cursor[a] += (rpm / g->grain_rpm[a]) * rate * pitch;
        if (g->xf_on[a]) {
            int k = g->xf_grain[a];
            if (g->xf_cursor[a] >= (float)sw->grain[k+1])
                g->xf_cursor[a] -= (float)(sw->grain[k+1] - sw->grain[k]);
            uint32_t i1 = (uint32_t)g->xf_cursor[a];
            float f1 = g->xf_cursor[a] - (float)i1;
            float s2 = (sw->samples[i1]*(1.0f-f1) + sw->samples[i1+1]*f1) / 32768.0f;
            float t = g->xf_t[a];
            s = s*(1.0f-t) + s2*t;
            g->xf_cursor[a] += (rpm / g->xf_rpm[a]) * rate * pitch;
            g->xf_t[a] += 1.0f / (0.012f * 44100.0f);
            if (g->xf_t[a] >= 1.0f) {   /* promote secondary to primary */
                g->grain_idx[a] = k; g->play_cursor[a] = g->xf_cursor[a];
                g->grain_rpm[a] = g->xf_rpm[a]; g->xf_on[a] = 0;
            }
        }
        eng += s * (a ? load : 1.0f - load);
    }
    return eng * 0.55f;   /* sweeps are recorded near full scale */
}
#include "rival_sounds_host.h"

static void driving_audio_cb(void *ud, Uint8 *stream, int len) {
    if (engine_paused) { memset(stream, 0, (size_t)len); return; }
    (void)ud;
    static float hit = 0.0f, lp = 0.0f, hit_lp=0, scrape=0, scrape_lp=0;
    int16_t *out = (int16_t *)stream;
    int n = len / 2;                 /* mono S16 */
    static float hp = 0.0f; static double sq = 0.0;
    EngineSynthState *e = &g_engine;
    float target = e->target_rpm, load = e->load, master = e->master_volume;
    float road = g_road_vol, skid = g_skid, wall=g_scrape;
    float vol = g_vol_master, vol_eng = g_vol_engine, vol_tire = g_vol_tire, vol_sfx = g_vol_sfx;
    float new_hit = g_hit;
    unsigned groups = sfg_groups(race_sounds);
    if (groups & SFG_HAS_IMPACT) hit = g_hit = 0.0f;
    SfgInput effects = {.hit=new_hit, .master=vol, .sfx_volume=vol_sfx,
                        .tire_volume=(race_features & 1u) ? vol_tire : 0,
                        .skid=(race_features & 1u) ? skid : 0, .road=(race_features & 1u) ? road : 0,
                        .speed=g_road_mps, .gear=(race_features & 1u) ? g_sfx_gear : 0,
                        .skid_gain=race_levels.skid, .road_gain=race_levels.road};
    if ((race_features & 1u) && (groups & SFG_HAS_SKID)) skid = 0;
    if ((race_features & 1u) && (groups & SFG_HAS_ROAD)) road = 0;
    if ((race_features & 2u) && (groups & SFG_HAS_SCRAPE)) wall = 0;
    if (g_hit > hit) hit = g_hit; g_hit = 0.0f;   /* latch a new collision */
    for (int i = 0; i < n; i++) {
        /* engine inertia: revs chase the target (~110ms), load a bit faster */
        e->current_rpm  += (target - e->current_rpm)  * 0.0002f;
        e->current_load += (load   - e->current_load) * 0.0005f;
        float w[3]; eng_band_weights(e->current_rpm, w);
        float eng = 0.0f;
        if (e->gin.has_gin_data) {
            eng = gin_sample(&e->gin, e->current_rpm, e->current_load, 1) * master;
        } else if (e->sample_mode) {
            /* Ginsu path: idle loop below ~2200rpm, crossfading into the 3
               RPM-band loop pairs; accel vs decel crossfaded by load */
            float wi = (2200.0f - e->current_rpm) / 1200.0f;   /* 1 at idle, 0 by 2200 */
            if (wi < 0) wi = 0; if (wi > 1) wi = 1;
            AudioSampleBand *ib = &e->idle_band;
            ib->playback_index += (e->current_rpm / ENG_IDLE_RPM) * (ib->srate / 44100.0f);
            while (ib->playback_index >= (float)ib->sample_count)
                ib->playback_index -= (float)ib->sample_count;
            ib->volume = wi * master;
            if (ib->volume > 1e-4f) {
                uint32_t i0 = (uint32_t)ib->playback_index;
                uint32_t i1 = i0 + 1 < ib->sample_count ? i0 + 1 : 0;
                float fr = ib->playback_index - (float)i0;
                eng += (ib->samples[i0]*(1.0f-fr) + ib->samples[i1]*fr) / 32768.0f * ib->volume;
            }
            for (int b = 0; b < 3; b++) {
                float ratio = e->current_rpm / ENG_CENTER[b];
                for (int a = 0; a < 2; a++) {
                    AudioSampleBand *sb = a ? &e->accel_bands[b] : &e->decel_bands[b];
                    sb->playback_index += ratio * (sb->srate / 44100.0f);
                    while (sb->playback_index >= (float)sb->sample_count)
                        sb->playback_index -= (float)sb->sample_count;
                    sb->volume = w[b] * (1.0f - wi)
                               * (a ? e->current_load : 1.0f - e->current_load) * master;
                    if (sb->volume < 1e-4f) continue;
                    uint32_t i0 = (uint32_t)sb->playback_index;
                    uint32_t i1 = i0 + 1 < sb->sample_count ? i0 + 1 : 0;
                    float fr = sb->playback_index - (float)i0;
                    float s = (sb->samples[i0]*(1.0f-fr) + sb->samples[i1]*fr) / 32768.0f;
                    eng += s * sb->volume;
                }
            }
            eng *= 1.6f;   /* the game loops are quieter than full scale */
        } else {
            float fund = ENG_FIRE_HZ(e->current_rpm);
            for (int b = 0; b < 3; b++) {
                AudioBand *bd = &e->bands[b];
                /* pitch = base_freq * (rpm / center) == the shared fundamental */
                bd->phase += fund / 44100.0f; if (bd->phase >= 1.0f) bd->phase -= 1.0f;
                bd->volume = w[b] * (0.30f + 0.70f*e->current_load) * master;
                if (bd->volume < 1e-4f) continue;
                float s = 0.0f;
                for (int h = 0; h < 4; h++)
                    s += ENG_HARM[b][h].amp *
                         sinf(6.2831853f * ENG_HARM[b][h].mult * bd->phase);
                eng += s * bd->volume;
            }
            eng *= 0.6f;   /* mix gain: matches the old synth's loudness */
        }

        /* --- auxiliary acoustics, layered over any engine mode --- */
        {
            AuxAudio *x = &g_aux;
            float rf = e->current_rpm / ENG_REDLINE_RPM;
            float anz = frand();
            /* turbo whine: pitch and volume follow load * rpm */
            float tv = e->current_load * rf; if (tv > 1.0f) tv = 1.0f;
            x->turbo_phase += (1200.0f * (1.0f + 1.5f*rf)) / 44100.0f;
            if (x->turbo_phase >= 1.0f) x->turbo_phase -= 1.0f;
            eng += (sinf(6.2831853f*x->turbo_phase)*0.8f + anz*0.2f)
                 * tv * 0.045f * master;
            /* blow-off valve: boost vented on a sharp lift-off (load falls
               from >0.7 to <0.15 within the ~150ms hiload memory) */
            x->hiload -= 4.5f / 44100.0f;
            if (e->current_load > x->hiload) x->hiload = e->current_load;
            if (x->hiload > 0.7f && e->current_load < 0.15f && rf > 0.3f &&
                x->bov_env < 0.01f) { x->bov_env = 0.9f; x->hiload = 0.0f; }
            if (x->bov_env > 0.002f) {
                x->bov_hp += (anz - x->bov_hp) * 0.45f;   /* hissy top end */
                eng += (anz - x->bov_hp) * x->bov_env * 0.5f * master;
                x->bov_env *= 0.99975f;                   /* ~250ms tail */
            }
            /* overrun pops: high rpm + closed throttle, irregular intervals */
            if (e->current_rpm > 4000.0f && e->current_load < 0.05f) {
                x->pop_timer -= 1.0f / 44100.0f;
                if (x->pop_timer <= 0.0f) {
                    g_rng = g_rng*1664525u + 1013904223u;
                    x->pop_timer = 0.10f + (float)(g_rng >> 20 & 1023) / 1023.0f * 0.20f;
                    x->pop_env = 0.5f + (float)(g_rng >> 8 & 255) / 255.0f * 0.5f;
                }
            } else x->pop_timer = 0.12f;
            if (x->pop_env > 0.003f) {
                x->pop_lp += (anz - x->pop_lp) * 0.10f;   /* deep bang */
                eng += x->pop_lp * x->pop_env * 2.2f * master;
                x->pop_env *= 0.9992f;                    /* ~35ms transient */
            }
        }
        eng += rival_engines_sample();
        /* road/wind: low-passed white noise scaled by speed */
        float nz = frand();
        lp += (nz - lp) * 0.25f;
        float env = lp * road;
        /* tyre screech: high-passed noise + a squeal square wave while drifting */
        hp += (nz - hp) * 0.5f;
        sq += 920.0/44100.0; if (sq >= 1.0) sq -= 1.0;
        float scr = ((nz - hp)*0.7f + (sq < 0.5 ? 0.15f : -0.15f)) * skid;
        /* collision: short noise burst that decays */
        hit_lp+=(frand()-hit_lp)*.08f;
        float thud = hit_lp * hit; hit *= 0.9985f;
        scrape+=(wall-scrape)*.0005f;scrape_lp+=(nz-scrape_lp)*.03f;
        float s = (eng*vol_eng + (env + scr)*vol_tire + (thud*.8f + scrape_lp*scrape)*vol_sfx) * vol;
        int v = (int)(s * 11000.0f);
        if (v > 32767) v = 32767; if (v < -32768) v = -32768;
        out[i] = (int16_t)v;
    }
    car_audio_render(out, n, vol * vol_sfx);
    rival_nitro_render(out, n, vol * vol_sfx);
#ifdef AUDIO_RACE_SOUNDS
    sfg_render(race_sounds, &effects, out, n);
#endif
}

static void audio_cb(void *ud, Uint8 *stream, int len) {
    if (audio_source.fill) { audio_source.fill(audio_source.user, (int16_t *)stream, len / 2); return; }
    driving_audio_cb(ud, stream, len);
    if (audio_music.fill) audio_music.fill(audio_music.user, (int16_t *)stream, len / 2);
    if (audio_menu.fill) audio_menu.fill(audio_menu.user, (int16_t *)stream, len / 2);
}

/* asserts the crossfade math: pure bands at the centers, 50/50 at the
 * midpoints, and the weights always partition to 1. */
void audio_selftest(void) {
    g_hit=0;
    audio_wall_contact(20,4,1);
    assert(g_hit>.3f && g_scrape>0 && g_scrape<=.06f);
    g_hit=0;audio_wall_contact(20,4,1.0f/60);
    assert(g_hit==0); /* one sustained contact cannot restart a crash each tick */
    for(int i=0;i<60;i++)audio_wall_contact(.15f,2,1.0f/60);
    assert(g_hit==0 && g_scrape>0 && g_scrape<.02f);
    audio_wall_contact(.15f,0,1.0f/60);assert(g_scrape==0);
    audio_wall_contact(0,20,1.0f/60);assert(g_scrape==0);
    audio_wall_contact(20,4,1);assert(g_hit>.3f);
    audio_wall_contact(0,0,1);g_hit=0;
    float w[3];
    eng_band_weights(1000.0f, w); assert(w[0]==1.0f && w[1]==0.0f && w[2]==0.0f);
    eng_band_weights(1500.0f, w); assert(w[0]==1.0f);
    eng_band_weights(2750.0f, w); assert(fabsf(w[0]-0.5f)<1e-4f && fabsf(w[1]-0.5f)<1e-4f);
    eng_band_weights(4000.0f, w); assert(w[1]==1.0f);
    eng_band_weights(5500.0f, w); assert(fabsf(w[1]-0.5f)<1e-4f && fabsf(w[2]-0.5f)<1e-4f);
    eng_band_weights(8000.0f, w); assert(w[2]==1.0f && w[0]==0.0f);
    for (float r = 800.0f; r <= 8200.0f; r += 37.0f) {
        eng_band_weights(r, w);
        assert(fabsf(w[0]+w[1]+w[2]-1.0f) < 1e-4f);
    }
    /* gearbox: a 20s 0->top ramp must climb 1..6 with rpm in [idle, redline]
     * and no flapping; the way back down must land in 1st. */
    int gear = 1, maxg = 1; float st = 0.0f;
    for (int i = 0; i <= 1200; i++) {
        eng_gearbox_step(i/1200.0f, 1.0f, 1.0f/60.0f, &gear, &st);
        assert(gear >= 1 && gear <= ENG_GEARS);
        assert(g_engine.target_rpm >= ENG_IDLE_RPM - 1.0f &&
               g_engine.target_rpm <= ENG_REDLINE_RPM + 1.0f);
        if (gear > maxg) maxg = gear;
    }
    assert(maxg == ENG_GEARS);
    for (int i = 1200; i >= 0; i--)
        eng_gearbox_step(i/1200.0f, 0.0f, 1.0f/60.0f, &gear, &st);
    assert(gear == 1);
    gear = 0;
    for (int i = 0; i < 120; i++) eng_gearbox_step(.3f, 1.0f, 1.0f/60.0f, &gear, &st);
    assert(gear >= 1 && g_engine.target_rpm > ENG_IDLE_RPM * 1.5f);
    g_engine.target_rpm = ENG_IDLE_RPM; g_engine.load = 0.0f;   /* reset */
}

SDL_AudioDeviceID audio_init(void) {
    engine_paused = 0;
    SDL_AudioSpec want; SDL_memset(&want, 0, sizeof want);
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 1;
    want.samples = 1024; want.callback = audio_cb;
    SDL_AudioDeviceID adev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (adev) SDL_PauseAudioDevice(adev, 0);
    return adev;
}

void audio_profile_volumes(float master, float engine, float tire, float sfx) {
    g_vol_master = fminf(1, fmaxf(0, master)); g_vol_engine = fminf(1, fmaxf(0, engine));
    g_vol_tire = fminf(1, fmaxf(0, tire)); g_vol_sfx = fminf(1, fmaxf(0, sfx));
}
