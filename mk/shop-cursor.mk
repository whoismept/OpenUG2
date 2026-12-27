
shop-cursor-test: tools/shop_cursor_test.c tools/shop_cursor_frame.py src/shop_ui.h src/main.c
	@mkdir -p build
	python3 tools/shop_cursor_frame.py src/main.c build/shop_cursor_frame.inc
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc -Ibuild tools/shop_cursor_test.c -o build/shop_cursor_test -lm
	./build/shop_cursor_test
.PHONY: shop-cursor-test
