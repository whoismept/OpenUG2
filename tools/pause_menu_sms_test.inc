/* Synthetic delivery, old save compatibility and the real pause adapter. */
static void sms_checks(void) {
    static Career c, loaded;
    static ShopCareer data;
    career_new(&c);
    strcpy(data.sms[0].name, "SMS_INSTRUCTION");
    strcpy(data.sms[1].name, "SMS_LOC_TEXT_TEST");
    strcpy(data.sms[2].name, "SMS_UNLOCK_TEST");
    data.nsms = 3;
    for (int i = 0; i < 3; i++) data.sms[i].hash = shop_hash(data.sms[i].name);
    data.sms[1].trigger = 12; data.sms[1].arg = 2u << 16 | 3;
    data.sms[2].trigger = 12; data.sms[2].arg = data.sms[1].arg;
    data.region_count[2] = 3; data.region_kind[2] = SHOP_RACE_REGULAR;
    ShopProgress g = {0};
    assert(!career_messages_deliver(&c, &data, &g, 0));
    assert(career_messages_deliver(&c, &data, &g, 1) == 1);
    assert(!career_messages_deliver(&c, &data, &g, 1));
    g.wins[2][SHOP_RACE_URL] = 3;
    assert(!career_messages_deliver(&c, &data, &g, 0));
    g.wins[2][SHOP_RACE_REGULAR] = 2;
    assert(!career_messages_deliver(&c, &data, &g, 0));
    g.wins[2][SHOP_RACE_REGULAR] = 3;
    assert(career_messages_deliver(&c, &data, &g, 0) == 1);
    assert(!career_message_has(&c, data.sms[2].hash, 0));
    assert(!career_messages_deliver(&c, &data, &g, 0));
    assert(career_grant(&c, "CEV/00000017"));
    assert(career_grant(&c, "BODY/TEST"));
    c.money = 1234;
    assert(career_message_read(&c, data.sms[0].hash));
    assert(career_save(&c, "build/sms-test.sav"));
    assert(career_load(&loaded, "build/sms-test.sav") == 1);
    assert(loaded.money == 1234 && career_owns(&loaded, "BODY/TEST") && career_owns(&loaded, "CEV/00000017"));
    assert(career_message_has(&loaded, data.sms[0].hash, 1));
    assert(career_message_has(&loaded, data.sms[1].hash, 0) && !career_message_has(&loaded, data.sms[1].hash, 1));
    FILE *old = fopen("build/sms-old.sav", "w"); assert(old);
    fputs(CAREER_FILE_MAGIC "\nmoney 99\nevent 7 1 1 1\nown BODY/OLD\n", old); fclose(old);
    assert(career_load(&loaded, "build/sms-old.sav") == 1);
    assert(loaded.nowned == 1 && loaded.money == 99 && career_event_won(&loaded, 7));
    assert(!career_message_has(&loaded, data.sms[0].hash, 0));

    PauseMenu *p = calloc(1, sizeof *p); assert(p);
    ug_strtab_init(&p->assets.strings);
    ug_strtab_add(&p->assets.strings, "SMS_INSTRUCTION_SUBJECT", "Synthetic instruction");
    char body[1100]; memset(body, 'a', sizeof body - 1); body[sizeof body - 1] = 0;
    ug_strtab_add(&p->assets.strings, "SMS_INSTRUCTION_BODY", body);
    pause_menu_set_messages(p, &c, &data, "build/sms-test.sav");
    pause_menu_open(p); pause_menu_update(p, .01f);
    assert(p->ps.entries[1].id == PE_SMS && p->ps.entries[1].action == PE_ACT_OPEN_SMS);
    pause_key(p, PMK_RIGHT); pause_key(p, PMK_ACCEPT);
    pause_menu_update(p, .4f);
    assert(p->sms_active && p->sms.n == 2 && p->sms.sel == 1);
    pause_key(p, PMK_UP); pause_key(p, PMK_ACCEPT);
    assert(fe_sms_showing(&p->sms) && strlen(fe_sms_text(&p->sms)->body) == strlen(body));
    p->view = PM_SMS;
    UgRect back = pause_button_bounds(p, PAUSE_BACK), read = pause_button_bounds(p, PAUSE_CONTINUE);
    pause_pointer_press(p, back.x + back.w/2, back.y + back.h/2); assert(!fe_sms_showing(&p->sms));
    pause_pointer_press(p, read.x + read.w/2, read.y + read.h/2); assert(fe_sms_showing(&p->sms));
    pause_pointer_press(p, back.x + back.w/2, back.y + back.h/2); assert(!fe_sms_showing(&p->sms));
    pause_key(p, PMK_DOWN); pause_key(p, PMK_ACCEPT);
    assert(fe_sms_showing(&p->sms) && !fe_sms_unread(&p->sms));
    assert(career_load(&loaded, "build/sms-test.sav") == 1 && career_message_has(&loaded, data.sms[1].hash, 1));
    pause_key(p, PMK_BACK); pause_key(p, PMK_BACK);
    assert(!p->sms_active && p->open);
    pause_open_messages(p); assert(!fe_sms_unread(&p->sms));
    /* A failed save must leave the row unread and keep it in the list. */
    char key[32]; career_message_key(key, data.sms[1].hash, 1); career_revoke(&c, key);
    pause_menu_set_messages(p, &c, &data, "build/missing-directory/sms.sav");
    pause_open_messages(p); pause_message_read(p);
    assert(!fe_sms_showing(&p->sms) && fe_sms_unread(&p->sms) == 1 && !career_message_has(&c, data.sms[1].hash, 1));
    /* Shop/car changes retain receipts; New Career removes them. */
    career_buy(&c, "CAR/TEST", 100); assert(career_message_has(&c, data.sms[0].hash, 1));
    career_new(&c); pause_open_messages(p); assert(p->sms.n == 0);
    pause_menu_set_messages(p, NULL, NULL, NULL); pause_menu_open(p);
    for (int i = 0; i < p->ps.n; i++) assert(p->ps.entries[i].id != PE_SMS);
    ug_strtab_free(&p->assets.strings);
    pause_menu_destroy(p);
    remove("build/sms-test.sav"); remove("build/sms-old.sav");
    puts("PASS: delivery boundaries, duplicate prevention, old saves, receipts/read roundtrip, full text, pause routing, failed-save rollback, ownership and reset");
}

static unsigned char *sms_read_file(const char *path, long *len) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) || (*len = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET)) { fclose(f); return NULL; }
    unsigned char *d = malloc((size_t)*len);
    if (!d || fread(d, 1, (size_t)*len, f) != (size_t)*len) { free(d); d = NULL; }
    fclose(f); return d;
}
static int sms_data_checks(const char *root) {
    if (!root) { puts("SKIP: provide a player data directory"); return 77; }
    char path[1024]; long len;
    snprintf(path, sizeof path, "%s/GLOBAL/GLOBALB.BUN", root);
    unsigned char *d = sms_read_file(path, &len);
    if (!d) { puts("SKIP: career data unavailable"); return 77; }
    static ShopCareer data;
    assert(shop_career_read(d, len, &data)); free(d);
    assert(data.nsms == 167);
    int kinds[10] = {0};
    for (int i = 0; i < data.nsms; i++) { assert(data.sms[i].kind < 10); kinds[data.sms[i].kind]++; }
    assert(kinds[1] == 34 && kinds[3] == 38 && kinds[5] == 53 && kinds[9] == 42);
    UgAssets assets; char error[256];
    assert(ug_assets_open_ingame(&assets, root, NULL, error, sizeof error));
    FeSms *mail = calloc(1, sizeof *mail); assert(mail);
    FeSmsItem *items = calloc(5, sizeof *items); assert(items);
    int selected[5], n = 0;
    for (int i = 0; i < data.nsms; i++)
        if (!strcmp(data.sms[i].name, "SMS_INSTRUCTION") || !strncmp(data.sms[i].name, "SMS_LOC_TEXT_", 13)) {
            assert(n < 5); selected[n++] = i;
        }
    assert(n == 5 && fe_sms_build(&data, &assets.strings, selected, n, items, 5) == 5);
    for (int i = 0; i < 5; i++) {
        char key[64]; snprintf(key, sizeof key, "%s_BODY", items[i].name);
        const char *body = ug_strtab_get(&assets.strings, ug_hash_upper(key));
        assert(items[i].subject[0] && body && !strcmp(body, items[i].body));
        assert(ug_strtab_get(&assets.strings, data.sms[selected[i]].sender));
    }
    fe_sms_open_list(mail, items, 5); free(items);
    GvScreen scr = {0}; assert(fe_sms_bind(mail, &scr, &assets));
    fe_sms_sync(mail, &scr);
    assert(scr.scene.n == 142);
    printf("PASS: 167 records, 34/38/53/42 kinds, five complete bodies and sender keys, 142-node authored mailbox binding\n");
    gv_screen_free(&scr); free(mail); ug_assets_close(&assets);
    return 0;
}
