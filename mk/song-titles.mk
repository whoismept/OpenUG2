SRC += src/music_chyron.c
HDRS += src/music_chyron.h

build/music_chyron_test: tools/music_chyron_test.c src/music_chyron.c src/music_chyron.h $(wildcard src/ugui/*.c) $(wildcard src/ugui/*.h)
	@mkdir -p build
	$(CC) $(CFLAGS) $(UGUI_FLAGS) -Isrc tools/music_chyron_test.c src/music_chyron.c $(UGUI_SRC) -o $@ $(UGUI_IMAGE_LIBS) -lm
music-chyron-test: build/music_chyron_test
	./build/music_chyron_test "$(MUSIC_DATA)"
.PHONY: music-chyron-test
