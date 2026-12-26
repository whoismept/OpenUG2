#ifndef ROAD_SECTORS_H
#define ROAD_SECTORS_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    float x, y;
} RoadSegment;
typedef struct {
    uint16_t id;
    float min_x, min_y, max_x, max_y;
    size_t first_segment, segment_count;
} RoadSector;
typedef struct {
    RoadSector *sectors;
    RoadSegment *segments;
    size_t sector_count, segment_count;
} RoadSectors;

/* Parse a complete 0x34121 chunk, including its eight-byte header.
 * On success the caller owns the returned arrays; free with road_sectors_free.
 * The output must be empty on entry. Returns zero on malformed data or OOM. */
int road_sectors_parse(RoadSectors *out, const void *chunk, size_t size);
void road_sectors_free(RoadSectors *roads);
#endif
