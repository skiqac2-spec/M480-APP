#!/usr/bin/env python3
"""Builds the M480 mapper test ROM from main.bin (compiled test program).

  make_rom.py main.bin out.gba [size_mb]     (default 48 -> expanded ROM)

Everything in the file is generated here (font, pictures, page tags); no game data.
"""
import struct
import sys

FONT = {
    ' ': ["     "] * 7,
    '0': [" ### ", "#   #", "#  ##", "# # #", "##  #", "#   #", " ### "],
    '1': ["  #  ", " ##  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### "],
    '2': [" ### ", "#   #", "    #", "   # ", "  #  ", " #   ", "#####"],
    '3': ["#####", "   # ", "  #  ", "   # ", "    #", "#   #", " ### "],
    '4': ["   # ", "  ## ", " # # ", "#  # ", "#####", "   # ", "   # "],
    '5': ["#####", "#    ", "#### ", "    #", "    #", "#   #", " ### "],
    '6': ["  ## ", " #   ", "#    ", "#### ", "#   #", "#   #", " ### "],
    '7': ["#####", "    #", "   # ", "  #  ", " #   ", " #   ", " #   "],
    '8': [" ### ", "#   #", "#   #", " ### ", "#   #", "#   #", " ### "],
    '9': [" ### ", "#   #", "#   #", " ####", "    #", "   # ", " ##  "],
    'A': [" ### ", "#   #", "#   #", "#####", "#   #", "#   #", "#   #"],
    'B': ["#### ", "#   #", "#   #", "#### ", "#   #", "#   #", "#### "],
    'C': [" ### ", "#   #", "#    ", "#    ", "#    ", "#   #", " ### "],
    'D': ["#### ", "#   #", "#   #", "#   #", "#   #", "#   #", "#### "],
    'E': ["#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####"],
    'F': ["#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#    "],
    'G': [" ### ", "#   #", "#    ", "# ###", "#   #", "#   #", " ####"],
    'H': ["#   #", "#   #", "#   #", "#####", "#   #", "#   #", "#   #"],
    'I': [" ### ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### "],
    'J': ["  ###", "   # ", "   # ", "   # ", "   # ", "#  # ", " ##  "],
    'K': ["#   #", "#  # ", "# #  ", "##   ", "# #  ", "#  # ", "#   #"],
    'L': ["#    ", "#    ", "#    ", "#    ", "#    ", "#    ", "#####"],
    'M': ["#   #", "## ##", "# # #", "# # #", "#   #", "#   #", "#   #"],
    'N': ["#   #", "#   #", "##  #", "# # #", "#  ##", "#   #", "#   #"],
    'O': [" ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "],
    'P': ["#### ", "#   #", "#   #", "#### ", "#    ", "#    ", "#    "],
    'Q': [" ### ", "#   #", "#   #", "#   #", "# # #", "#  # ", " ## #"],
    'R': ["#### ", "#   #", "#   #", "#### ", "# #  ", "#  # ", "#   #"],
    'S': [" ####", "#    ", "#    ", " ### ", "    #", "    #", "#### "],
    'T': ["#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  "],
    'U': ["#   #", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "],
    'V': ["#   #", "#   #", "#   #", "#   #", "#   #", " # # ", "  #  "],
    'W': ["#   #", "#   #", "#   #", "# # #", "# # #", "# # #", " # # "],
    'X': ["#   #", "#   #", " # # ", "  #  ", " # # ", "#   #", "#   #"],
    'Y': ["#   #", "#   #", " # # ", "  #  ", "  #  ", "  #  ", "  #  "],
    'Z': ["#####", "    #", "   # ", "  #  ", " #   ", "#    ", "#####"],
    '/': ["    #", "    #", "   # ", "  #  ", " #   ", "#    ", "#    "],
    ':': ["     ", " ##  ", " ##  ", "     ", " ##  ", " ##  ", "     "],
    '-': ["     ", "     ", "     ", "#####", "     ", "     ", "     "],
    '.': ["     ", "     ", "     ", "     ", "     ", " ##  ", " ##  "],
    '!': ["  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "     ", "  #  "],
    '?': [" ### ", "#   #", "    #", "   # ", "  #  ", "     ", "  #  "],
    '@': [" ### ", "#   #", "# ###", "# # #", "# ###", "#    ", " ####"],
}

MB = 1024 * 1024
BLK = 4 * MB


def font_bytes():
    out = bytearray(64 * 8)
    for c, rows in FONT.items():
        i = ord(c) - 32
        for r, s in enumerate(rows):
            out[i * 8 + r] = sum((1 << (4 - k)) for k, ch in enumerate(s) if ch == '#')
    return bytes(out)


def hsv(h, s, v):
    i = int(h * 6) % 6
    f = h * 6 - int(h * 6)
    p, q, t = v * (1 - s), v * (1 - s * f), v * (1 - s * (1 - f))
    return [(v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q)][i]


def picture(k, total):
    """120x64 RGB555 picture: coloured background with 'BANK k' and its file offset."""
    w, h = 120, 64
    r0, g0, b0 = hsv((k * 0.13) % 1.0, 0.65, 0.85)
    px = []
    for y in range(h):
        for x in range(w):
            shade = 0.55 + 0.45 * ((x + y) % 16 < 8)
            px.append([r0 * shade, g0 * shade, b0 * shade])

    def text(s, x0, y0, scale, col):
        x = x0
        for c in s:
            rows = FONT.get(c, FONT['?'])
            for ry, row in enumerate(rows):
                for rx, ch in enumerate(row):
                    if ch == '#':
                        for sy in range(scale):
                            for sx in range(scale):
                                xx, yy = x + rx * scale + sx, y0 + ry * scale + sy
                                if 0 <= xx < w and 0 <= yy < h:
                                    px[yy * w + xx] = col
            x += 6 * scale

    label = ('BANK %d' if k < 10 else 'BANK%d') % k if k >= 4 else 'TOP %d' % k
    scale = 3
    tw = len(label) * 6 * scale - scale
    text(label, (w - tw) // 2 + 1, 13, scale, [0, 0, 0])
    text(label, (w - tw) // 2, 12, scale, [1, 1, 1])
    sub = '@%dMB' % (k * 4)
    text(sub, (w - (len(sub) * 12 - 2)) // 2, 42, 2, [1, 1, 0.6])
    data = bytearray()
    for r, g, b in px:
        v = int(r * 31) | (int(g * 31) << 5) | (int(b * 31) << 10)
        data += struct.pack('<H', v)
    return bytes(data)


def main():
    code = open(sys.argv[1], 'rb').read()
    out_path = sys.argv[2]
    size_mb = int(sys.argv[3]) if len(sys.argv) > 3 else 48
    assert size_mb % 4 == 0 and size_mb >= 8
    nblk = size_mb // 4
    assert len(code) < MB
    rom = bytearray(b'\xff' * (size_mb * MB))
    rom[0:len(code)] = code
    # header: title, game code, maker, fixed value, checksum
    rom[0xA0:0xAC] = b'M480MAPTEST\0'
    rom[0xAC:0xB0] = b'ZM4E'
    rom[0xB0:0xB2] = b'01'
    rom[0xB2] = 0x96
    rom[0xB3:0xBD] = b'\0' * 10
    rom[0xBD] = (-(sum(rom[0xA0:0xBD]) + 0x19)) & 0xFF
    rom[MB:MB + 512] = font_bytes()
    rom[MB + 0x200:MB + 0x204] = struct.pack('<I', nblk)
    for k in range(1, nblk):
        base = k * BLK
        for p in range(BLK // 0x8000):
            off = base + p * 0x8000
            rom[off:off + 8] = struct.pack('<II', 0xB10C0000 | k, (k << 8) | p)
        pic = picture(k, nblk)
        rom[base + 0x100:base + 0x100 + len(pic)] = pic
    with open(out_path, 'wb') as f:
        f.write(rom)
    print('%s: %d MB, %d blocks' % (out_path, size_mb, nblk))


if __name__ == '__main__':
    main()
