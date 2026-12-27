#ifndef GPS_SIGNAL_HUD_TYPES_H
#define GPS_SIGNAL_HUD_TYPES_H
#include "ugui/ugui_bundle.h"
#include "ugui/ugui_fng.h"
typedef struct { UgPlayer player; UgProps props; } GpsHudAnimation;
typedef struct {
 UgFngPackage package; UgStrTab language;
 GpsHudAnimation status, selector[3], decoration[3];
 int dish, heading, message, circle[3], back[3];
 double clock;
} GpsHud;
#endif
