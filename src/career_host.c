#include "career_host.h"
#include <errno.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#endif
static int readable(const char *path) {
#ifdef _WIN32
    DWORD a = GetFileAttributesA(path);
    if (a == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    if (a & FILE_ATTRIBUTE_REPARSE_POINT) return 0;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    BY_HANDLE_FILE_INFORMATION info;
    int ok = GetFileInformationByHandle(h, &info) && info.nNumberOfLinks == 1 &&
             !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    CloseHandle(h); return ok;
#else
    struct stat s;
    if (lstat(path, &s)) return errno == ENOENT;
    if (!S_ISREG(s.st_mode) || s.st_nlink != 1) return 0;
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    return fclose(f) == 0;
#endif
}
CareerHost *ch_load(const FeProfile *p, const char *name) {
    CareerHost *h = calloc(1, sizeof *h);
    if (!h) return NULL;
    int ok = fep_directory(p, name, h->directory, sizeof h->directory);
    ok = ok && snprintf(h->career_file, sizeof h->career_file, "%s/career.sav", h->directory) < (int)sizeof h->career_file;
    ok = ok && snprintf(h->garage_file, sizeof h->garage_file, "%s/garage.sav", h->directory) < (int)sizeof h->garage_file;
    ok = ok && snprintf(h->custom_file, sizeof h->custom_file, "%s/custom.sav", h->directory) < (int)sizeof h->custom_file;
    ok = ok && snprintf(h->laps_file, sizeof h->laps_file, "%s/laps.sav", h->directory) < (int)sizeof h->laps_file;
    if (ok) ok = readable(h->career_file) && readable(h->garage_file) && readable(h->custom_file) && readable(h->laps_file);
    if (ok) {
        const char *files[] = { h->career_file, h->garage_file, h->custom_file, h->laps_file };
        for (int i = 0; ok && i < 4; i++) {
            char tmp[520]; snprintf(tmp, sizeof tmp, "%s.tmp", files[i]);
            ok = readable(tmp);
        }
    }
    if (ok) {
        h->saved = career_load(&h->career, h->career_file);
        ok = h->saved >= 0 && garage_load(&h->garage, h->garage_file) >= 0 && garage_load(&h->custom, h->custom_file) >= 0 && lap_records_load(&h->laps, h->laps_file) >= 0;
    }
    if (!ok) { free(h); return NULL; }
    return h;
}
int ch_change(FeProfile *p, const char *name, int operation, const ChBinding *b) {
    if (operation < CH_LOAD || operation > CH_DELETE) return 0;
    if (operation == CH_CREATE && !fep_new(p, name)) return 0;
    CareerHost *next = ch_load(p, name);
    if (!next) {
        if (operation == CH_CREATE) fep_delete(p, name);
        return 0;
    }
    const char *controls = strcmp(name, FEP_LEGACY) ? next->directory : NULL;
    int ok = cx_profile(b->input, controls, operation != CH_DELETE);
    if (operation == CH_DELETE) { if (ok) ok = fep_delete(p, name); }
    else if (ok) {
        *b->career = next->career; *b->garage = next->garage; *b->laps = next->laps; *b->custom = next->custom;
        strcpy(b->career_file, next->career_file); strcpy(b->garage_file, next->garage_file);
        strcpy(b->laps_file, next->laps_file); strcpy(b->custom_file, next->custom_file); *b->saved = next->saved;
        strcpy(p->active, name);
        if (!fep_remember(p)) fprintf(stderr, "Profiles: could not remember selection.\n");
    }
    if (!ok && operation == CH_CREATE) fep_delete(p, name);
    free(next);
    return ok;
}
