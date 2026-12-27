SRC += src/nis_char.c src/nis_skel.c src/nis_render.c
HDRS += src/nis_char.h src/nis_skel.h src/nis_render.h src/nis_bank.h

race-intro-test nis-data-test nis-anim-test: src/nis_bank.h

nis-render-test: tools/nis_render_test.c tools/nis_char_test.c src/nis_render.c src/nis_render.h src/nis_char.c src/nis_skel.c src/nis_anim.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/nis_render_test.c src/nis_render.c src/nis_char.c src/nis_skel.c src/nis_anim.c src/race_intro.c src/nis_flyover.c -o build/nis_render_test -lm -lz
	./build/nis_render_test
.PHONY: nis-render-test

nis-render-negative-test: tools/nis_render_test.c tools/nis_char_test.c src/nis_render.c src/nis_render.h src/nis_char.c src/nis_skel.c src/nis_anim.c
	@mkdir -p build
	sed '/NisRender \*nr = \*owner;/i\    visible = 0;' src/nis_render.c > build/nis_render_without.c
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/nis_render_test.c build/nis_render_without.c src/nis_char.c src/nis_skel.c src/nis_anim.c src/race_intro.c src/nis_flyover.c -o build/nis_render_without -lm -lz
	@if ./build/nis_render_without > build/nis-render-negative.log 2>&1; then echo "nis-render-negative-test: FAIL"; exit 1; else echo "nis-render-negative-test: PASS (missing drawing detected)"; fi
.PHONY: nis-render-negative-test

nis-char-data-check: tools/nis_char_data_check.py
	python3 tools/nis_char_data_check.py
	python3 tools/nis_char_data_check.py build/no-such-character-root
	python3 tools/nis_char_data_check.py "$(DATA)"
.PHONY: nis-char-data-check

nis-char-test: tools/nis_char_test.c src/nis_char.c src/nis_char.h src/nis_skel.c src/nis_skel.h src/nis_bank.h src/nis_anim.c src/nis_anim.h src/nfsu2.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/nis_char_test.c src/nis_char.c src/nis_skel.c src/nis_anim.c -o build/nis_char_test -lm -lz
	./build/nis_char_test
	./build/nis_char_test build/no-such-character-root
	./build/nis_char_test "$(DATA)"
.PHONY: nis-char-test
