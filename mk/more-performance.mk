HDRS += src/shop_performance.h

shop-performance-test: build/shop_performance_test
	./build/shop_performance_test
.PHONY: shop-performance-test

SHOP_PERFORMANCE_TEST_SRC := src/lateral.c src/drive_stage1.c src/contact.c src/body_response.c src/drive_contact.c src/drivetrain.c src/braking.c src/resistance.c src/physics.c src/camera.c
build/shop_performance_test: tools/shop_performance_test.c src/main.c $(SHOP_PERFORMANCE_TEST_SRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -Isrc tools/shop_performance_test.c $(SHOP_PERFORMANCE_TEST_SRC) -o $@ -lm -lz
