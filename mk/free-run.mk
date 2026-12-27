HDRS += src/free_run.h

ifeq ($(UNAME),Darwin)
FREE_RUN_GC := -Wl,-dead_strip
else
FREE_RUN_GC := -Wl,--gc-sections
endif
free-run-test: tools/free_run_test.c src/main_menu.c src/fe_profile.c src/free_run.h src/world.c $(HDRS)
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -ffunction-sections -fdata-sections -Isrc tools/free_run_test.c src/main_menu.c src/fe_profile.c src/world.c src/gui_view.c $(GUI_ART_SRC) src/options_menu.c src/settings.c $(wildcard src/ugui/*.c) src/rhi_gl_state.c $(FREE_RUN_GC) -o build/scratch/free_run_test $(SDL_LIBS) $(GL_LIBS) $(UGUI_IMAGE_LIBS) -lm -lz
	./build/scratch/free_run_test
.PHONY: free-run-test
