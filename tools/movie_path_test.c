#include "data_path.h"
#include <assert.h>
#include <unistd.h>

int main(void) {
    char root[512], path[1024], resolved[1024];
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = "/tmp";
    assert(snprintf(root, sizeof root, "%s/n2-path-XXXXXX", tmp) < (int)sizeof root);
    assert(mkdtemp(root));
    snprintf(path, sizeof path, "%s/MiXeD", root); assert(!mkdir(path, 0700));
    snprintf(path, sizeof path, "%s/MiXeD/DaTa.Bin", root);
    FILE *f = fopen(path, "wb"); assert(f); assert(fputc('a', f) == 'a'); fclose(f);
    snprintf(path, sizeof path, "%s/mixed/data.bin", root);
    f = n2_data_fopen(path, "rb"); assert(f && fgetc(f) == 'a'); fclose(f);
    assert(n2_resolve_path(path, resolved, sizeof resolved));
    assert(strstr(resolved, "/MiXeD/DaTa.Bin"));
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
