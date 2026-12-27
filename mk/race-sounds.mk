# Sounds during a race; extends the lists of menu-sounds.mk, which is read before this file.
SFX_SRC += src/sfx_game.c
SFX_HDR += src/sfx_game.h src/mix_levels.h
SRC += src/sfx_game.c
HDRS += src/sfx_game.h src/mix_levels.h

sfx-game-check: tools/sfx_game_check.c tools/sfx_test_bank.h $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SFX_GAME_TEST_FLAGS) -Isrc tools/sfx_game_check.c $(SFX_SRC) -o build/sfx_game_check -lm $(SFX_GAME_TEST_LIBS)
	./build/sfx_game_check build
.PHONY: sfx-game-check
sfx-race-audio-test: tools/sfx_race_audio_test.c tools/sfx_test_bank.h src/audio.c src/audio.h src/gui_nav.c src/gui_nav.h $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) $(SFX_RACE_TEST_FLAGS) -Isrc tools/sfx_race_audio_test.c src/gui_nav.c $(SFX_SRC) src/music.c src/music_player.c src/music_trax.c -o build/sfx_race_audio_test $(SDL_LIBS) -lm
	SDL_AUDIODRIVER=dummy ./build/sfx_race_audio_test build
.PHONY: sfx-race-audio-test
