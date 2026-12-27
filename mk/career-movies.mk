SRC += src/career_movie.c
HDRS += src/career_movie.h src/frame_hooks.h

career-movie-test: tools/career_movie_test.c src/career_movie.c src/career_movie.h src/career.h src/shop.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/career_movie_test.c src/career_movie.c -o build/career_movie_test -lm
	./build/career_movie_test build
.PHONY: career-movie-test career-movie-data-check

career-movie-data-check:
	python3 tools/career_movie_data_check.py "$(DATA)"

boot-sequence-test: src/career_movie.c src/career_movie.h src/career.h src/shop.h
boot-sequence-test: MOVIE_SRC += src/career_movie.c
movie-test: career-movie-test
