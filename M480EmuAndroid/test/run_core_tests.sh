#!/bin/bash
# Core-only mapper tests: builds the test ROMs and runs them through gpSP
# (x86_64 natively, arm64 dynarec under qemu-aarch64 = the code phones run).
#   test/run_core_tests.sh OUTDIR
# needs: gcc g++ arm-none-eabi-gcc aarch64-linux-gnu-gcc/g++ qemu-aarch64 python3-pil
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-$ROOT/test/out}
mkdir -p "$OUT"
"$ROOT/fetch_core.sh"
python3 "$ROOT/test/testrom/make_rom.py" "$OUT/test64.gba" 64
python3 "$ROOT/test/testrom/make_rom.py" "$OUT/test32.gba" 32
cd "$ROOT/test/harness"
make -s -j"$(nproc)" ARCH=x86_64
make -s -j"$(nproc)" ARCH=arm64
fail=0
for rom in test64 test32; do
  for mode in drc interp; do
    echo "=== x86_64 $rom $mode"; ./out-x86_64/harness "$OUT/$rom.gba" "$OUT/x86_64-$rom-$mode" $mode 2>/dev/null || fail=1
    echo "=== arm64 $rom $mode";  qemu-aarch64 ./out-arm64/harness "$OUT/$rom.gba" "$OUT/arm64-$rom-$mode" $mode 2>/dev/null || fail=1
  done
done
python3 - "$OUT" <<'PY'
import sys, glob, os
from PIL import Image
for p in glob.glob(sys.argv[1] + '/*/*.ppm'):
    Image.open(p).resize((480, 320), Image.NEAREST).save(p[:-4] + '.png')
PY
[ $fail = 0 ] && echo "ALL CORE TESTS PASSED" || { echo "CORE TESTS FAILED"; exit 1; }
