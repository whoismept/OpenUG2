SRC += src/music.c src/music_player.c src/music_trax.c
HDRS += src/music.h src/music_player.h src/music_mode.h src/music_trax.h third_party/minimp3/minimp3.h

# Synthetic music fixtures; the optional player-data check needs MUSIC_DATA explicitly.
music-test: tools/music_test.c src/music.c src/music.h third_party/minimp3/minimp3.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/music_test.c src/music.c -o build/music_test -lm
	./build/music_test
.PHONY: music-test

music-data-test: tools/music_data_test.c src/music.c src/music.h third_party/minimp3/minimp3.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/music_data_test.c src/music.c -o build/music_data_test -lm
	./build/music_data_test "$(MUSIC_DATA)"
.PHONY: music-data-test

music-trax-test: tools/music_trax_test.c src/music_trax.c src/music_trax.h src/settings.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/music_trax_test.c src/music_trax.c -o build/music_trax_test
	./build/music_trax_test
.PHONY: music-trax-test

music-player-test: tools/music_player_test.c src/audio.c src/audio.h src/music_player.c src/music_trax.c src/music_player.h src/music_mode.h src/music_trax.h src/music.h src/settings.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/music_player_test.c src/audio.c src/music_player.c src/music_trax.c src/gui_nav.c $(SFX_SRC) -o build/music_player_test $(SDL_LIBS) -lm
	./build/music_player_test
.PHONY: music-player-test
