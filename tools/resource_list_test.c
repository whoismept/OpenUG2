/* The track and car lists come in name order whatever order the directory returns. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "resource.h"

static void touch(const char *path) { FILE *f = fopen(path, "wb"); assert(f && fclose(f) == 0); }

int main(void) {
    static const char *const names[] = { "M", "C", "Z", "A", "Q", "F", "B" };
    static const char *const sorted[] = { "A", "B", "C", "F", "M", "Q", "Z" };
    const char *root = "build/resource_list_fixture";
    char path[256], list[16][64], want[64];
    int n = (int)(sizeof names / sizeof names[0]), sel = -1;
    mkdir(root, 0755);
    snprintf(path, sizeof path, "%s/CARS", root); mkdir(path, 0755);
    for (int i = 0; i < n; i++) {
        snprintf(path, sizeof path, "%s/STREAM%s.BUN", root, names[i]); touch(path);
        snprintf(path, sizeof path, "%s/CARS/%s", root, names[i]); mkdir(path, 0755);
        snprintf(path, sizeof path, "%s/CARS/%s/GEOMETRY.BIN", root, names[i]); touch(path);
    }
    assert(res_list_tracks(root, list, 16, "STREAMF", &sel) == n && sel == 3);
    for (int i = 0; i < n; i++) { snprintf(want, sizeof want, "STREAM%s", sorted[i]); assert(!strcmp(list[i], want)); }
    sel = -1;
    assert(res_list_cars(root, list, 16, "B", &sel) == n && sel == 1);
    for (int i = 0; i < n; i++) assert(!strcmp(list[i], sorted[i]));
    sel = 5;
    assert(res_list_cars(root, list, 16, "NONE", &sel) == n && sel == 5);   /* unknown: the choice stays */
    puts("resource_list_test: PASS");
    return 0;
}
