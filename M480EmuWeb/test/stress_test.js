// 315MB mapper stress test in an iPhone-sized Chromium (test/rom/stress.c).
// node stress_test.js <url> <xromtest315.gba> <outdir>
// Waits for the result screen (whole GBA screen green = pass, red = errors), then
// opens the menu to read bank/memory info, and checks the frame rate afterwards.
const { chromium, devices } = require('playwright');
(async () => {
  const [url, rom, out] = process.argv.slice(2);
  const browser = await chromium.launch();
  const ctx = await browser.newContext({ ...devices['iPhone 13'] });
  const page = await ctx.newPage();
  const errs = [];
  page.on('pageerror', e => errs.push(e.message));
  page.on('console', m => { if (m.type() === 'error') errs.push(m.text()); });
  await page.goto(url); await page.waitForTimeout(300);
  const t0 = Date.now();
  await page.setInputFiles('#romIn2', rom);
  await page.waitForFunction(() => /fps/.test(document.getElementById('stat').textContent), null, { timeout: 60000 });
  const tLoad = Date.now() - t0;
  // result screen: pixel (230,150) is green (pass) or red (fail); during the run it is dark
  const px = () => page.evaluate(() => Array.from(document.getElementById('screen').getContext('2d').getImageData(230, 150, 1, 1).data.slice(0, 3)));
  let p;
  for (;;) {
    p = await px();
    if (p[0] > 60 || p[1] > 60) break;
    if (Date.now() - t0 > 300000) { console.log('TIMEOUT'); break; }
    await page.waitForTimeout(250);
  }
  const tDone = Date.now() - t0;
  await page.waitForTimeout(3000);   // steady state frame rate after the test
  const stat = await page.textContent('#stat');
  await page.screenshot({ path: out + '/stress315_result.png' });
  await page.click('#menuBtn'); await page.waitForTimeout(400);
  const info = await page.textContent('#info');
  await page.screenshot({ path: out + '/stress315_menu.png' });
  console.log(JSON.stringify({ result: p[1] > p[0] ? 'PASS' : 'FAIL', pixel: p, loadMs: tLoad, totalMs: tDone, stat, info, errors: errs }, null, 1));
  await browser.close();
})();
