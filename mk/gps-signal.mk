# Satellite presentation shares the existing route guide and UI sound bus.
GPS_SIGNAL_HUD_HDR += src/gps_signal_hud_types.h src/gps_signal_hud_data.h src/gps_signal_hud_draw.h
HDRS += src/gps_satellite.h src/gps_signal_audio.h $(GPS_SIGNAL_HUD_HDR)
GPS_SIGNAL_UI_SRC += src/ugui/ugui_fng.c src/ugui/ugui_anim.c src/ugui/ugui_util.c src/ugui/ugui_bundle.c src/ugui/ugui_strtab.c
# Existing HUD recipes already link SDL_LIBS. Supply their additional UI readers
# here without replacing recipes owned by the HUD and test-link fragments.
GPS_SIGNAL_HUD_TARGETS += hud-test hud-caller-state-test hud-blend-test build/hud_asset_probe
$(GPS_SIGNAL_HUD_TARGETS): SDL_LIBS += $(GPS_SIGNAL_UI_SRC)
$(GPS_SIGNAL_HUD_TARGETS): $(GPS_SIGNAL_UI_SRC) $(GPS_SIGNAL_HUD_HDR)

gps-satellite-test: tools/gps_satellite_test.c src/gps_satellite.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/gps_satellite_test.c -o build/scratch/gps_satellite_test
	./build/scratch/gps_satellite_test
.PHONY: gps-satellite-test

# Optional installed-file rendering check; this runs the HUD probe, not the game.
gps-signal-hud-test: build/hud_asset_probe
	@mkdir -p build/scratch/gps-display
	SDL_VIDEODRIVER=$(if $(filter Darwin,$(UNAME)),cocoa,$(if $(WINDOWS),windows,offscreen)) ./build/hud_asset_probe "$(DATA)" build/scratch/gps-display --satellite
.PHONY: gps-signal-hud-test
