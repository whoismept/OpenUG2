SRC += src/touch_controls.c
HDRS += src/touch_controls.h

touch-controls-test: tools/touch_controls_test.c src/touch_controls.c src/touch_controls.h src/controls_store.c src/options_menu.c $(GUI_ART_SRC) src/controls_bind.h src/controls_menu.h src/controls_store.h src/controls_sdl.h src/options_menu.h $(GUI_ART_HDR) src/controls_sdl.c src/settings.c
	@mkdir -p build
	$(CC) $(CFLAGS) -DTC_TEST_RENDER $(SDL_CFLAGS) -Isrc tools/touch_controls_test.c src/touch_controls.c src/controls_sdl.c $(CONTROLS_SRC) src/settings.c -o build/touch_controls_test $(SETTINGS_LIBS) $(SDL_LIBS) -lm
	SDL_VIDEODRIVER=dummy ./build/touch_controls_test
.PHONY: touch-controls-test
