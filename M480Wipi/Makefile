# M480 WIPI emulator
#   make        : Windows Mobile 6.1 exe (cegcc / arm-mingw32ce)
#   make rt     : rebuild the Java runtime library (needs javac) -> src/rt_jar.c
#   make host   : PC test build (Linux, headless)
CE_CC ?= arm-mingw32ce-gcc
CORE = src/class.c src/heap.c src/interp.c src/native.c src/str.c src/zip.c src/gfx.c src/image.c \
       src/audio.c src/api.c src/pkg.c src/app.c src/ui.c src/rt_jar.c
KTF = src/ktf.c src/ktf_java.c src/ktf_wipic.c src/ktf_app.c src/ktf_thunk.S
CE_SRC = $(CORE) $(KTF) src/pal_ce.c src/main_ce.c

.PHONY: all rt host ktftest clean
all: out/M480Wipi.exe

out/res.o: res/m480wipi.rc res/m480wipi.ico
	mkdir -p out
	arm-mingw32ce-windres -I res res/m480wipi.rc -o $@

out/M480Wipi.exe: $(CE_SRC) src/*.h src/ktf_lcdui.inc out/res.o
	mkdir -p out
	$(CE_CC) -std=gnu99 -O2 -march=armv5te -mtune=arm1136j-s -fno-strict-aliasing -D_WIN32_WCE=0x502 -DUNDER_CE -DUNICODE -D_UNICODE \
	  -Wall -Wno-unused-function -o $@ $(CE_SRC) out/res.o -Wl,--major-subsystem-version=5,--minor-subsystem-version=2 -laygshell -lmmtimer -static-libgcc -lm
	arm-mingw32ce-strip $@ || true

rt:
	rm -rf build/rt && mkdir -p build/rt
	javac -nowarn -source 8 -target 8 -bootclasspath build/rt -sourcepath rt -d build/rt -encoding UTF-8 $$(find rt -name '*.java')
	python3 mkrt.py build/rt src/rt_jar.c

host:
	mkdir -p build && gcc -O1 -g -Wall -Wno-unused-function -o build/m480host $(filter-out src/ui.c,$(CORE)) src/pal_host.c src/font_host.c test/ktf_stub.c test/main_host.c -lm

# KTF native test: ARM Linux build run under qemu-arm
#   make ktftest && qemu-arm build/ktf_host <game folder> <seconds> [prefix] [keys]
ktftest:
	mkdir -p build && arm-linux-gnueabi-gcc -std=gnu99 -O1 -g -marm -march=armv5te -Wall -Wno-unused-function -static -o build/ktf_host \
	  $(KTF) src/zip.c src/gfx.c src/image.c src/audio.c src/pal_host.c src/font_host.c test/ksc_host.c test/ktf_host.c -lm

clean:
	rm -rf out build
