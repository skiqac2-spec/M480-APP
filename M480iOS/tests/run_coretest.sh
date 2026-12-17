#!/bin/bash
# Builds gpSP (interpreter only, no JIT - same as the iPhone app) + the M480 mapper patch,
# builds the test ROMs and runs the core-only mapper test. Works on Linux and macOS.
#   needs: git, python3, cc/c++ ; arm-none-eabi-gcc only if testrom/main.bin is missing
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
OUT=${OUT:-$HERE/out}
mkdir -p "$OUT"
"$ROOT/core/fetch_core.sh"
G=$ROOT/core/gpsp
[ -f "$ROOT/testrom/main.bin" ] || "$ROOT/testrom/build.sh"
python3 "$ROOT/testrom/make_rom.py" "$ROOT/testrom/main.bin" "$OUT/m480_maptest_48mb.gba" 48
python3 "$ROOT/testrom/make_rom.py" "$ROOT/testrom/main.bin" "$OUT/m480_maptest_32mb.gba" 32
python3 "$ROOT/testrom/make_rom.py" "$ROOT/testrom/main.bin" "$OUT/m480_maptest_8mb.gba" 8

DEFS="-D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565 -DINLINE=inline -DHAVE_POSIX_MEMALIGN -DROM_BUFFER_SIZE=32"
INC="-I$G -I$G/libretro -I$G/libretro/libretro-common/include"
CFL="-O2 -w $DEFS $INC"
LC=$G/libretro/libretro-common
SRC_C="$G/main.c $G/gba_memory.c $G/savestate.c $G/input.c $G/sound.c $G/cheats.c $G/memmap.c $G/serial.c
 $G/gbp.c $G/rfu.c $G/serial_proto.c $G/libretro/libretro.c $G/gba_cc_lut.c $G/bios_data_gen.c
 $LC/compat/compat_posix_string.c $LC/compat/compat_strl.c $LC/compat/fopen_utf8.c $LC/encodings/encoding_utf.c
 $LC/file/file_path.c $LC/file/file_path_io.c $LC/streams/file_stream.c $LC/string/stdstring.c
 $LC/time/rtime.c $LC/vfs/vfs_implementation.c"
OBJ=$OUT/obj; rm -rf "$OBJ"; mkdir -p "$OBJ"
for f in $SRC_C; do cc $CFL -c "$f" -o "$OBJ/$(basename "$f" .c).o" & done; wait
for f in "$G/video.cc" "$G/cpu.cc"; do c++ $CFL -fno-rtti -fno-exceptions -std=c++11 -c "$f" -o "$OBJ/$(basename "$f" .cc).o"; done
cc $CFL -c "$HERE/coretest.c" -o "$OBJ/coretest.o"
c++ -o "$OUT/coretest" "$OBJ"/*.o -lm
cd "$OUT"
./coretest m480_maptest_48mb.gba m480_maptest_32mb.gba m480_maptest_8mb.gba frame.raw
