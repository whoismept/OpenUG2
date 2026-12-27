SRC += src/rear_mirror.c
HDRS += src/rear_mirror.h

# Synthetic rear-view policy and framebuffer checks; no game data.
rear-mirror-test: tools/rear_mirror_test.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/rear_mirror_test.c -o build/rear_mirror_test -lm
	./build/rear_mirror_test

rear-mirror-gl-test: tools/rear_mirror_test.c src/rear_mirror.c src/render.c src/rhi_gl.c $(HDRS) src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -DREAR_MIRROR_GL_TEST -Isrc tools/rear_mirror_test.c src/rear_mirror.c src/render.c src/render_params.c src/rhi_gl_state.c src/tex_override.c -o build/rear_mirror_gl_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	$(if $(WINDOWS),,SDL_VIDEODRIVER=$(if $(filter Darwin,$(UNAME)),cocoa,offscreen)) ./build/rear_mirror_gl_test
# Compile-check the GLES and Vulkan backend variants.
rear-mirror-backend-check: src/rear_mirror.c $(HDRS) src/generated_shaders.h
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DN2_GLES -fsyntax-only src/rear_mirror.c
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DN2_VULKAN -fsyntax-only src/rear_mirror.c

# DATA points at an installed game. The test only reads its car files.
rear-mirror-car-test: tools/rear_mirror_car_test.c src/main.c src/rear_mirror.c src/render.c src/render_params.c src/rhi_gl.c src/rhi_gl_state.c src/tex_override.c $(HDRS) src/generated_shaders.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/rear_mirror_car_test.c src/rear_mirror.c src/render.c src/render_params.c src/rhi_gl.c src/rhi_gl_state.c src/tex_override.c -Wl,--gc-sections -o build/scratch/rear_mirror_car_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	SDL_VIDEODRIVER=offscreen ./build/scratch/rear_mirror_car_test "$(DATA)"

rear-mirror-car-gles-test: tools/rear_mirror_car_test.c src/main.c src/rear_mirror.c src/render.c src/render_params.c src/rhi_gl.c src/rhi_gl_state.c src/tex_override.c $(HDRS) src/generated_shaders.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections -DN2_GLES -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/rear_mirror_car_test.c src/rear_mirror.c src/render.c src/render_params.c src/rhi_gl.c src/rhi_gl_state.c src/tex_override.c -Wl,--gc-sections -o build/scratch/rear_mirror_car_gles_test $(SDL_LIBS) -lGLESv2 -lz -lm
	SDL_VIDEODRIVER=offscreen ./build/scratch/rear_mirror_car_gles_test "$(DATA)"
.PHONY: rear-mirror-test rear-mirror-gl-test rear-mirror-backend-check rear-mirror-car-test rear-mirror-car-gles-test
