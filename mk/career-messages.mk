SRC += src/fe_sms.c
HDRS += src/career_messages.h src/fe_sms.h
PAUSE_TEST_SRC += src/fe_sms.c

career-messages-test: tools/career_messages_test.c src/career_messages.h src/shop.h src/career.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/career_messages_test.c -o build/career_messages_test -lm
	./build/career_messages_test
.PHONY: career-messages-test

fe-sms-test: build/pause_menu_test
	./build/pause_menu_test sms
.PHONY: fe-sms-test

HDRS += src/host_career_start.h
