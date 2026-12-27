#ifndef OPENUG2_GPS_SATELLITE_H
#define OPENUG2_GPS_SATELLITE_H

/* Search results and the display state are separate: an earlier failure stays
 * visible while a retry is pending. Zero initialization means no destination. */
enum { GPS_SAT_SEARCHING, GPS_SAT_UNABLE, GPS_SAT_NO_PATH,
       GPS_SAT_CONNECTED, GPS_SAT_INACTIVE };
enum { GPS_RESULT_NONE, GPS_RESULT_SEARCHING, GPS_RESULT_CONNECTED,
       GPS_RESULT_NO_PATH, GPS_RESULT_UNABLE };
typedef struct {
    int active, pending, result, connected_latch;
} GpsSatellite;

static inline void gps_satellite_clear(GpsSatellite *s) {
    *s=(GpsSatellite){0};
}
/* Replacement cancels the previous result. A busy search rejects duplicates. */
static inline int gps_satellite_request(GpsSatellite *s, int replacement) {
    if (replacement) gps_satellite_clear(s);
    if (s->pending) return 0;
    s->active=1; s->pending=1;
    return 1;
}
static inline void gps_satellite_complete(GpsSatellite *s, int result) {
    if (!s->active || !s->pending) return;
    s->pending=0;
    s->result=result;
}
/* Reaching the goal ends the route client, while the selected destination
 * remains on the map until the destination manager removes it. */
static inline void gps_satellite_arrive(GpsSatellite *s) {
    s->pending=0; s->result=GPS_RESULT_NONE;
}
static inline int gps_satellite_state(const GpsSatellite *s, int racing) {
    if (!s->active || racing) return GPS_SAT_INACTIVE;
    if (s->result==GPS_RESULT_NO_PATH) return GPS_SAT_NO_PATH;
    if (s->result==GPS_RESULT_UNABLE) return GPS_SAT_UNABLE;
    if (s->pending) return GPS_SAT_SEARCHING;
    if (s->result==GPS_RESULT_CONNECTED) return GPS_SAT_CONNECTED;
    return GPS_SAT_INACTIVE;
}
/* Return the one-shot connected event; callers can route it to the UI mixer. */
static inline int gps_satellite_connected_event(GpsSatellite *s, int racing) {
    int connected=gps_satellite_state(s,racing)==GPS_SAT_CONNECTED;
    int event=connected && !s->connected_latch;
    s->connected_latch=connected;
    return event;
}
static inline int gps_satellite_retry(const GpsSatellite *s, int racing) {
    return s->active && !s->pending && !racing &&
        (s->result==GPS_RESULT_NO_PATH || s->result==GPS_RESULT_UNABLE);
}
#endif
