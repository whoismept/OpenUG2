SRC += src/lap_knockout.c
HDRS += src/lap_knockout.h src/lap_knockout_host.h

ifeq ($(UNAME),Darwin)
LAP_KNOCKOUT_GC := -Wl,-dead_strip
else
LAP_KNOCKOUT_GC := -Wl,--gc-sections
endif
lap-knockout-test: tools/lap_knockout_test.c tools/lap_knockout_host_test.c src/lap_knockout.c src/lap_knockout.h src/lap_knockout_host.h src/world.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/lap_knockout_test.c src/lap_knockout.c -o build/lap_knockout_test -lm
	./build/lap_knockout_test
	$(CC) $(CFLAGS) -DSDL_MAIN_HANDLED $(filter-out -Dmain=SDL_main,$(SDL_CFLAGS)) -ffunction-sections -fdata-sections -Isrc tools/lap_knockout_host_test.c src/lap_knockout.c src/world.c $(LAP_KNOCKOUT_GC) -o build/lap_knockout_host_test -lz -lm
	./build/lap_knockout_host_test
.PHONY: lap-knockout-test

HDRS += src/host_actor_presence.h src/knockout_actor_presence.h

HDRS += src/host_result_caption.h

HDRS += src/host_finish_policy.h src/host_return_policy.h src/knockout_finish_step.h
