HDRS += src/car_sounds.h src/car_sounds_control.h src/car_sounds_host.h src/car_sounds_frame.h

car-sounds-test: tools/car_sounds_test.c src/car_sounds.h src/mix_levels.h src/sfx_bank.c src/sfx_play.c src/sfx_bank.h src/sfx_play.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/car_sounds_test.c src/sfx_bank.c src/sfx_play.c -o build/scratch/car_sounds_test -lm
	./build/scratch/car_sounds_test
.PHONY: car-sounds-test

car-sounds-host-test: tools/car_sounds_host_test.c src/audio.c src/audio.h src/car_sounds.h src/car_sounds_host.h src/car_sounds_control.h src/car_sounds_frame.h $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/car_sounds_host_test.c src/gui_nav.c $(SFX_SRC) -o build/scratch/car_sounds_host_test $(SDL_LIBS) -lm
	SDL_AUDIODRIVER=dummy ./build/scratch/car_sounds_host_test
.PHONY: car-sounds-host-test
