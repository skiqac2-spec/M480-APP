#!/usr/bin/env python3
"""대화 그림(MotionPortrait)에서 눈·입 위치를 찾아 chara/<이름>/얼굴.txt 로 저장
엔진이 이걸 보고 눈 깜빡임·입 움직임을 그림.
얼굴.txt:  눈 x0 y0 x1 y1 x0 y0 x1 y1 / 입 x0 y0 x1 y1 (최종 그림 픽셀 좌표)"""
import sys, os, glob
sys.argv = sys.argv[:1] + ['/home/claude/game/neptune']
sys.path.insert(0, '/home/claude/tools')
import numpy as np
from PIL import Image
import mpb, build_game as B

def feats(P, at):
    hl = mpb.holes_all(P, at); hl.sort(key=lambda h: -h[1])
    eyes = [h[0] for h in hl[:2]]
    if len(eyes) != 2: eyes = list(mpb.eye_boxes(P))
    ecx = sum((e[0] + e[2]) / 2 for e in eyes) / 2; ey_ = min(e[1] for e in eyes)
    rest = [h[0] for h in hl[2:] if (h[0][1] + h[0][3]) / 2 < ey_ and abs((h[0][0] + h[0][2]) / 2 - ecx) < 0.05]
    eyes.sort(key=lambda b: b[0])
    return eyes, (rest[0] if rest else None)

done = set()
for cid, folder in B.CHARA.items():
    if folder in done: continue
    d = os.path.join(B.OUT, 'chara', folder)
    P = '%s/%06d/face.mpb' % (B.MPDIR, cid)
    tp = '%s/event/mp/%06d/tex_all.png' % (B.PNG, cid)
    if not (os.path.exists(d + '/기본.png') and os.path.exists(P) and os.path.exists(tp)): continue
    done.add(folder)
    try:
        at = Image.open(tp).convert('RGBA')
        S = 720
        im = mpb.render4(P, at, (), size=S)
        bb = im.getbbox(); fin = Image.open(d + '/기본.png'); fb = fin.getbbox()
        s = (fb[3] - fb[1]) / (bb[3] - bb[1])
        ox = fb[0] - bb[0] * s; oy = fb[3] - bb[3] * s
        eyes, mouth = feats(P, at)
        def conv(b):
            x0, y0, x1, y1 = b
            return [round(x0 * S * s + ox), round((1 - y1) * S * s + oy), round(x1 * S * s + ox), round((1 - y0) * S * s + oy)]
        E = [conv(e) for e in eyes]
        L = ['눈 ' + ' '.join(map(str, E[0] + E[1]))]
        if mouth:
            M = conv(mouth)
            L.append('입 ' + ' '.join(map(str, M)))
        open(d + '/얼굴.txt', 'w', encoding='utf-8').write('\n'.join(L) + '\n')
        print(folder, L, flush=True)
    except Exception as ex:
        print('ERR', folder, ex, flush=True)
