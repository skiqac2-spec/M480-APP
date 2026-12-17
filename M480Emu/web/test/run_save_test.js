// 세이브 시험: SRAM 자동 저장(IndexedDB) → 새로고침 후 부팅 횟수 증가, 상태 저장/불러오기, 세이브 내보내기/가져오기
const { chromium, devices } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const [site, rom, outDir] = process.argv.slice(2);
fs.mkdirSync(outDir, { recursive: true });
const srv = http.createServer((q, r) => { let p = path.join(site, q.url.split('?')[0]); if (p.endsWith('/')) p += 'index.html';
  fs.readFile(p, (e, d) => { if (e) { r.writeHead(404); r.end(); return; } r.writeHead(200, { 'content-type': p.endsWith('.html') ? 'text/html; charset=utf-8' : 'application/octet-stream' }); r.end(d); }); }).listen(0);
(async () => {
  const url = `http://127.0.0.1:${srv.address().port}/index.html`;
  const browser = await chromium.launch();
  const dev = { ...devices['iPhone 13'] }; delete dev.defaultBrowserType;
  const ctx = await browser.newContext({ ...dev, acceptDownloads: true });
  const page = await ctx.newPage();
  const res = {};
  async function boot() {
    await page.goto(url);
    await page.setInputFiles('#fRom', rom);
    await page.waitForFunction(() => window.__gba && window.__gba.running);
    await page.waitForTimeout(1500);
  }
  await boot();
  await page.evaluate(() => window.__gba.flushSram());
  await boot();
  await page.screenshot({ path: path.join(outDir, 'boot2.png') });
  // 상태 저장 → 조금 진행 → 불러오기
  res.saveState = await page.evaluate(async () => { await window.__gba.saveState(1); return 'ok'; });
  await page.waitForTimeout(800);
  res.loadState = await page.evaluate(async () => { await window.__gba.loadState(1); return document.getElementById('toast').textContent; });
  // 상태 저장에 뱅크가 들어가는지: 저장 → 뱅크가 바뀔 때까지 진행 → 불러온 직후 뱅크 확인
  await page.evaluate(() => document.getElementById('mInfo').click());
  await page.waitForTimeout(300);
  const b0 = await page.evaluate(async () => { const b = window.__gba.info.banks.join(); await window.__gba.call({ t: 'saveState' }).then((r) => { window.__st = r.state; }); return b; });
  await page.waitForFunction((b) => window.__gba.info.banks.join() !== b, b0, { timeout: 10000 });
  const b1 = await page.evaluate(() => window.__gba.info.banks.join());
  await page.evaluate(() => window.__gba.call({ t: 'loadState', state: window.__st }));
  await page.waitForTimeout(60);
  const b2 = await page.evaluate(() => window.__gba.info.banks.join());
  res.stateBanks = { saved: b0, changedTo: b1, afterLoad: b2 };
  // 내보내기 (게시 페이지 밖이므로 .sav 직접 다운로드)
  const [dl] = await Promise.all([page.waitForEvent('download'), page.evaluate(() => window.__gba.exportSave())]);
  const savPath = path.join(outDir, dl.suggestedFilename()); await dl.saveAs(savPath);
  const sav = fs.readFileSync(savPath);
  res.export = { name: dl.suggestedFilename(), size: sav.length, boots: sav[0xFFF0] | (sav[0xFFF1] << 8), tag: sav.slice(0xFFF2, 0xFFF4).toString() };
  // 가져오기: 부팅 횟수를 40 으로 바꾼 세이브를 넣으면 다시 시작해서 41 이 보여야 함
  sav[0xFFF0] = 40; sav[0xFFF1] = 0; fs.writeFileSync(savPath, sav);
  await page.evaluate(() => document.getElementById('bMenu').click());
  await page.setInputFiles('#fSav', savPath);
  await page.waitForTimeout(1500);
  await page.screenshot({ path: path.join(outDir, 'after-import.png') });
  console.log(JSON.stringify(res));
  await browser.close(); srv.close();
})().catch((e) => { console.error(e); process.exit(1); });
