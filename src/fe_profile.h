/* Named save directories. Player keeps the pre-profile paths for downgrades.
 * Directory layout, limits and lifecycle are local design choices. */
#ifndef OPENUG2_FE_PROFILE_H
#define OPENUG2_FE_PROFILE_H
#include "settings.h"
#define FEP_MAX_PROFILES 32
#define FEP_LEGACY "Player"
typedef struct FeProfile {
    char root[400], names[FEP_MAX_PROFILES][ST_NAME_MAX + 1];
    char active[ST_NAME_MAX + 1];
    int count, writable;
} FeProfile;
int fep_init(FeProfile *p, const char *career_file, int writable);
int fep_refresh(FeProfile *p);
int fep_directory(const FeProfile *p, const char *name, char *out, size_t cap);
int fep_last(const FeProfile *p, char out[ST_NAME_MAX + 1]);
int fep_remember(const FeProfile *p);
int fep_new(FeProfile *p, const char *name);
/* Caller first validates every save; the active and legacy profiles are retained. */
int fep_delete(FeProfile *p, const char *name);
#endif
