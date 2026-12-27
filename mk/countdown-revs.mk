
countdown-test: tools/countdown_test.c tools/drive_stage5_test.c tools/drive_stage1_test.c src/player_motion.h src/body_response.c src/drive_contact.c src/contact.c src/drive_stage1.c src/drivetrain.c src/braking.c src/lateral.c src/resistance.c src/physics.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/countdown_test.c src/body_response.c src/drive_contact.c src/contact.c src/drive_stage1.c src/drivetrain.c src/braking.c src/lateral.c src/resistance.c src/physics.c -o build/countdown_test -lm
	./build/countdown_test
.PHONY: countdown-test
