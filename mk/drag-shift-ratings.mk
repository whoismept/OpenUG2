HDRS += src/drag_shift_rules.h

lap-records-test-more:
	@mkdir -p build
	python3 tools/lap_records_host_check.py src/main.c build/lap_records_host_test.c
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc build/lap_records_host_test.c -o build/lap_records_host_test -lm
	./build/lap_records_host_test
lap-records-test: lap-records-test-more
.PHONY: lap-records-test-more

drag-shift-test: tools/drag_shift_test.c src/physics.c src/physics.h src/drag_shift_rules.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/drag_shift_test.c src/physics.c -o build/drag_shift_test -lm
	./build/drag_shift_test
.PHONY: drag-shift-test

drag-shift-data-check: tools/drag_shift_data_check.c src/drag_shift_rules.h src/hud_race.c src/hud_asset.c src/ugui/ugui_codec.c src/ugui/ugui_strtab.c src/ugui/ugui_util.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/drag_shift_data_check.c src/hud_race.c src/hud_asset.c src/ugui/ugui_codec.c src/ugui/ugui_strtab.c src/ugui/ugui_util.c -o build/drag_shift_data_check -lm
	./build/drag_shift_data_check
.PHONY: drag-shift-data-check

hud-race-test: src/drag_shift_rules.h

HDRS += src/host_finish_policy.h src/host_return_policy.h
