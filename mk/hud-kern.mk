HDRS += src/hud_kern.h
hud-kern-test: tools/hud_kern_test.c src/hud_kern.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/hud_kern_test.c -o build/scratch/hud_kern_test
	./build/scratch/hud_kern_test
.PHONY: hud-kern-test

HDRS += src/hud_words.h
hud-words-test: tools/hud_words_test.c src/hud_words.h src/drag_shift_rules.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/hud_words_test.c -o build/scratch/hud_words_test -lm
	./build/scratch/hud_words_test
.PHONY: hud-words-test
