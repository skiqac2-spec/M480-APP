#!/usr/bin/env python3
"""Builds the M480 mapper test ROM.

  make_rom.py OUT.gba SIZE_MB      (SIZE_MB a multiple of 4; e.g. 64 or 32)

The file is filled block by block (4MB each, never all in memory at once).
"""
import os, struct, subprocess, sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(HERE, 'build')
MB4 = 4 << 20
TAG_OFS = 0x100000
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'

def rgb565(img):
    out = bytearray()
    px = img.convert("RGB").tobytes()
    for i in range(0, len(px), 3):
        r, g, b = px[i], px[i+1], px[i+2]
        out += struct.pack('<H', (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10))  # GBA BGR555
    return bytes(out)

def strip(text, bg, fg=(255, 255, 255), size=22):
    im = Image.new('RGB', (240, 32), bg)
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype(FONT, size)
    w = d.textlength(text, font=f)
    d.text(((240 - w) / 2, 3), text, font=f, fill=fg)
    return rgb565(im)

PALETTE = [(200, 40, 40), (40, 140, 40), (40, 70, 190), (170, 110, 20), (140, 40, 160), (20, 140, 150),
           (110, 110, 110), (190, 60, 120)]

def main():
    out, size_mb = sys.argv[1], int(sys.argv[2])
    assert size_mb % 4 == 0 and size_mb >= 8
    blocks = size_mb // 4
    os.makedirs(BUILD, exist_ok=True)
    open(os.path.join(BUILD, 'pass.bin'), 'wb').write(strip('PASS', (0, 150, 0)))
    open(os.path.join(BUILD, 'fail.bin'), 'wb').write(strip('FAIL', (190, 0, 0)))
    open(os.path.join(BUILD, 'wait.bin'), 'wb').write(strip('default banks...', (60, 60, 60), size=18))
    cc = ['arm-none-eabi-gcc', '-marm', '-mcpu=arm7tdmi', '-O2', '-ffreestanding', '-nostdlib', '-fno-builtin',
          '-Wall', '-T', 'gba.ld', 'crt0.s', 'main.c', '-o', os.path.join(BUILD, 'test.elf')]
    subprocess.check_call(cc, cwd=HERE)
    subprocess.check_call(['arm-none-eabi-objcopy', '-O', 'binary', os.path.join(BUILD, 'test.elf'),
                           os.path.join(BUILD, 'test.bin')])
    code = bytearray(open(os.path.join(BUILD, 'test.bin'), 'rb').read())
    assert len(code) < TAG_OFS
    struct.pack_into('<I', code, 0xC0, blocks)
    chk = 0
    for b in code[0xA0:0xBD]:
        chk = (chk - b) & 0xFF
    code[0xBD] = (chk - 0x19) & 0xFF
    with open(out, 'wb') as f:
        for k in range(blocks):
            blk = bytearray(b'\xff' * MB4)
            if k == 0:
                blk[:len(code)] = code
            tag = struct.pack('<4sIII', b'M480', k, (~k) & 0xFFFFFFFF, 0)
            pic = strip('BLOCK %d' % k, PALETTE[k % len(PALETTE)], size=24)
            blk[TAG_OFS:TAG_OFS + 16] = tag
            blk[TAG_OFS + 16:TAG_OFS + 16 + len(pic)] = pic
            struct.pack_into('<I', blk, MB4 - 4, 0xE0D00000 | k)
            f.write(blk)
    print('wrote %s (%d MB, %d blocks, code %d bytes)' % (out, size_mb, blocks, len(code)))

main()
