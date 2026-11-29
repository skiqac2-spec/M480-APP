# M480Cap 캡처·녹화 - Windows Mobile 6.x (ARM) 빌드
# 필요: CeGCC (arm-mingw32ce) 툴체인 (PATH에 있거나 /opt/cegcc)
CC      := arm-mingw32ce-gcc
WINDRES := arm-mingw32ce-windres
STRIP   := arm-mingw32ce-strip
MZDEF   := -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -DMINIZ_NO_INFLATE_APIS
CFLAGS  := -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE -Wall -Wno-unused-function $(MZDEF)
LDFLAGS := -static -Wl,--major-subsystem-version=5,--minor-subsystem-version=2
SRCS    := src/cap.c src/jpeg.c src/avi.c src/png.c src/miniz/miniz.c src/miniz/miniz_tdef.c

all: M480Cap.exe M480CapHook.dll

M480CapHook.dll: src/hook.c src/hookshm.h
	$(CC) -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE -Wall -shared -static-libgcc -o $@ src/hook.c $(LDFLAGS)
	$(STRIP) $@

res.o: res/m480cap.rc res/m480cap.ico
	$(WINDRES) -I res $< -o $@

M480Cap.exe: $(SRCS) src/*.h res.o
	$(CC) $(CFLAGS) -o $@ $(SRCS) res.o $(LDFLAGS)
	$(STRIP) $@

# PC(와인)에서 화면 미리보기: make preview SCR=0  (0 처음, 1 설정, 2 갤러리, 3 녹화 중)
SCR ?= 0
preview:
	x86_64-w64-mingw32-gcc -O1 -Wall -Wno-unused-function -DUNICODE -D_UNICODE $(MZDEF) -DPREVIEW_W=320 -DPREVIEW_H=294 \
	  -DPREVIEW_SCR=$(SCR) '-DPREVIEW_FONT=L"Noto Sans CJK KR"' -include test/preview/ce_stubs.h \
	  -o M480Cap-preview.exe $(SRCS) -mwindows -municode -lwinmm

# PC(리눅스)에서 JPEG/AVI 검사
test:
	gcc -O2 -o test/t_jpeg test/t_jpeg.c src/jpeg.c
	gcc -O2 -o test/t_avi test/t_avi.c src/avi.c src/jpeg.c -lm

clean:
	rm -f M480Cap.exe M480CapHook.dll M480Cap-preview.exe res.o test/t_jpeg test/t_avi
