WORLD_LOAD_TEST_SRC := tools/world_load_test.c src/world.c src/resource.c src/world_instance.c \
                       src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c src/physics.c

build/world_load_test: $(WORLD_LOAD_TEST_SRC) $(HDRS) src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc $(WORLD_LOAD_TEST_SRC) -o $@ $(SDL_LIBS) $(GL_LIBS) -lz -lm

world-load-test: build/world_load_test
	./build/world_load_test
.PHONY: world-load-test
