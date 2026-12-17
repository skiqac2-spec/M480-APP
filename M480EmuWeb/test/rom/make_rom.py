import struct, sys
code = open(sys.argv[1], 'rb').read()
size_mb = int(sys.argv[3]) if len(sys.argv) > 3 else 48
out = open(sys.argv[2], 'wb')
front = code + b'\0' * (16*1024*1024 - len(code))
out.write(front)
import array
for b in range(4, size_mb // 4):
    a = array.array('I', range(0x100000))
    a = array.array('I', [(b << 24) | i for i in range(0x100000)])
    out.write(a.tobytes())
out.close()
