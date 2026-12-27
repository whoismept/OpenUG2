LAN_SRC := src/lan.c
LAN_LIBS := $(if $(WINDOWS),-lws2_32)
SDL_LIBS += $(LAN_LIBS)
SRC += $(LAN_SRC)
HDRS += src/lan.h src/lan_race.h

build/lan_test$(EXEEXT): tools/lan_test.c src/lan.c src/lan.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc tools/lan_test.c -o $@ -lm $(LAN_LIBS)
build/lan_race_test$(EXEEXT): tools/lan_race_test.c src/lan.c src/lan.h src/lan_race.h $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/lan_race_test.c -o $@ -lm $(SDL_LIBS)
lan-test: build/lan_test$(EXEEXT) build/lan_race_test$(EXEEXT)
	./build/lan_test$(EXEEXT) --no-sockets
	./build/lan_race_test$(EXEEXT)
lan-socket-test: build/lan_test$(EXEEXT)
	./build/lan_test$(EXEEXT) --sockets
build/lan_peer$(EXEEXT): tools/lan_peer.c $(LAN_SRC) src/lan.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc tools/lan_peer.c $(LAN_SRC) -o $@ -lm $(SDL_LIBS)
lan-peer: build/lan_peer$(EXEEXT)
.PHONY: lan-test lan-socket-test lan-peer

HDRS += src/host_countdown.h src/host_countdown_lan.h
