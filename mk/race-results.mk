SRC += src/postrace.c
HDRS += src/postrace.h

POSTRACE_TEST_SRC = src/gui_view.c src/options_menu.c src/settings.c $(GUI_ART_SRC) $(wildcard src/ugui/*.c) src/rhi_gl.c src/rhi_gl_state.c
build/postrace_test build/postrace_check: tools/postrace_test.c src/postrace.c src/postrace.h $(POSTRACE_TEST_SRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/postrace_test.c $(POSTRACE_TEST_SRC) -o $@ $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) -lm
postrace-test: build/postrace_test
	./build/postrace_test
	python3 tools/postrace_host_test.py src/main.c "$(CC)"
postrace-check: build/postrace_check
	./build/postrace_check
	./build/postrace_check "$(DATA)"
.PHONY: postrace-test postrace-check
