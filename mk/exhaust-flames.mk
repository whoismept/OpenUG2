SRC += src/nitro_flame.c
HDRS += src/nitro_flame.h src/exhaust_flame_draw.h

nitro-flame-test: tools/nitro_flame_test.c src/nitro_flame.c src/nitro_flame.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/nitro_flame_test.c src/nitro_flame.c -o build/nitro_flame_test -lm
	./build/nitro_flame_test "$(FLAME_DATA)"
.PHONY: nitro-flame-test

exhaust-flame-test: tools/exhaust_flame_test.c tools/nitro_flame_test.c src/exhaust_flame_draw.h src/nitro_flame.c src/nitro_flame.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/exhaust_flame_test.c src/nitro_flame.c -o build/exhaust_flame_test -lm
	./build/exhaust_flame_test
.PHONY: exhaust-flame-test
