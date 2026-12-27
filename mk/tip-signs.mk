HDRS += src/world_tips.h src/world_tip_draw.h

world-tips-test: tools/world_tips_test.c src/world_tips.h src/asset_chunks.h src/challenge.h src/shop_ui.h src/main.c src/shop.h src/career.h
	@mkdir -p build/scratch
	sed -n '/^static int career_flag(/p; /^static int career_flag_set(/p' src/main.c > build/scratch/tip_flags.inc
	sed -n '/^static int career_unread(/,/^}/p; /^static void career_mail_build(/,/^}/p' src/main.c > build/scratch/tip_mailbox.inc
	sed -n '/^            if (career_on && roam && !pause_frame && !quick_ev && g_run < 0 && g_chal_read)/,/^            }/p' src/main.c > build/scratch/tip_collect.inc
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/world_tips_test.c -o build/world_tips_test -lm
	./build/world_tips_test
.PHONY: world-tips-test
