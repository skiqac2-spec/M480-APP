# 블라인드 포커 - 빌드
#   make        : Windows Mobile 6.1 (ARM, cegcc/arm-mingw32ce 필요)
#   make pc     : 윈도우 PC 테스트판 (mingw-w64 필요)
#   make shots  : 리눅스에서 화면 미리보기 PNG (libcairo2-dev 필요) -> test/preview/shots/
CC      := arm-mingw32ce-gcc
WINDRES := arm-mingw32ce-windres
STRIP   := arm-mingw32ce-strip
CFLAGS  := -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE -Wall -Wno-unused-function
LDFLAGS := -static -laygshell -Wl,--major-subsystem-version=5,--minor-subsystem-version=2
PC_CC   ?= x86_64-w64-mingw32-gcc

all: BlindPoker.exe

res.o: res/poker.rc res/poker.ico
	$(WINDRES) -I res $< -o $@

BlindPoker.exe: src/poker.c res.o
	$(CC) $(CFLAGS) -o $@ src/poker.c res.o $(LDFLAGS)
	$(STRIP) $@

pc: src/poker.c
	$(PC_CC) -O2 -Wall -Wno-unused-function -DUNICODE -D_UNICODE -o BlindPoker_PC.exe src/poker.c -mwindows -static -lgdi32

shots: src/poker.c test/preview/shots.c test/preview/shim.h
	gcc -O1 -Wall -Wno-unused-function -I test/preview -o /tmp/poker_shots test/preview/shots.c $$(pkg-config --cflags --libs cairo)
	mkdir -p test/preview/shots && cd test/preview && /tmp/poker_shots

clean:
	rm -f BlindPoker.exe BlindPoker_PC.exe res.o
