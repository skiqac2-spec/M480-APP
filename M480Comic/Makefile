# M480Comic build (shares networking/TLS code with ../M480Web)
# make ce   -> ARM Windows Mobile build (needs arm-mingw32ce toolchain in /opt/cegcc)
# make win  -> desktop Win32 test build (i686-w64-mingw32), runnable under wine

WEB := ../M480Web
BEARSSL_SRC := $(wildcard $(WEB)/third_party/bearssl/src/*/*.c)
APP_SRC := src/main.c src/extract.c src/imgdec.c src/local.c tls13/tls13.c
# archive reading (ZIP/RAR/7Z) shared with ../M480Files
FILES := ../M480Files/third_party
LZ := $(FILES)/lzma
LZ_SRC := $(addprefix $(LZ)/,7zAlloc.c 7zArcIn.c 7zBuf.c 7zCrc.c 7zCrcOpt.c 7zDec.c 7zStream.c Bcj2.c Bra.c Bra86.c BraIA64.c CpuArch.c Delta.c Lzma2Dec.c LzmaDec.c Ppmd7.c Ppmd7Dec.c)
ARC_DEFS := -DZ7_PPMD_SUPPORT -DMINIZ_NO_STDIO -DMINIZ_NO_TIME
MBED := third_party/mbedtls
MBED_SRC := $(wildcard $(MBED)/library/*.c)
MBED_FLAGS := -Itls13 -I$(MBED)/include -I$(MBED)/library -DMBEDTLS_CONFIG_FILE='"mbedtls_config_m480.h"'
SHARED_SRC := $(WEB)/src/net.c $(WEB)/src/url.c $(WEB)/src/util.c
INC := -DNET_TLS13 -Itls13 -I$(MBED)/include -DMBEDTLS_CONFIG_FILE='"mbedtls_config_m480.h"' -Isrc -I$(WEB)/src -Ithird_party -I$(WEB)/third_party -I$(WEB)/third_party/bearssl/inc -I$(WEB)/third_party/bearssl/src
BRDEFS := -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_WIN32_RAND=0

CEGCC ?= /opt/cegcc
CE_CC := $(CEGCC)/bin/arm-mingw32ce-gcc
CE_WINDRES := $(CEGCC)/bin/arm-mingw32ce-windres
CE_CFLAGS := -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE -D_UNICODE $(INC) $(BRDEFS) -Wall -Wno-unused-function -Wno-pointer-sign
CE_LDFLAGS := -static -Wl,--stack=0x40000 -Wl,--major-subsystem-version=5,--minor-subsystem-version=2 -lws2

W_CC := i686-w64-mingw32-gcc
W_CFLAGS := -O2 -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_PCLMUL=0 -DBR_RDRAND=0 -DUNICODE -D_UNICODE $(INC) $(BRDEFS) -Wall -Wno-unused-function -Wno-pointer-sign
W_LDFLAGS := -static -mwindows -municode -lws2_32 -lgdi32 -luser32

BR_CE_OBJ := $(patsubst $(WEB)/third_party/bearssl/src/%.c,build/ce/br/%.o,$(BEARSSL_SRC))
BR_W_OBJ := $(patsubst $(WEB)/third_party/bearssl/src/%.c,build/win/br/%.o,$(BEARSSL_SRC))
MB_CE_OBJ := $(patsubst $(MBED)/library/%.c,build/ce/mb/%.o,$(MBED_SRC))
MB_W_OBJ := $(patsubst $(MBED)/library/%.c,build/win/mb/%.o,$(MBED_SRC))
APP_CE_OBJ := $(patsubst tls13/%.c,build/ce/%.o,$(patsubst src/%.c,build/ce/%.o,$(APP_SRC))) $(patsubst $(WEB)/src/%.c,build/ce/web_%.o,$(SHARED_SRC))
APP_W_OBJ := $(patsubst tls13/%.c,build/win/%.o,$(patsubst src/%.c,build/win/%.o,$(APP_SRC))) $(patsubst $(WEB)/src/%.c,build/win/web_%.o,$(SHARED_SRC))
ARC_CE_OBJ := build/ce/arc.o build/ce/miniz.o $(patsubst $(LZ)/%.c,build/ce/lz/%.o,$(LZ_SRC))
ARC_W_OBJ := build/win/arc.o build/win/miniz.o $(patsubst $(LZ)/%.c,build/win/lz/%.o,$(LZ_SRC))

all: ce

ce: build/M480Comic.exe
win: build/M480Comic-win32.exe

build/ce/br/%.o: $(WEB)/third_party/bearssl/src/%.c
	@mkdir -p $(dir $@)
	$(CE_CC) $(CE_CFLAGS) -c $< -o $@
build/win/br/%.o: $(WEB)/third_party/bearssl/src/%.c
	@mkdir -p $(dir $@)
	$(W_CC) $(W_CFLAGS) -c $< -o $@
build/ce/web_%.o: $(WEB)/src/%.c $(WEB)/src/*.h
	@mkdir -p $(dir $@)
	$(CE_CC) $(CE_CFLAGS) -c $< -o $@
build/win/web_%.o: $(WEB)/src/%.c $(WEB)/src/*.h
	@mkdir -p $(dir $@)
	$(W_CC) $(W_CFLAGS) -c $< -o $@
build/ce/mb/%.o: $(MBED)/library/%.c tls13/mbedtls_config_m480.h
	@mkdir -p $(dir $@)
	$(CE_CC) -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 $(MBED_FLAGS) -c $< -o $@
build/win/mb/%.o: $(MBED)/library/%.c tls13/mbedtls_config_m480.h
	@mkdir -p $(dir $@)
	$(W_CC) -O2 $(MBED_FLAGS) -c $< -o $@
build/ce/tls13.o: tls13/tls13.c tls13/*.h
	@mkdir -p $(dir $@)
	$(CE_CC) -O2 -march=armv5te -mtune=arm1136j-s -D_WIN32_WCE=0x0502 -DUNICODE $(MBED_FLAGS) -Wall -c $< -o $@
build/win/tls13.o: tls13/tls13.c tls13/*.h
	@mkdir -p $(dir $@)
	$(W_CC) -O2 -DUNICODE $(MBED_FLAGS) -Wall -c $< -o $@
build/ce/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(CE_CC) $(CE_CFLAGS) -c $< -o $@
build/win/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(W_CC) $(W_CFLAGS) -c $< -o $@

build/ce/arc.o: src/arc.c src/arc.h $(FILES)/dmc_unrar.c
	@mkdir -p $(dir $@)
	$(CE_CC) $(CE_CFLAGS) $(ARC_DEFS) -I$(FILES) -Wno-unused-variable -Wno-unused-but-set-variable -c $< -o $@
build/win/arc.o: src/arc.c src/arc.h $(FILES)/dmc_unrar.c
	@mkdir -p $(dir $@)
	$(W_CC) $(W_CFLAGS) $(ARC_DEFS) -I$(FILES) -Wno-unused-variable -Wno-unused-but-set-variable -c $< -o $@
build/ce/miniz.o: $(FILES)/miniz.c
	@mkdir -p $(dir $@)
	$(CE_CC) $(CE_CFLAGS) $(ARC_DEFS) -w -c $< -o $@
build/win/miniz.o: $(FILES)/miniz.c
	@mkdir -p $(dir $@)
	$(W_CC) $(W_CFLAGS) $(ARC_DEFS) -w -c $< -o $@
build/ce/lz/%.o: $(LZ)/%.c
	@mkdir -p $(dir $@)
	$(CE_CC) $(CE_CFLAGS) $(ARC_DEFS) -w -c $< -o $@
build/win/lz/%.o: $(LZ)/%.c
	@mkdir -p $(dir $@)
	$(W_CC) $(W_CFLAGS) $(ARC_DEFS) -w -c $< -o $@

build/ce/res.o: res/m480comic.rc res/m480comic.ico
	@mkdir -p build/ce
	$(CE_WINDRES) -I res $< -o $@

build/M480Comic.exe: $(APP_CE_OBJ) $(ARC_CE_OBJ) $(BR_CE_OBJ) $(MB_CE_OBJ) build/ce/res.o
	$(CE_CC) -o $@ $^ $(CE_LDFLAGS)
	$(CEGCC)/bin/arm-mingw32ce-strip $@

build/M480Comic-win32.exe: $(APP_W_OBJ) $(ARC_W_OBJ) $(BR_W_OBJ) $(MB_W_OBJ)
	$(W_CC) -o $@ $^ $(W_LDFLAGS)

clean:
	rm -rf build
