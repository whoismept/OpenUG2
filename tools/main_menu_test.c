/* Front-end pointer checks with made-up scene geometry; optional installed-data inspection. */
#include <stdio.h>
#include <string.h>
#include "../src/main_menu.c"
#define finish finish_package
#include "synth_pkgs.h"
#undef finish

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); failures++; } } while (0)
static Pkg *pkg;
static void setup(MainMenu *m, MmScreen s) {
    drop_screen(m); free(pkg); pkg = calloc(1, sizeof *pkg);
    memset(m, 0, sizeof *m);
    m->open = m->visual = 1; m->shown = s;
    gc_init(&m->car, GC_RAIL_HUB); gc_set_entries(&m->car, 3, NULL); gc_snap_to(&m->car, 1);
    m->n = 3;
    for (int i = 0; i < 3; i++) m->entry[i].act = DO_CAREER;
    UgFngObject *g = add(pkg, UG_OBJ_GROUP, "moving group", 0, -140, .7f, .8f);
    add(pkg, UG_OBJ_IMAGE, "ScrollBar_Arrow_1", -280, 0, 30, 20);
    add(pkg, UG_OBJ_IMAGE, "ScrollBar_Arrow_2", 280, 0, 30, 20);
    for (int i = 0; i < 3; i++) add(pkg, UG_OBJ_IMAGE, NULL, (i - 1) * 150, 0, 80, 40);
    add(pkg, UG_OBJ_IMAGE, NULL, 0, 0, 70, 30)->name_hash = N_QC_LOGO;
    for (int i = 1; i < pkg->n; i++) { pkg->obj[i].has_parent = 1; pkg->obj[i].parent_guid = g->guid; }
    finish_package(pkg); CHECK(gv_screen_attach(&m->scr, &pkg->pk, NULL, "pointer fixture"));
    for (int i = 1; i < m->scr.scene.n; i++) {
        m->scr.scene.nodes[i].tex = 1; m->scr.scene.nodes[i].untextured = 0;
    }
    m->cv.scr = &m->scr; m->cv.bound = 1; m->cv.nslots = 3;
    for (int i = 0; i < 3; i++) m->cv.slot[i] = 3 + i;
    m->nlist = 15; m->off = 5; m->ncars = m->npick = 3; m->qcar = m->at = 1;
    for (int i = 0; i < 3; i++) m->pick[i] = i;
}
static void click(MainMenu *m, float x, float y) { main_menu_pointer(m, x + 320, y + 240, 1); }
static void at(MainMenu *m, int node) {
    float x = m->scr.scene.nodes[node].we, y = m->scr.scene.nodes[node].wf;
    click(m, x, y);
}
static void synthetic(void) {
    MainMenu m = {0};
    const MmScreen screens[] = { MM_MAIN, MM_CAREER, MM_QR_MODE, MM_QR_TRACK, MM_QR_CAR };
    for (int k = 0; k < 5; k++) {
        setup(&m, screens[k]);
        click(&m, GC_ARROW_R_X, GC_ARROW_Y); click(&m, m.car.master_x, m.car.master_y);
        click(&m, m.car.master_x + GC_PITCH, m.car.master_y);
        CHECK(m.car.cur == 1 && m.qcar == 1 && m.shown == screens[k]);
        at(&m, 2); CHECK(screens[k] == MM_QR_CAR ? m.qcar == 2 : screens[k] == MM_QR_TRACK ? qr_pos(&m) == 7 : m.car.cur == 2);
        int cur = m.car.cur, car = m.qcar;
        at(&m, 2); CHECK(m.car.cur == cur && m.qcar == car);
        if (screens[k] == MM_QR_TRACK) CHECK(qr_pos(&m) == 7);
        setup(&m, screens[k]); at(&m, 1);
        CHECK(screens[k] == MM_QR_CAR ? m.qcar == 0 : screens[k] == MM_QR_TRACK ? qr_pos(&m) == 5 : m.car.cur == 0);
        setup(&m, screens[k]); m.scr.scene.nodes[2].app_hidden = 1; at(&m, 2);
        CHECK(m.car.cur == 1 && m.qcar == 1);
        m.scr.scene.nodes[2].app_hidden = 0; m.scr.scene.nodes[2].wcolor.a = 0; at(&m, 2);
        CHECK(m.car.cur == 1 && m.qcar == 1);
        setup(&m, screens[k]); m.scr.scene.nodes[0].app_hidden = 1; at(&m, 2);
        CHECK(m.car.cur == 1 && m.qcar == 1);
        setup(&m, screens[k]); m.visual = 0; at(&m, 2); CHECK(m.car.cur == 1 && m.qcar == 1);
        if (screens[k] == MM_QR_CAR) continue;
        setup(&m, screens[k]); at(&m, 5); CHECK(screens[k] == MM_QR_TRACK ? qr_pos(&m) == 7 : m.car.cur == 2);
        setup(&m, screens[k]); m.car.disabled[2] = 1; at(&m, 5); CHECK(m.car.cur == 1);
        m.car.disabled[2] = 0; m.scr.scene.nodes[5].app_hidden = 1; at(&m, 5); CHECK(m.car.cur == 1);
        setup(&m, screens[k]); m.pointer_wait = 1; at(&m, 2); CHECK(m.car.cur == 1);
        m.pointer_wait = 0; gc_step(&m.car, -1); at(&m, 2); CHECK(m.car.cur == 0);
    }
    setup(&m, MM_QR_CAR);
    m.npick = 2; m.pick[0] = 2; m.pick[1] = 0; m.at = 0; m.qcar = 2;
    at(&m, 2); CHECK(m.at == 1 && m.qcar == 0);
    setup(&m, MM_QR_CAR);
    MmCar cars[3] = {{.name="A"}, {.name="B", .custom=1}, {.name="C", .career=1}};
    m.cars = cars; m.filter[0] = MM_CARS_STOCK;
    pkg->obj[6].name_hash = N_QC_FILTER_R;
    at(&m, 6); CHECK(m.filter[0] == MM_CARS_MINE && m.qcar == 1 && m.npick == 1);
    pkg->obj[6].name_hash = N_QC_FILTER_L;
    m.scr.scene.nodes[6].app_hidden = 1; at(&m, 6); CHECK(m.filter[0] == MM_CARS_MINE);
    m.scr.scene.nodes[6].app_hidden = 0; at(&m, 6); CHECK(m.filter[0] == MM_CARS_STOCK);
    setup(&m, MM_CUST_CAR); m.filter[1] = MM_CARS_MINE; m.cust = 1;
    UgFngObject delicon = {0}; UgNode delnode = {0};
    delicon.name_hash = hb_icon[4]; delnode.obj = &delicon; delnode.visible = 1;
    delnode.we = 200; delnode.wf = 200;
    m.bar.loaded = 1; m.bar.scene.nodes = &delnode; m.bar.scene.n = 1;
    click(&m, 200, 200); CHECK(m.dlg.open && m.dlg_kind == DLG_DELETE);
    m.bar.loaded = 0;
    setup(&m, MM_MAIN);
    /* The scaled quad ends at x=28; the unscaled box would incorrectly include x=35. */
    CHECK(gv_image_hit(&m.scr, 4, 27, -140)); CHECK(!gv_image_hit(&m.scr, 4, 35, -140));
    CHECK(!gv_image_hit(&m.scr, -1, 0, 0)); CHECK(!gv_image_hit(&m.scr, 100, 0, 0));
    m.scr.scene.nodes[4].tex = 0; CHECK(!gv_image_hit(&m.scr, 4, 0, -140));
    m.scr.scene.nodes[4].tex = 1;
    m.scr.scene.nodes[4].props.w[UG_P_SIZE] = 0; CHECK(!gv_image_hit(&m.scr, 4, 0, -140));
    m.scr.scene.nodes[4].props.w[UG_P_SIZE] = 80;
    /* Rotate a narrow quad: bounding-box corners outside the quad stay inert. */
    m.scr.scene.nodes[4].wa = .7071f; m.scr.scene.nodes[4].wb = .7071f;
    m.scr.scene.nodes[4].wc = -.7071f; m.scr.scene.nodes[4].wd = .7071f;
    CHECK(gv_image_hit(&m.scr, 4, 20, -120)); CHECK(!gv_image_hit(&m.scr, 4, 35, -175));
    setup(&m, MM_MAIN); at(&m, 4); CHECK(m.shown == MM_CAREER && m.pointer_wait);
    click(&m, 0, -140); CHECK(m.shown == MM_CAREER);
    setup(&m, MM_CAREER); m.entry[1].act = DO_NEW; m.saved = 1; at(&m, 4); CHECK(m.dlg.open);
    at(&m, 2); CHECK(m.car.cur == 1 && m.dlg.open);
    setup(&m, MM_QR_CAR); m.scr.scene.nodes[6].app_hidden = 1; at(&m, 6); CHECK(m.open);
    m.scr.scene.nodes[6].app_hidden = 0; at(&m, 6); CHECK(!m.open && m.pending == MM_QUICK_RACE);
    setup(&m, MM_MAIN); m.scr.draw_ok = 0; at(&m, 2); CHECK(m.car.cur == 1);
    setup(&m, MM_MAIN);
    UgFngObject icon = {0}; UgNode node = {0};
    icon.name_hash = hb_icon[0]; node.obj = &icon; node.visible = 1;
    node.we = m.scr.scene.nodes[2].we; node.wf = m.scr.scene.nodes[2].wf;
    m.bar.loaded = 1; m.bar.scene.nodes = &node; m.bar.scene.n = 1; m.bar_hover = -1;
    at(&m, 2); CHECK(m.dlg.open && m.car.cur == 1); m.bar.loaded = 0;
    drop_screen(&m); free(pkg); pkg = NULL;
}
static void print_node(const MainMenu *m, const char *label, int i) {
    if (i < 0) { printf(" %s=absent", label); return; }
    const UgNode *n = &m->scr.scene.nodes[i];
    printf(" %s=(%.1f,%.1f)%s", label, n->we + 320, n->wf + 240,
           gv_image_hit(&m->scr, i, n->we, n->wf) ? "" : "[hidden]");
}
static void installed(void) {
    const char *data = getenv("OPENUG2_DATA");
    if (!data || !*data) { puts("SKIP installed screens: OPENUG2_DATA is unset"); return; }
    MainMenu m = {0};
    if (!ug_assets_open_ingame(&m.assets, data, NULL, m.status, sizeof m.status)) {
        printf("SKIP installed screens: %s\n", m.status); ug_assets_close(&m.assets); return;
    }
    m.assets_open = m.compatible = m.open = 1; m.saved = 1;
    MmTrack tracks[3] = { { .kind = 1 }, { .kind = 2 }, { .kind = 1 } };
    MmCar cars[3] = {0};
    /* Select an installed logo without embedding a catalogue of the player's cars. */
    for (int i = 0; i < m.assets.tex.n; i++) {
        const char *name = m.assets.tex.t[i].name;
        if (!strncmp(name, "SECONDARY_LOGO_", 15)) { snprintf(cars[0].name, sizeof cars[0].name, "%s", name + 15); break; }
    }
    cars[1] = cars[2] = cars[0]; main_menu_set_quick_race(&m, tracks, 3, cars, 3, 1);
    const MmScreen screens[] = { MM_MAIN, MM_CAREER, MM_QR_MODE, MM_QR_TRACK, MM_QR_CAR };
    const char *names[] = { "main", "career", "race mode", "track", "car" };
    for (int k = 0; k < 5; k++) {
        m.nlist = 3; for (int i = 0; i < 3; i++) m.list[i] = i;
        load_screen(&m, screens[k], 0); CHECK(m.visual);
        if (!m.visual) { printf("%s unavailable: %s\n", names[k], m.status); continue; }
        for (int i = 0; i < 120; i++) main_menu_update(&m, 1.0f / 60);
        printf("%s:", names[k]);
        print_node(&m, "left", ug_scene_find_name(&m.scr.scene, hn("ScrollBar_Arrow_1")));
        print_node(&m, "right", ug_scene_find_name(&m.scr.scene, hn("ScrollBar_Arrow_2")));
        if (screens[k] == MM_QR_CAR) {
            print_node(&m, "logo", ug_scene_find_name(&m.scr.scene, N_QC_LOGO)); printf(" neighbour=absent");
        } else {
            print_node(&m, "focus", m.cv.slot[m.car.cur]); print_node(&m, "neighbour-right", m.cv.slot[m.car.cur + 1]);
        }
        puts("");
        int cur = m.car.cur, car = m.qcar;
        click(&m, GC_ARROW_R_X, GC_ARROW_Y); CHECK(m.car.cur == cur && m.qcar == car);
        int right = ug_scene_find_name(&m.scr.scene, hn("ScrollBar_Arrow_2"));
        if (right >= 0 && gv_image_hit(&m.scr, right, m.scr.scene.nodes[right].we, m.scr.scene.nodes[right].wf)) {
            at(&m, right); CHECK(screens[k] == MM_QR_CAR ? m.qcar > car : m.car.cur > cur);
        }
    }
    drop_screen(&m); drop_bar(&m); ug_assets_close(&m.assets);
}
int main(int argc, char **argv) {
    synthetic();
    if (argc > 1 && !strcmp(argv[1], "--real")) installed();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    else puts("main menu pointer tests passed");
    return failures != 0;
}
