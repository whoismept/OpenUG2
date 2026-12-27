HDRS += src/sky_morph.h

sky-morph-test: tools/sky_morph_test.c src/sky_morph.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/sky_morph_test.c -o build/sky_morph_test
	./build/sky_morph_test
.PHONY: sky-morph-test
