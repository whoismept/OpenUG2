
sfx-collision-test: tools/sfx_collision_test.c $(SFX_SRC) $(SFX_HDR)
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/sfx_collision_test.c src/sfx_bank.c src/sfx_play.c -o build/scratch/sfx_collision_test -lm
	./build/scratch/sfx_collision_test
.PHONY: sfx-collision-test
