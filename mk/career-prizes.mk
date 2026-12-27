
career-payout-test: tools/career_payout_test.c src/career.h src/shop.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/career_payout_test.c -o build/career_payout_test -lm
	./build/career_payout_test
.PHONY: career-payout-test

career-payout-check: career-payout-test
	python3 tools/career_payout_check.py
.PHONY: career-payout-check
