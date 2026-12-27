HDRS += src/world_tips.h src/world_tip_draw.h

world-tips-test: tools/world_tips_test.c src/world_tips.h src/asset_chunks.h src/career_messages.h src/shop.h src/career.h
	@mkdir -p build/scratch
	$(CC) $(CFLAGS) -Isrc tools/world_tips_test.c -o build/world_tips_test -lm
	./build/world_tips_test
.PHONY: world-tips-test
