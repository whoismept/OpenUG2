#include "fe_profile.h"
#include "save_replace.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define mkdir_one(p) _mkdir(p)
#define rmdir_one(p) _rmdir(p)
#else
#include <unistd.h>
#define mkdir_one(p) mkdir(p, 0700)
#define rmdir_one(p) rmdir(p)
#endif

/* No links or special files in the profile tree. 0 absent, 1 present, -1 refused. */
static int entry(const char *path, int directory) {
#ifdef _WIN32
    DWORD a = GetFileAttributesA(path);
    if (a == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND ||
        GetLastError() == ERROR_PATH_NOT_FOUND ? 0 : -1;
    if (a & FILE_ATTRIBUTE_REPARSE_POINT) return -1;
    if (directory) return a & FILE_ATTRIBUTE_DIRECTORY ? 1 : -1;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    BY_HANDLE_FILE_INFORMATION info;
    int ok = GetFileInformationByHandle(h, &info) && info.nNumberOfLinks == 1 &&
             !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    CloseHandle(h); return ok ? 1 : -1;
#else
    struct stat s;
    if (lstat(path, &s)) return errno == ENOENT ? 0 : -1;
    return (directory ? S_ISDIR(s.st_mode) : S_ISREG(s.st_mode) && s.st_nlink == 1) ? 1 : -1;
#endif
}
/* Portable names also avoid device aliases and case collisions on Windows. */
static int name_valid(const char *name) {
    if (!st_profile_name_valid(name) || name[0] == '.') return 0;
    char stem[ST_NAME_MAX + 1]; size_t n = 0;
    for (const unsigned char *c = (const unsigned char *)name; *c; c++) {
        if (*c < 32 || *c > 126) return 0;
    }
    while (name[n] && name[n] != '.') { stem[n] = (char)toupper((unsigned char)name[n]); n++; }
    stem[n] = 0;
    if (!strcmp(stem, "CON") || !strcmp(stem, "PRN") || !strcmp(stem, "AUX") || !strcmp(stem, "NUL")) return 0;
    return !(n == 4 && (!strncmp(stem, "COM", 3) || !strncmp(stem, "LPT", 3)) && stem[3] >= '1' && stem[3] <= '9');
}
static int same_name(const char *a, const char *b) {
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
    return !*a && !*b;
}
int fep_directory(const FeProfile *p, const char *name, char *out, size_t cap) {
    if (!p || !out || !cap || !name_valid(name)) return 0;
    if (!strcmp(name, FEP_LEGACY)) return snprintf(out, cap, "%s", p->root) < (int)cap;
    char parent[512];
    if (snprintf(parent, sizeof parent, "%s/profiles", p->root) >= (int)sizeof parent || entry(parent, 1) != 1) return 0;
    return snprintf(out, cap, "%s/%s", parent, name) < (int)cap && entry(out, 1) == 1;
}
int fep_refresh(FeProfile *p) {
    p->count = 1;
    strcpy(p->names[0], FEP_LEGACY);
    char path[512]; snprintf(path, sizeof path, "%s/profiles", p->root);
    int exists = entry(path, 1);
    if (!exists) return 1;
    if (exists < 0) return 0;
    DIR *d = opendir(path);
    if (!d) return 0;
    struct dirent *e;
    int read_ok = 1;
    for (;;) {
        errno = 0; e = readdir(d);
        if (!e) { read_ok = errno == 0; break; }
        if (e->d_name[0] == '.' || !name_valid(e->d_name) || same_name(e->d_name, FEP_LEGACY)) continue;
        if (p->count >= FEP_MAX_PROFILES) { closedir(d); return 0; }
        if (!fep_directory(p, e->d_name, path, sizeof path)) continue;
        strcpy(p->names[p->count++], e->d_name);
    }
    int ok = closedir(d) == 0 && read_ok;
    for (int i = 1; i < p->count; i++) for (int j = i + 1; j < p->count; j++)
        if (strcmp(p->names[i], p->names[j]) > 0) {
            char tmp[ST_NAME_MAX + 1]; strcpy(tmp, p->names[i]);
            strcpy(p->names[i], p->names[j]); strcpy(p->names[j], tmp);
        }
    return ok;
}
int fep_init(FeProfile *p, const char *career_file, int writable) {
    memset(p, 0, sizeof *p);
    const char *slash = career_file ? strrchr(career_file, '/') : NULL;
#ifdef _WIN32
    const char *back = career_file ? strrchr(career_file, '\\') : NULL;
    if (back && (!slash || back > slash)) slash = back;
#endif
    if (!slash || slash == career_file || (size_t)(slash - career_file) >= sizeof p->root) return 0;
    memcpy(p->root, career_file, (size_t)(slash - career_file));
    strcpy(p->active, FEP_LEGACY); p->writable = writable;
    return fep_refresh(p);
}
int fep_new(FeProfile *p, const char *name) {
    if (!p->writable || !name_valid(name) ||
        same_name(name, FEP_LEGACY) || !fep_refresh(p) || p->count >= FEP_MAX_PROFILES) return 0;
    for (int i = 0; i < p->count; i++) if (same_name(name, p->names[i])) return 0;
    char path[512];
    /* The existing config root is created by the host, using its normal helper. */
    snprintf(path, sizeof path, "%s/profiles", p->root);
    if (!entry(path, 1) && mkdir_one(path)) return 0;
    if (entry(path, 1) != 1) return 0;
    snprintf(path, sizeof path, "%s/profiles/%s", p->root, name);
    if (mkdir_one(path)) return 0; /* exclusive: an existing save is never replaced */
    if (fep_refresh(p)) return 1;
    rmdir_one(path);
    fep_refresh(p);
    return 0;
}
int fep_delete(FeProfile *p, const char *name) {
    char dir[512], path[800];
    if (!p->writable || !name || same_name(name, p->active) || same_name(name, FEP_LEGACY) ||
        !fep_directory(p, name, dir, sizeof dir)) return 0;
    /* Preflight all children before removing anything; unknown files are retained. */
    const char *files[] = { "career.sav", "garage.sav", "custom.sav", "laps.sav", "controls.ini" };
    DIR *d = opendir(dir); if (!d) return 0;
    struct dirent *e; int ok = 1;
    for (;;) {
        errno = 0; e = readdir(d);
        if (!e) { if (errno) ok = 0; break; }
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        int known = !strcmp(e->d_name, "OPENUG2");
        for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) known |= !strcmp(e->d_name, files[i]);
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (!known || entry(path, !strcmp(e->d_name, "OPENUG2")) != 1) ok = 0;
    }
    if (closedir(d)) ok = 0;
    if (!ok) return 0;
    snprintf(path, sizeof path, "%s/OPENUG2", dir);
    if (entry(path, 1) == 1) {
        d = opendir(path); if (!d) return 0;
        for (;;) {
            errno = 0; e = readdir(d);
            if (!e) { if (errno) ok = 0; break; }
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (strcmp(e->d_name, "OPENUG2")) ok = 0;
        }
        if (closedir(d)) ok = 0;
        if (!ok) return 0;
    }
    if (st_profile_status(dir, "OPENUG2") == ST_OK && st_profile_delete(dir, "OPENUG2") != ST_OK) return 0;
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, files[i]);
        if (remove(path) && errno != ENOENT) return 0;
    }
    snprintf(path, sizeof path, "%s/OPENUG2", dir);
    if (rmdir_one(path) && errno != ENOENT) return 0;
    if (rmdir_one(dir)) return 0;
    return fep_refresh(p);
}

int fep_last(const FeProfile *p, char out[ST_NAME_MAX + 1]) {
    char path[512], line[ST_NAME_MAX + 3];
    snprintf(path, sizeof path, "%s/active-profile", p->root);
    if (entry(path, 0) != 1) return 0;
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    int ok = fgets(line, sizeof line, f) != NULL;
    if (ok) {
        size_t n = strcspn(line, "\r\n");
        ok = n > 0 && n <= ST_NAME_MAX && line[n] == '\n' && fgetc(f) == EOF && !ferror(f);
        line[n] = 0;
    }
    if (fclose(f)) ok = 0;
    if (!ok || !fep_directory(p, line, path, sizeof path)) return 0;
    strcpy(out, line);
    return 1;
}
int fep_remember(const FeProfile *p) {
    char path[512], tmp[520];
    if (!p->writable) return 0;
    snprintf(path, sizeof path, "%s/active-profile", p->root);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (entry(path, 0) < 0 || entry(tmp, 0) < 0) return 0;
    FILE *f = fopen(tmp, "wb"); if (!f) return 0;
    fprintf(f, "%s\n", p->active);
    return save_replace(f, tmp, path);
}
