/* Small synthetic parser, threshold and persistence check. */
#include "career_messages.h"
#include <assert.h>
static void put32(unsigned char *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8 * i));
}
static int chunk(unsigned char *d, int p, uint32_t tag, int size) {
    put32(d + p, tag); put32(d + p + 4, (uint32_t)size); return p + 8;
}
int main(void) {
    unsigned char d[1024] = {0};
    int p = 8, q;
    p = chunk(d, p, 0x34A11u, 136); d[p + 24] = 1; d[p + 55] = 1; p += 136;
    p = chunk(d, p, 0x34A12u, 160); p += 160;
    const char names[] = "SMS_LOC_TEXT_TEST";
    p = chunk(d, p, 0x34A1Du, sizeof names); memcpy(d + p, names, sizeof names); p += sizeof names;
    p = chunk(d, p, 0x34A17u, 40); q = p;
    d[p + 2] = 12; d[p + 5] = 1; put32(d + p + 8, 1u << 16 | 2);
    d[p + 20] = 255; d[p + 21] = 255; /* bad name offset is skipped */
    p += 40; chunk(d, 0, 0x80034A10u, p - 8);
    static ShopCareer data; static Career c, loaded;
    assert(shop_career_read(d, p, &data));
    assert(data.nsms == 1 && data.sms[0].hash == shop_hash(names));
    assert(data.region_count[1] == 2);
    ShopProgress g = {0}; career_new(&c);
    g.wins[1][SHOP_RACE_REGULAR] = 1;
    assert(!career_messages_deliver(&c, &data, &g, 0));
    g.wins[1][SHOP_RACE_REGULAR] = 2;
    assert(career_messages_deliver(&c, &data, &g, 0) == 1);
    assert(!career_messages_deliver(&c, &data, &g, 0));
    assert(!career_has_nonmessage_ownership(&c));
    assert(career_message_read(&c, data.sms[0].hash));
    assert(!career_has_nonmessage_ownership(&c));
    assert(career_grant(&c, "CAR/TEST") && career_has_nonmessage_ownership(&c));
    assert(career_revoke(&c, "CAR/TEST") && !career_has_nonmessage_ownership(&c));
    assert(career_grant(&c, "CEV/TEST") && career_has_nonmessage_ownership(&c));
    assert(career_revoke(&c, "CEV/TEST") && !career_has_nonmessage_ownership(&c));
    assert(career_save(&c, "build/career-messages.sav"));
    assert(career_load(&loaded, "build/career-messages.sav") == 1);
    assert(career_message_has(&loaded, data.sms[0].hash, 1));
    remove("build/career-messages.sav");
    /* A partial record disables the message table; absent data remains harmless. */
    put32(d + q - 4, 39); assert(shop_career_read(d, p, &data) && data.nsms == 0);
    assert(!shop_career_read(NULL, 0, &data) && data.nsms == 0);
    puts("PASS: synthetic message parsing, threshold delivery, deduplication and saved read state");
    return 0;
}
