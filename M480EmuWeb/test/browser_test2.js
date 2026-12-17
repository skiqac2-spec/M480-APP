// Extra checks: SRAM autosave across reloads (IndexedDB), save state restoring banks,
// a 32MB ROM (bank writes ignored), a tiny normal ROM, landscape layout.
const { chromium, devices } = require('playwright');
const [url, dir, out] = process.argv.slice(2);
(async () => {
  const browser = await chromium.launch();
  const dev = devices['iPhone 13'];
  const ctx = await browser.newContext({ ...dev });
  let page = await ctx.newPage();
  const errs = []; page.on('pageerror', e => errs.push(e.message));
  const boot = async (rom) => {
    await page.goto(url); await page.waitForTimeout(300);
    await page.setInputFiles('#romIn2', dir + '/' + rom);
    await page.waitForFunction(() => /fps/.test(document.getElementById('stat').textContent), null, { timeout: 30000 });
    await page.waitForTimeout(1200);
  };
  const tapA = async () => { const a = await page.locator('#kA').boundingBox(); await page.touchscreen.tap(a.x + 35, a.y + 35); await page.waitForTimeout(700); };
  const rows = () => page.evaluate(() => { const c = document.getElementById('screen').getContext('2d');
      return [0,1,2,3].map(w => { const d = c.getImageData(2, 28 + w * 32, 1, 1).data; return d[1] > d[0] ? 'ok' : 'NG'; }).join(' '); });
  // 1) SRAM boot counter: boot twice, count should go 1 -> 2
  await boot('xromtest48.gba'); await page.waitForTimeout(1500);
  await page.screenshot({ path: out + '/sram_boot1.png' });
  await boot('xromtest48.gba');
  await page.screenshot({ path: out + '/sram_boot2.png' });
  // 2) save state at step 2, move to step 3, load state -> banks 11/8/4/9 again
  await tapA(); await tapA();
  console.log('step2 banks', await page.textContent('#stat'));
  await page.click('#menuBtn'); await page.click('#stateRow button >> nth=0'); await page.waitForTimeout(500);
  await page.click('#closeBtn');
  await tapA();
  console.log('step3 banks', await page.textContent('#stat'));
  await page.click('#menuBtn'); await page.waitForTimeout(300);
  await page.screenshot({ path: out + '/menu.png' });
  await page.click('#stateRow button >> nth=1'); await page.waitForTimeout(1500);
  console.log('after state load', await page.textContent('#stat'), (await page.evaluate(() => document.getElementById('info').textContent)));
  // 3) 32MB ROM: bank writes ignored -> step1 rows should be NG (still 4..7)
  await boot('xromtest32.gba');
  console.log('32MB step0', await rows()); await tapA(); console.log('32MB step1 (expect NG: writes ignored)', await rows());
  await page.screenshot({ path: out + '/rom32_step1.png' });
  // 4) small ROM runs
  await boot('small.gba'); console.log('small ROM', await page.textContent('#stat'));
  await page.close();
  // 5) landscape
  const ctx2 = await browser.newContext({ ...dev, viewport: { width: dev.viewport.height, height: dev.viewport.width } });
  page = await ctx2.newPage();
  await boot('xromtest48.gba'); await tapA();
  await page.screenshot({ path: out + '/landscape.png' });
  console.log('landscape', await page.textContent('#stat'), 'errors:', errs.join('; ') || 'none');
  await browser.close();
})();
