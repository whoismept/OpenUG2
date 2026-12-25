/* Career messages use existing ownership keys so version 1 saves stay readable. */
#ifndef OPENUG2_CAREER_MESSAGES_H
#define OPENUG2_CAREER_MESSAGES_H
#include "career.h"
#include "shop.h"

static void career_message_key(char key[32], uint32_t hash, int read) {
    snprintf(key, 32, read ? "SMS_READ/%08x" : "SMS/%08x", hash);
}
static int career_message_has(const Career *c, uint32_t hash, int read) {
    char key[32]; career_message_key(key, hash, read); return career_owns(c, key);
}
/* Message bookkeeping must not suppress the host's starting-car fallback. All
 * other ownership keys keep their previous meaning, including progress keys. */
static int career_has_nonmessage_ownership(const Career *c) {
    for (int i = 0; c && i < c->nowned; i++)
        if (strncmp(c->owned[i], "SMS/", 4) && strncmp(c->owned[i], "SMS_READ/", 9)) return 1;
    return 0;
}
static int career_message_receive(Career *c, uint32_t hash) {
    if (!hash || career_message_has(c, hash, 0)) return 0;
    char key[32]; career_message_key(key, hash, 0); return career_grant(c, key);
}
static int career_message_read(Career *c, uint32_t hash) {
    if (!career_message_has(c, hash, 0)) return 0;
    char key[32]; career_message_key(key, hash, 1); return career_grant(c, key);
}
/* Project policy: announce districts using the count/stage interpretation already
 * present in upstream career progress. New Career receives the instruction. */
static int career_messages_deliver(Career *c, const ShopCareer *data, const ShopProgress *g, int opening) {
    int n = 0;
    for (int i = 0; c && data && g && i < data->nsms; i++) {
        const ShopSms *m = &data->sms[i];
        int stage = (int)(m->arg >> 16), count = (int)(m->arg & 65535u);
        int ready = opening && !strcmp(m->name, "SMS_INSTRUCTION");
        if (!strncmp(m->name, "SMS_LOC_TEXT_", 13) && stage > 0 && stage < 8 &&
            (m->trigger == 10 || m->trigger == 12) && count > 0 &&
            data->region_count[stage] == count &&
            data->region_kind[stage] == (m->trigger == 10 ? SHOP_RACE_URL : SHOP_RACE_REGULAR))
            ready = g->wins[stage][data->region_kind[stage]] >= count;
        if (ready) n += career_message_receive(c, m->hash);
    }
    return n;
}
#endif
