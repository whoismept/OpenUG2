HDRS += src/neighbourhoods.h
neighbourhoods-test: tools/neighbourhoods_test.c src/neighbourhoods.h src/asset_chunks.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/neighbourhoods_test.c -o build/scratch/neighbourhoods_test -lm
	./build/scratch/neighbourhoods_test
	./build/scratch/neighbourhoods_test "$(DATA)"
.PHONY: neighbourhoods-test
