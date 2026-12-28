HDRS += src/fall_guard.h
fall-guard-test: tools/fall_guard_test.c src/fall_guard.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/fall_guard_test.c -o build/scratch/fall_guard_test -lm
	./build/scratch/fall_guard_test
.PHONY: fall-guard-test
