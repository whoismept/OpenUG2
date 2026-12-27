HDRS += src/platform_ios.h

# Compile the mobile path on a desktop host; does not launch the game.
ios-host: $(SRC) $(HDRS) src/generated_world_debug_shaders.h src/generated_shaders.h ios/platform_ios.c ios/include/openssl/sha.h
	@mkdir -p build
	$(CC) -Iios/include $(CFLAGS) -DN2_GLES -DN2_IOS $(SDL_CFLAGS) $(SRC) ios/platform_ios.c -o build/nfsu2-ios-host $(SDL_LIBS) -lGLESv2 $(shell pkg-config --libs libpng) -lz -lm

.PHONY: ios-host

rhi-main-target-test: tools/rhi_main_target_test.c src/rhi_gl.c src/rhi_gl_state.c src/rhi.h src/rhi_gl.h src/rhi_gl_state.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DGLS_TEST_MAIN -Isrc tools/rhi_main_target_test.c src/rhi_gl.c src/rhi_gl_state.c -o build/rhi_main_target_test $(SDL_LIBS) $(GL_LIBS) -lm
	./build/rhi_main_target_test
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/rhi_main_target_test.c -o build/rhi_main_target_constant
	./build/rhi_main_target_constant
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DN2_GLES -Isrc tools/rhi_main_target_test.c -o build/rhi_main_target_gles_constant
	./build/rhi_main_target_gles_constant
.PHONY: rhi-main-target-test

HDRS += src/frame_hooks.h
