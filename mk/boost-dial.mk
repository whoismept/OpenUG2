HDRS += src/turbo_boost.h

turbo-boost-test: tools/turbo_boost_test.c src/turbo_boost.h src/turbo_state.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/turbo_boost_test.c -o build/scratch/turbo_boost_test -lm
	./build/scratch/turbo_boost_test
.PHONY: turbo-boost-test
