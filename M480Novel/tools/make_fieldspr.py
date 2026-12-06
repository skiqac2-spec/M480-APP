#!/usr/bin/env python3
"""도트화한 걷기 프레임(방향별 폴더) -> 엔진 '필드' 스프라이트 (0번=서기, 1번~=걷기)
사용: make_fieldspr.py 출력폴더 위=폴더 아래=폴더 왼쪽=폴더 오른쪽=폴더"""
import sys, os, glob
import numpy as np
from PIL import Image
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
L = ['# 이름 = 시트파일, 프레임수, 열수, 칸너비, 칸높이, 기준x, 기준y, 초당프레임, 반복(1)/유지(2)/한번(0)']
files = {'위': 'f_up', '아래': 'f_down', '왼쪽': 'f_left', '오른쪽': 'f_right', '북': 'f_n', '남': 'f_s', '동': 'f_e', '서': 'f_w'}
hmax = 0
for arg in sys.argv[2:]:
    nm, d = arg.split('=')
    fr = sorted(glob.glob(d + '/00_*.png'))[:1] + sorted(glob.glob(d + '/02_*.png'))
    ims = [Image.open(f).convert('RGBA') for f in fr]
    # 모든 프레임을 합친 범위로 잘라 칸 크기를 줄임
    bb = [im.getbbox() for im in ims]
    x0 = min(b[0] for b in bb); y0 = min(b[1] for b in bb); x1 = max(b[2] for b in bb); y1 = max(b[3] for b in bb)
    cw, ch = x1 - x0, y1 - y0
    sh = Image.new('RGBA', (cw * len(ims), ch))
    for k, im in enumerate(ims): sh.paste(im.crop((x0, y0, x1, y1)), (k * cw, 0))
    sh.save(os.path.join(out, files[nm] + '.png'))
    b = bb[0]; ax = (b[0] + b[2]) // 2 - x0; ay = b[3] - y0 - 1
    hmax = max(hmax, b[3] - b[1])
    L.append('%s = %s, %d, %d, %d, %d, %d, %d, 10, 1' % (nm, files[nm], len(ims), len(ims), cw, ch, ax, ay))
L.insert(1, '키 = %d' % hmax)
open(os.path.join(out, 'sprite.txt'), 'w', encoding='utf-8-sig').write('\n'.join(L) + '\n')
print(out, L[1:])
