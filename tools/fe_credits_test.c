/* Synthetic text, plus an optional read-only installed-data check. */
#include "fe_credits.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static void write_units(const char *path, const unsigned *units, size_t n) {
    FILE *f = fopen(path, "wb"); assert(f);
    for (size_t i = 0; i < n; i++) { fputc(units[i] & 255, f); fputc(units[i] >> 8, f); }
    assert(!fclose(f));
}
int main(int argc, char **argv) {
    assert(argc >= 2);
    char root[512], dir[600], path[640];
    snprintf(root, sizeof root, "%s/credits-fixture", argv[1]); mkdir(root, 0700);
    snprintf(dir, sizeof dir, "%s/CREDITS", root); mkdir(dir, 0700);
    snprintf(path, sizeof path, "%s/NA_ENGLISH.TXT", dir);
    const unsigned text[] = {0xfeff,'T','e','a','m','\r','\n','\r','\n',0xe9,' ',0xd83d,0xde00,'\n',0,'X'};
    write_units(path, text, sizeof text / sizeof *text);
    FeCredits c = {0};
    assert(fcr_open(&c, root, "English"));
    assert(c.nlines == 3 && !strcmp(c.line[0], "Team") && !*c.line[1]);
    assert(!strcmp(c.line[2], "\xc3\xa9 \xf0\x9f\x98\x80"));
    float y, alpha;
    assert(!fcr_place(-1, &y, &alpha) && !fcr_place(NAN, &y, &alpha));
    assert(fcr_place(4000, &y, &alpha) && y == 0 && alpha == 255);
    fcr_update(&c, NAN); assert(c.ms == 0);
    fcr_update(&c, 1e30f); assert(c.ms == 9200);
    assert(!fcr_open(&c, root, "missing") && c.nlines == 0 && !c.text && !c.line);
    assert(!fcr_open(&c, root, "../English"));
    const unsigned bad[] = {0xfeff,0xd800};
    write_units(path, bad, 2); assert(!fcr_open(&c, root, "English") && !c.text);
    const unsigned empty[] = {0xfeff};
    write_units(path, empty, 1); assert(!fcr_open(&c, root, "English"));
    unsigned wide[202] = {0xfeff};
    for (int i = 1; i <= 200; i++) wide[i] = 'Q';
    write_units(path, wide, 202); assert(fcr_open(&c, root, "English"));
    assert(c.nlines == 1 && strlen(c.line[0]) == 200);
    fcr_close(&c); fcr_close(&c);
    puts("fe_credits_test: synthetic PASS");
    if (argc < 3) { puts("fe_credits_test: installed data SKIP (set CREDITS_DATA)"); return 0; }
    if (!fcr_open(&c, argv[2], "English")) { puts("fe_credits_test: installed data SKIP (text unavailable)"); return 0; }
    printf("installed English lines: %d\n", c.nlines);
    UgAssets a = {0}; char err[160];
    assert(ug_assets_open(&a, argv[2], NULL, err, sizeof err));
    const UgAssetPackage *pkg = ug_assets_package(&a, "Credits.fng"); assert(pkg);
    UgFngPackage f = {0}; assert(ug_fng_parse(pkg->data, pkg->len, &f, err, sizeof err));
    int texts = 0, template = 0;
    for (int i = 0; i < f.nobj; i++) {
        texts += f.obj[i].is_text;
        template += f.obj[i].name_hash == 0xe6093486u;
    }
    printf("installed Credits package: objects=%d text=%d template=%d icon=%d label=%d\n",
           f.nobj, texts, template, ug_assets_texture_by_name(&a, "OPTIONS_ICON_CREDITS") >= 0,
           ug_strtab_get(&a.strings, 0x0905101Fu) != NULL);
    assert(template == 1 && ug_assets_texture_by_name(&a, "OPTIONS_ICON_CREDITS") >= 0);
    assert(pkg->key == 0xE5FE9776u && ug_texlib_find(&a.tex, 0x51009E20u) >= 0);
    assert(ug_strtab_get(&a.strings, 0x0905101Fu));
    ug_fng_free(&f); ug_assets_close(&a); fcr_close(&c);
    puts("fe_credits_test: installed data PASS");
    return 0;
}
