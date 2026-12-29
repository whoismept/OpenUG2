LOT_SCENE_SRC := src/lot_scene.c src/lot_door.c
LOT_SCENE_HDR := src/world_motion.h src/lot_scene.h src/lot_door.h src/lot_cue.h
SRC += $(LOT_SCENE_SRC)
HDRS += src/lot_world.h $(LOT_SCENE_HDR)

lot-scene-test: tools/lot_scene_test.c tools/nis_test_data.h $(LOT_SCENE_SRC) $(LOT_SCENE_HDR) \
                src/nis_anim.c src/nis_anim.h src/nis_bank.h src/nis_flyover.c src/nis_flyover.h src/shop.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/lot_scene_test.c $(LOT_SCENE_SRC) src/nis_anim.c src/nis_flyover.c -o build/lot_scene_test -lm
	./build/lot_scene_test
.PHONY: lot-scene-test
