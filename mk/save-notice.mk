SRC += src/save_notice.c
HDRS += src/save_notice.h

# Headless save notices use the player's locale and authored dialog resources.
save-notice-test:
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -O0 $(SDL_CFLAGS) -Isrc tools/save_notice_test.c src/gui_view.c src/options_menu.c src/settings.c $(GUI_ART_SRC) $(UGUI_SRC) src/ugui/ugui_gl.c src/rhi_gl_state.c -o build/scratch/save_notice_test $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) -lm
	$(CC) $(CFLAGS) -O0 $(SDL_CFLAGS) -ffunction-sections -fdata-sections -Isrc tools/save_notice_host_test.c src/save_notice.c src/camera.c src/gui_view.c src/options_menu.c src/settings.c $(GUI_ART_SRC) $(UGUI_SRC) src/ugui/ugui_gl.c src/rhi_gl_state.c -Wl,--gc-sections -o build/scratch/save_notice_host_test $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) -lz -lm
	./build/scratch/save_notice_test "$(OPENUG2_DATA)" build/scratch
	./build/scratch/save_notice_host_test build/scratch
.PHONY: save-notice-test

HDRS += src/host_event_filter.h

HDRS += src/host_career_start.h
