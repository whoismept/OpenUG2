# Data-only bank reader and mixer; synthetic fixtures, no game installation.
SFX_SRC := src/sfx_bank.c src/sfx_play.c src/sfx_fe.c
SFX_HDR := src/sfx_bank.h src/sfx_play.h src/sfx_fe.h
SRC += src/gui_nav.c $(SFX_SRC)
GUI_ART_SRC += src/gui_nav.c
HDRS += $(SFX_HDR) src/gui_nav.h

sfx-bank-test: tools/sfx_bank_test.c src/sfx_bank.c src/sfx_bank.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/sfx_bank_test.c src/sfx_bank.c -o build/sfx_bank_test
	./build/sfx_bank_test build
.PHONY: sfx-bank-test
sfx-play-test: tools/sfx_play_test.c src/sfx_bank.c src/sfx_play.c $(SFX_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/sfx_play_test.c src/sfx_bank.c src/sfx_play.c -o build/sfx_play_test -lm
	./build/sfx_play_test
.PHONY: sfx-play-test
sfx-fe-test: tools/sfx_fe_test.c tools/sfx_test_bank.h $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/sfx_fe_test.c $(SFX_SRC) -o build/sfx_fe_test -lm
	./build/sfx_fe_test build
.PHONY: sfx-fe-test
sfx-audio-test: tools/sfx_audio_test.c tools/sfx_test_bank.h src/audio.c src/audio.h src/options_menu.c src/settings.c $(GUI_ART_SRC) $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/sfx_audio_test.c src/options_menu.c src/settings.c $(GUI_ART_SRC) $(SFX_SRC) src/music.c src/music_player.c src/music_trax.c -o build/sfx_audio_test $(SDL_LIBS) -lm
	SDL_AUDIODRIVER=dummy ./build/sfx_audio_test build
.PHONY: sfx-audio-test

gui-nav-test: tools/gui_nav_test.c $(GUI_ART_SRC) $(GUI_ART_HDR) src/options_menu.c src/settings.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/gui_nav_test.c $(GUI_ART_SRC) src/options_menu.c src/settings.c -o build/gui_nav_test $(SETTINGS_LIBS) -lm
	./build/gui_nav_test
.PHONY: gui-nav-test

# Headless navigation notifications for filtered cars and deletion.
menu-sound-filter-test: tools/menu_sound_filter_test.c src/main_menu.c src/fe_profile.c src/gui_view.c $(GUI_ART_SRC) $(filter-out src/ugui/ugui_gl.c,$(wildcard src/ugui/*.c)) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/menu_sound_filter_test.c src/fe_profile.c src/gui_view.c $(GUI_ART_SRC) src/options_menu.c src/settings.c $(UGUI_SRC) src/ugui/ugui_gl.c src/rhi_gl_state.c -o build/menu_sound_filter_test $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) -lm -lz
	./build/menu_sound_filter_test
.PHONY: menu-sound-filter-test
