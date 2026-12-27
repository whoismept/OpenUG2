SRC += src/fe_profile.c src/career_host.c
HDRS += src/fe_profile.h src/career_host.h src/save_text.h

profile-test: tools/fe_profile_test.c src/fe_profile.c src/career_host.c src/controls_sdl.c src/settings.c src/controls_store.c src/controls_bind.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/fe_profile_test.c src/fe_profile.c src/career_host.c src/controls_sdl.c src/settings.c src/controls_store.c src/controls_bind.c -o build/fe_profile_test $(SETTINGS_LIBS) $(SDL_LIBS) -lm
	./build/fe_profile_test
.PHONY: profile-test

PROFILE_MENU_SRC := src/main_menu.c src/gui_view.c $(GUI_ART_SRC) src/options_menu.c src/settings.c src/fe_profile.c $(wildcard src/ugui/*.c) src/rhi_gl_state.c
profile-menu-test: tools/fe_profile_menu_test.c $(PROFILE_MENU_SRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/fe_profile_menu_test.c $(PROFILE_MENU_SRC) -o build/fe_profile_menu_test $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) -lm -lz
	./build/fe_profile_menu_test
.PHONY: profile-menu-test

career-test: src/save_text.h

lap-records-test: src/save_text.h

shop-test: src/save_text.h

settings-test: src/save_replace.h

settings-boundary-test: src/save_replace.h
