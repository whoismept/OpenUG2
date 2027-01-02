#ifndef OPENUG2_GPS_GUIDE_H
#define OPENUG2_GPS_GUIDE_H
#include "world.h"
#include "hud.h"

typedef struct GpsGuide GpsGuide;
/* Missing road data or a worker failure leaves the existing world router in use. */
/* Captures resolve the request before drawing, preserving deterministic shots. */
GpsGuide *gps_guide_create(const char *tracks_root, int capture);
void gps_guide_free(GpsGuide *g);
/* The place nearest by open roads, on the roads the arrow follows; the nearest as the crow
 * flies when none can be reached. -1 without places. Solved at once, a few milliseconds. */
int gps_guide_nearest(const GpsGuide *g, const World *w, const float from[2], const float (*to)[2], int n);
void gps_guide_cancel(GpsGuide *g, DbgState *d);
/* Consume the existing destination mailbox, update/retry the route, then sample
 * the arrow. The worker only reads its own road network, never World or DbgState. */
void gps_guide_tick(GpsGuide *g, const World *w, DbgState *d,
                    const float car[3], float speed_mps, float dt);
void gps_guide_hud(const GpsGuide *g, HudState *s);
/* One event on entering the connected display, suppressed during races. */
int gps_guide_connected_event(GpsGuide *g, int racing);
#endif
