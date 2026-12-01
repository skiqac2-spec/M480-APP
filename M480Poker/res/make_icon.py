#!/usr/bin/env python3
"""블라인드 포커 아이콘 생성 (16/32/48, 8bit + 32bit BMP 항목 - WM6.1 호환)"""
import struct, sys
from PIL import Image, ImageDraw

def render(size):
    S = size * 8
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, S - 1, S - 1], radius=int(S * 0.23), fill=255)
    im.paste(Image.new("RGBA", (S, S), (20, 92, 56, 255)), (0, 0), mask)
    d = ImageDraw.Draw(im)
    # 뒷면 카드 (기울임 대신 겹치기)
    d.rounded_rectangle([S*0.14, S*0.20, S*0.56, S*0.82], radius=int(S*0.07), fill=(252,250,242,255))
    d.rounded_rectangle([S*0.18, S*0.24, S*0.52, S*0.78], radius=int(S*0.05), fill=(150,24,40,255))
    # 앞면 카드 + 하트
    d.rounded_rectangle([S*0.42, S*0.16, S*0.86, S*0.80], radius=int(S*0.07), fill=(252,250,242,255), outline=(40,40,40,255), width=int(S*0.02))
    r = (214, 36, 44, 255)
    cx, cy, h = S*0.64, S*0.50, S*0.13
    d.ellipse([cx-h, cy-h, cx, cy], fill=r); d.ellipse([cx, cy-h, cx+h, cy], fill=r)
    d.polygon([(cx-h, cy-h*0.45), (cx+h, cy-h*0.45), (cx, cy+h*1.1)], fill=r)
    return im.resize((size, size), Image.LANCZOS)

def bmp_entry(im, bits):
    n = im.size[0]
    px = im.load()
    androw = ((n + 31) // 32) * 4
    andmask = bytearray()
    for y in range(n - 1, -1, -1):
        row = bytearray(androw)
        for x in range(n):
            if px[x, y][3] < 128:
                row[x // 8] |= 0x80 >> (x % 8)
        andmask += row
    if bits == 32:
        hdr = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 32, 0, 0, 0, 0, 0, 0)
        data = bytearray()
        for y in range(n - 1, -1, -1):
            for x in range(n):
                r, g, b, a = px[x, y]
                data += bytes((b, g, r, a))
        return hdr + bytes(data) + bytes(andmask), 0, 32
    # 8bit: 배경을 검정으로 합성 후 팔레트화
    bg = Image.new("RGB", im.size, (0, 0, 0))
    bg.paste(im, (0, 0), im)
    q = bg.quantize(colors=256, method=Image.MEDIANCUT)
    pal = q.getpalette()[:768]
    pal += [0] * (768 - len(pal))
    hdr = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 8, 0, 0, 0, 0, 256, 0)
    ptab = bytearray()
    for i in range(256):
        ptab += bytes((pal[i * 3 + 2], pal[i * 3 + 1], pal[i * 3], 0))
    qp = q.load()
    rowb = ((n + 3) // 4) * 4
    data = bytearray()
    for y in range(n - 1, -1, -1):
        row = bytearray(rowb)
        for x in range(n):
            row[x] = qp[x, y]
        data += row
    return hdr + bytes(ptab) + bytes(data) + bytes(andmask), 0, 8

entries = []
for bits in (8, 32):
    for sz in (16, 32, 48):
        blob, cc, bc = bmp_entry(render(sz), bits)
        entries.append((sz, bc, blob))
out = bytearray(struct.pack("<HHH", 0, 1, len(entries)))
off = 6 + 16 * len(entries)
for sz, bc, blob in entries:
    out += struct.pack("<BBBBHHII", sz, sz, 0, 0, 1, bc, len(blob), off)
    off += len(blob)
for sz, bc, blob in entries:
    out += blob
open(sys.argv[1] if len(sys.argv) > 1 else "poker.ico", "wb").write(out)
render(256).save("icon_preview.png") if "--preview" in sys.argv else None
