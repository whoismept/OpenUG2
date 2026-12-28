HDRS += src/style_points.h src/style_race.h

style-points-test: tools/style_points_test.c tools/style_race_test.c src/style_points.h src/style_race.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/style_points_test.c -o build/scratch/style_points_test -lm
	./build/scratch/style_points_test
	$(CC) $(CFLAGS) -Isrc tools/style_race_test.c -o build/scratch/style_race_test -lm
	./build/scratch/style_race_test
.PHONY: style-points-test

style-data-check: tools/style_data_check.c src/style_race.h src/style_points.h src/hud_asset.c src/hud_race.c src/ugui/ugui_codec.c
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/style_data_check.c src/hud_asset.c src/hud_race.c src/ugui/ugui_codec.c -o build/scratch/style_data_check -lm
	./build/scratch/style_data_check "$(OPENUG2_DATA)"
.PHONY: style-data-check

HDRS += src/style_host.h
style-host-test: tools/style_host_test.c src/style_host.h src/style_points.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/style_host_test.c -o build/scratch/style_host_test -lm
	./build/scratch/style_host_test
.PHONY: style-host-test
