
.PHONY: headlight-pool-test
headlight-pool-test: tools/headlight_pool_test.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c src/render.h src/nfsu2.h src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/headlight_pool_test.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c -o build/headlight_pool_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/headlight_pool_test
