#!/bin/bash
# Downloads libretro gpSP at the pinned commit (same one M480Emu uses), applies the
# M480 expanded-ROM mapper patch (identical to M480Emu/patches/gpsp.patch on the
# m480emu-gba-expanded-rom branch) and turns the builtin BIOS into a C file so the
# Xcode build needs no .incbin assembler.
#   ./fetch_core.sh            -> M480iOS/core/gpsp
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
D=${1:-$HERE/gpsp}
COMMIT=$(cat "$HERE/gpsp.commit")
if [ ! -f "$D/.m480_patched" ]; then
    rm -rf "$D"
    git init -q "$D"
    git -C "$D" remote add origin https://github.com/libretro/gpsp
    git -C "$D" fetch -q --depth 1 origin "$COMMIT"
    git -C "$D" checkout -q FETCH_HEAD
    (cd "$D" && patch -p1 -s < "$HERE/gpsp.patch")
    python3 - "$D/bios/open_gba_bios.bin" "$D/bios_data_gen.c" <<'EOF'
import sys
data = open(sys.argv[1], 'rb').read()
assert len(data) == 16384
with open(sys.argv[2], 'w') as f:
    f.write('/* generated from bios/open_gba_bios.bin (replaces bios_data.S) */\n')
    f.write('unsigned char open_gba_bios_rom[16384] = {\n')
    for i in range(0, len(data), 16):
        f.write('  ' + ','.join('0x%02x' % b for b in data[i:i+16]) + ',\n')
    f.write('};\n')
EOF
    touch "$D/.m480_patched"
fi
echo "gpSP ready: $D"
