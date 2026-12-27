HDRS += src/career_roads.h src/career_closures.h

career-closures-test: tools/career_closures_test.c src/world_scenery.h src/world_collision.h src/physics.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/career_closures_test.c src/physics.c -o build/career_closures_test -lm
	./build/career_closures_test "$(OPENUG2_DATA)"
.PHONY: career-closures-test

career-roads-test: tools/career_roads_test.c src/ai.c src/world.c src/resource.c src/world_instance.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c src/physics.c $(HDRS) src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/career_roads_test.c src/ai.c src/world.c src/resource.c src/world_instance.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c src/physics.c -o build/career_roads_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/career_roads_test "$(OPENUG2_DATA)"
.PHONY: career-roads-test

world-group-test: src/world_scenery.h
