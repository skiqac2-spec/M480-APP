// Browser test: loads a ROM in an iPhone-sized Chromium, presses A via touch to step
// through the mapper test, screenshots each step.  node browser_test.js <url> <rom> <outdir> [landscape]
const { chromium, devices } = require('playwright');
(async () => {
  const [url, rom, out, land] = process.argv.slice(2);
  const browser = await chromium.launch();
  const dev = devices['iPhone 13'];
  const ctx = await browser.newContext({ ...dev, ...(land ? { viewport: { width: dev.viewport.height, height: dev.viewport.width } } : {}) });
  const page = await ctx.newPage();
  const logs = [];
  page.on('console', m => logs.push(m.type() + ': ' + m.text()));
  page.on('pageerror', e => logs.push('pageerror: ' + e.message));
  await page.goto(url);
  await page.waitForTimeout(500);
  await page.screenshot({ path: out + '/0_empty.png' });
  await page.setInputFiles('#romIn2', rom);
  await page.waitForFunction(() => /fps/.test(document.getElementById('stat').textContent), null, { timeout: 30000 });
  await page.waitForTimeout(1500);
  await page.screenshot({ path: out + '/1_step0.png' });
  const a = await page.locator('#kA').boundingBox();
  for (let s = 1; s <= 3; s++) {
    await page.touchscreen.tap(a.x + a.width / 2, a.y + a.height / 2);
    await page.waitForTimeout(800);
    await page.screenshot({ path: out + `/${s + 1}_step${s}.png` });
    // grab raw screen pixels to check row colors (green = ok)
    const rows = await page.evaluate(() => {
      const c = document.getElementById('screen').getContext('2d');
      return [0, 1, 2, 3].map(w => Array.from(c.getImageData(2, 26 + w * 32 + 2, 1, 1).data.slice(0, 3)));
    });
    console.log('step', s, 'rows', JSON.stringify(rows), await page.textContent('#stat'));
  }
  await page.waitForTimeout(2000);
  console.log('stat', await page.textContent('#stat'));
  console.log(logs.filter(l => !/^log/.test(l)).slice(0, 20).join('\n'));
  await browser.close();
})();
