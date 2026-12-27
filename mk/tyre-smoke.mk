SRC += src/tyre_fx.c
HDRS += src/tyre_fx_drive.h src/tyre_fx.h src/tyre_fx_draw.h

# Synthetic emitter, per-wheel state and optional installed-bundle checks.
TYRE_FX_DATA ?=
tyre-fx-test: src/tyre_fx_drive.h tools/tyre_fx_test.c src/tyre_fx.c src/tyre_fx.h src/nitro_flame.c src/nitro_flame.h src/asset_chunks.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/tyre_fx_test.c src/tyre_fx.c src/nitro_flame.c -o build/tyre_fx_test -lz -lm
	./build/tyre_fx_test "$(TYRE_FX_DATA)"
.PHONY: tyre-fx-test
