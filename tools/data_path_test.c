#include "data_path.h"
#include "resource.h"
#include <assert.h>
#include <unistd.h>

int main(void) {
    char root[] = "build/scratch/path-XXXXXX", path[1024], resolved[1024];
    assert(mkdtemp(root));
    snprintf(path, sizeof path, "%s/MiXeD", root); assert(!mkdir(path, 0700));
    snprintf(path, sizeof path, "%s/MiXeD/DaTa.Bin", root);
    FILE *f = fopen(path, "wb"); assert(f); assert(fputc('a', f) == 'a'); fclose(f);
    snprintf(path, sizeof path, "%s/MiXeD/Cars", root); assert(!mkdir(path, 0700));
    snprintf(path, sizeof path, "%s/MiXeD/Cars/Car", root); assert(!mkdir(path, 0700));
    snprintf(path, sizeof path, "%s/MiXeD/Cars/Car/geometry.bin", root);
    f = fopen(path, "wb"); assert(f); fclose(f);
    snprintf(path, sizeof path, "%s/mixed/data.bin", root);
    f = n2_data_fopen(path, "rb"); assert(f && fgetc(f) == 'a'); fclose(f);
    assert(n2_resolve_path(path, resolved, sizeof resolved));
    assert(strstr(resolved, "/MiXeD/DaTa.Bin"));
    long len = 0;
    unsigned char *mapped = res_map_file(path, &len);
    assert(mapped && len == 1 && mapped[0] == 'a');
    res_unmap_file(mapped, len);
    unsigned char *read = n2_read_file(path, &len);
    assert(read && len == 1 && read[0] == 'a'); free(read);
    snprintf(path, sizeof path, "%s/MiXeD/streamA.bun", root);
    f = fopen(path, "wb"); assert(f); fclose(f);
    snprintf(path, sizeof path, "%s/mixed", root);
    char tracks[2][64]; int selected = -1;
    assert(res_list_tracks(path, tracks, 2, "STREAMA", &selected) == 1);
    assert(selected == 0 && !strcmp(tracks[0], "STREAMA"));
    snprintf(path, sizeof path, "%s/MiXeD/streamA.bun", root); assert(!unlink(path));
    snprintf(path, sizeof path, "%s/mixed", root);
    selected = -1;
    assert(res_list_cars(path, tracks, 2, "Car", &selected) == 1);
    assert(selected == 0 && !strcmp(tracks[0], "CAR"));   /* as in the game's own tables */
    snprintf(path, sizeof path, "%s/MiXeD/Cars/Car/geometry.bin", root); assert(!unlink(path));
    snprintf(path, sizeof path, "%s/MiXeD/Cars/Car", root); assert(!rmdir(path));
    snprintf(path, sizeof path, "%s/MiXeD/Cars", root); assert(!rmdir(path));
    snprintf(path, sizeof path, "%s/MiXeD/data.bin", root);
    f = fopen(path, "wb"); assert(f); assert(fputc('b', f) == 'b'); fclose(f);
    f = n2_data_fopen(path, "rb"); assert(f && fgetc(f) == 'b'); fclose(f);
    snprintf(path, sizeof path, "%s/mixed", root);
    DIR *d = n2_data_opendir(path); assert(d); closedir(d);
    snprintf(path, sizeof path, "%s/MiXeD/missing", root); assert(!n2_data_fopen(path, "rb"));
    snprintf(path, sizeof path, "%s/MiXeD/data.bin", root); assert(!unlink(path));
    snprintf(path, sizeof path, "%s/MiXeD/DaTa.Bin", root); assert(!unlink(path));
    snprintf(path, sizeof path, "%s/MiXeD", root); assert(!rmdir(path)); assert(!rmdir(root));
    return 0;
}
