/* save_replace.h -- put a finished sibling file in place of a save.
 *
 * The caller writes "<path>.tmp" and hands over the open stream. The new data is
 * on the disk before it takes the old file's name, and the old file is never
 * removed first, so an interruption at any point leaves one complete save. */
#ifndef OPENUG2_SAVE_REPLACE_H
#define OPENUG2_SAVE_REPLACE_H

#include <stdio.h>
#ifdef _WIN32
#include <io.h>
/* Declared here: windows.h defines near and far, which the including files use as names. */
__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
#else
#include <unistd.h>
#endif

/* Closes f in every case. Returns 1 when path holds the new data; otherwise the
 * temporary file is gone and path is as it was. */
static int save_replace(FILE *f, const char *tmp, const char *path) {
    int ok = !ferror(f);
    if (fflush(f) != 0) ok = 0;
#ifdef _WIN32
    if (ok && _commit(_fileno(f)) != 0) ok = 0;
#else
    if (ok && fsync(fileno(f)) != 0) ok = 0;
#endif
    if (fclose(f) != 0) ok = 0;
#ifdef _WIN32
    if (ok) ok = MoveFileExA(tmp, path, 1 | 8) != 0;   /* REPLACE_EXISTING | WRITE_THROUGH */
#else
    if (ok) ok = rename(tmp, path) == 0;
#endif
    if (!ok) remove(tmp);
    return ok;
}

#endif
