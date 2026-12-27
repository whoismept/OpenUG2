/* Exercise shop transitions without opening a window or loading game files. */
#include <assert.h>
#include <stdio.h>
#include "../src/shop_ui.c"

int main(void) {
    UgFngObject objects[3] = {0};
    objects[0].type=UG_OBJ_GROUP; objects[0].guid=1;
    objects[1].type=UG_OBJ_TEXT; objects[1].guid=2;
    objects[1].name_hash=0x42ADB44Cu; objects[1].has_parent=1; objects[1].parent_guid=1;
    objects[2].type=UG_OBJ_TEXT; objects[2].guid=3;
    UgFngPackage package = {0}; package.obj=objects; package.nobj=3;
    GvScreen screen = {0};
    assert(gv_screen_attach(&screen,&package,NULL,"SyntheticChart.fng"));
    fe_dyno_chart_bind(&screen);
    assert(!screen.scene.nodes[0].app_hidden && !screen.scene.nodes[1].app_hidden);
    assert(screen.scene.nodes[2].app_hidden);
    gv_screen_free(&screen);
    ShopUi u = {0};
    ShopMenu m;
    shop_menu_begin(&m,0,SHOP_GARAGE);
    shop_menu_category(&m,"Car Select");
    shop_menu_item(&m,"Car", "", SHOP_DO_CAR,0,0,0);
    shop_menu_category(&m,"Dyno");
    shop_menu_item(&m,"Dyno", "", SHOP_DO_DYNO,0,0,0);
    u.menu=&m; u.want=u.shown=SU_CATEGORY; u.total=2; u.pick=-1;
    gc_init(&u.car,GC_RAIL_PAUSE); gc_set_entries(&u.car,2,NULL); gc_snap_to(&u.car,1);
    shop_ui_key(&u,SHOP_UI_ACCEPT);
    assert(u.want==SU_DYNO && shop_ui_inside(&u));
    assert(shop_ui_focus_item(&u)==-1 && shop_ui_open_cat(&u)==-1);
    shop_ui_key(&u,SHOP_UI_ACCEPT); assert(u.pick==-1);
    shop_ui_key(&u,SHOP_UI_RIGHT); assert(u.want==SU_DYNO);
    float t[9],g[4][9]={{0}};
    for(int i=0;i<9;i++){t[i]=.2f;g[2][i]=.1f;}
    shop_ui_dyno_car(&u,"FIRST",t,g,1000,7000,2);
    assert(u.dyno.valid && u.dyno.peak_torque>299);
    shop_ui_dyno_car(&u,"SECOND",NULL,g,0,0,0);
    assert(!u.dyno.valid && !strcmp(u.dyno_car,"SECOND"));
    shop_ui_key(&u,SHOP_UI_BACK); assert(u.want==SU_CATEGORY && u.cat==1);
    shop_ui_close(&u); assert(!m.open && !u.menu);
    /* Existing car browser still delivers its selection. */
    m.open=1; u.menu=&m; u.cat=0; u.total=1; u.off=0;
    u.want=u.shown=SU_ITEMS; gc_set_entries(&u.car,1,NULL); gc_snap_to(&u.car,0);
    shop_ui_key(&u,SHOP_UI_ACCEPT);
    assert(shop_ui_update(&u,0,0,NULL,NULL)==0);
    shop_ui_close(&u);
    puts("dyno UI: entry, back, no purchase, car change and existing selection passed");
    return 0;
}
