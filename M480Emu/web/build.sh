#!/bin/bash
# M480 웹 GBA 에뮬레이터 빌드
#  1) gpSP 를 고정 커밋으로 받는다 (../patches/gpsp.commit)
#  2) M480 매퍼 패치(../patches/gpsp.patch) + 웹 패치(patches/gpsp-web.patch) 적용
#  3) emcc(Emscripten) 로 WebAssembly 인터프리터 빌드 (JIT 없음)
#  4) www/ 의 파일과 합쳐 out/ 에 완성본을 만든다
#     out/index.html  : 한 파일짜리 완성본 (그대로 열면 됨)
#     out/site/       : 홈 화면 추가(PWA)용 폴더 (index.html, manifest, sw.js, 아이콘)
# 필요: git, emcc (Emscripten 3.x), python3
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
W="$HERE/work"
OUT="$HERE/out"
mkdir -p "$W" "$OUT"

COMMIT="$(cat "$ROOT/patches/gpsp.commit")"
if [ ! -d "$W/gpsp/.git" ]; then
  git clone -q https://github.com/libretro/gpsp "$W/gpsp"
fi
cd "$W/gpsp"
git fetch -q origin "$COMMIT" 2>/dev/null || true
git checkout -q -f "$COMMIT"
git clean -qfdx
git apply "$ROOT/patches/gpsp.patch"
git apply "$HERE/patches/gpsp-web.patch"

# 내장 바이오스(open_gba_bios.bin)를 C 배열로
python3 - <<'EOF'
d = open('bios/open_gba_bios.bin', 'rb').read()
with open('bios_data_web.c', 'w') as f:
    f.write('const unsigned char open_gba_bios_rom[%d] = {' % len(d))
    f.write(','.join(str(b) for b in d))
    f.write('};\n')
EOF

LC=libretro/libretro-common
SRC_C="main.c gba_memory.c savestate.c input.c sound.c cheats.c memmap.c serial.c gbp.c rfu.c serial_proto.c
  libretro/libretro.c gba_cc_lut.c bios_data_web.c
  $LC/compat/compat_posix_string.c $LC/compat/compat_strl.c $LC/compat/fopen_utf8.c
  $LC/encodings/encoding_utf.c $LC/file/file_path.c $LC/file/file_path_io.c
  $LC/streams/file_stream.c $LC/string/stdstring.c $LC/time/rtime.c $LC/vfs/vfs_implementation.c
  $HERE/src/frontend.c"
SRC_CC="video.cc cpu.cc"
DEFS="-DWEB_FRONTEND -D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565 -DINLINE=inline -DROM_BUFFER_SIZE=32 -DNDEBUG"
INC="-I. -Ilibretro -I$LC/include"
OPT="-O3 -fno-strict-aliasing -Wno-everything"

mkdir -p obj
OBJS=""
for f in $SRC_C; do
  o="obj/$(echo "$f" | tr '/' '_' | sed 's/\.c$/.o/')"
  emcc $OPT $DEFS $INC -std=gnu99 -c "$f" -o "$o"
  OBJS="$OBJS $o"
done
for f in $SRC_CC; do
  o="obj/$(echo "$f" | tr '/' '_' | sed 's/\.cc$/.o/')"
  em++ $OPT $DEFS $INC -std=gnu++11 -fno-exceptions -fno-rtti -c "$f" -o "$o"
  OBJS="$OBJS $o"
done

em++ $OPT $OBJS -o "$W/gpsp-core.js" \
  -s MODULARIZE=1 -s EXPORT_NAME=createGpsp -s ENVIRONMENT=worker \
  -s SINGLE_FILE=1 -s INITIAL_MEMORY=50331648 -s ALLOW_MEMORY_GROWTH=1 \
  -s FILESYSTEM=0 -s EXIT_RUNTIME=0 \
  -s EXPORTED_RUNTIME_METHODS='["UTF8ToString"]' \
  -s EXPORTED_FUNCTIONS='["_malloc","_free","_web_init","_web_load","_web_run","_web_fb","_web_audio","_web_audio_count","_web_reset","_web_backup","_web_backup_size","_web_state_size","_web_state_save","_web_state_load","_web_banks","_web_file_pages"]'

echo "코어 크기: $(wc -c < "$W/gpsp-core.js") 바이트"
python3 "$HERE/tools/assemble.py" "$W/gpsp-core.js" "$HERE/www" "$OUT"
echo "완료: $OUT/index.html , $OUT/site/"
