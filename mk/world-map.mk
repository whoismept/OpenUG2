SRC += src/fe_worldmap.c src/fe_worldmap_city.c
HDRS += src/fe_worldmap.h src/fe_worldmap_city.h
PAUSE_TEST_SRC += src/fe_worldmap.c
PAUSE_TEST_HDR += src/fe_worldmap.h

# Synthetic city-map checks share the authored-view dependencies; no game data or GL context.
MAP_TEST_SRC := src/fe_worldmap.c src/fe_worldmap_city.c src/gui_view.c src/options_menu.c src/settings.c $(GUI_ART_SRC) $(filter-out src/ugui/ugui_gl.c,$(wildcard src/ugui/*.c))
build/fe_worldmap_test: tools/fe_worldmap_test.c $(MAP_TEST_SRC) src/fe_worldmap.h src/fe_worldmap_city.h src/shop.h $(GUI_ART_HDR) $(wildcard src/ugui/*.h) tools/ugui_demo_app.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(UGUI_FLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Wno-missing-field-initializers -Werror -Isrc tools/fe_worldmap_test.c $(MAP_TEST_SRC) -o $@ $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) -lm
fe-worldmap-test: build/fe_worldmap_test
	env -u UGUI_DATA -u NFSU2_DATA ./build/fe_worldmap_test
worldmap-test: fe-worldmap-test build/pause_menu_test
	env -u UGUI_DATA -u NFSU2_DATA ./build/pause_menu_test worldmap
.PHONY: fe-worldmap-test worldmap-test
