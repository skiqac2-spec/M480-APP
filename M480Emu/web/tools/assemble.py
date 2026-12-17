#!/usr/bin/env python3
"""완성본 조립: python3 assemble.py gpsp-core.js www/ out/
 out/index.html          : 본문만 있는 한 파일 (Artifact 게시용, 앞뒤 html/head 는 게시할 때 붙음)
 out/site/index.html     : 그대로 올리면 되는 완전한 페이지 (GitHub Pages 등, 오프라인용 sw.js 포함)
 out/site/*.png, manifest.webmanifest, sw.js : 홈 화면 추가(PWA)용
"""
import json, os, sys
from PIL import Image, ImageDraw

core, www, out = sys.argv[1], sys.argv[2], sys.argv[3]
site = os.path.join(out, 'site')
os.makedirs(site, exist_ok=True)

def rd(p):
    return open(p, encoding='utf-8').read()

wsrc = rd(core) + '\n' + rd(os.path.join(www, 'worker.js'))
asrc = rd(os.path.join(www, 'audio.js'))
for s in (wsrc, asrc):
    assert '</script' not in s.lower()
tpl = rd(os.path.join(www, 'index.html'))
body = tpl.replace('__WORKER_SRC__', wsrc).replace('__AUDIO_SRC__', asrc)
open(os.path.join(out, 'index.html'), 'w', encoding='utf-8').write(body)

head = ('<!doctype html><html lang="ko" data-sw="1"><head><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover,user-scalable=no">'
        '<link rel="manifest" href="manifest.webmanifest"><link rel="apple-touch-icon" href="apple-touch-icon.png">'
        '<link rel="icon" href="icon-192.png"></head><body>')
open(os.path.join(site, 'index.html'), 'w', encoding='utf-8').write(head + body + '</body></html>')

# 아이콘: 어두운 게임기 몸체, 화면, 십자키, 빨간 A/B
def icon(n, path, pad=0.0):
    im = Image.new('RGB', (n, n), '#16181d')
    d = ImageDraw.Draw(im)
    s = n / 512
    def R(x0, y0, x1, y1, r, c):
        d.rounded_rectangle([x0 * s, y0 * s, x1 * s, y1 * s], radius=r * s, fill=c)
    R(56, 96, 456, 300, 26, '#0b0c0f')
    R(84, 120, 428, 276, 8, '#3d7d6e')
    R(108, 150, 236, 166, 4, '#a7e0c9'); R(108, 186, 300, 202, 4, '#a7e0c9'); R(108, 222, 200, 238, 4, '#a7e0c9')
    R(96, 352, 216, 392, 10, '#2b2d34'); R(136, 312, 176, 432, 10, '#2b2d34')
    d.ellipse([352 * s, 318 * s, 416 * s, 382 * s], fill='#ff5a4e')
    d.ellipse([286 * s, 362 * s, 350 * s, 426 * s], fill='#ff5a4e')
    im.save(path)
icon(192, os.path.join(site, 'icon-192.png'))
icon(512, os.path.join(site, 'icon-512.png'))
icon(180, os.path.join(site, 'apple-touch-icon.png'))

json.dump({
    'name': 'GBA 웹 에뮬레이터', 'short_name': 'GBA', 'start_url': './', 'scope': './',
    'display': 'standalone', 'orientation': 'any', 'background_color': '#16181d', 'theme_color': '#16181d',
    'icons': [{'src': 'icon-192.png', 'sizes': '192x192', 'type': 'image/png'},
              {'src': 'icon-512.png', 'sizes': '512x512', 'type': 'image/png', 'purpose': 'any maskable'}]
}, open(os.path.join(site, 'manifest.webmanifest'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)

open(os.path.join(site, 'sw.js'), 'w', encoding='utf-8').write(
"""// 오프라인용: 처음 연 뒤에는 인터넷 없이도 열린다 (롬과 세이브는 캐시하지 않음)
const C = 'm480-gba-v1', FILES = ['./', 'index.html', 'manifest.webmanifest', 'icon-192.png', 'icon-512.png', 'apple-touch-icon.png'];
self.addEventListener('install', e => { e.waitUntil(caches.open(C).then(c => c.addAll(FILES))); self.skipWaiting(); });
self.addEventListener('activate', e => { e.waitUntil(caches.keys().then(ks => Promise.all(ks.filter(k => k !== C).map(k => caches.delete(k))))); self.clients.claim(); });
self.addEventListener('fetch', e => {
  if (e.request.method !== 'GET' || new URL(e.request.url).origin !== location.origin) return;
  e.respondWith(fetch(e.request).then(r => { const cp = r.clone(); caches.open(C).then(c => c.put(e.request, cp)); return r; })
    .catch(() => caches.match(e.request).then(r => r || caches.match('index.html'))));
});
""")
print('index.html', os.path.getsize(os.path.join(out, 'index.html')), 'bytes')
