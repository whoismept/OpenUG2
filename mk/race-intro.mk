SRC += src/race_intro.c src/nis_anim.c src/nis_flyover.c
HDRS += src/race_intro.h src/nis_anim.h src/nis_flyover.h

# Authored race-start scene and camera decoding, with invented test assets.
race-intro-test: tools/race_intro_test.c tools/nis_test_data.h src/asset_chunks.h src/race_intro.c src/race_intro.h src/nis_anim.c src/nis_anim.h src/nis_flyover.c src/nis_flyover.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/race_intro_test.c src/race_intro.c src/nis_anim.c src/nis_flyover.c -o build/race_intro_test -lm
	./build/race_intro_test
.PHONY: race-intro-test

nis-data-test: tools/nis_data_test.c src/asset_chunks.h src/nfsu2.h src/race_intro.c src/race_intro.h src/nis_anim.c src/nis_anim.h src/nis_flyover.c src/nis_flyover.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/nis_data_test.c src/race_intro.c src/nis_anim.c src/nis_flyover.c -o build/nis_data_test -lm -lz
	./build/nis_data_test
	./build/nis_data_test build/no-such-intro-root
	./build/nis_data_test "$(DATA)"
.PHONY: nis-data-test

nis-anim-test: tools/nis_anim_test.c tools/nis_test_data.h src/nis_anim.c src/nis_anim.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/nis_anim_test.c src/nis_anim.c -o build/nis_anim_test -lm
	./build/nis_anim_test
.PHONY: nis-anim-test

flyover-test: tools/flyover_test.c src/nis_flyover.c src/nis_flyover.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/flyover_test.c src/nis_flyover.c -o build/flyover_test -lm
	./build/flyover_test
.PHONY: flyover-test

HDRS += src/host_hud_frame.h

HDRS += src/host_countdown.h src/host_countdown_intro.h

HDRS += src/host_event_filter.h

HDRS += src/race_intro_host.h

race-intro-variants-test: tools/race_intro_variants_test.c tools/nis_test_data.h src/race_intro.c src/race_intro.h src/nis_anim.c src/nis_flyover.c src/nis_char.c src/nis_skel.c
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/race_intro_variants_test.c src/race_intro.c src/nis_anim.c src/nis_flyover.c src/nis_char.c src/nis_skel.c -o build/race_intro_variants_test -lm -lz
	./build/race_intro_variants_test
	./build/race_intro_variants_test "$(DATA)"
.PHONY: race-intro-variants-test

race-intro-host-test: tools/race_intro_host_test.c src/race_intro_host.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/race_intro_host_test.c -o build/race_intro_host_test -lm
	./build/race_intro_host_test
.PHONY: race-intro-host-test

HDRS += src/race_intro_hydraulics.h src/race_intro_effects.h src/race_intro_effects_draw.h
race-intro-hydraulics-test: tools/race_intro_hydraulics_test.c src/race_intro_hydraulics.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/race_intro_hydraulics_test.c -o build/scratch/race_intro_hydraulics_test -lm
	./build/scratch/race_intro_hydraulics_test
	./build/scratch/race_intro_hydraulics_test "$(DATA)"
.PHONY: race-intro-hydraulics-test

race-intro-effects-test: tools/race_intro_effects_test.c src/race_intro_effects.h src/race_intro_effects_draw.h src/race_intro_hydraulics.h src/tyre_fx.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/race_intro_effects_test.c -o build/scratch/race_intro_effects_test -lm
	./build/scratch/race_intro_effects_test "$(DATA)"
.PHONY: race-intro-effects-test
