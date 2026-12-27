HDRS += src/race_message_map.h

race-message-map-test: tools/race_message_map_test.c tools/race_message_input_test.c src/race_message_map.h src/shop_ui.c
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/race_message_map_test.c -o build/scratch/race_message_map_test -lm
	./build/scratch/race_message_map_test
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/race_message_input_test.c src/gui_view.c $(GUI_ART_SRC) src/options_menu.c src/settings.c src/controls_store.c src/controls_sdl.c $(UGUI_SRC) src/ugui/ugui_gl.c src/rhi_gl_state.c src/fe_dyno_chart.c src/fe_dyno_math.c src/drivetrain.c src/braking.c -o build/scratch/race_message_input_test $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) -lm
	./build/scratch/race_message_input_test
.PHONY: race-message-map-test
