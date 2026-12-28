HDRS += src/nitrous.h src/drag_steer.h src/rival_engine.h src/finish_roll.h
nitrous-test: tools/nitrous_test.c src/nitrous.h src/drivetrain.c src/drivetrain.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/nitrous_test.c src/drivetrain.c src/braking.c -o build/scratch/nitrous_test -lm
	./build/scratch/nitrous_test
drag-steer-test: tools/drag_steer_test.c src/drag_steer.h src/lateral.c src/lateral.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/drag_steer_test.c src/lateral.c -o build/scratch/drag_steer_test -lm
	./build/scratch/drag_steer_test
RIVAL_ENGINE_SRC := src/drive_stage1.c src/drive_contact.c src/drivetrain.c src/braking.c src/resistance.c src/lateral.c src/contact.c src/body_response.c src/race_rules.c \
	src/physics.c src/ai.c src/world.c src/resource.c src/world_instance.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c
rival-engine-test: tools/rival_engine_test.c src/rival_engine.h $(RIVAL_ENGINE_SRC) $(HDRS) src/generated_shaders.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/rival_engine_test.c $(RIVAL_ENGINE_SRC) -o build/scratch/rival_engine_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/scratch/rival_engine_test
	./build/scratch/rival_engine_test "$(DATA)"
finish-roll-test: tools/finish_roll_test.c src/finish_roll.h $(RIVAL_ENGINE_SRC) $(HDRS) src/generated_shaders.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/finish_roll_test.c $(RIVAL_ENGINE_SRC) -o build/scratch/finish_roll_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/scratch/finish_roll_test
.PHONY: nitrous-test drag-steer-test rival-engine-test finish-roll-test
