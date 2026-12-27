HDRS += src/drift_drive.h src/drift_targets.h src/drift_fx.h
DRIFT_DRIVE_SRC := src/race_rules.c src/tire_marks.c src/physics.c src/ai.c src/world.c src/resource.c src/world_instance.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c
drift-drive-test: tools/drift_drive_test.c src/drift_drive.h $(DRIFT_DRIVE_SRC) $(HDRS) src/generated_shaders.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/drift_drive_test.c $(DRIFT_DRIVE_SRC) -o build/scratch/drift_drive_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/scratch/drift_drive_test
.PHONY: drift-drive-test
