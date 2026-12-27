#ifndef OPENUG2_DATA_PATH_H
#define OPENUG2_DATA_PATH_H

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <ctype.h>

/* Directory snapshots are shared by all lookups in this translation unit. */
typedef struct N2PathCache {
    char *dir;
    char **names;
    size_t count;
    struct N2PathCache *next;
} N2PathCache;
static N2PathCache *n2_path_cache;

static inline char *n2_path_copy(const char *s) {
    size_t n = strlen(s) + 1; char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}
static inline int n2_path_equal(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++)) return 0;
    }
    return *a == *b;
}
static inline N2PathCache *n2_path_listing(const char *dir) {
    N2PathCache *c;
    for (c = n2_path_cache; c; c = c->next) if (!strcmp(c->dir, dir)) return c;
    DIR *d = opendir(dir); if (!d) return NULL;
    c = (N2PathCache *)calloc(1, sizeof *c);
    if (!c || !(c->dir = n2_path_copy(dir))) { free(c); closedir(d); return NULL; }
    struct dirent *e;
    while ((e = readdir(d))) {
        char *name = n2_path_copy(e->d_name);
        char **names = name ? (char **)realloc(c->names, (c->count + 1) * sizeof *names) : NULL;
        if (!names) { free(name); break; }
        c->names = names; c->names[c->count++] = name;
    }
    closedir(d); c->next = n2_path_cache; n2_path_cache = c; return c;
}
/* Exact spelling always wins, including when names differ only by case. */
static inline int n2_resolve_path(const char *path, char *out, size_t cap) {
    struct stat st; size_t len = strlen(path), used = 0;
    if (!cap || len >= cap) return 0;
    if (!stat(path, &st)) { memcpy(out, path, len + 1); return 1; }
    const char *p = path;
    if (*p == '/') { out[used++] = '/'; p++; }
#ifdef _WIN32
    else if (p[0] && p[1] == ':') { out[used++] = *p++; out[used++] = *p++; if (*p == '/' || *p == '\\') { out[used++] = *p++; } }
#endif
    out[used] = 0;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *end = strchr(p, '/'); size_t n = end ? (size_t)(end-p) : strlen(p);
        if (used && out[used-1] != '/') { if (used + 1 >= cap) return 0; out[used++] = '/'; }
        if (used + n >= cap) return 0;
        memcpy(out + used, p, n); out[used+n] = 0;
        if (stat(out, &st)) {
            char component[4096]; if (n >= sizeof component) return 0;
            memcpy(component, p, n); component[n] = 0;
            size_t parent_len = used; if (parent_len > 1 && out[parent_len-1] == '/') parent_len--;
            char saved = out[parent_len]; out[parent_len] = 0;
            N2PathCache *c = n2_path_listing(parent_len ? out : "."); out[parent_len] = saved;
            const char *match = NULL;
            if (c) for (size_t i = 0; i < c->count; i++)
                if (n2_path_equal(c->names[i], component) && (!match || strcmp(c->names[i], match) < 0)) match = c->names[i];
            if (!match) return 0;
            n = strlen(match); if (used + n >= cap) return 0;
            memcpy(out + used, match, n + 1);
        }
        used += n; p = end ? end + 1 : p + strlen(p);
    }
    return used != 0 && !stat(out, &st);
}
static inline FILE *n2_data_fopen(const char *path, const char *mode) {
    FILE *f = fopen(path, mode); char resolved[4096];
    if (f) return f;
    return n2_resolve_path(path, resolved, sizeof resolved) ? fopen(resolved, mode) : NULL;
}
static inline DIR *n2_data_opendir(const char *path) {
    DIR *d = opendir(path); char resolved[4096];
    if (d) return d;
    return n2_resolve_path(path, resolved, sizeof resolved) ? opendir(resolved) : NULL;
}
#endif
