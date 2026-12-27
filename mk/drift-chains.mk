SRC += src/race_rules.c
HDRS += src/race_rules.h

race-drift-rules-test: tools/race_drift_rules_test.c src/race_rules.c src/race_rules.h src/race.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/race_drift_rules_test.c src/race_rules.c -o build/race_drift_rules_test -lm
	./build/race_drift_rules_test
.PHONY: race-drift-rules-test

HDRS += src/host_result_caption.h

HDRS += src/host_finish_policy.h src/host_return_policy.h src/drift_finish_policy.h
