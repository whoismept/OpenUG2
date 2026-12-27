SRC += src/fe_trax.c
HDRS += src/fe_trax.h
PAUSE_TEST_HDR += tools/music_player_fixture.h src/fe_trax.h src/music_chyron.h
PAUSE_TEST_SRC += src/music_player.c src/music_trax.c src/fe_trax.c src/music_chyron.c

menu-sound-filter-test: GUI_ART_SRC += src/fe_profile.c
menu-sound-filter-test: src/fe_profile.c
menu-sound-filter-test sfx-audio-test: SDL_LIBS += $(SETTINGS_LIBS)
music-player-test: SDL_LIBS += $(SFX_SRC) src/gui_nav.c
