# M480 경량화 - Windows Mobile 6.x (ARM) 빌드
# 필요: CeGCC (arm-mingw32ce) 툴체인 (PATH에 있거나 /opt/cegcc)
CC      := arm-mingw32ce-gcc
WINDRES := arm-mingw32ce-windres
STRIP   := arm-mingw32ce-strip
CFLAGS  := -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE -Wall -Wno-unused-function
LDFLAGS := -static -Wl,--major-subsystem-version=5,--minor-subsystem-version=2

all: M480Slim.exe

res.o: res/m480slim.rc res/m480slim.ico
	$(WINDRES) -I res $< -o $@

M480Slim.exe: src/slim.c res.o
	$(CC) $(CFLAGS) -o $@ src/slim.c res.o $(LDFLAGS)
	$(STRIP) $@

# PC(와인)에서 화면 미리보기: make preview TAB=0  (0 상태 1 자동실행 2 오늘화면 3 튜닝 4 정리)
TAB ?= 0
preview:
	x86_64-w64-mingw32-gcc -O1 -Wall -DUNICODE -D_UNICODE -DPREVIEW_W=320 -DPREVIEW_H=294 -DPREVIEW_TAB=$(TAB) \
	  -DPREVIEW_FONT=L\"NanumGothic\" -include test/preview/ce_stubs.h \
	  -o M480Slim-preview.exe src/slim.c -mwindows -municode

clean:
	rm -f M480Slim.exe M480Slim-preview.exe res.o
