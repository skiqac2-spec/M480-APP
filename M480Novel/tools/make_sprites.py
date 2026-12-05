#!/usr/bin/env python3
"""블렌더 렌더 프레임 -> M480Novel 전투 스프라이트 (애니메이션별 시트 + sprite.txt)
사용: make_sprites.py 렌더폴더 출력폴더 키높이px "대기=00,공격=65,..." [--fps 12] [--loop 대기,승리] [--ref 00]
  키높이px: 기준 애니(ref) 첫 프레임의 캐릭터 높이를 이 픽셀로 맞춤
"""
import sys, os, glob, argparse
import numpy as np
from PIL import Image

ap = argparse.ArgumentParser()
ap.add_argument('src'); ap.add_argument('dst'); ap.add_argument('height', type=float); ap.add_argument('anims')
ap.add_argument('--fps', type=int, default=12)
ap.add_argument('--loop', default='대기,승리,달리기')
ap.add_argument('--hold', default='쓰러짐', help='마지막 프레임 유지')
ap.add_argument('--ref', default='')
ap.add_argument('--maxw', type=int, default=1024)
a = ap.parse_args()

pairs = [x.split('=') for x in a.anims.split(',')]
os.makedirs(a.dst, exist_ok=True)

def frames(aid):
    return sorted(glob.glob(os.path.join(a.src, '%s_*.png' % aid)))

def bbox(im):
    al = np.asarray(im)[:, :, 3]
    ys, xs = np.where(al > 8)
    if not len(xs): return None
    return xs.min(), ys.min(), xs.max() + 1, ys.max() + 1

ref = a.ref or pairs[0][1]
r0 = Image.open(frames(ref)[0]).convert('RGBA')
bx = bbox(r0)
scale = a.height / (bx[3] - bx[1])
foot_x = (bx[0] + bx[2]) / 2.0          # 렌더 좌표의 발 위치 (모든 애니 공통 카메라)
foot_y = bx[3]
lines = ['# 이름 = 시트파일, 프레임수, 열수, 칸너비, 칸높이, 기준x, 기준y, 초당프레임, 반복(1)/유지(2)/한번(0)',
         '키 = %d' % round(a.height)]
loops = set(a.loop.split(',')); holds = set(a.hold.split(','))
total = 0
for name, aid in pairs:
    fs = frames(aid)
    if not fs: print('없음', aid); continue
    ims = [Image.open(f).convert('RGBA') for f in fs]
    x0 = y0 = 10 ** 9; x1 = y1 = -1
    for im in ims:
        b = bbox(im)
        if b: x0, y0, x1, y1 = min(x0, b[0]), min(y0, b[1]), max(x1, b[2]), max(y1, b[3])
    x0 -= 2; y0 -= 2; x1 += 2; y1 += 2
    cw = int(np.ceil((x1 - x0) * scale)); chh = int(np.ceil((y1 - y0) * scale))
    cols = max(1, min(len(ims), a.maxw // cw))
    rows = (len(ims) + cols - 1) // cols
    while rows * chh > 1024 and cols * cw < a.maxw:
        cols += 1; rows = (len(ims) + cols - 1) // cols
    sheet = Image.new('RGBA', (cols * cw, rows * chh), (0, 0, 0, 0))
    for i, im in enumerate(ims):
        c = im.crop((x0, y0, x1, y1)).resize((cw, chh), Image.LANCZOS)
        sheet.alpha_composite(c, ((i % cols) * cw, (i // cols) * chh))
    fn = 'a_%s.png' % aid
    sheet.save(os.path.join(a.dst, fn), optimize=True)
    ax = round((foot_x - x0) * scale); ay = round((foot_y - y0) * scale)
    mode = 1 if name in loops else 2 if name in holds else 0
    lines.append('%s = %s, %d, %d, %d, %d, %d, %d, %d, %d' % (name, fn[:-4], len(ims), cols, cw, chh, ax, ay, a.fps, mode))
    total += sheet.size[0] * sheet.size[1] * 3
    print(name, aid, len(ims), 'frames', sheet.size, 'cell', cw, chh)
open(os.path.join(a.dst, 'sprite.txt'), 'w', encoding='utf-8-sig').write('\n'.join(lines) + '\n')
print('메모리(디코딩) 약 %.1f MB' % (total / 1e6))
