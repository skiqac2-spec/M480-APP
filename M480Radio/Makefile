# M480 라디오 - Windows Mobile 6.x (ARM) 빌드
#   make            : 폰용 M480Radio.exe  (cegcc /opt/cegcc + ../M480Tube/ffmpeg-ce 필요:
#                     cd ../M480Tube && ./build_ffmpeg.sh ce)
#   make cab        : 설치 파일 M480Radio.cab (gcab 필요)
#   make hosttest   : 리눅스에서 실제 방송 받아 보기 시험 (libcurl, libavcodec 필요)
#   make shots      : 리눅스에서 화면 미리보기 PNG (libcairo2-dev, fonts-nanum)
TUBE := ../M480Tube
WEB  := ../M480Web
FF   := $(TUBE)/ffmpeg-ce
CC   := /opt/cegcc/bin/arm-mingw32ce-gcc
WINDRES := /opt/cegcc/bin/arm-mingw32ce-windres
STRIP := /opt/cegcc/bin/arm-mingw32ce-strip

BEARSSL_SRC := $(wildcard $(WEB)/third_party/bearssl/src/*/*.c)
APP_SRC := src/main.c src/engine.c src/hls.c src/demux.c src/dec.c src/dsp.c src/chan.c src/fetch_win.c \
           src/radiolog.c src/stbimpl.c
TUBE_SRC := $(TUBE)/src/net.c $(TUBE)/src/url.c $(TUBE)/src/util.c $(TUBE)/src/json.c $(TUBE)/src/ce_compat.c
INC := -Isrc -I$(TUBE)/src -I$(TUBE)/compat -I$(WEB)/third_party -I$(WEB)/third_party/bearssl/inc -I$(WEB)/third_party/bearssl/src -I$(FF)/include
BRDEFS := -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_WIN32_RAND=0
CFLAGS := -O2 -DBUILD_UNIX=$(shell date +%s)UL -march=armv5te -mtune=xscale -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE \
          $(INC) $(BRDEFS) -Wall -Wno-unused-function -Wno-pointer-sign -Wno-deprecated-declarations
LDFLAGS := -static -Wl,--stack=0x40000 -Wl,--major-subsystem-version=5,--minor-subsystem-version=2 \
           -L$(FF)/lib -lavcodec -lavutil -lws2 -laygshell

BR_OBJ   := $(patsubst $(WEB)/third_party/bearssl/src/%.c,build/br/%.o,$(BEARSSL_SRC))
APP_OBJ  := $(patsubst src/%.c,build/%.o,$(APP_SRC))
TUBE_OBJ := $(patsubst $(TUBE)/src/%.c,build/tube/%.o,$(TUBE_SRC))

all: M480Radio.exe

build/br/%.o: $(WEB)/third_party/bearssl/src/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
build/tube/%.o: $(TUBE)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
build/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
build/res.o: res/m480radio.rc res/m480radio.ico
	@mkdir -p build
	$(WINDRES) -I res $< -o $@

M480Radio.exe: $(APP_OBJ) $(TUBE_OBJ) $(BR_OBJ) build/res.o
	$(CC) -o $@ $^ $(LDFLAGS)
	$(STRIP) $@

cab: M480Radio.exe
	mkdir -p out && cp M480Radio.exe README.txt _setup.xml m480radio_channels.txt out/
	cd out && rm -f M480Radio.cab && gcab -c -z M480Radio.cab _setup.xml M480Radio.exe README.txt m480radio_channels.txt && rm _setup.xml

hosttest:
	gcc -O2 -Wall -Wno-unused-function -Wno-format-truncation -o hosttest test/host_radio.c src/engine.c src/hls.c src/demux.c src/dec.c src/dsp.c \
	  src/chan.c src/fetch_curl.c $(TUBE)/src/json.c -Isrc -I$(TUBE)/src $$(pkg-config --cflags --libs libavcodec libavutil) -lcurl -lpthread -lm

shots:
	gcc -O1 -w -Isrc -I$(TUBE)/src -o /tmp/radio_shots test/preview/shots.c src/chan.c $(TUBE)/src/json.c $$(pkg-config --cflags --libs cairo) -lpthread
	mkdir -p test/preview/shots && cd test/preview && /tmp/radio_shots

clean:
	rm -rf build out M480Radio.exe hosttest
