HDRS += src/split_times.h
split-times-test: tools/split_times_test.c src/split_times.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/split_times_test.c -o build/scratch/split_times_test -lm
	./build/scratch/split_times_test
.PHONY: split-times-test
