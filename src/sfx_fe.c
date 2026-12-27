/* Menu interaction samples, with inferred roles. */
#include "sfx_fe.h"

#include "sfx_bank.h"
#include "sfx_play.h"

#include <stdio.h>
#include <stdlib.h>

#define SFXFE_BANK_COMMON "SOUND/GLOBAL/FE_COMMON_MB.abk"

/* Menu role choices are inferred from measured duration, level and timbre.
 * The GPS connected binding is established separately from those choices. */
enum { ROLE_NAV, ROLE_ACCEPT, ROLE_BACK, ROLE_DENIED, ROLE_GPS_CONNECTED, ROLE_COUNT };
static const int role_index[ROLE_COUNT] = { 14, 9, 8, 13, 17 };
/* The connected event uses common-bank selector 18 (scanner index 17). */
/* Playback gains and debounce windows are listening-policy choices. */
static const float role_gain[ROLE_COUNT] = { 0.55f, 0.60f, 0.60f, 0.85f, 1.0f };
/* Debounce per role, milliseconds. */
static const int role_debounce_ms[ROLE_COUNT] = { 70, 120, 120, 250, 0 };

static const int event_role[SFX_FE_EVENT_COUNT] = {
    ROLE_NAV, ROLE_ACCEPT, ROLE_BACK, ROLE_DENIED, ROLE_GPS_CONNECTED
};

struct SfxFe {
    SfxClip clip[ROLE_COUNT];
    int role_ok[ROLE_COUNT];
    struct SfxPlayer *mix;
    float volume;
    uint32_t rate;
    int q[SFX_FE_QUEUE];
    unsigned q_head;                    /* consumer (audio thread) */
    unsigned q_tail;                    /* producer (game thread) */
    unsigned dropped;
    float since_ms[ROLE_COUNT];                  /* audio-thread only: ms since the role last fired */
    int voice[ROLE_COUNT];                       /* audio-thread only: last handle per role */
};

static int open_bank(SfxBank *b, const char *root, const char *rel) {
    char path[1024];
    if (snprintf(path, sizeof path, "%s/%s", root, rel) >= (int)sizeof path) return 0;
    if (!sfx_bank_open_file(b, path)) return 0;
    return 1;
}

SfxFe *sfx_fe_create(const char *dataroot, uint32_t out_rate) {
    if (!dataroot || !out_rate) return NULL;
    SfxFe *m = (SfxFe *)calloc(1, sizeof *m);
    if (!m) return NULL;
    SfxBank bank = {0};
    int have = open_bank(&bank, dataroot, SFXFE_BANK_COMMON);
    for (int r = 0; r < ROLE_COUNT; r++) {
        m->role_ok[r] = have && sfx_clip_from_bank(&m->clip[r], &bank, role_index[r]);
    }
    sfx_bank_close(&bank);
    if (!m->role_ok[ROLE_NAV] && !m->role_ok[ROLE_ACCEPT] && !m->role_ok[ROLE_BACK] &&
        !m->role_ok[ROLE_DENIED] && !m->role_ok[ROLE_GPS_CONNECTED]) {
        sfx_fe_destroy(m);                                       /* nothing playable: stay silent */
        return NULL;
    }
    m->mix = sfx_player_create(out_rate);
    if (!m->mix) { sfx_fe_destroy(m); return NULL; }
    m->volume = 1.0f;
    m->rate = out_rate;
    for (int r = 0; r < ROLE_COUNT; r++) m->since_ms[r] = 1e9f;  /* every role may fire at once */
    return m;
}

void sfx_fe_destroy(SfxFe *m) {
    if (!m) return;
    if (m->mix) sfx_stop_all(m->mix);                            /* voices before their clips */
    for (int r = 0; r < ROLE_COUNT; r++) sfx_clip_free(&m->clip[r]);
    sfx_player_destroy(m->mix);
    free(m);
}

void sfx_fe_set_volume(SfxFe *m, float volume) {
    if (!m) return;
    if (!(volume >= 0.0f)) volume = 0.0f;                        /* NaN and negatives -> silent */
    m->volume = volume > 1.0f ? 1.0f : volume;
}

int sfx_fe_event(SfxFe *m, int event) {
    if (!m || event < 0 || event >= SFX_FE_EVENT_COUNT) return 0;
    unsigned next = (m->q_tail + 1) % SFX_FE_QUEUE;
    if (next == m->q_head) { m->dropped++; return 0; }           /* full: drop the newest */
    m->q[m->q_tail] = event;
    m->q_tail = next;
    return 1;
}

void sfx_fe_render(SfxFe *m, int16_t *out, int n) {
    if (!m || !out || n <= 0) return;
    float frame_ms = 1000.0f * (float)n / (float)m->rate;              /* output frames to milliseconds */
    float vol = m->volume;
    if (!(vol > 0.0f)) {                                         /* muted: nothing queues or plays */
        sfx_stop_all(m->mix);
        while (m->q_head != m->q_tail) {
            m->q_head = (m->q_head + 1) % SFX_FE_QUEUE;
            m->dropped++;
        }
    } else {
        int oneshots = 0;
        for (int r = 0; r < ROLE_COUNT; r++) {
            if (m->voice[r]) sfx_set(m->mix, m->voice[r], role_gain[r] * vol, 1.0f);
            if (m->role_ok[r] && m->voice[r] && sfx_active(m->mix, m->voice[r]))
                oneshots++;
        }
        while (m->q_head != m->q_tail) {                         /* single consumer drains all */
            int event = m->q[m->q_head];
            m->q_head = (m->q_head + 1) % SFX_FE_QUEUE;
            int r = event_role[event];
            if (!m->role_ok[r]) continue;
            if (m->since_ms[r] < role_debounce_ms[r]) { m->dropped++; continue; }
            if (oneshots) { sfx_stop_all(m->mix); oneshots = 0; }
            float g = role_gain[r] * vol;
            int v = sfx_play(m->mix, &m->clip[r], g > 1.0f ? 1.0f : g, 1.0f, 0);
            if (v) { m->voice[r] = v; m->since_ms[r] = 0.0f; oneshots++; }
        }
    }
    sfx_mix_s16(m->mix, out, n);
    for (int r = 0; r < ROLE_COUNT; r++)
        if (m->since_ms[r] < 1e8f) m->since_ms[r] += frame_ms;
}

unsigned sfx_fe_dropped(const SfxFe *m) { return m ? m->dropped : 0; }
int sfx_fe_voices(const SfxFe *m) {
    if (!m) return 0;
    int n = 0;
    for (int r = 0; r < ROLE_COUNT; r++)
        if (m->role_ok[r] && sfx_active(m->mix, m->voice[r])) n++;
    return n;
}
int sfx_fe_event_voice(const SfxFe *m, int event) {
    if (!m || event < 0 || event >= SFX_FE_EVENT_COUNT) return -1;
    int r = event_role[event];
    return m->role_ok[r] ? role_index[r] : -1;
}
