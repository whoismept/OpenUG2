SRC += src/fe_credits.c
HDRS += src/fe_credits.h
PAUSE_TEST_SRC += src/fe_credits.c

build/fe_credits_test: tools/fe_credits_test.c src/fe_credits.c src/fe_credits.h $(filter-out src/ugui/ugui_gl.c,$(wildcard src/ugui/*.c)) $(wildcard src/ugui/*.h) tools/ugui_demo_app.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(UGUI_FLAGS) -Isrc tools/fe_credits_test.c src/fe_credits.c $(UGUI_SRC) -o $@ $(UGUI_IMAGE_LIBS) -lm
fe-credits-test: build/fe_credits_test
	./build/fe_credits_test build $(CREDITS_DATA)
.PHONY: fe-credits-test
