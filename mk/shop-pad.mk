HDRS += src/shop_controller.h

shop-controller-test: tools/shop_controller_test.c src/shop_controller.h src/shop_ui.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/shop_controller_test.c -o build/shop_controller_test $(LDFLAGS)
	./build/shop_controller_test
.PHONY: shop-controller-test
