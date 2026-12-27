
hud-blend-test: tools/hud_blend_test.c src/hud.c src/hud_race.c src/ugui/ugui_codec.c src/hud_asset.c src/hud_texture.c src/hud_baseline.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c $(HDRS) src/generated_world_debug_shaders.h src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -DHUD_TEST_HOOKS -Isrc tools/hud_blend_test.c src/hud.c src/hud_race.c src/ugui/ugui_codec.c src/hud_asset.c src/hud_texture.c src/hud_baseline.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c -o build/hud_blend_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	SDL_VIDEODRIVER=$(if $(filter Darwin,$(UNAME)),cocoa,offscreen) ./build/hud_blend_test
.PHONY: hud-blend-test

hud-blend-census:
	python3 tools/hud_blend_census.py "$(DATA)"
.PHONY: hud-blend-census
