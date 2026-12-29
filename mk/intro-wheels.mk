# Rolling distance follows the fixed-rate opening path, independent of render rate.
.PHONY: intro-wheels-test
intro-wheels-test: tools/intro_wheels_test.c src/race_intro.c src/race_intro.h src/nis_anim.c src/nis_anim.h src/nis_flyover.c src/nis_flyover.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/intro_wheels_test.c src/race_intro.c src/nis_anim.c src/nis_flyover.c -o build/scratch/intro_wheels_test -lm
	./build/scratch/intro_wheels_test
