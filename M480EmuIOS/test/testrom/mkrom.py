#!/usr/bin/env python3
"""시험 롬 만들기: mkrom.py testrom.bin 출력.gba 크기MB

파일의 모든 32비트 워드에 그 워드의 파일 위치를 적는다 (코드 영역 제외).
각 4MB 블록 b 의 0x3F0000 에는 0x900D0000|b 를 돌려주는 작은 ARM 함수를 넣는다.
"""
import struct, sys

MB4 = 4 * 1024 * 1024

def main():
    code = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    size = int(sys.argv[3]) * 1024 * 1024
    assert size % MB4 == 0 and len(code) < 0x100000
    # header checksum + file size
    code = bytearray(code)
    struct.pack_into('<I', code, 0xE4, size)
    code[0xBD] = (-(sum(code[0xA0:0xBD]) + 0x19)) & 0xFF
    with open(out, 'wb') as f:
        for b in range(size // MB4):
            base = b * MB4
            # little-endian words whose value is their own offset
            blk = bytearray(struct.pack('<%dI' % (MB4 // 4),
                                        *range(base, base + MB4, 4)))
            if b == 0:
                blk[:len(code)] = code
            fn = struct.pack('<III', 0xE59F0000, 0xE12FFF1E, 0x900D0000 | b)
            blk[0x3F0000:0x3F0000 + len(fn)] = fn
            f.write(blk)

if __name__ == '__main__':
    main()
