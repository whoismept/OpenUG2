SRC += src/speed_blur.c
HDRS += src/speed_blur.h

SPEED_BLUR_TEST_SRC := tools/speed_blur_test.c src/speed_blur.c src/rhi_gl.c src/rhi_gl_state.c
speed-blur-test: $(SPEED_BLUR_TEST_SRC) src/speed_blur.h src/rhi.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc $(SPEED_BLUR_TEST_SRC) -o build/speed_blur_test $(SDL_LIBS) $(GL_LIBS) -lm
	SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy ./build/speed_blur_test
.PHONY: speed-blur-test

speed-blur-gles-test: $(SPEED_BLUR_TEST_SRC) src/speed_blur.h src/rhi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DN2_GLES $(SDL_CFLAGS) -Isrc $(SPEED_BLUR_TEST_SRC) -o build/speed_blur_gles_test $(SDL_LIBS) -lGLESv2 -lm
	SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy ./build/speed_blur_gles_test
.PHONY: speed-blur-gles-test
