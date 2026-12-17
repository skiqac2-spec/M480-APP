#!/usr/bin/env python3
"""시험 롬 만들기: python3 make_rom.py program.bin out.gba [크기MB]
모든 32KB 페이지의 0x7FF0 에 'M480', 4MB 블록 번호, 페이지 번호(블록 안)를 넣는다."""
import struct, sys
prog = open(sys.argv[1], 'rb').read()
size_mb = int(sys.argv[3]) if len(sys.argv) > 3 else 48
assert len(prog) <= 0x7F00, 'program too big'
hdr = bytearray(prog)
chk = 0
for b in hdr[0xA0:0xBD]:
    chk = (chk - b) & 0xFF
hdr[0xBD] = (chk - 0x19) & 0xFF
with open(sys.argv[2], 'wb') as f:
    for i in range(size_mb * 32):
        blk, page = i // 128, i % 128
        fill = struct.pack('<H', (blk * 0x1111 + page) & 0xFFFF) * (0x8000 // 2)
        pg = bytearray(fill)
        if i == 0:
            pg[:len(hdr)] = hdr
        pg[0x7FF0:0x8000] = struct.pack('<IIII', 0x3038344D, blk, page, size_mb // 4)
        f.write(pg)
