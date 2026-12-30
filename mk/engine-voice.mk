HDRS += src/engine_voice.h src/rival_sounds_host.h src/rival_sounds_frame.h
engine-voice-test: tools/engine_voice_test.c src/engine_voice.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/engine_voice_test.c -o build/scratch/engine_voice_test -lm
	./build/scratch/engine_voice_test
	./build/scratch/engine_voice_test "$(DATA)"
.PHONY: engine-voice-test

rival-sounds-test: tools/rival_sounds_test.c src/audio.c src/audio.h src/rival_sounds_host.h src/engine_voice.h src/car_sounds.h src/car_sounds_host.h $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/rival_sounds_test.c src/gui_nav.c $(SFX_SRC) -o build/scratch/rival_sounds_test $(SDL_LIBS) -lm
	./build/scratch/rival_sounds_test "$(DATA)"
.PHONY: rival-sounds-test
