# Build a 315MB test ROM (same size as the real game): code in the front 16MB,
# block b (4..78) filled with words (b<<24)|index, the last block only 3MB long.
# python3 make_rom315.py stress.bin xromtest315.gba
import array, sys
code = open(sys.argv[1], 'rb').read()
total = 315 * 1024 * 1024
with open(sys.argv[2], 'wb') as out:
    out.write(code + b'\0' * (16 * 1024 * 1024 - len(code)))
    idx = array.array('I', range(0x100000))
    for b in range(4, 79):
        blk = array.array('I', (i | (b << 24) for i in idx)).tobytes()
        left = total - out.tell()
        out.write(blk[:min(len(blk), left)])
    assert out.tell() == total
