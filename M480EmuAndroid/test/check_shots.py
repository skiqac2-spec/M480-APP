#!/usr/bin/env python3
"""Checks emulator screenshots: the test ROM's green PASS bar must be visible
(and no red FAIL bar).  Usage: check_shots.py DIR"""
import sys
from PIL import Image

def count(im, rgb, tol=20):
    px = im.convert('RGB').resize((im.width // 4, im.height // 4)).getdata()
    return sum(1 for p in px if all(abs(p[i] - rgb[i]) <= tol for i in range(3)))

ok = True
for name in ['android-2-test64-portrait', 'android-3-test64-landscape', 'android-5-test32-portrait']:
    try:
        im = Image.open('%s/%s.png' % (sys.argv[1], name))
    except Exception as e:
        print('%s: missing (%s)' % (name, e)); ok = False; continue
    g, r = count(im, (0, 150, 0)), count(im, (190, 0, 0))
    res = g > 200 and r < 50
    print('%s: green %d red %d -> %s' % (name, g, r, 'PASS' if res else 'FAIL'))
    ok &= res
sys.exit(0 if ok else 1)
