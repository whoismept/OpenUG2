/* Checked tokens for the project's text saves. */
#ifndef OPENUG2_SAVE_TEXT_H
#define OPENUG2_SAVE_TEXT_H
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 1 line, 0 EOF, -1 damaged or overlong; reject embedded NULs. */
static int save_line(FILE *f, char *line, size_t cap) {
    size_t n = 0; int c;
    while ((c = fgetc(f)) != EOF) {
        if (!c || n + 1 >= cap) return -1;
        if (c == '\n') break;
        line[n++] = (char)c;
    }
    line[n] = 0;
    return ferror(f) ? -1 : c == EOF && !n ? 0 : 1;
}
static void save_space(const char **p) { while (isspace((unsigned char)**p)) (*p)++; }
static int save_word(const char **p, const char *word) {
    save_space(p);
    size_t n = strlen(word);
    if (strncmp(*p, word, n) || ((*p)[n] && !isspace((unsigned char)(*p)[n]))) return 0;
    *p += n; return 1;
}
static int save_number(const char **p, long long lo, long long hi, long long *out) {
    char *end; save_space(p); errno = 0;
    long long n = strtoll(*p, &end, 10);
    if (end == *p || errno || n < lo || n > hi || (*end && !isspace((unsigned char)*end))) return 0;
    *p = end; *out = n; return 1;
}
static int save_int(const char **p, int *out) {
    long long n;
    if (!save_number(p, INT_MIN, INT_MAX, &n)) return 0;
    *out = (int)n; return 1;
}
static int save_real(const char **p, double *out) {
    char *end; save_space(p); errno = 0;
    double n = strtod(*p, &end);
    if (end == *p || errno || !isfinite(n) || (*end && !isspace((unsigned char)*end))) return 0;
    *p = end; *out = n; return 1;
}
static int save_end(const char *p) { save_space(&p); return !*p; }
static int save_name(const char **p, char *out, size_t cap) {
    save_space(p); size_t n = 0;
    while (**p && !isspace((unsigned char)**p)) {
        if (n + 1 >= cap) return 0;
        out[n++] = *(*p)++;
    }
    out[n] = 0; return n > 0;
}
#endif
