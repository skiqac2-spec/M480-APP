# M480Share PC 주고받기 - Windows Mobile 6.x (ARM) 앱 + PC(Windows) 프로그램
# 필요: CeGCC (arm-mingw32ce) 툴체인 (PATH 에 있거나 /opt/cegcc), PC 쪽은 mingw-w64 (i686)
CC      := arm-mingw32ce-gcc
WINDRES := arm-mingw32ce-windres
STRIP   := arm-mingw32ce-strip
CFLAGS  := -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE -Wall -Wno-unused-function
LDFLAGS := -static -Wl,--major-subsystem-version=5,--minor-subsystem-version=2 -lws2

PC_CC      := i686-w64-mingw32-gcc
PC_WINDRES := i686-w64-mingw32-windres

all: M480Share.exe M480Share_PC.exe

res.o: res/m480share.rc res/m480share.ico
	$(WINDRES) -I res $< -o $@

M480Share.exe: src/share.c res.o
	$(CC) $(CFLAGS) -o $@ src/share.c res.o $(LDFLAGS)
	$(STRIP) $@

pcres.o: res/pc.rc res/m480share.ico
	$(PC_WINDRES) -I res $< -o $@

M480Share_PC.exe: pc/share_pc.c pcres.o
	$(PC_CC) -O2 -Wall -municode -mwindows -o $@ pc/share_pc.c pcres.o -static -lws2_32 -lcomdlg32 -lshell32 -lole32 -lgdi32
	i686-w64-mingw32-strip $@

# 리눅스에서 통신 시험 (PC 쪽과 M480 쪽을 실제로 주고받게 함): make test
W := -Wno-unused-variable -Wno-unused-function -Wno-pointer-sign -Wno-format-truncation
test:
	gcc -O1 -g -Wall $(W) -DNET_TEST -DUINT_PTR=uintptr_t -o test/t_pc test/t_pc.c -lpthread
	gcc -O1 -g -Wall $(W) -DNET_TEST -o test/t_m480 test/t_m480.c -lpthread
	bash test/run_test.sh

clean:
	rm -f M480Share.exe M480Share_PC.exe res.o pcres.o test/t_pc test/t_m480

.PHONY: all test clean
