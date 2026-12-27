HDRS += src/save_import.h

# SAVE=FILE also reads a player's own save of the original game.
save-import-test: tools/save_import_test.c src/save_import.h src/career.h src/garage.h src/settings.c src/settings.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/save_import_test.c src/settings.c -o build/save_import_test $(SETTINGS_LIBS) -lm
	./build/save_import_test build "$(SAVE)"
.PHONY: save-import-test
