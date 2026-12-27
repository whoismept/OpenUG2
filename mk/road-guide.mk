GPS_TEST_WORLD_SRC := src/world.c src/resource.c src/world_instance.c src/render.c src/render_params.c src/rhi_gl_state.c src/rhi_gl.c src/tex_override.c src/physics.c
SRC += src/gps_retail.c src/road_sectors.c src/gps_guide.c
HDRS += src/gps_retail.h src/road_sectors.h src/gps_guide.h src/gps_marker.h

# Road routing, route projection and optional player-asset checks.

gps-retail-goal-test: tools/gps_retail_goal_test.c src/gps_retail.c src/road_sectors.c src/gps_retail.h src/road_sectors.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/gps_retail_goal_test.c src/gps_retail.c src/road_sectors.c -o build/gps_retail_goal_test -lm
	./build/gps_retail_goal_test

gps-route-test: tools/gps_route_test.c src/gps_marker.h src/nfsu2.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/gps_route_test.c -o build/gps_route_test -lz -lm
	./build/gps_route_test

gps-marker-test: tools/gps_marker_test.c src/gps_marker.h src/nfsu2.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/gps_marker_test.c -o build/gps_marker_test -lz -lm
	@./build/gps_marker_test; status=$$?; if [ $$status -ne 77 ]; then exit $$status; fi

gps-marker-render-test: tools/gps_marker_render_test.c src/render.c src/render_params.c src/hud_baseline.c src/hud_asset.c src/hud_texture.c src/rhi_gl.c src/rhi_gl_state.c src/tex_override.c $(HDRS) src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/gps_marker_render_test.c src/render.c src/render_params.c src/hud_baseline.c src/hud_asset.c src/hud_texture.c src/rhi_gl.c src/rhi_gl_state.c src/tex_override.c -o build/gps_marker_render_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/gps_marker_render_test

gps-guide-test: tools/gps_guide_test.c src/gps_guide.c src/gps_retail.c src/road_sectors.c $(GPS_TEST_WORLD_SRC) $(HDRS) src/generated_shaders.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/gps_guide_test.c src/gps_guide.c src/gps_retail.c src/road_sectors.c $(GPS_TEST_WORLD_SRC) -o build/gps_guide_test $(SDL_LIBS) $(GL_LIBS) -lz -lm
	./build/gps_guide_test

gps-route-bench: tools/gps_route_bench.c src/gps_retail.c src/road_sectors.c src/gps_retail.h src/road_sectors.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/gps_route_bench.c src/gps_retail.c src/road_sectors.c -o build/gps_route_bench $(SDL_LIBS) -lm
	@./build/gps_route_bench; status=$$?; if [ $$status -ne 77 ]; then exit $$status; fi

.PHONY: gps-marker-render-test gps-retail-goal-test gps-route-test gps-marker-test gps-guide-test gps-route-bench

HDRS += src/host_hud_frame.h
