// 브라우저 자동 확인: node test/run_test.js <site폴더> <롬> <결과폴더> [portrait|landscape]
// 아이폰 크기(390x844) 화면에서 롬을 열고, 화면의 PASS/FAIL 칸 색과 뱅크 값을 기록하고 스크린샷을 남긴다.
const { chromium, devices } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');

const [site, rom, outDir, orient = 'portrait'] = process.argv.slice(2);
fs.mkdirSync(outDir, { recursive: true });
const types = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.png': 'image/png', '.webmanifest': 'application/manifest+json' };
const srv = http.createServer((q, r) => {
  let p = path.join(site, decodeURIComponent(q.url.split('?')[0]));
  if (p.endsWith('/')) p += 'index.html';
  fs.readFile(p, (e, d) => { if (e) { r.writeHead(404); r.end(); return; } r.writeHead(200, { 'content-type': types[path.extname(p)] || 'application/octet-stream' }); r.end(d); });
}).listen(0);

(async () => {
  const port = srv.address().port;
  const browser = await chromium.launch();
  const dev = { ...devices['iPhone 13'] };
  if (orient === 'landscape') dev.viewport = { width: 844, height: 390 };
  delete dev.defaultBrowserType;
  const ctx = await browser.newContext({ ...dev, deviceScaleFactor: 2 });
  const page = await ctx.newPage();
  const logs = [];
  page.on('console', (m) => logs.push(m.text()));
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  await page.goto(`http://127.0.0.1:${port}/index.html`);
  await page.screenshot({ path: path.join(outDir, `0-start-${orient}.png`) });
  await page.setInputFiles('#fRom', rom);
  await page.waitForFunction(() => window.__gba && window.__gba.running, null, { timeout: 30000 });
  if (process.env.INFO) await page.evaluate(() => document.getElementById('mInfo').click());
  const samples = [];
  const t0 = Date.now();
  let shot = 0;
  while (Date.now() - t0 < Number(process.env.SECS || 10) * 1000) {
    await page.waitForTimeout(250);
    const s = await page.evaluate(() => {
      const c = document.getElementById('screen'), g = c.getContext('2d');
      const p = g.getImageData(152, 124, 1, 1).data;      // PASS/FAIL 칸
      const i = window.__gba.info;
      return { pass: p[1] > 120 && p[0] < 60, fail: p[0] > 120 && p[1] < 60, rgb: [p[0], p[1], p[2]], banks: i && i.banks, mb: i && i.mbRead, fps: window.__gba.fps };
    });
    s.t = Date.now() - t0;
    samples.push(s);
    if (s.banks && !samples.slice(0, -1).some((x) => x.banks && x.banks.join() === s.banks.join())) {
      await page.screenshot({ path: path.join(outDir, `${++shot}-banks-${s.banks.join('')}-${orient}.png`) });
    }
  }
  if (process.env.TOUCH) {
    // 터치 버튼 시험: A 와 방향키 오른쪽을 동시에 누른 채로 스크린샷
    const a = await page.locator('#kA').boundingBox(), d = await page.locator('#dpad').boundingBox();
    const cdp = await ctx.newCDPSession(page);
    await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [
      { x: a.x + a.width / 2, y: a.y + a.height / 2, id: 1 }, { x: d.x + d.width * 0.9, y: d.y + d.height / 2, id: 2 }] });
    await page.waitForTimeout(400);
    await page.screenshot({ path: path.join(outDir, `touch-A-right-${orient}.png`) });
    await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
  }
  fs.writeFileSync(path.join(outDir, `samples-${orient}.json`), JSON.stringify({ samples, logs }, null, 1));
  const fails = samples.filter((s) => s.fail).length, passes = samples.filter((s) => s.pass).length;
  const bankSets = [...new Set(samples.filter((s) => s.banks).map((s) => s.banks.join(',')))];
  console.log(JSON.stringify({ passes, fails, total: samples.length, bankSets, fps: samples.map((s) => s.fps).slice(-5), mbRead: samples.at(-1).mb }));
  console.log(logs.filter((l) => /ERROR|error/.test(l)).slice(0, 10).join('\n'));
  await browser.close(); srv.close();
})().catch((e) => { console.error(e); process.exit(1); });
