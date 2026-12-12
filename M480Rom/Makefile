# M480 롬 도구 - M480 쪽 백업 도우미(WM6.1 ARM) + PC 프로그램(윈도우 11, 64비트)
# 필요: CeGCC (arm-mingw32ce, /opt/cegcc), PC 쪽은 mingw-w64 (x86_64)
CC      := arm-mingw32ce-gcc
WINDRES := arm-mingw32ce-windres
STRIP   := arm-mingw32ce-strip
CFLAGS  := -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE -Wall -Wno-unused-function
LDFLAGS := -static -Wl,--major-subsystem-version=5,--minor-subsystem-version=2 -lws2

PC_CC      := x86_64-w64-mingw32-gcc
PC_WINDRES := x86_64-w64-mingw32-windres

all: M480Rom.exe M480RomTool_PC.exe

res.o: res/m480rom.rc res/m480rom.ico
	$(WINDRES) -I res $< -o $@

M480Rom.exe: src/rom.c src/md5.h res.o
	$(CC) $(CFLAGS) -o $@ src/rom.c res.o $(LDFLAGS)
	$(STRIP) $@

pcres.o: res/pc.rc res/m480rom.ico res/pc.manifest
	$(PC_WINDRES) -I res $< -o $@

M480RomTool_PC.exe: pc/romtool_pc.c src/md5.h pcres.o
	$(PC_CC) -O2 -Wall -municode -mwindows -o $@ pc/romtool_pc.c pcres.o -static -lws2_32 -lcomdlg32 -lcomctl32 -lshell32 -lole32 -lsetupapi -lgdi32 -luuid
	x86_64-w64-mingw32-strip $@

# M480 쪽 화면 미리보기 (와인): make preview SCR=0  (0 처음 1 백업 끝 2 보내는 중)
SCR ?= 0
preview:
	x86_64-w64-mingw32-gcc -O1 -Wall -DUNICODE -D_UNICODE -DPREVIEW_W=320 -DPREVIEW_H=294 -DPREVIEW_SCR=$(SCR) \
	  -DPREVIEW_FONT=L\"NanumGothic\" -include test/preview/ce_stubs.h \
	  -o M480Rom-preview.exe src/rom.c -mwindows -municode -lws2_32

clean:
	rm -f M480Rom.exe M480RomTool_PC.exe M480Rom-preview.exe res.o pcres.o

.PHONY: all preview clean
