#!/usr/bin/env python3
"""높이 지도 손질 + 높이까지 따진 도달 검사
 - 마스크로는 갈 수 있는데 높이가 0(못 감)인 칸은 가까운 바닥 높이로 채움
 - 입구에서 걷기(4)/점프(13)로 못 가는 지점을 알려줌"""
import sys, numpy as np
from PIL import Image
from collections import deque
from scipy import ndimage
STEP, JUMP = 4, 13
for n in sys.argv[1:]:
    raw = open(n + '.hgt', 'rb').read()
    w, h = np.frombuffer(raw[:4], '<u2'); H = np.frombuffer(raw[4:], np.uint8).reshape(h, w).copy()
    m = np.asarray(Image.open(n + '_mask.png').convert('L')) > 128
    mh = m[::2, ::2][:h, :w]
    hole = mh & (H == 0)
    if hole.any() and (H > 0).any():
        idx = ndimage.distance_transform_edt(H == 0, return_distances=False, return_indices=True)
        H[hole] = H[idx[0][hole], idx[1][hole]]
    open(n + '.hgt', 'wb').write(np.array([w, h], '<u2').tobytes() + H.tobytes())
    L = [l.split() for l in open(n + '.txt') if l[0] in 'NP']
    N = [(l[1], int(l[2]), int(l[3])) for l in L if l[0] == 'N']
    P = [(l[1] + ':' + l[2], int(l[3]), int(l[4])) for l in L if l[0] == 'P']
    ok = mh & (H > 0); G = H.astype(int) - 128
    sx, sy = N[0][1] // 2, N[0][2] // 2
    ys, xs = np.nonzero(ok); k = np.argmin((xs - sx) ** 2 + (ys - sy) ** 2); s = (ys[k], xs[k])
    seen = np.zeros_like(ok); seen[s] = 1; q = deque([s])
    while q:
        y, x = q.popleft()
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            yy, xx = y + dy, x + dx
            if 0 <= yy < h and 0 <= xx < w and ok[yy, xx] and not seen[yy, xx] and G[yy, xx] <= G[y, x] + JUMP:
                seen[yy, xx] = 1; q.append((yy, xx))
    bad = []
    for nm, x, y in N + P:
        if x < 0: continue
        x2, y2 = x // 2, y // 2
        r = seen[max(0, y2 - 6):y2 + 7, max(0, x2 - 6):x2 + 7]
        if not r.any(): bad.append(nm)
    print(n.split('/')[-1], 'holes filled', int(hole.sum()), 'unreachable(height):', bad)
