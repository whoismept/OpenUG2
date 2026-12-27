
SHOP_TEST_DIR ?= build
shop-transaction-test: tools/shop_transaction_test.c tools/shop_transaction_check.py src/main.c src/shop.h src/career.h src/garage.h
	@mkdir -p $(SHOP_TEST_DIR)
	python3 tools/shop_transaction_check.py $(or $(SHOP_SOURCE),src/main.c) $(SHOP_TEST_DIR)/shop_transaction_impl.inc
	$(CC) $(CFLAGS) -Isrc -I$(SHOP_TEST_DIR) tools/shop_transaction_test.c -o $(SHOP_TEST_DIR)/shop_transaction_test -lm
	./$(SHOP_TEST_DIR)/shop_transaction_test $(SHOP_TEST_DIR)
.PHONY: shop-transaction-test
