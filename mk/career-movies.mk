# Intro playback uses the game's renderer and audio device.
MOVIE_SRC := src/movie_player.c src/vp6.c src/ea_movie.c src/ea_adpcm.c
MOVIE_HDR := src/movie_player.h src/vp6.h src/ea_movie.h src/ea_adpcm.h src/data_path.h
SRC += $(MOVIE_SRC) src/movie_screen.c src/boot_sequence.c src/career_movie.c
HDRS += $(MOVIE_HDR) src/movie_screen.h src/movie_pcm.h src/boot_sequence.h src/career_movie.h

career-movie-test: tools/career_movie_test.c src/career_movie.c src/career_movie.h src/career.h src/shop.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/career_movie_test.c src/career_movie.c -o build/career_movie_test -lm
	./build/career_movie_test build
.PHONY: career-movie-test career-movie-data-check

career-movie-data-check:
	python3 tools/career_movie_data_check.py "$(DATA)"

build/vp6_test: tools/vp6_test.c src/vp6.c src/ea_movie.c $(MOVIE_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/vp6_test.c src/vp6.c src/ea_movie.c -o $@ -lm

build/ea_adpcm_test: tools/ea_adpcm_test.c src/ea_adpcm.c src/ea_movie.c $(MOVIE_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/ea_adpcm_test.c src/ea_adpcm.c src/ea_movie.c -o $@ -lm

build/movie_player_test: tools/movie_player_test.c $(MOVIE_SRC) $(MOVIE_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/movie_player_test.c $(MOVIE_SRC) -o $@ $(SDL_LIBS) -lm

movie-pcm-test: tools/movie_pcm_test.c src/movie_pcm.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/movie_pcm_test.c -o build/movie_pcm_test
	./build/movie_pcm_test

movie-path-test: tools/movie_path_test.c src/data_path.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/movie_path_test.c -o build/movie_path_test
	./build/movie_path_test

boot-sequence-test: src/career_movie.c src/career_movie.h src/career.h src/shop.h tools/boot_sequence_test.c tools/synth_movie.h src/boot_sequence.c src/movie_screen.c src/movie_pcm.h $(MOVIE_SRC) $(MOVIE_HDR) src/boot_sequence.h src/movie_screen.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/boot_sequence_test.c src/boot_sequence.c src/career_movie.c src/movie_screen.c $(MOVIE_SRC) -o build/boot_sequence_test $(SDL_LIBS) -lm
	SDL_AUDIODRIVER=dummy ./build/boot_sequence_test build

movie-input-test: tools/synth_movie.h tools/movie_input_test.c $(MOVIE_SRC) $(MOVIE_HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/movie_input_test.c $(MOVIE_SRC) -o build/movie_input_test $(SDL_LIBS) -lm
	./build/movie_input_test build

# Optional checks use only the player's local files; absent data skips cleanly.
VP6_MOVIES ?=
vp6-test: build/vp6_test
	@if test -f "$(VP6_MOVIES)/ealogo_en.vp6"; then ./build/vp6_test decode "$(VP6_MOVIES)/ealogo_en.vp6" 0; else echo 'vp6-test: SKIP (set VP6_MOVIES)'; fi

ea-adpcm-test: build/ea_adpcm_test
	@if test -f "$(VP6_MOVIES)/ealogo_en.vp6"; then ./build/ea_adpcm_test decode "$(VP6_MOVIES)/ealogo_en.vp6"; else echo 'ea-adpcm-test: SKIP (set VP6_MOVIES)'; fi

movie-player-test: build/movie_player_test
	@if test -f "$(VP6_MOVIES)/ealogo_en.vp6"; then ./build/movie_player_test frames "$(VP6_MOVIES)/ealogo_en.vp6"; else echo 'movie-player-test: SKIP (set VP6_MOVIES)'; fi

audio-sink-test: tools/audio_sink_test.c src/audio.c src/audio.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/audio_sink_test.c -o build/audio_sink_test $(SDL_LIBS) -lm
	SDL_AUDIODRIVER=dummy ./build/audio_sink_test

movie-test: career-movie-test audio-sink-test movie-input-test movie-pcm-test boot-sequence-test movie-path-test vp6-test ea-adpcm-test movie-player-test
.PHONY: audio-sink-test movie-test movie-input-test movie-pcm-test boot-sequence-test movie-path-test vp6-test ea-adpcm-test movie-player-test
