#!/bin/sh
# M480Emu Web build: libretro gpSP (interpreter) + M480 expanded ROM mapper -> WebAssembly
# Needs: emscripten (emcc) in PATH, git, python3.  Output: web/gpsp-core.js (+ asm.js fallback)
set -e
cd "$(dirname "$0")"
ROOT=$(pwd)
B=$ROOT/build
COMMIT=$(cat patches/gpsp.commit)
mkdir -p "$B"
if [ ! -d "$B/gpsp/.git" ]; then
  git clone -q https://github.com/libretro/gpsp.git "$B/gpsp"
fi
cd "$B/gpsp"
git checkout -q -f "$COMMIT"
git clean -qfd
git apply "$ROOT/patches/gpsp-web.patch"
# built-in open source BIOS as a C array (bios_data.S uses .incbin, not usable in wasm)
python3 - <<'PY'
d = open('bios/open_gba_bios.bin','rb').read()
d = d + b'\0' * (16384 - len(d))
with open('bios_data_web.c','w') as f:
    f.write('#include <stdint.h>\nuint8_t open_gba_bios_rom[16384] = {\n')
    for i in range(0, len(d), 32):
        f.write(','.join(str(b) for b in d[i:i+32]) + ',\n')
    f.write('};\n')
PY
LC=libretro/libretro-common
SRC_C="main.c gba_memory.c savestate.c input.c sound.c cheats.c memmap.c serial.c gbp.c rfu.c serial_proto.c
 libretro/libretro.c gba_cc_lut.c bios_data_web.c
 $LC/compat/compat_posix_string.c $LC/compat/compat_strl.c $LC/compat/fopen_utf8.c $LC/encodings/encoding_utf.c
 $LC/file/file_path.c $LC/file/file_path_io.c $LC/streams/file_stream.c $LC/string/stdstring.c $LC/time/rtime.c
 $LC/vfs/vfs_implementation.c $ROOT/src/web_main.c"
SRC_CC="video.cc cpu.cc"
DEFS="-DHAVE_STRINGS_H -DHAVE_STDINT_H -DHAVE_INTTYPES_H -D__LIBRETRO__ -DINLINE=inline -DFRONTEND_SUPPORTS_RGB565 -DM480_XROM_RESIDENT -DNDEBUG"
INC="-I. -Ilibretro -I$LC/include"
OPT="-O3 -flto"
mkdir -p obj
OBJS=""
for f in $SRC_C; do
  o=obj/$(echo "$f" | tr '/.' '__').o
  emcc $OPT $DEFS $INC -Wno-everything -c "$f" -o "$o"
  OBJS="$OBJS $o"
done
for f in $SRC_CC; do
  o=obj/$(echo "$f" | tr '/.' '__').o
  em++ $OPT $DEFS $INC -std=c++11 -fno-rtti -fno-exceptions -Wno-everything -c "$f" -o "$o"
  OBJS="$OBJS $o"
done
LINK="-sMODULARIZE=1 -sEXPORT_NAME=createGpsp -sENVIRONMENT=worker -sSINGLE_FILE=1 -sSINGLE_FILE_BINARY_ENCODE=0
 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=96MB -sSTACK_SIZE=1MB -sFORCE_FILESYSTEM=1 -lworkerfs.js
 -sEXPORTED_RUNTIME_METHODS=FS,WORKERFS,HEAPU8,HEAP16,HEAPU32,stringToUTF8,UTF8ToString
 -sEXPORTED_FUNCTIONS=_malloc,_free -sINCOMING_MODULE_JS_API=print,printErr,locateFile"
em++ $OPT $OBJS $LINK -sWASM=1 -o "$ROOT/web/gpsp-core.js"
em++ $OPT $OBJS $LINK -sWASM=0 -o "$ROOT/web/gpsp-core-asmjs.js"
ls -l "$ROOT/web/gpsp-core.js" "$ROOT/web/gpsp-core-asmjs.js"
