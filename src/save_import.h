/* save_import.h -- start an OpenUG2 career from a save of the original PC game.
 *
 * Reads the bank balance and the bought cars. Everything else in the save stays untouched: race
 * results (the meaning of their state values is not known), stage, installed parts and paint.
 * The save is only read. Its container and checksums are checked by st_container_parse.
 * Places in the 54 930-byte profile payload and their sources: docs/PROVENANCE.md, CAR-14. */
#ifndef OPENUG2_SAVE_IMPORT_H
#define OPENUG2_SAVE_IMPORT_H

#include <errno.h>
#include "career.h"
#include "garage.h"
#include "settings.h"

#define SAVE_IMPORT_CARS 5
enum {   /* payload offsets: file offset - 36 */
    SAVE_IMPORT_BANK = 0xA146,
    SAVE_IMPORT_CAR = 0x5844, SAVE_IMPORT_CAR_SIZE = 0x7F2,
    SAVE_IMPORT_CAR_ID = 0x1C, SAVE_IMPORT_CAR_BOUGHT = 0x431
};

typedef struct {
    int64_t money;
    int ncars;
    uint32_t car[SAVE_IMPORT_CARS];   /* hashed folder names, without doubles */
} SaveImport;

static uint32_t save_import_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The game files' name hash, in upper case like the car folders. */
static uint32_t save_import_hash(const char *s) {
    uint32_t h = 0xFFFFFFFFu;
    for (; *s; s++) h = h * 33u + (uint32_t)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
    return h;
}

/* 1 when the bytes are a valid save of the known version. */
static int save_import_parse(const uint8_t *d, size_t n, SaveImport *out) {
    StContainerView v;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (st_container_parse(d, n, &v) != ST_OK || v.size_a != 8 || v.size_b != ST_PAYLOAD_SIZE ||
        save_import_u32(v.a) != ST_PROFILE_VERSION || save_import_u32(v.a + 4) != ST_PAYLOAD_SIZE) return 0;
    uint32_t bank = save_import_u32(v.b + SAVE_IMPORT_BANK);
    if (bank > 0x7FFFFFFFu) return 0;
    out->money = bank;
    for (int i = 0; i < SAVE_IMPORT_CARS; i++) {
        const uint8_t *r = v.b + SAVE_IMPORT_CAR + i * SAVE_IMPORT_CAR_SIZE;
        uint32_t id = save_import_u32(r + SAVE_IMPORT_CAR_ID);
        int known = 0;
        for (int k = 0; k < out->ncars; k++) known |= out->car[k] == id;
        if (r[SAVE_IMPORT_CAR_BOUGHT] == 1 && id && !known) out->car[out->ncars++] = id;
    }
    return 1;
}

/* 0 only when there is certainly no such file: one that cannot be opened may still hold a career. */
static int save_import_exists(const char *path) {
    errno = 0;
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return 1; }
    return errno != ENOENT;
}

/* Writes new career and garage files. NULL when done, else the reason; then nothing was written.
 * cars: the installed car folders. *missing: bought cars that are not among them. */
static const char *save_import_run(const char *save, const char *career_file, const char *garage_file,
                                   char (*cars)[64], int ncars, SaveImport *in, int *missing) {
    static Career c; static Garage g;
    *missing = 0;
    if (save_import_exists(career_file) || save_import_exists(garage_file))
        return "there is already a career; move career.sav and garage.sav away first";
    FILE *f = fopen(save, "rb");
    if (!f) return "the file cannot be opened";
    static uint8_t bytes[ST_PROFILE_FILE_SIZE + 1];
    size_t n = fread(bytes, 1, sizeof bytes, f);
    fclose(f);
    if (!save_import_parse(bytes, n, in)) return "this is not a valid save of the PC game";
    career_new(&c); garage_new(&g);
    c.money = in->money;
    for (int i = 0; i < in->ncars; i++) {
        char key[80] = "";
        int k = 0;
        while (k < ncars && save_import_hash(cars[k]) != in->car[i]) k++;
        if (k < ncars) snprintf(key, sizeof key, "CAR/%s", cars[k]);
        if (k == ncars || !garage_name_ok(cars[k]) || !career_grant(&c, key)) { ++*missing; continue; }
        if (!g.current[0]) snprintf(g.current, sizeof g.current, "%.31s", cars[k]);
    }
    if (!c.nowned) return "none of its cars is installed";
    /* The career first: it holds the money and the cars. If the import is cut off before the garage is
     * written, everything imported is there and only the choice of the first car is missing. */
    if (!career_save(&c, career_file)) return "the career cannot be written";
    if (!garage_save(&g, garage_file)) { remove(career_file); return "the garage cannot be written"; }
    return NULL;
}

#endif
