SRC += src/career_airport.c
HDRS += src/career_airport.h

career-airport-test: tools/career_airport_test.c tools/nis_test_data.h src/career_airport.c src/career_airport.h src/nis_flyover.c src/nis_flyover.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/career_airport_test.c src/career_airport.c src/nis_flyover.c -o build/career_airport_test -lm
	./build/career_airport_test
.PHONY: career-airport-test

airport-data-test: tools/airport_data_test.c src/career_airport.c src/nis_flyover.c src/world.c src/resource.c src/world_instance.c src/world_resident.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c src/physics.c $(HDRS) src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/airport_data_test.c src/career_airport.c src/nis_flyover.c src/world.c src/resource.c src/world_instance.c src/world_resident.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c src/physics.c -o build/airport_data_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/airport_data_test "$(DATA)"
.PHONY: airport-data-test

HDRS += src/host_hud_frame.h

HDRS += src/host_countdown.h src/host_countdown_intro.h
