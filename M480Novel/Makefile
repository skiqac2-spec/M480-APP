# M480 노벨 엔진 - 빌드
#   make wm   : Windows Mobile 6.1 (ARM, cegcc/arm-mingw32ce 필요)
#   make pc   : 윈도우 PC 테스트판 (mingw-w64 필요)
#   make prev : Linux 미리보기 도구 (tools/harness.c)
CE_CC  ?= arm-mingw32ce-gcc
PC_CC  ?= i686-w64-mingw32-gcc
CORE   = src/main.c src/util.c src/gfx.c src/audio.c src/data.c src/vn.c src/battle.c src/sprite.c src/rpg.c src/ui.c src/input.c
SRC    = $(CORE) src/plat_win.c
HDR    = src/nv.h src/stb_image.h

all: wm pc

wm: out/M480Novel.exe
pc: out/M480Novel_PC.exe

out/M480Novel.exe: $(SRC) $(HDR)
	mkdir -p out
	$(CE_CC) -std=gnu99 -O2 -march=armv5te -mtune=xscale -D_WIN32_WCE=0x502 -DUNDER_CE -DUNICODE -D_UNICODE \
	  -Wall -Wno-unused-function -o $@ $(SRC) -laygshell -static-libgcc
	arm-mingw32ce-strip $@ || true

out/M480Novel_PC.exe: $(SRC) $(HDR)
	mkdir -p out
	$(PC_CC) -std=gnu99 -O2 -mwindows -static -DUNICODE -D_UNICODE -o $@ $(SRC) -lgdi32 -luser32 -lwinmm

prev: $(CORE) $(HDR) tools/harness.c
	gcc -std=gnu99 -O1 -g -o /tmp/nvh tools/harness.c $(CORE) -lm

clean:
	rm -rf out
