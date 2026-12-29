// Print docs/manual/cover.html (the wraparound cover, one sheet) to PDF with headless Chrome, the same way pdf.mjs
// prints the manual. The page size comes from the CSS. Stops if a picture is missing.
//
// usage: node cover-pdf.mjs COVER_HTML OUT_PDF
import { writeFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { launch, sleep } from './cdp.mjs';

const [htmlPath, outPath] = process.argv.slice(2);
if (!htmlPath || !outPath) { console.error('usage: node cover-pdf.mjs COVER_HTML OUT_PDF'); process.exit(2); }

const browser = await launch();
let failed = '';
try {
  const page = await browser.newPage();
  await page.goto(pathToFileURL(resolve(htmlPath)).href);
  await page.eval('document.fonts.ready.then(function () { return true; })');
  await sleep(300);
  const missing = await page.eval(`Array.prototype.filter.call(document.images, function (i) { return !i.complete || !i.naturalWidth; })
    .map(function (i) { return i.getAttribute('src'); })`);
  if (missing.length) failed = 'picture missing: ' + missing.join(', ');
  else {
    const r = await page.send('Page.printToPDF', { printBackground: true, preferCSSPageSize: true, displayHeaderFooter: false });
    writeFileSync(outPath, Buffer.from(r.data, 'base64'));
  }
} finally {
  await browser.close();
}
if (failed) { console.error('cover-pdf.mjs: ' + failed); process.exit(1); }
console.log('cover-pdf.mjs: wrote ' + outPath);
process.exit(0);
