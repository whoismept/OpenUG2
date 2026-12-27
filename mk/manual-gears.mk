
# Manual driver and Player option checks, using invented tuning only.
manual-gears-test: tools/manual_gears_test.c tools/drive_stage1_test.c tools/drive_stage5_test.c $(HDRS) $(GUI_ART_SRC)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/manual_gears_test.c src/lateral.c src/drive_stage1.c src/contact.c src/body_response.c src/drive_contact.c src/drivetrain.c src/braking.c src/resistance.c src/physics.c src/options_menu.c src/settings.c $(GUI_ART_SRC) -o build/manual_gears_test $(SETTINGS_LIBS) -lm
	./build/manual_gears_test
	./build/manual_gears_test --auto > build/manual-auto.trace
.PHONY: manual-gears-test
