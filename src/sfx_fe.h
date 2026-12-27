/* Menu sound event vocabulary and playback. */
#ifndef OPENUG2_SFX_FE_H
#define OPENUG2_SFX_FE_H

#include <stdint.h>

typedef struct SfxFe SfxFe;

/* Playback event vocabulary. The host maps GUI notifications to these values. */
enum {
    SFX_FE_MOVE,
    SFX_FE_ACCEPT,
    SFX_FE_BACK,
    SFX_FE_ERROR,
    SFX_FE_GPS_CONNECTED,
    SFX_FE_EVENT_COUNT
};

#define SFX_FE_QUEUE 16    /* pending events; overflow drops the NEWEST (a stuck key loses a blip, not audio) */

/* Loads the common menu bank, returning NULL when no interaction can play.
 * All operations, including events, setters and queries, must be serialized
 * against render by the host. No internal threads or synchronization. */
SfxFe *sfx_fe_create(const char *dataroot, uint32_t out_rate);
void sfx_fe_destroy(SfxFe *m);
/* Master times effects gain, clamped to 0..1; negative / NaN mute. */
void sfx_fe_set_volume(SfxFe *m, float volume);
/* Bounded queue; newest event is dropped on overflow. */
int sfx_fe_event(SfxFe *m, int event);
/* Adds mono s16 samples at the creation rate; no allocation or file I/O.
 * Muting stops active voices and drains pending events. Different interactions
 * interrupt the previous click; repeats obey per-role debounce. */
void sfx_fe_render(SfxFe *m, int16_t *out, int n);

unsigned sfx_fe_dropped(const SfxFe *m);    /* ring-full + debounce drops (tests/telemetry) */
int sfx_fe_voices(const SfxFe *m);          /* voices currently playing (tests) */
int sfx_fe_event_voice(const SfxFe *m, int event);  /* mapped clip index, -1 = silent event */

#endif
