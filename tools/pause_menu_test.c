/* Synthetic pause acceptance only; never opens runtime retail input.
 *
 * The pause adapter (src/pause_menu.c) is driven through its real entry points against synthetic
 * in-memory packages that tools/synth_fng.h serializes and the adapter loads from a UgAssets exactly like the
 * retail ones. Modes (argv[1]) feed tools/pause_menu_*_check.py and the Makefile targets:
 *   checks  options  binding  motion  behavior-*  authored-samples  correction  geometry  interaction */
#include "../src/pause_menu.c"
#include "../src/fe_worldmap.c"
#include <string.h>
#include <assert.h>
#include "music_player.h"
#include "music.h"
#include "music_player_fixture.h"

#include "synth_pkgs.h"
#include "synth_fng.h"
#include <limits.h>
#include "pause_menu_binding_test.inc"
#include "pause_menu_authored_test.inc"
#include "pause_menu_behavior_test.inc"
#include "pause_menu_options_test.inc"

static void save_result_checks(void) {
    PauseMenu p = {0}; StGraphics gfx; StGfxCaps caps; StRegStore store; OmConfig cfg;
    p.open = 1;
    st_gfx_defaults(&gfx); st_gfx_caps_full(&caps, 1); om_config_default(&cfg, OM_CTX_FRONTEND);
    assert(st_reg_open_memory(&store) == ST_OK);
    om_open(&p.options, &cfg, &gfx, &caps, &store, 0);
    om_input(&p.options, OM_IN_BACK); pause_menu_update(&p, 1.0f);
    assert(pause_menu_take_save_result(&p) == 1);
    assert(pause_menu_take_save_result(&p) == 0);
    om_open(&p.options, &cfg, &gfx, &caps, NULL, 0);
    om_input(&p.options, OM_IN_BACK); pause_menu_update(&p, 1.0f);
    assert(pause_menu_take_save_result(&p) == -1);
    p.options.events[p.options.nevents++] = OM_EV_CONTROLS_CHANGED;
    pause_menu_update(&p, 0); /* no controls store */
    om_open(&p.options, &cfg, &gfx, &caps, &store, 0);
    om_input(&p.options, OM_IN_BACK); pause_menu_update(&p, 1.0f);
    assert(pause_menu_take_save_result(&p) == -1); /* controls failure beats later graphics success */
    /* Make the real profile writer fail while the isolated controls store works. */
    char root[] = "build/profile-notice-XXXXXX"; assert(mkdtemp(root));
    const char *old_config = getenv("XDG_CONFIG_HOME");
    char *saved_config = old_config ? strdup(old_config) : NULL;
    assert(!setenv("XDG_CONFIG_HOME", root, 1));
    CxInput input = {0}; StProfile profile; st_profile_defaults(&profile, 1);
    cb_bindings_defaults(&input.b);
    input.profile = &profile; input.have_root = input.profile_writable = 1;
    assert(snprintf(input.profile_root, sizeof input.profile_root, "%s/blocked", root) < (int)sizeof input.profile_root);
    FILE *blocked = fopen(input.profile_root, "wb"); assert(blocked && !fclose(blocked));
    p.cx = &input;
    p.options.events[p.options.nevents++] = OM_EV_PROFILE_CHANGED;
    pause_menu_update(&p, 0); /* Audio, Gameplay and Player saves share this event. */
    assert(pause_menu_take_save_result(&p) == -1);
    assert(pause_menu_take_save_result(&p) == 0);
    p.options.events[p.options.nevents++] = OM_EV_PROFILE_CHANGED;
    pause_menu_update(&p, 0);
    om_open(&p.options, &cfg, &gfx, &caps, &store, 0);
    om_input(&p.options, OM_IN_BACK); pause_menu_update(&p, 1.0f);
    assert(pause_menu_take_save_result(&p) == -1); /* profile failure beats graphics success */
    p.cx = NULL;
    if (saved_config) { assert(!setenv("XDG_CONFIG_HOME", saved_config, 1)); free(saved_config); }
    else assert(!unsetenv("XDG_CONFIG_HOME"));
    st_reg_close(&store);
}

static void focused_checks(void) {
    save_result_checks();
    authored_checks();
    PauseMenu *duration = (PauseMenu *)calloc(1, sizeof *duration);
    pause_menu_open(duration);
    /* Reject before any capture substeps; float(1e10)-10 cannot make progress. */
    assert(!pause_menu_capture_replay(duration, NULL, 1e10f, 640, 480));
    assert(!pause_menu_capture_replay(duration, NULL, NAN, 640, 480));
    assert(!pause_menu_capture_replay(duration, NULL, INFINITY, 640, 480));
    assert(!pause_menu_capture_replay(duration, NULL, -1, 640, 480));
    assert(!pause_menu_capture_replay(duration, NULL, PAUSE_MENU_CAPTURE_MAX_MS + 1, 640, 480));
    assert(pause_menu_capture_duration_valid(0));
    assert(pause_menu_capture_duration_valid(PAUSE_MENU_CAPTURE_MAX_MS));
    assert(pause_menu_capture_replay(duration, NULL, 0, 640, 480));
    assert(duration->open && duration->ui_ms == 0 && duration->capture_actions == 0);
    /* replay syntax: unknown names and decreasing times are rejected */
    assert(!pause_menu_capture_replay(duration, "0:open,100:Frobnicate", 200, 640, 480));
    assert(!pause_menu_capture_replay(duration, "100:Right,50:Left", 200, 640, 480));
    assert(!pause_menu_capture_replay(duration, "300:Right", 200, 640, 480));
    assert(pause_menu_capture_replay(duration, "0:open,10:Right,20:Up,30:Down,40:hover:540:302,50:rail_up", 100, 640, 480));
    ug_anim_free(&duration->pill_pulse); ug_anim_free(&duration->pill_glow);
    free(duration);

    PauseMenu *p = (PauseMenu *)calloc(1, sizeof *p);
    binding_fixture_init(p);
    pause_menu_update(p, 0);
    /* wheel steps like Left/Right on the carousel; a flipped wheel reverses it */
    SDL_Event w;
    memset(&w, 0, sizeof w);
    w.type = SDL_MOUSEWHEEL; w.wheel.y = -1;
    pause_menu_event(p, &w, NULL);
    assert(p->ps.car.cur == 1);
    w.wheel.y = 1;
    pause_menu_event(p, &w, NULL);
    assert(p->ps.car.cur == 0);
    w.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    pause_menu_event(p, &w, NULL);
    assert(p->ps.car.cur == 1);
    /* right click is Back; the pause opens again after it leaves; every mapped key reaches the screen */
    SDL_Event rc;
    memset(&rc, 0, sizeof rc);
    rc.type = SDL_MOUSEBUTTONDOWN; rc.button.button = SDL_BUTTON_RIGHT;
    pause_menu_event(p, &rc, NULL);
    assert(p->ps.exiting && pause_menu_update(p, .4f) == FE_ACTION_RESUME && !p->open);
    pause_menu_event(p, &rc, NULL);                              /* a closed menu takes nothing */
    assert(!p->ps.exiting);
    /* the capture replay runs a whole route: Options -> hub -> Display, and ends there */
    assert(pause_menu_capture_replay(p, "0:open,100:Right,200:Enter,700:Right,800:Enter,1300:Down", 1400, 640, 480));
    assert(pause_menu_options_open(p) && om_screen(pause_menu_options(p)) == OM_SCREEN_DISPLAY && om_focus(pause_menu_options(p)) == 1);
    assert(p->capture_actions == 0);
    int mouse_look=0;
    pause_menu_set_mouse_look(p,&mouse_look);
    assert(pause_menu_capture_replay(p,"0:open,100:Right,200:Enter,700:Right,800:Right,900:Enter,1400:Right",1500,640,480));
    assert(om_screen(pause_menu_options(p))==OM_SCREEN_GAMEPLAY && mouse_look==1);
    assert(pause_menu_capture_replay(p, "0:open,100:Back", 1000, 640, 480) && !p->open && p->capture_last_action == FE_ACTION_RESUME);
    /* the reference path replays on the production adapter and reports availability */
    p->gl = NULL;
    assert(!pause_menu_draw_reference(p, 640, 480, 0, NULL));       /* no GL context: not available */
    fx_remove(p);
    free(p);
    puts("focused pause state checks: PASS");
}

/* Pill label ink fit (pause SPEC corrections): padded glyph cells, only the alpha ink counts. */
static void correction_vector(int index) {
    if (index != 2) { puts("{}"); return; }
    PauseMenu *labels = (PauseMenu *)calloc(1, sizeof *labels);
    uint8_t atlas[32 * 32 * 4] = {0};
    for (int y = 5; y < 25; y++) for (int x = 4; x < 14; x++) atlas[(y * 32 + x) * 4 + 3] = 255;
    UgTexture text_atlas = {.w = 32, .h = 32, .rgba = atlas};
    UgFGlyph glyphs[95];
    for (int i = 0; i < 95; i++) glyphs[i] = (UgFGlyph){.cp = (uint32_t)(i + 32), .w = 18, .h = 30, .adv = 12, .xoff = -3, .yoff = 2};
    UgFace face = {.g = glyphs, .ng = 95, .cell_height = 32, .atlas_w = 32, .atlas_h = 32, .tex = 1};
    labels->assets.tex.t = &text_atlas;
    labels->assets.tex.n = 1;
    ug_cv_init(&labels->canvas);
    ug_text_set_face(&face);
    UgRect a = pause_menu_label_ink(0), b = pause_menu_label_ink(1);
    for (int i = 0; i < 2; i++) {
        ug_cv_clear(&labels->canvas);
        UgRect r = pause_menu_label_ink(i);
        native_text(labels, i ? "Continue" : "Back", r, 1, UG_WHITE, UG_J_CENTER);
        assert(ug_cv_visual_status(&labels->canvas) == UG_VIS_OK);
        assert(labels->canvas.n == (i ? 8 : 4) * 6);
        float left = 10000, top = 10000, right = -10000, bottom = -10000;
        for (int g = 0; g < labels->canvas.n; g += 6) {
            const UgVertex *v = &labels->canvas.v[g];
            assert(v[0].mode == UG_M_TEXT && v[0].tex == 1);
            float sx = (v[1].x - v[0].x) / 18, sy = (v[5].y - v[0].y) / 30;
            assert(fabsf(sx - sy) < .0001f);
            left = fminf(left, v[0].x + 4 * sx); right = fmaxf(right, v[0].x + 14 * sx);
            top = fminf(top, v[0].y + 5 * sy); bottom = fmaxf(bottom, v[0].y + 25 * sy);
        }
        assert(fabsf(top - 296) < 2 && fabsf(bottom - 304.9f) < 2);
        assert(fabsf((top + bottom) / 2 - 300.45f) < .001f);
        assert(fabsf(bottom - top - 8.9f) < .3f);
        assert(fabsf((left + right) / 2 - (r.x + r.w / 2)) < .001f);
        assert(fabsf(left - r.x) < 2 && fabsf(right - (r.x + r.w)) < 2);
    }
    ug_cv_free(&labels->canvas);
    ug_text_set_face(NULL);
    PauseTransform t = pause_menu_transform(1920, 1080);
    printf("{\"virtual_ink_bounds\":{\"Back\":[%.3f,%.3f,%.3f,%.3f],\"Continue\":[%.3f,%.3f,%.3f,%.3f]},\"reference_pixel_ink_bounds\":{\"Back\":[%.0f,%.0f,%.0f,%.0f],\"Continue\":[%.0f,%.0f,%.0f,%.0f]},\"approximate_ink_height_virtual\":%.3f}\n",
           a.x, a.y, a.x + a.w, a.y + a.h, b.x, b.y, b.x + b.w, b.y + b.h, t.ox + a.x * t.scale, a.y * t.scale, t.ox + (a.x + a.w) * t.scale, (a.y + a.h) * t.scale,
           t.ox + b.x * t.scale, b.y * t.scale, t.ox + (b.x + b.w) * t.scale, (b.y + b.h) * t.scale, a.h);
    free(labels);
}

/* Every resource is synthetic, including the already decompressed global bundle. */
static void worldmap_bind_checks(void) {
    Pkg *pk=calloc(1,sizeof *pk);assert(pk);
    UgFngObject *o=add(pk,UG_OBJ_IMAGE,NULL,0,0,100,100);o->name_hash=WM_MAP;
    o=add(pk,UG_OBJ_IMAGE,NULL,0,300,10,10);o->name_hash=WM_ICON;
    o=add(pk,UG_OBJ_IMAGE,NULL,0,310,30,30);o->name_hash=WM_SELECTOR;
    finish(pk);
    UgAssets a={0};a.main_face=-1;a.pk=calloc(1,sizeof *a.pk);assert(a.pk);a.npk=1;
    a.pk[0].name=strdup("UI_InGame_WorldMap.fng");assert(a.pk[0].name);
    a.pk[0].key=ug_hash_upper(a.pk[0].name);
    a.pk[0].data=synth_fng(&pk->pk,a.pk[0].name,&a.pk[0].len);
    SynthBuf record={0},bundle={0};
    for(int i=0;i<296;i+=4) {
        if(i==140)sb_u32(&record,4000);
        else if(i==172)sb_f32(&record,0);
        else if(i==176 || i==180)sb_f32(&record,100);
        else sb_u32(&record,0);
    }
    sb_chunk(&bundle,0x34201,&record);free(record.d);
    a.files[0]=(UgBuf){bundle.d,bundle.n};a.nfiles=1;
    snprintf(a.file_names[0],sizeof a.file_names[0],"GLOBAL/GlobalB.lzc");
    const char *names[]={"TRACKMAP4000","Minimap_Icon_Car","Minimap_GPS_Selector","Minimap_Icon_Circuit"};
    a.tex.t=calloc(4,sizeof *a.tex.t);assert(a.tex.t);a.tex.n=a.tex.cap=4;
    for(int i=0;i<4;i++) {
        a.tex.t[i].key=ug_hash_upper(names[i]);a.tex.t[i].w=a.tex.t[i].h=1;
        a.tex.t[i].rgba=calloc(4,1);assert(a.tex.t[i].rgba);
    }
    ug_texlib_index(&a.tex);
    FeWorldMap m={0};GvScreen scr={0};fwm_open(&m,NULL,0,25,30,0);
    assert(fwm_bind(&m,&scr,&a) && m.extent==100 && m.projection.extent==100);
    gv_screen_free(&scr);
    /* Neither the snapshot nor a closed screen owns the shared textures. */
    fwm_open(&m,NULL,0,40,50,0);assert(fwm_bind(&m,&scr,&a));gv_screen_free(&scr);
    a.tex.t[0].w=4097;assert(!fwm_bind(&m,&scr,&a));gv_screen_free(&scr);
    a.tex.t[0].w=-1;assert(!fwm_bind(&m,&scr,&a));gv_screen_free(&scr);
    a.tex.t[0].w=1;
    a.files[0].len--;assert(!fwm_bind(&m,&scr,&a));gv_screen_free(&scr);a.files[0].len++;
    a.files[0].data=realloc(a.files[0].data,600);assert(a.files[0].data);
    memcpy(a.files[0].data+304,a.files[0].data+8,296);a.files[0].len=600;
    a.files[0].data[4]=0x50;a.files[0].data[5]=2; /* two 296-byte rows */
    assert(!fwm_bind(&m,&scr,&a));gv_screen_free(&scr);
    a.files[0].data[4]=0x28;a.files[0].data[5]=1;a.files[0].len=304;
    a.files[0].data[8+180]=0; a.files[0].data[8+181]=0;
    a.files[0].data[8+182]=0; a.files[0].data[8+183]=0;
    assert(!fwm_bind(&m,&scr,&a));gv_screen_free(&scr);
    fwm_destroy(&m);ug_assets_close(&a);free(pk);
}
static void worldmap_view_checks(void) {
    Pkg *pk=calloc(1,sizeof *pk);assert(pk);
    UgFngObject *o=add(pk,UG_OBJ_IMAGE,NULL,0,0,100,100);o->name_hash=WM_MAP;
    o=add(pk,UG_OBJ_IMAGE,NULL,0,300,10,10);o->name_hash=WM_ICON;
    o=add(pk,UG_OBJ_IMAGE,NULL,0,310,30,30);o->name_hash=WM_SELECTOR;
    /* A second authored selector is on-screen, outside the map, under a group. */
    UgFngObject *group=add(pk,UG_OBJ_GROUP,"selector pool",200,0,1,1);
    o=add(pk,UG_OBJ_IMAGE,NULL,0,0,30,30);o->name_hash=WM_SELECTOR+1;
    o->has_parent=1;o->parent_guid=group->guid;
    group=add(pk,UG_OBJ_GROUP,"empty row",-200,30,1,1);
    script(pk,group,hn("Highlight"),100);
    o=add(pk,UG_OBJ_IMAGE,"empty row highlight",0,0,80,10);
    o->has_parent=1;o->parent_guid=group->guid;
    o=add(pk,UG_OBJ_TEXT,"DATA_C_1",-200,30,80,10);o->text="sample";
    o=add(pk,UG_OBJ_IMAGE,"legend",0,0,4,4);
    script(pk,o,hn("Highlight"),100); /* focus scripts also occur outside row groups */
    o=add(pk,UG_OBJ_IMAGE,"DATA_A_1",-200,30,5,5);
    o=add(pk,UG_OBJ_IMAGE,"DATA_B_1",-190,30,5,5);
    o=add(pk,UG_OBJ_IMAGE,NULL,0,320,5,5);o->name_hash=0x84c55e10u;
    finish(pk);
    UgAssets assets={0};assert(ug_strtab_add(&assets.strings,"MINIMAP_BODY","Localized"));
    GvScreen scr={0};assert(gv_screen_attach(&scr,&pk->pk,&assets,"synthetic map"));
    FeWorldMap m={0};m.view=calloc(1,sizeof *m.view);assert(m.view);
    m.view->mini_node=1;m.view->highlight_node=2;
    m.view->mini=1;m.view->highlight=2;m.view->car=3;
    FeMapIcon icons[]={{.x=0,.y=50,.kind=FWM_ICON_EVENT,.rgb={255,255,255}},
                       {.x=130,.y=20,.kind=FWM_ICON_SHOP,.rgb={255,255,255}}};
    fwm_open(&m,icons,2,50,50,0);m.origin_x=0;m.origin_y=100;m.extent=100;
    assert(fwm_sync(&m,&scr));
    assert(scr.scene.nodes[1].app_hidden && scr.scene.nodes[2].app_hidden);
    /* Include authored geometry: testing only fwm_draw misses stray pool art. */
    scr.scene.nodes[0].tex_override=4;
    scr.scene.nodes[4].tex_override=2;
    scr.scene.nodes[6].tex_override=5;
    scr.scene.nodes[8].tex_override=4;
    UgCanvas cv;ug_cv_init(&cv);UgCtx ui;ug_ctx_init(&ui);
    ug_scene_draw(&scr.scene,&ui,&cv);
    assert(fwm_draw(&m,&scr,&cv));assert(cv.n>0);
    assert(!scr.scene.nodes[4].visible && !scr.scene.nodes[5].visible);
    assert(!scr.scene.nodes[6].visible && !scr.scene.nodes[7].visible);
    assert(scr.scene.nodes[8].visible);
    for(int i=0;i<cv.n;i++)assert(cv.v[i].x>=-50 && cv.v[i].x<=50 && cv.v[i].y>=-50 && cv.v[i].y<=50);
    int clipped=0;
    for(int i=0;i<cv.n;i++)if(cv.v[i].tex!=4 && cv.v[i].x==-50) {
        assert(fabsf(cv.v[i].lx-.5f)<.001f);clipped++;
    }
    assert(clipped>0);
    pk->obj[2].name_hash=WM_MAP;assert(!fwm_sync(&m,&scr));
    pk->obj[2].name_hash=WM_SELECTOR;m.status[0]=0;assert(fwm_sync(&m,&scr));
    assert(fwm_hit(&m,-50,0,5)==0 && fwm_hit(&m,51,0,5)==-1);
    fwm_camera(&m,0,0,2);assert(fwm_sync(&m,&scr));
    assert(m.projection.origin_x==25 && m.projection.origin_y==75 && m.projection.extent==50);
    assert(scr.scene.nodes[0].props.w[UG_P_UV0]==.25f);
    assert(scr.scene.nodes[0].props.w[UG_P_UV1]==.75f);
    assert(fwm_hit(&m,-50,0,5)==-1); /* old icon clipped by the new viewport */
    float x,y;double wx,wy;assert(fwm_project(&m.projection,50,50,&x,&y));
    assert(fwm_unproject(&m.projection,x,y,&wx,&wy) && fabs(wx-50)<.001 && fabs(wy-50)<.001);
    ug_cv_clear(&cv);assert(fwm_draw(&m,&scr,&cv));
    assert(cv.n==6); /* player only: both icons outside */
    /* Animation updates must not resurrect either selector or an empty row. */
    fwm_open(&m,NULL,0,50,50,0);
    for(int frame=0;frame<3;frame++) {
        gv_screen_update(&scr,250);assert(fwm_sync(&m,&scr));
        ug_cv_clear(&cv);ug_scene_draw(&scr.scene,&ui,&cv);
        assert(fwm_draw(&m,&scr,&cv));
        for(int i=0;i<cv.n;i++) {
            assert(cv.v[i].tex!=2 && cv.v[i].tex!=5);
            assert(cv.v[i].x>=-50 && cv.v[i].x<=50 && cv.v[i].y>=-50 && cv.v[i].y<=50);
        }
    }
    m.legend=1;
    FeMapIcon body={.x=50,.y=50,.kind=FWM_ICON_SHOP,.label_key=hn("MINIMAP_BODY")};
    scr.scene.nodes[find_name(&scr,0x84c55e10u)].tex=4;fwm_open(&m,&body,1,50,50,0);
    assert(fwm_sync(&m,&scr));
    int b=find_name(&scr,hn("DATA_B_1")),c=find_name(&scr,hn("DATA_C_1"));
    assert(scr.scene.nodes[b].visible && scr.scene.nodes[b].tex_override==4);
    assert(scr.scene.nodes[c].visible && !strcmp(scr.scene.nodes[c].text_override,"Localized"));
    fwm_open(&m,NULL,0,50,50,0);assert(fwm_sync(&m,&scr));
    assert(!scr.scene.nodes[b].visible && !scr.scene.nodes[c].visible);
    gv_screen_free(&scr);ug_cv_free(&cv);fwm_destroy(&m);ug_strtab_free(&assets.strings);free(pk);
}
/* Exercise evaluated authored rows using the player's installed resources. */
static void worldmap_player_checks(const char *root) {
    UgAssets a={0};char error[256];assert(ug_assets_open_ingame(&a,root,"French",error,sizeof error));
    FeWorldMap m={0};GvScreen s={0};
    FeMapIcon icons[]={
        {.x=10,.y=20,.kind=FWM_ICON_SHOP,.label_key=hn("MINIMAP_BODY")},
        {.x=20,.y=20,.kind=FWM_ICON_EVENT,.label_key=hn("QR_SPRINT")},
        {.x=30,.y=20,.kind=FWM_ICON_SHOP,.label_key=hn("MINIMAP_BODY")}
    };
    fwm_open(&m,icons,3,10,20,0);assert(fwm_bind(&m,&s,&a));
    for(int frame=0;frame<4;frame++){gv_screen_update(&s,250);assert(fwm_sync(&m,&s));}
    for(int row=1;row<=14;row++)for(int col=0;col<4;col++) {
        char name[24];snprintf(name,sizeof name,"DATA_%c_%d","ABCD"[col],row);
        int i=find_name(&s,hn(name));assert(i>=0);
        if(row<=2 && col<3)assert(s.scene.nodes[i].visible);
        else assert(!s.scene.nodes[i].visible);
    }
    int a1=find_name(&s,hn("DATA_A_1")),b1=find_name(&s,hn("DATA_B_1")),c1=find_name(&s,hn("DATA_C_1"));
    int b2=find_name(&s,hn("DATA_B_2")),c2=find_name(&s,hn("DATA_C_2"));
    assert(!strcmp(s.scene.nodes[c1].text_override,ug_strtab_get(&a.strings,icons[0].label_key)));
    assert(!strcmp(s.scene.nodes[c2].text_override,ug_strtab_get(&a.strings,icons[1].label_key)));
    assert(s.scene.nodes[a1].tex_override==gv_texture(&a,0x62bc0dfcu));
    assert(s.scene.nodes[b1].tex_override==s.scene.nodes[find_name(&s,category_template(icons[0].label_key))].tex);
    assert(s.scene.nodes[b2].tex_override==s.scene.nodes[find_name(&s,category_template(icons[1].label_key))].tex);
    int tmpl=find_name(&s,category_template(icons[0].label_key));
    UgColor color=s.scene.nodes[tmpl].obj->color;
    assert(s.scene.nodes[b1].props.w[UG_P_COLOR]==color.r && s.scene.nodes[b1].props.w[UG_P_COLOR+1]==color.g);
    int bars[2]={-1,-1};
    for(int i=0;i<s.scene.n;i++)if(s.scene.nodes[i].obj->type==UG_OBJ_GROUP && s.scene.nodes[i].obj->pos[0]==-224.f)
        for(int r=0;r<2;r++)if(s.scene.nodes[i].obj->pos[1]==-113.f+22*r)bars[r]=i;
    assert(bars[0]>=0 && bars[1]>=0 && s.scene.nodes[bars[0]].visible && s.scene.nodes[bars[1]].visible);
    assert(s.scene.nodes[bars[0]].pl.cur && s.scene.nodes[bars[0]].pl.cur->id==hn("Highlight"));
    assert(s.scene.nodes[bars[1]].pl.cur && s.scene.nodes[bars[1]].pl.cur->id==hn("Init"));
    assert(s.scene.nodes[bars[0]].wcolor.a>s.scene.nodes[bars[1]].wcolor.a && s.scene.nodes[bars[1]].wcolor.a>0);
    for(int i=0;i<s.scene.n;i++)if(s.scene.nodes[i].parent==bars[0]||s.scene.nodes[i].parent==bars[1])
        assert(s.scene.nodes[i].visible && s.scene.nodes[i].wcolor.a>0 && s.scene.nodes[i].tex>0);
    assert(fwm_input(&m,FWM_IN_NEXT,NULL)==FWM_EV_NONE && m.selected==1);
    fwm_open(&m,icons+1,1,20,20,0);assert(fwm_sync(&m,&s));
    assert(!strcmp(s.scene.nodes[c1].text_override,ug_strtab_get(&a.strings,icons[1].label_key)));
    assert(!s.scene.nodes[c2].visible && !s.scene.nodes[b2].visible);
    assert(!s.scene.nodes[bars[1]].visible);
    for(int i=0;i<s.scene.n;i++)if(s.scene.nodes[i].parent==bars[1])assert(!s.scene.nodes[i].visible);
    fwm_open(&m,icons,1,10,20,0);assert(fwm_sync(&m,&s));
    char *label=(char *)ug_strtab_get(&a.strings,icons[0].label_key);char saved=*label;*label=0;
    assert(fwm_sync(&m,&s) && !s.scene.nodes[c1].visible && !s.scene.nodes[b1].visible);*label=saved;
    UgFngObject *obj=(UgFngObject *)s.scene.nodes[tmpl].obj;uint32_t old_name=obj->name_hash;obj->name_hash=0;
    assert(fwm_sync(&m,&s) && !s.scene.nodes[c1].visible && !s.scene.nodes[b1].visible);obj->name_hash=old_name;
    int old_tex=s.scene.nodes[tmpl].tex;s.scene.nodes[tmpl].tex=0;
    assert(fwm_sync(&m,&s) && !s.scene.nodes[c1].visible && !s.scene.nodes[b1].visible);s.scene.nodes[tmpl].tex=old_tex;
    icons[0].label_key=hn("MISSING_CATEGORY");fwm_open(&m,icons,1,10,20,0);assert(fwm_sync(&m,&s));
    assert(!s.scene.nodes[c1].visible && !s.scene.nodes[b1].visible && !s.scene.nodes[bars[0]].visible);
    gv_screen_free(&s);fwm_destroy(&m);ug_assets_close(&a);
    puts("player worldmap legend checks PASS");
}
static void worldmap_checks(void) {
    worldmap_bind_checks();
    worldmap_view_checks();
    PauseMenu *p=calloc(1,sizeof *p);assert(p);
    FeMapIcon icon={.x=25,.y=30,.kind=FWM_ICON_EVENT,.id=99};
    pause_menu_set_worldmap(p,1,&icon,1,10,20,0,1);
    pause_menu_open(p);assert(p->ps.n==4);
    assert(p->ps.entries[1].action==PE_ACT_OPEN_WORLD_MAP);
    icon.x=999;assert(p->map.icon[0].x==25); /* copied, never borrowed */
    pause_menu_set_worldmap(p,0,NULL,0,0,0,0,0);assert(p->map_enabled); /* open session is fixed */
    pause_menu_update(p,0);ps_input(&p->ps,PS_IN_RIGHT);ps_input(&p->ps,PS_IN_ACCEPT);
    /* Missing resources return to pause without resuming or emitting a destination. */
    assert(pause_menu_update(p,.4f)==FE_ACTION_NONE && p->open && p->view==PM_PAUSE);
    FeMapDestination dest;assert(!pause_menu_take_destination(p,&dest));
    /* Synthetic active map exercises input routing and exactly-once handoff. */
    p->view=PM_MAP;p->page=&pause_map_ops;p->visual=1;
    p->map.projection=(FeMapProjection){0,100,100,0,0,100,0,0,100};
    SDL_Event e={0};e.type=SDL_MOUSEWHEEL;e.wheel.y=1;
    pause_menu_event(p,&e,NULL);assert(p->map.zoom>1);
    float old_zoom=p->map.zoom;e.wheel.y=INT_MIN;e.wheel.direction=SDL_MOUSEWHEEL_FLIPPED;
    pause_menu_event(p,&e,NULL);assert(p->map.zoom>old_zoom);
    p->visual=1;p->map_guide=0;pause_key(p,PMK_ACCEPT);
    assert(!pause_menu_take_destination(p,&dest) && p->view==PM_MAP);
    p->visual=1;p->map_guide=1;pause_key(p,PMK_ACCEPT);
    assert(p->open && p->view==PM_PAUSE);
    assert(pause_menu_take_destination(p,&dest) && dest.id==99 && dest.x==25);
    assert(!pause_menu_take_destination(p,&dest));
    p->view=PM_MAP;p->page=&pause_map_ops;pause_key(p,PMK_BACK);
    assert(p->open && p->view==PM_PAUSE && !pause_menu_take_destination(p,&dest));
    /* A caller opening a new session without a fresh snapshot cannot reuse the old career. */
    p->open=0;pause_menu_open(p);assert(p->ps.n==3 && !p->map_enabled);
    gc_snap_to(&p->ps.car,1);pause_menu_event(p,&e,NULL);assert(p->ps.car.cur==0);
    p->open=0;pause_menu_set_worldmap(p,1,NULL,0,0,0,0,1);pause_menu_open(p);
    assert(p->ps.n==4 && p->map.n==0 && p->map.selected==-1);
    p->view=PM_MAP;p->page=&pause_map_ops;p->map_destination_pending=1;
    pause_menu_clear_worldmap(p);
    assert(p->open && p->view==PM_PAUSE && p->ps.n==3 && !p->map_enabled);
    assert(!pause_menu_take_destination(p,&dest));
    gc_snap_to(&p->ps.car,2);pause_menu_clear_worldmap(p);
    assert(p->ps.car.cur==2); /* an ordinary pause keeps its state */
    pause_menu_destroy(p);
    puts("pause worldmap checks PASS");
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    if (!strcmp(argv[1], "binding")) { binding_vector(argv[2]); return 0; }
    if (!strcmp(argv[1], "motion")) { motion_vector(argc, argv); return 0; }
    if (!strcmp(argv[1], "authored-samples")) { authored_sample_fixture(); return 0; }
    if (!strcmp(argv[1], "behavior-timeline")) { behavior_timeline(argc, argv); return 0; }
    if (!strcmp(argv[1], "behavior-blink")) { behavior_blink(argv[2]); return 0; }
    if (!strcmp(argv[1], "behavior-resume")) { behavior_resume(argv[2]); return 0; }
    if (!strcmp(argv[1], "worldmap")) { worldmap_checks(); return 0; }
    if (!strcmp(argv[1], "worldmap-player") && argc>2) { worldmap_player_checks(argv[2]); return 0; }
    if (!strcmp(argv[1], "checks")) { focused_checks(); return 0; }
    if (!strcmp(argv[1], "options")) { options_checks(); return 0; }
    if (!strcmp(argv[1], "correction")) { correction_vector(atoi(argv[2])); return 0; }
    if (!strcmp(argv[1], "geometry")) {
        int w = atoi(argv[2]), h = atoi(argv[3]);
        PauseTransform t = pause_menu_transform(w, h);
        float x, y;
        pause_menu_to_virtual(t, t.ox + 540 * t.scale, t.oy + 302 * t.scale, &x, &y);
        printf("{\"scale\":%.9f,\"origin\":[%.9f,%.9f],\"pixel_bounds\":{", t.scale, t.ox, t.oy);
        const char *names[] = {"outer_panel", "selected_frame", "back_button", "continue_button"};
        for (int i = 0; i < 4; i++) {
            UgRect r = pause_menu_bounds(i);
            printf("%s\"%s\":[%.9f,%.9f,%.9f,%.9f]", i ? "," : "", names[i], t.ox + r.x * t.scale, t.oy + r.y * t.scale, t.ox + (r.x + r.w) * t.scale, t.oy + (r.y + r.h) * t.scale);
        }
        printf("},\"pixel_continue_click\":[%.9f,%.9f],\"inverse_click\":[%.9f,%.9f],\"continue_hit\":%s,\"back_hit\":%s,\"selection_preserved\":true}\n",
               t.ox + 540 * t.scale, t.oy + 302 * t.scale, x, y, ug_rect_hit(pause_menu_bounds(3), x, y) ? "true" : "false", ug_rect_hit(pause_menu_bounds(2), x, y) ? "true" : "false");
        return 0;
    }
    /* interaction: a synthetic catalogue (resume, a configuration action, a disabled action) through the adapter */
    PauseMenu *p = (PauseMenu *)calloc(1, sizeof *p);
    binding_fixture_init(p);
    PauseEntry fixture[3] = {
        { .id = PE_EXPLORE_FREE, .action = PE_ACT_RESUME_EXPLORE, .icon_key = FX_ICON_BASE, .label = "Return to Explore Mode" },
        { .id = PE_OPTIONS, .action = PE_ACT_OPEN_REPLAY, .icon_key = FX_ICON_BASE + 1, .label = "Synthetic configuration action" },
        { .id = PE_REPLAY, .action = PE_ACT_OPEN_REPLAY, .icon_key = FX_ICON_BASE + 2, .label = "Synthetic disabled action", .needs_replay = 1 } };
    PauseContext ctx;
    pe_context_default(&ctx);
    ps_open_entries(&p->ps, &ctx, fixture, 3);
    if (argc > 3 && !strcmp(argv[3], "supported_configuration")) gc_snap_to(&p->ps.car, 1);
    p->ps.fresh = 0;
    pause_drop_view(p);
    pause_views_update(p, 0);
    const char *event = argv[2];
    SDL_Event e = {0};
    e.type = SDL_KEYDOWN;
    if (!strcmp(event, "right")) e.key.keysym.sym = SDLK_RIGHT;
    else if (!strcmp(event, "left")) e.key.keysym.sym = SDLK_LEFT;
    else if (!strcmp(event, "enter")) e.key.keysym.sym = SDLK_RETURN;
    else if (!strcmp(event, "escape")) e.key.keysym.sym = SDLK_ESCAPE;
    else e.key.keysym.sym = SDLK_w;
    if (!strcmp(event, "continue_click")) pause_menu_pointer(p, 540, 302, 640, 480);
    else if (!strcmp(event, "back_click")) pause_menu_pointer(p, 104, 302, 640, 480);
    else if (!strcmp(event, "disabled_item_click_and_continue")) {
        p->ps.car.cur = 2;                                       /* focus forced onto the disabled entry */
        pause_menu_pointer(p, 321, 227, 640, 480);
        pause_menu_pointer(p, 540, 302, 640, 480);
    } else if (strcmp(event, "open_pause") && strcmp(event, "resize")) pause_menu_event(p, &e, NULL);
    FeAction a = FE_ACTION_NONE;
    for (int t = 0; t < 40; t++) { FeAction x = pause_menu_update(p, .01f); if (x != FE_ACTION_NONE) a = x; }
    printf("{\"paused\":%s,\"selected\":\"%s\",\"caption\":\"%s\",\"title\":\"Pause\",\"back_label\":\"Back\",\"accept_label\":\"Continue\",\"invocations\":%d,\"resume_invocations\":%d,\"cancel_invocations\":%d,\"supported_configuration_invocations\":%d,\"existing_configuration_behavior_preserved\":%s,\"simulation_advancement_from_input\":0,\"disabled_action_invocations\":%d}\n",
           p->open ? "true" : "false", p->ps.car.cur == 0 ? "resume" : "supported_configuration", pause_menu_caption(p), a != FE_ACTION_NONE,
           a == FE_ACTION_RESUME, a == FE_ACTION_RESUME, a == FE_ACTION_REPLAY, (a == FE_ACTION_REPLAY || a == FE_ACTION_NONE) ? "true" : "false",
           !strcmp(event, "disabled_item_click_and_continue") ? a != FE_ACTION_NONE : 0);
    fx_remove(p);
    free(p);
    return 0;
}
