# M480 파일 - Windows Mobile 6.x (ARM) 빌드
# 필요: CeGCC (arm-mingw32ce) 툴체인 (PATH에 있거나 /opt/cegcc)
CC      := arm-mingw32ce-gcc
WINDRES := arm-mingw32ce-windres
STRIP   := arm-mingw32ce-strip
DEFS    := -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE -DZ7_PPMD_SUPPORT -DMINIZ_NO_STDIO -DMINIZ_NO_TIME
CFLAGS  := -O2 -march=armv5te -mtune=arm1136j-s $(DEFS) -Wall -Wno-unused-function
LDFLAGS := -static -Wl,--major-subsystem-version=5,--minor-subsystem-version=2

L := third_party/lzma
LZMA := $(L)/7zAlloc.c $(L)/7zArcIn.c $(L)/7zBuf.c $(L)/7zCrc.c $(L)/7zCrcOpt.c $(L)/7zDec.c $(L)/7zStream.c \
        $(L)/Bcj2.c $(L)/Bra.c $(L)/Bra86.c $(L)/BraIA64.c $(L)/CpuArch.c $(L)/Delta.c $(L)/Lzma2Dec.c \
        $(L)/LzmaDec.c $(L)/Ppmd7.c $(L)/Ppmd7Dec.c
OBJS := build/main.o build/arc.o build/miniz.o $(patsubst $(L)/%.c,build/lz_%.o,$(LZMA)) build/res.o

all: M480Files.exe

build:
	mkdir -p build

build/main.o: src/main.c src/arc.h | build
	$(CC) $(CFLAGS) -c -o $@ $<
build/arc.o: src/arc.c src/arc.h third_party/dmc_unrar.c | build
	$(CC) $(CFLAGS) -Wno-unused-variable -Wno-unused-but-set-variable -c -o $@ $<
build/miniz.o: third_party/miniz.c | build
	$(CC) $(CFLAGS) -w -c -o $@ $<
build/lz_%.o: $(L)/%.c | build
	$(CC) $(CFLAGS) -w -c -o $@ $<
build/res.o: res/m480files.rc res/m480files.ico | build
	$(WINDRES) -I res $< -o $@

M480Files.exe: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)
	$(STRIP) $@

# PC(와인) 화면 미리보기: test/preview/build.sh
clean:
	rm -rf build M480Files.exe
