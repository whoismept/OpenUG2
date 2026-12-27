#include "fe_credits.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Project presentation choices: one pass, no rewrapping, one line every 600 ms,
 * eight seconds across a 320-unit panel, with 250 ms fades. */
#define LINE_MS 8000.0f
#define STEP_MS 600.0f

int fcr_place(float age, float *y, float *alpha) {
    if (!isfinite(age) || age < 0 || age > LINE_MS) return 0;
    *y = 160.0f - 320.0f * age / LINE_MS;
    float a = fminf(age, LINE_MS - age) / 250.0f;
    *alpha = 255.0f * fminf(a, 1.0f);
    return 1;
}
static char *put_utf8(char *o, unsigned c) {
    if (c < 0x80) *o++ = (char)c;
    else if (c < 0x800) { *o++ = (char)(0xc0 | c >> 6); *o++ = (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) {
        *o++ = (char)(0xe0 | c >> 12); *o++ = (char)(0x80 | (c >> 6 & 63)); *o++ = (char)(0x80 | (c & 63));
    } else {
        *o++ = (char)(0xf0 | c >> 18); *o++ = (char)(0x80 | (c >> 12 & 63));
        *o++ = (char)(0x80 | (c >> 6 & 63)); *o++ = (char)(0x80 | (c & 63));
    }
    return o;
}
static unsigned unit(const unsigned char *b, size_t i) { return b[2*i] | (unsigned)b[2*i+1] << 8; }
static int parse(FeCredits *c, const unsigned char *b, size_t len) {
    if (len < 2 || len % 2 || unit(b, 0) != 0xfeff) return 0;
    size_t n = len / 2, lines = 0;
    c->text = malloc(n * 3 + 1);
    c->line = malloc((n + 1) * sizeof *c->line);
    if (!c->text || !c->line) return 0;
    char *o = c->text;
    c->line[lines++] = o;
    for (size_t i = 1; i < n; i++) {
        unsigned ch = unit(b, i);
        if (!ch) break;
        if (ch == '\r') {
            if (i + 1 < n && unit(b, i + 1) == '\n') i++;
            ch = '\n';
        }
        if (ch == '\n') { *o++ = 0; c->line[lines++] = o; continue; }
        if (ch >= 0xd800 && ch <= 0xdbff) {
            unsigned lo = i + 1 < n ? unit(b, i + 1) : 0;
            if (lo < 0xdc00 || lo > 0xdfff) return 0;
            ch = 0x10000 + ((ch - 0xd800) << 10) + lo - 0xdc00;
            i++;
        } else if (ch >= 0xdc00 && ch <= 0xdfff) return 0;
        o = put_utf8(o, ch);
    }
    *o = 0;
    if (lines > 1 && !*c->line[lines - 1]) lines--;
    if (lines == 1 && !*c->line[0]) return 0;
    c->nlines = (int)lines;
    return 1;
}
int fcr_open(FeCredits *c, const char *dataroot, const char *language) {
    char path[1024], name[40], err[160];
    fcr_close(c);
    if (!dataroot || !language) return 0;
    size_t k = 0;
    for (; language[k] && k < sizeof name - 1; k++) {
        unsigned char ch = (unsigned char)language[k];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_')) return 0;
        name[k] = (char)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
    }
    if (!k || language[k]) return 0;
    name[k] = 0;
    /* Project default: English selects the North American file; no fallback for missing languages. */
    const char *file_name = !strcmp(name, "ENGLISH") ? "NA_ENGLISH" : name;
    int count = snprintf(path, sizeof path, "%s/CREDITS/%s.TXT", dataroot, file_name);
    if (count < 0 || (size_t)count >= sizeof path) return 0;
    UgBuf file = {0};
    if (!ug_file_read(path, &file, err, sizeof err)) return 0;
    int ok = file.len <= 4 * 1024 * 1024 && parse(c, file.data, file.len);
    ug_buf_free(&file);
    if (!ok) fcr_close(c);
    return ok;
}
void fcr_close(FeCredits *c) {
    free(c->text); free(c->line); memset(c, 0, sizeof *c);
}
void fcr_update(FeCredits *c, float ms) {
    if (c->nlines && isfinite(ms) && ms > 0)
        c->ms = fminf(c->ms + ms, (c->nlines - 1) * STEP_MS + LINE_MS);
}
void fcr_draw(const FeCredits *c, const UgAssets *a, UgCanvas *cv) {
    const UgFace *face = ug_assets_main_face(a), *old = ug_text_face();
    if (!c->nlines || !face) return;
    ug_text_set_face(face);
    int newest = (int)(c->ms / STEP_MS);
    if (newest >= c->nlines) newest = c->nlines - 1;
    for (int i = newest; i >= 0; i--) {
        float y, alpha, width, height;
        if (!fcr_place(c->ms - (float)i * STEP_MS, &y, &alpha)) break;
        const char *line = c->line[i];
        if (!*line) continue;
        ug_text_measure(line, .8f, 0, 0, UG_GLYPHS_MOUSE, &width, &height);
        float scale = width > 520 ? .8f * 520 / width : .8f;
        ug_text_draw(cv, line, 0, y, scale, UG_RGBA(50, 50, 50, (unsigned char)alpha),
                     UG_J_CENTER | UG_J_VCENTER, 0, 0, UG_GLYPHS_MOUSE);
    }
    ug_text_set_face(old);
}
