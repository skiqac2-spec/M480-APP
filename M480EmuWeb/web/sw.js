/* Offline cache for self-hosted copies (GitHub Pages etc.). Never caches ROM or save data. */
const C = 'm480gba-web-v1';
const FILES = ['./', 'index.html', 'core-worker.js', 'gpsp-core.js', 'gpsp-core-asmjs.js', 'audio-worklet.js',
  'manifest.webmanifest', 'icon-192.png', 'icon-512.png', 'apple-touch-icon.png'];
self.addEventListener('install', e => e.waitUntil(caches.open(C).then(c => c.addAll(FILES)).then(() => self.skipWaiting())));
self.addEventListener('activate', e => e.waitUntil(caches.keys().then(ks => Promise.all(ks.filter(k => k !== C).map(k => caches.delete(k)))).then(() => self.clients.claim())));
self.addEventListener('fetch', e => {
  if (e.request.method !== 'GET') return;
  e.respondWith(caches.match(e.request).then(r => r || fetch(e.request)));
});
