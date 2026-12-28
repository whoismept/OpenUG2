SRC += src/split_view.c
HDRS += src/split_view.h src/local_player.h

split-render-test: tools/split_render_test.c src/split_view.c src/split_view.h src/rhi_gl.c src/rhi_gl_state.c src/rhi.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/split_render_test.c src/split_view.c src/rhi_gl.c src/rhi_gl_state.c -o build/split_render_test $(SDL_LIBS) $(GL_LIBS) -lm
	SDL_VIDEODRIVER=$(if $(filter Darwin,$(UNAME)),cocoa,$(if $(WINDOWS),windows,offscreen)) ./build/split_render_test
.PHONY: split-render-test

split-view-test: tools/split_view_test.c src/split_view.c src/split_view.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/split_view_test.c src/split_view.c -o build/split_view_test -lm
	./build/split_view_test

.PHONY: split-view-test

split-controls-test: tools/split_controls_test.c src/controls_sdl.c src/controls_sdl.h src/controls_store.c src/controls_bind.c src/controls_menu.c src/settings.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/split_controls_test.c src/controls_sdl.c $(CONTROLS_SRC) src/settings.c -o build/split_controls_test $(SETTINGS_LIBS) $(SDL_LIBS) -lm
	SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1 ./build/split_controls_test
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DN2_IOS -Isrc tools/split_controls_test.c src/controls_sdl.c $(CONTROLS_SRC) src/settings.c -o build/split_controls_mobile_test $(SETTINGS_LIBS) $(SDL_LIBS) -lm
	SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1 ./build/split_controls_mobile_test
.PHONY: split-controls-test

HDRS += src/host_hud_frame.h

HDRS += src/host_finish_policy.h src/host_return_policy.h src/split_result_policy.h
