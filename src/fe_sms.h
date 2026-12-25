/* Career mailbox state and authored package binding. */

#ifndef OPENUG2_FE_SMS_H
#define OPENUG2_FE_SMS_H

#include "career_messages.h"
#include "ugui/ugui_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FE_SMS_MAX SHOP_CAREER_SMS
#define FE_SMS_WINDOW 10
#define FE_SMS_SUBJECT_FILL 96

typedef struct FeSmsItem { char name[40]; char subject[96]; char body[2048]; int unread; } FeSmsItem;

/* Receipt order; sel browses the list, opened is -1 until a row is read. */
typedef struct FeSms {
    FeSmsItem item[FE_SMS_MAX];
    int n, sel;
    int opened;
    int unread_total;
    int text_missing;
    char status[160];
    float header_scale;
    char header[96], count[64], caption[96], sender[64];
} FeSms;

/* Received indices select data rows; FE_SMS_ALL is for inspection only. */
#define FE_SMS_ALL (-1)
int fe_sms_build(const ShopCareer *cd, const UgStrTab *lang, const int *received, int nreceived,
                 FeSmsItem *out, int cap);

void fe_sms_open_list(FeSms *s, const FeSmsItem *items, int n);

void fe_sms_select(FeSms *s, int delta);

int fe_sms_open(FeSms *s);

void fe_sms_close(FeSms *s);

const FeSmsItem *fe_sms_text(const FeSms *s);

int fe_sms_showing(const FeSms *s);

int fe_sms_unread(const FeSms *s);

struct GvScreen;
struct UgAssets;

/* Requires the host to open the in-game assets. Missing artwork fails closed. */
int fe_sms_bind(FeSms *s, struct GvScreen *scr, const struct UgAssets *a);

void fe_sms_sync(FeSms *s, struct GvScreen *scr);

#ifdef __cplusplus
}
#endif
#endif
