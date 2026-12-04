# M480Player build
# make ce   -> Windows Mobile ARM build (needs /opt/cegcc and ./build_ffmpeg.sh ce)
# make win  -> desktop Win32 test build (needs i686-w64-mingw32 and ./build_ffmpeg.sh win)
# make test -> PC decode tests (needs ./build_ffmpeg.sh host and test media in test/media)

APP_SRC := src/main.c src/player.c src/media.c src/yuv565.c src/util.c
CE_SRC := src/ce_compat.c
FFLIBS := -lavformat -lavcodec -lswscale -lswresample -lavutil

CE_CC := /opt/cegcc/bin/arm-mingw32ce-gcc
CE_WINDRES := /opt/cegcc/bin/arm-mingw32ce-windres
CE_FF := ffmpeg-ce
CE_CFLAGS := -O2 -march=armv5te -mtune=xscale -D_WIN32_WCE=0x0502 -Icompat -DUNICODE -D_UNICODE -Isrc -I$(CE_FF)/include \
	-Wall -Wno-unused-function -Wno-pointer-sign -Wno-deprecated-declarations
CE_LDFLAGS := -static -Wl,--stack=0x40000 -Wl,--major-subsystem-version=5,--minor-subsystem-version=2 \
	-L$(CE_FF)/lib $(FFLIBS) -laygshell

W_CC := i686-w64-mingw32-gcc
W_FF := ffmpeg-win
W_CFLAGS := -O2 -DUNICODE -D_UNICODE -Isrc -I$(W_FF)/include -Wall -Wno-unused-function -Wno-pointer-sign -Wno-deprecated-declarations
W_LDFLAGS := -static -mwindows -municode -L$(W_FF)/lib $(FFLIBS) -lgdi32 -luser32 -lwinmm -lbcrypt

APP_CE_OBJ := $(patsubst src/%.c,build/ce/%.o,$(APP_SRC) $(CE_SRC))
APP_W_OBJ := $(patsubst src/%.c,build/win/%.o,$(APP_SRC))

all: ce

ce: build/M480Player.exe
win: build/M480Player-win32.exe

build/ce/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(CE_CC) $(CE_CFLAGS) -c $< -o $@
build/win/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(W_CC) $(W_CFLAGS) -c $< -o $@

build/ce/res.o: res/m480player.rc res/m480player.ico
	@mkdir -p build/ce
	$(CE_WINDRES) -I res $< -o $@

build/M480Player.exe: $(APP_CE_OBJ) build/ce/res.o
	$(CE_CC) -o $@ $(APP_CE_OBJ) build/ce/res.o $(CE_LDFLAGS)
	/opt/cegcc/bin/arm-mingw32ce-strip $@

build/M480Player-win32.exe: $(APP_W_OBJ)
	$(W_CC) -o $@ $^ $(W_LDFLAGS)

# PC tests of the decode/convert code
H_FF := ffmpeg-host
test: build/t_media build/t_render
	@ls test/media/* >/dev/null 2>&1 || ./test/make_media.sh
	./build/t_media test/media/*
build/t_media: test/t_media.c src/media.c src/media.h
	@mkdir -p build
	gcc -O1 -Wall -Wno-deprecated-declarations -I$(H_FF)/include $< src/media.c -o $@ -L$(H_FF)/lib $(FFLIBS) -lm
build/t_render: test/t_render.c src/media.c src/yuv565.c
	@mkdir -p build
	gcc -O1 -Wall -Wno-deprecated-declarations -I$(H_FF)/include $< src/media.c src/yuv565.c -o $@ -L$(H_FF)/lib $(FFLIBS) -lm

clean:
	rm -rf build/ce build/win build/*.exe build/t_*
