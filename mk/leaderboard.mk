HDRS += src/race_standings.h
race-standings-test: tools/race_standings_test.c src/race_standings.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/race_standings_test.c -o build/scratch/race_standings_test -lm
	./build/scratch/race_standings_test
.PHONY: race-standings-test
