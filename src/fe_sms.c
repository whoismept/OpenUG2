/* Authored mailbox node identities and language keys come from game data.
 * Selection, wrapping, hidden deletion and header fitting are project choices. */

#include "fe_sms.h"
#include "gui_view.h"

#include <stdio.h>
#include <string.h>

#define FES_HEADER_W 562.0f

static void sms_copy(char *dst, size_t cap, const char *src) {
    snprintf(dst, cap, "%s", src ? src : "");
}

static const char *sms_key(const UgStrTab *lang, const char *key) {
    if (!lang || !key) return NULL;
    return ug_strtab_get(lang, ug_hash_upper(key));
}

static void sms_fill_n(char *out, size_t cap, const char *fmt, int value) {
    const char *at = strstr(fmt, "%d");
    if (!at) { sms_copy(out, cap, fmt); return; }
    snprintf(out, cap, "%.*s%d%s", (int)(at - fmt), fmt, value, at + 2);
}
static void sms_text(const ShopCareer *cd, const UgStrTab *lang, const ShopSms *m,
                     char *subject, size_t scap, char *body, size_t bcap, int *missing) {
    (void)cd;
    char key[64];
    snprintf(key, sizeof key, "%s_SUBJECT", m->name);
    sms_copy(subject, scap, sms_key(lang, key));
    snprintf(key, sizeof key, "%s_BODY", m->name);
    sms_copy(body, bcap, sms_key(lang, key));
    if (missing) *missing = !subject[0] && !body[0];
}

int fe_sms_build(const ShopCareer *cd, const UgStrTab *lang, const int *received, int nreceived,
                 FeSmsItem *out, int cap) {
    if (!cd || !out || cap <= 0) return 0;
    if (cap > FE_SMS_MAX) cap = FE_SMS_MAX;
    int n = 0;
    int total = nreceived == FE_SMS_ALL ? cd->nsms : nreceived;
    if (nreceived != FE_SMS_ALL && !received) return 0;
    for (int k = 0; k < total && n < cap; k++) {
        int i = nreceived == FE_SMS_ALL ? k : received[k];
        if (i < 0 || i >= cd->nsms) continue;
        int duplicate = 0;
        for (int j = 0; j < k && nreceived != FE_SMS_ALL; j++) if (received[j] == i) duplicate = 1;
        if (duplicate) continue;
        FeSmsItem *it = &out[n++];
        memset(it, 0, sizeof *it);
        sms_copy(it->name, sizeof it->name, cd->sms[i].name);
        int missing;
        sms_text(cd, lang, &cd->sms[i], it->subject, sizeof it->subject, it->body, sizeof it->body, &missing);
        it->unread = 1;
    }
    return n;
}

void fe_sms_open_list(FeSms *s, const FeSmsItem *items, int n) {
    if (!s) return;
    memset(s, 0, sizeof *s);
    if (n < 0 || !items) n = 0;
    if (n > FE_SMS_MAX) n = FE_SMS_MAX;
    int newest = -1;
    for (int i = 0; i < n; i++) {
        s->item[i] = items[i];
        s->item[i].name[sizeof s->item[i].name - 1] = 0;
        s->item[i].subject[sizeof s->item[i].subject - 1] = 0;
        s->item[i].body[sizeof s->item[i].body - 1] = 0;
        if (!s->item[i].subject[0] && !s->item[i].body[0]) s->text_missing++;
        if (s->item[i].unread) { s->unread_total++; newest = i; }
    }
    s->n = n;
    s->opened = -1;
    s->header_scale = 1;

    s->sel = newest >= 0 ? newest : 0;
}

void fe_sms_select(FeSms *s, int delta) {
    if (!s || !s->n || !delta) return;
    int next = s->sel % s->n + delta;
    next %= s->n;
    if (next < 0) next += s->n;
    s->sel = next;
}

int fe_sms_open(FeSms *s) {
    if (!s || !s->n) return -1;
    if (s->item[s->sel].unread) { s->item[s->sel].unread = 0; if (s->unread_total > 0) s->unread_total--; }
    s->opened = s->sel;
    return s->opened;
}

void fe_sms_close(FeSms *s) {
    if (!s) return;
    s->opened = -1;
}

const FeSmsItem *fe_sms_text(const FeSms *s) {
    if (!s || !s->n) return NULL;
    return &s->item[s->opened >= 0 ? s->opened : s->sel];
}

int fe_sms_showing(const FeSms *s) { return s && s->opened >= 0; }
int fe_sms_unread(const FeSms *s) { return s ? s->unread_total : 0; }

#define FES_N_HEADER    0x42adb44cu

#define FES_RETURN      0x001c0cbbu
#define FES_DELETE      0x56b00632u
#define FES_SELECT_CAP  0x001335f0u
#define FES_COUNT       0x980822b3u
#define FES_ROW_TOP     0x9a3674c8u
#define FES_ROW         0x0c6e4198u
#define FES_ROW_HI      0x0c6e41a0u
#define FES_MAIL_TOP    0xe7afbca7u
#define FES_MAIL_LO     0x6bde8997u
#define FES_MAIL_HI     0x6bde899fu

typedef struct FesRows { int subject[FE_SMS_WINDOW]; int mail[FE_SMS_WINDOW]; int n; } FesRows;

static void rows_sort_top_down(GvScreen *s, int *at, int n) {
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (s->scene.nodes[at[a]].obj->pos[1] > s->scene.nodes[at[b]].obj->pos[1]) {
                int t = at[a]; at[a] = at[b]; at[b] = t;
            }
}

static int fes_rows(const GvScreen *s, FesRows *r) {
    int found[FE_SMS_WINDOW], nf;
    r->n = 0;
    for (int i = 0; i < FE_SMS_WINDOW; i++) { r->subject[i] = -1; r->mail[i] = -1; }
    nf = 0;
    for (int i = 0; i < s->scene.n && nf < FE_SMS_WINDOW; i++) {
        uint32_t g = s->scene.nodes[i].obj->name_hash;
        if (g == FES_ROW_TOP || (g >= FES_ROW && g <= FES_ROW_HI)) found[nf++] = i;
    }
    if (nf != FE_SMS_WINDOW) return 0;
    rows_sort_top_down((GvScreen *)s, found, nf);
    for (int i = 0; i < nf; i++) r->subject[i] = found[i];

    nf = 0;
    for (int i = 0; i < s->scene.n && nf < FE_SMS_WINDOW; i++) {
        uint32_t g = s->scene.nodes[i].obj->name_hash;
        if (g == FES_MAIL_TOP || (g >= FES_MAIL_LO && g <= FES_MAIL_HI)) found[nf++] = i;
    }
    if (nf != FE_SMS_WINDOW) return 0;
    rows_sort_top_down((GvScreen *)s, found, nf);
    for (int i = 0; i < nf; i++) r->mail[i] = found[i];
    r->n = FE_SMS_WINDOW;
    return 1;
}

static int fes_has(const GvScreen *s, uint32_t name_hash) {
    for (int i = 0; i < s->scene.n; i++)
        if (s->scene.nodes[i].obj->name_hash == name_hash) return 1;
    return 0;
}

int fe_sms_bind(FeSms *s, GvScreen *scr, const UgAssets *a) {
    if (s) s->header_scale = 1;
    if (!scr) return 0;
    if (!gv_screen_load(scr, a, "UI_SMS_Mailbox.fng")) return 0;
    FesRows r;
    if (!fes_rows(scr, &r)) {
        snprintf(scr->status, sizeof scr->status, "SMS mailbox rows missing (need 10 subject rows and 10 envelope icons)");
        return 0;
    }
    static const uint32_t roles[] = { FES_N_HEADER, FES_RETURN, FES_DELETE, FES_SELECT_CAP, FES_COUNT };
    for (unsigned k = 0; k < sizeof roles / sizeof roles[0]; k++)
        if (!fes_has(scr, roles[k])) {
            snprintf(scr->status, sizeof scr->status, "SMS mailbox role node missing (name %08x)", (unsigned)roles[k]);
            return 0;
        }
    return 1;
}

void fe_sms_sync(FeSms *s, GvScreen *scr) {
    if (!s || !scr || !scr->loaded) return;
    const UgAssets *a = scr->assets;
    const UgStrTab *lang = a && a->have_strings ? &a->strings : NULL;
    const FeSmsItem *shown = fe_sms_text(s);
    int showing = fe_sms_showing(s);

    if (shown && showing) {
        char fmt[96], line[96];
        sms_copy(fmt, sizeof fmt, ug_strtab_or(lang, 0xcc438b1eu, "Message %d of %d"));
        snprintf(line, sizeof line, "%s", fmt);
        const char *p1 = strstr(line, "%d"), *p2 = p1 ? strstr(p1 + 2, "%d") : NULL;
        if (p1 && p2)
            snprintf(s->header, sizeof s->header, "%.*s%d%.*s%d%s", (int)(p1-line),line,
                     s->sel+1,(int)(p2-p1-2),p1+2,s->n,p2+2);
        else sms_copy(s->header, sizeof s->header, line);
    } else {
        sms_copy(s->header, sizeof s->header, ug_strtab_or(lang, 0xaaabbd7au, "Incoming Mobile Message"));
    }

    {
        char fmt[96];
        sms_copy(fmt, sizeof fmt, ug_strtab_or(lang, 0x2ccba545u, "%d unread messages"));
        sms_fill_n(s->caption, sizeof s->caption, fmt, fe_sms_unread(s));
    }
    snprintf(s->count, sizeof s->count, "%d", fe_sms_unread(s));
    s->sender[0] = 0;
    s->status[0] = 0;
    if (shown && !shown->subject[0] && !shown->body[0])
        snprintf(s->status, sizeof s->status, "no language text for %.39s", shown->name);

    FesRows r;
    if (!fes_rows(scr, &r)) return;
    int first = 0;
    if (s->n > FE_SMS_WINDOW) {
        first = s->sel - FE_SMS_WINDOW / 2;
        if (first < 0) first = 0;
        if (first + FE_SMS_WINDOW > s->n) first = s->n - FE_SMS_WINDOW;
    }

    for (int i = 0; i < scr->scene.n; i++) {
        UgNode *n = &scr->scene.nodes[i];
        uint32_t g = n->obj->name_hash;
        if (g == FES_N_HEADER) {
            n->text_override = s->header;

            float tw = 0, th = 0, k = 1;
            const UgFace *was = ug_text_face();
            if (n->face) ug_text_set_face(n->face);
            if (ug_text_face()) ug_text_measure(s->header, 1, 0, 0, UG_GLYPHS_MOUSE, &tw, &th);
            ug_text_set_face(was);
            if (tw > FES_HEADER_W) k = FES_HEADER_W / tw;
            if (k != s->header_scale) {
                float sz[3] = { n->obj->size[0] * k, n->obj->size[1] * k, n->obj->size[2] };
                ug_scene_app_write(&scr->scene, i, UG_P_SIZE, 3, sz);
                s->header_scale = k;
            }
        }
        if (g == FES_COUNT) { n->text_override = s->caption; n->app_hidden = showing; }

        if (g == FES_RETURN) n->text_override = ug_strtab_or(lang, 0x001335f0u, "Back");
        if (g == FES_SELECT_CAP) n->app_hidden = showing;
        if (g == FES_DELETE) n->app_hidden = 1;
        for (int q = 0; q < r.n; q++) {
            int at = first + q;
            if (i == r.subject[q]) {
                const char *text = NULL;
                if (at < s->n && !showing)
                    text = s->item[at].subject[0] ? s->item[at].subject : s->item[at].name;
                n->text_override = text;
                n->app_hidden = text ? 0 : 1;
                float colour[4] = { at == s->sel ? 255.0f : 192.0f, 192.0f,
                                    at == s->sel ? 64.0f : 192.0f, 255.0f };
                ug_scene_app_write(&scr->scene,i,UG_P_COLOR,4,colour);
            }
            if (i == r.mail[q]) {

                n->app_hidden = (at < s->n && !showing && s->item[at].unread) ? 0 : 1;
            }
        }
    }
    ug_scene_relayout(&scr->scene);
}
