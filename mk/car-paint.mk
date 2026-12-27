HDRS += src/light_material.h
light-material-test: tools/light_material_test.c src/light_material.h src/asset_chunks.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/light_material_test.c -o build/scratch/light_material_test -lm
	./build/scratch/light_material_test
.PHONY: light-material-test
