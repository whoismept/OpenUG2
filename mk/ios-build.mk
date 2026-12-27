SRC += src/touch_controls.c
HDRS += src/touch_controls.h src/platform_ios.h

# Compile the mobile path on a desktop host; does not launch the game.
ios-host: $(SRC) $(HDRS) src/generated_world_debug_shaders.h src/generated_shaders.h ios/platform_ios.c ios/include/openssl/sha.h
	@mkdir -p build
	$(CC) -Iios/include $(CFLAGS) -DN2_GLES -DN2_IOS $(SDL_CFLAGS) $(SRC) ios/platform_ios.c -o build/nfsu2-ios-host $(SDL_LIBS) -lGLESv2 $(shell pkg-config --libs libpng) -lz -lm

touch-controls-test: tools/touch_controls_test.c src/touch_controls.c src/touch_controls.h src/controls_store.c src/options_menu.c $(GUI_ART_SRC) src/controls_bind.h src/controls_menu.h src/controls_store.h src/controls_sdl.h src/options_menu.h $(GUI_ART_HDR) src/controls_sdl.c src/settings.c
	@mkdir -p build
	$(CC) $(CFLAGS) -DTC_TEST_RENDER $(SDL_CFLAGS) -Isrc tools/touch_controls_test.c src/touch_controls.c src/controls_sdl.c $(CONTROLS_SRC) src/settings.c -o build/touch_controls_test $(SETTINGS_LIBS) $(SDL_LIBS) -lm
	SDL_VIDEODRIVER=dummy ./build/touch_controls_test
.PHONY: ios-host touch-controls-test

rhi-main-target-test: tools/rhi_main_target_test.c src/rhi_gl.c src/rhi_gl_state.c src/rhi.h src/rhi_gl.h src/rhi_gl_state.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DGLS_TEST_MAIN -Isrc tools/rhi_main_target_test.c src/rhi_gl.c src/rhi_gl_state.c -o build/rhi_main_target_test $(SDL_LIBS) $(GL_LIBS) -lm
	./build/rhi_main_target_test
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/rhi_main_target_test.c -o build/rhi_main_target_constant
	./build/rhi_main_target_constant
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DN2_GLES -Isrc tools/rhi_main_target_test.c -o build/rhi_main_target_gles_constant
	./build/rhi_main_target_gles_constant
.PHONY: rhi-main-target-test
