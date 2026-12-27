REPLAY_TEST_SRC := src/replay_screen.c src/gui_view.c src/options_menu.c src/settings.c src/controls_store.c src/controls_sdl.c $(GUI_ART_SRC) $(filter-out src/ugui/ugui_gl.c,$(wildcard src/ugui/*.c)) src/ugui/ugui_gl.c src/rhi_gl_state.c
REPLAY_TEST_LIBS = $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) -lz -lm
SRC += src/replay.c src/replay_screen.c src/replay_host.c
HDRS += src/replay.h src/replay_screen.h src/replay_host.h

replay-test: tools/replay_test.c src/replay.c src/replay.h replay-host-test
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/replay_test.c src/replay.c -o build/replay_test -lm
	./build/replay_test

replay-host-test: tools/replay_host_test.c src/replay_host.c src/replay.c src/replay_host.h src/replay.h $(REPLAY_TEST_SRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/replay_host_test.c src/replay.c $(REPLAY_TEST_SRC) -o build/replay_host_test $(REPLAY_TEST_LIBS)
	./build/replay_host_test

replay-screen-check: tools/replay_screen_check.c tools/synth_fng.h $(REPLAY_TEST_SRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/replay_screen_check.c $(REPLAY_TEST_SRC) -o build/replay_screen_check $(REPLAY_TEST_LIBS)
	@./build/replay_screen_check; status=$$?; if [ $$status -ne 77 ]; then exit $$status; fi

.PHONY: replay-test replay-host-test replay-screen-check

HDRS += src/host_event_filter.h

HDRS += src/host_actor_presence.h src/replay_actor_presence.h
