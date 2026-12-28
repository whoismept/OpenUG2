/* The neighbourhood zones and their announcement: an invented file, and the installed one when a data folder is given. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "neighbourhoods.h"
static unsigned char d[1024]; static long n;
static void zone(uint32_t kind, uint32_t code, float x0, float y0, float x1, float y1) {
    unsigned char *r = d + n; uint16_t points = 4, size = 68 + 32; float box[4] = {x0, y0, x1, y1}, xy[8] = {x0,y0, x1,y0, x1,y1, x0,y1};
    memset(r, 0, size); memcpy(r, &kind, 4); memcpy(r + 32, box, 16); memcpy(r + 48, &code, 4); memcpy(r + 64, &points, 2); memcpy(r + 66, &size, 2);
    memcpy(r + 68, xy, 32); n += size;
}
static int drive(Neighbourhoods *z, float x, float y, int ticks) { int said = -1; while (ticks--) { int s = neighbourhoods_step(z, x, y); if (s >= 0) { assert(said < 0); said = s; } } return said; }
int main(int argc, char **argv) {
    n = 8; zone(5, 0, 0, 0, 9, 9); zone(17, neighbourhood_hash("STADIUM"), 0, 0, 100, 100); zone(17, 0, 100, 0, 200, 100); zone(17, 12345, 300, 0, 400, 100);
    uint32_t tag = 0x3414a, size = (uint32_t)(n - 8); memcpy(d, &tag, 4); memcpy(d + 4, &size, 4);
    Neighbourhoods z; assert(neighbourhoods_parse(&z, d, n) == 2 && z.zone[0].name == 9 && z.zone[1].name == 0);
    assert(drive(&z, 50, 50, 100) < 0);                 /* where it starts */
    assert(drive(&z, 101, 50, NEIGHBOURHOOD_TICKS - 1) < 0 && drive(&z, 99, 50, 5) < 0);   /* a wheel over the border */
    assert(drive(&z, 150, 50, 200) == 0 && drive(&z, 250, 50, 100) < 0 && drive(&z, 150, 50, 100) < 0);
    assert(drive(&z, 50, 50, 100) == 9);
    neighbourhoods_leave(&z); assert(drive(&z, 150, 50, 100) < 0);
    for (long cut = 0; cut < n; cut++) { Neighbourhoods c; assert(neighbourhoods_parse(&c, d, cut) <= 2); }
    assert(!neighbourhoods_parse(&z, NULL, 0) && drive(&z, 50, 50, 100) < 0);
    if (argc > 1) {
        char path[1024]; snprintf(path, sizeof path, "%s/TRACKS/ROUTESL4RA/PathsFreeRoam.bin", argv[1]);
        FILE *f = fopen(path, "rb"); if (!f) { puts("SKIP: no game data"); return 0; }
        fseek(f, 0, SEEK_END); long len = ftell(f); rewind(f); unsigned char *all = malloc((size_t)len);
        assert(all && fread(all, 1, (size_t)len, f) == (size_t)len); fclose(f);
        assert(neighbourhoods_parse(&z, all, len) == NEIGHBOURHOODS); free(all);
        unsigned names = 0; for (int i = 0; i < z.n; i++) names |= 1u << z.zone[i].name;
        assert(names == (1u << NEIGHBOURHOODS) - 1);      /* each name once */
    }
    puts("neighbourhoods ok"); return 0;
}
