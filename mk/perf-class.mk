HDRS += src/perf_class.h

perf-class-test: tools/perf_class_test.c src/perf_class.h $(HDRS)
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/perf_class_test.c src/drive_stage1.c src/contact.c src/body_response.c src/drive_contact.c src/lateral.c src/drivetrain.c src/braking.c src/resistance.c src/physics.c -o build/scratch/perf_class_test -lm
	./build/scratch/perf_class_test docs/cleanroom-driving-physics/test-vectors/s1_perf_class.csv $(DATA)
.PHONY: perf-class-test
