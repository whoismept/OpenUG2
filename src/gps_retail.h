#ifndef GPS_RETAIL_H
#define GPS_RETAIL_H
#include "road_sectors.h"

typedef struct { float x, y, z; } GpsRetailPoint;
typedef struct { int16_t index[2], sector[2]; } GpsRetailConnection;
typedef struct {
    RoadSectors roads;
    GpsRetailConnection *connections;
    size_t connection_count;
} GpsRetailNetwork;
typedef struct {
    GpsRetailPoint *points;
    size_t count;
    float cost;
} GpsRetailRoute;
/* Load RoutesFreeRoam.bin (or RoutesAll.bin). Network and route outputs must be zero initialized. */
int gps_retail_load(GpsRetailNetwork *network, const char *path);
void gps_retail_free(GpsRetailNetwork *network);
void gps_retail_route_free(GpsRetailRoute *route);
/* Shortest XY-distance route; closed_count receives expanded sample count.
 * Mode is retained for existing callers; the road graph is undirected. */
int gps_retail_branch_search(const GpsRetailNetwork *network, GpsRetailPoint start,
                             GpsRetailPoint goal, int mode, GpsRetailRoute *out,
                             size_t *closed_count);
#endif
