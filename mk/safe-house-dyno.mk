SRC += src/fe_dyno_math.c src/fe_dyno_chart.c
HDRS += src/fe_dyno_math.h src/fe_dyno_chart.h

# Read-only engine curves use the same torque evaluator as driving.
dyno-test: tools/fe_dyno_math_test.c src/fe_dyno_math.c src/fe_dyno_math.h src/drivetrain.c src/braking.c
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/fe_dyno_math_test.c src/fe_dyno_math.c src/drivetrain.c src/braking.c -o build/fe_dyno_math_test -lm
	./build/fe_dyno_math_test
.PHONY: dyno-test dyno-files-test

dyno-files-test:
	python3 tools/fe_dyno_files_test.py $(if $(DYNO_DATA),"$(DYNO_DATA)")

build/fe_dyno_ui_test: tools/fe_dyno_ui_test.c src/shop_ui.c src/fe_dyno_math.c src/fe_dyno_chart.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(UGUI_FLAGS) $(SDL_CFLAGS) -Isrc tools/fe_dyno_ui_test.c src/fe_dyno_math.c src/fe_dyno_chart.c src/drivetrain.c src/braking.c src/gui_view.c src/options_menu.c src/settings.c $(GUI_ART_SRC) $(UGUI_SRC) src/ugui/ugui_gl.c src/rhi_gl_state.c -o $@ $(UGUI_IMAGE_LIBS) $(SETTINGS_LIBS) $(SDL_LIBS) $(GL_LIBS) -lm
dyno-ui-test: build/fe_dyno_ui_test
	./build/fe_dyno_ui_test
.PHONY: dyno-ui-test
