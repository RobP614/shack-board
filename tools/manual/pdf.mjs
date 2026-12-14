// Print docs/manual/manual.html to PDF with headless Chrome, with correct page numbers in the contents list and in
// every cross-reference.
//
// Chrome cannot print "the page a link points to" by itself (no CSS target-counter), so the build prints twice:
//   pass 1  print with no page numbers known; pages.py reads the page of every link target from that PDF
//   pass 2  the numbers go back into the page as window.__PAGES (docs/manual/manual.js writes them in) and it is
//           printed again. If filling in the numbers moved anything, it prints again until the numbers stand still.
//
// The build stops with an error when manual.js reports a problem (a cross-reference with no target, an unnumbered
// target, an empty reference), when a picture is missing, or when a page number is unknown.
//
// usage: node pdf.mjs MANUAL_HTML OUT_PDF      (env MANUAL_PYTHON = a python with pymupdf; MANUAL_TMP = work dir)
import { writeFileSync, mkdirSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { tmpdir } from 'node:os';
import { launch, sleep } from './cdp.mjs';

const [htmlPath, outPath] = process.argv.slice(2);
if (!htmlPath || !outPath) { console.error('usage: node pdf.mjs MANUAL_HTML OUT_PDF'); process.exit(2); }
const here = dirname(fileURLToPath(import.meta.url));
const python = process.env.MANUAL_PYTHON || 'python3';
const work = process.env.MANUAL_TMP || tmpdir();
mkdirSync(work, { recursive: true });
const MAX_PASSES = 5;
const log = (m) => { if (process.env.MANUAL_DEBUG) console.error('pdf.mjs: ' + m); };

function fail(lines) {
  console.error('pdf.mjs: the manual was NOT built:');
  for (const l of [].concat(lines)) console.error('  - ' + l);
  process.exit(1);
}

async function printOnce(browser, pages) {
  const page = await browser.newPage();
  if (pages) await page.send('Page.addScriptToEvaluateOnNewDocument', { source: 'window.__PAGES = ' + JSON.stringify(pages) + ';' });
  log('loading');
  await page.goto(pathToFileURL(resolve(htmlPath)).href);
  log('loaded');
  await page.eval('document.fonts.ready.then(function () { return true; })');
  await sleep(300);
  const state = await page.eval(`(function () {
    var imgs = Array.prototype.slice.call(document.images);
    return {
      ran: Array.isArray(window.__MANUAL_ERRORS),
      errors: window.__MANUAL_ERRORS || [],
      missing: imgs.filter(function (i) { return !i.complete || !i.naturalWidth; }).map(function (i) { return i.getAttribute('src'); }),
      emptyRefs: Array.prototype.filter.call(document.querySelectorAll('a.xref, .pg'), function (e) { return !e.textContent.trim(); }).length
    };
  })()`);
  const problems = [];
  if (!state.ran) problems.push('manual.js did not run');
  for (const e of state.errors) if (pages || !/^no page number/.test(e)) problems.push(e);
  for (const m of state.missing) problems.push('picture missing: ' + m + ' (run tools/manual/build.sh to make the pictures)');
  if (state.emptyRefs) problems.push(state.emptyRefs + ' cross-reference(s) or page number(s) are empty');
  if (problems.length) fail(problems);
  log('printing');
  // The PDF comes back as a stream read in pieces: one reply holding the whole file is too large for the DevTools
  // socket once the manual passes a few megabytes (the reply never arrives).
  const r = await page.send('Page.printToPDF', {
    printBackground: true, preferCSSPageSize: true, displayHeaderFooter: false, generateTaggedPDF: true, generateDocumentOutline: true,
    transferMode: 'ReturnAsStream',
  });
  const chunks = [];
  for (;;) {
    const part = await page.send('IO.read', { handle: r.stream, size: 512 * 1024 });
    chunks.push(Buffer.from(part.data, part.base64Encoded ? 'base64' : 'utf8'));
    if (part.eof) break;
  }
  await page.send('IO.close', { handle: r.stream });
  log('printed');
  await page.close();
  return Buffer.concat(chunks);
}

function pageMap(pdfFile) {
  return JSON.parse(execFileSync(python, [join(here, 'pages.py'), 'map', pdfFile], { encoding: 'utf8' }));
}

const browser = await launch();
let pages = null, pdf = null, passes = 0, settled = false;
try {
  const tmpPdf = join(work, 'manual-pass.pdf');
  while (passes < MAX_PASSES) {
    passes++;
    pdf = await printOnce(browser, pages);
    writeFileSync(tmpPdf, pdf);
    const now = pageMap(tmpPdf);
    if (pages && JSON.stringify(now) === JSON.stringify(pages)) { settled = true; break; }
    pages = now;
  }
} finally {
  await browser.close();
}
if (!settled) fail('page numbers did not settle after ' + MAX_PASSES + ' passes');
writeFileSync(outPath, pdf);
console.log(`pdf.mjs: wrote ${outPath} (${Object.keys(pages).length} numbered targets, ${passes} passes)`);
process.exit(0);
