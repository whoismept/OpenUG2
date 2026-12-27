# Tyre, road and gear change sounds; the lists come from menu-sounds.mk and race-sounds.mk.
sfx-driving-test: tools/sfx_driving_test.c tools/sfx_test_bank.h src/audio.c src/audio.h src/gui_nav.c $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) $(SFX_DRIVING_TEST_FLAGS) -Isrc tools/sfx_driving_test.c src/gui_nav.c $(SFX_SRC) src/music.c src/music_player.c src/music_trax.c -o build/scratch/sfx_driving_test $(SDL_LIBS) -lm $(SFX_DRIVING_TEST_LIBS)
	SDL_AUDIODRIVER=dummy ./build/scratch/sfx_driving_test build/scratch
.PHONY: sfx-driving-test
