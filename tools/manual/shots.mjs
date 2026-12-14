// Screenshots of the setup page for the manual, with numbered callouts.
//
// Source: the standalone demo (firmware/webdev/dist/setup-demo.html), never a real board, so no private Wi-Fi name
// or address can appear. Each shot seeds the demo with sample settings, freezes the live preview on one frame,
// opens a tab, optionally types into fields, then captures the viewport. Callouts are positioned from the real
// bounding boxes of the controls they name (getBoundingClientRect), so they land exactly on them.
//
// usage: node shots.mjs DEMO_HTML OUT_DIR [shot-name ...]
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { pathToFileURL, fileURLToPath } from 'node:url';
import { launch, sleep } from './cdp.mjs';
import { SHOTS, PORTAL_SHOTS } from './shotlist.mjs';

const [demoPath, outDir, ...only] = process.argv.slice(2);
if (!demoPath || !outDir) { console.error('usage: node shots.mjs DEMO_HTML OUT_DIR [shot-name ...]'); process.exit(2); }
mkdirSync(outDir, { recursive: true });
// working copies of the pages go beside the tools (ignored by git), never into the picture folder
const workDir = process.env.MANUAL_TMP || fileURLToPath(new URL('./.out/tmp', import.meta.url));
mkdirSync(workDir, { recursive: true });

// ---------------------------------------------------------------- the seeded demo
// The demo keeps its settings in memory and starts at once. To start it with sample settings, the app script is
// held until a seed POST (to the demo's own mock API) has been applied. A second wrapper pins /api/frame to one
// named frame and lets a shot adjust /api/status, so every run gives the same picture.
// KNOWN SETUP-PAGE BUG (firmware/data/style.css, found while making this manual): the rule
//   .field>label,.field>.lbl{display:block;...}
// outranks .switch{display:flex}, so every On/Off switch on the form tabs draws as a bare knob on top of the word
// "On"/"Off". The pictures in the manual show the switch as it is meant to look (the same switch the Screens tab
// draws correctly). Once style.css is fixed this correction does nothing and can be deleted. Set MANUAL_FAITHFUL=1
// to shoot the page exactly as shipped.
const SWITCH_FIX = process.env.MANUAL_FAITHFUL ? '' :
  '<style>.field>label.switch{display:flex;margin-bottom:0;font-size:inherit;font-weight:inherit}</style>';

const HOOK = SWITCH_FIX + `
<script>
(function () {
  var inner = window.fetch, frames = {};
  ((window.__MOCK_FRAMES__ || {}).frames || []).forEach(function (x) {
    var bin = atob(x.rgb565), u = new Uint8Array(bin.length);
    for (var i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
    frames[x.name] = u;
  });
  window.fetch = function (input, init) {
    var url = typeof input === 'string' ? input : input.url, path = '';
    try { path = new URL(url, location.href).pathname; } catch (e) {}
    if (window.mockApi && window.mockApi.offline) return inner(input, init);   // the demo's "board unreachable" state
    if (path === '/api/frame' && window.__FRAME && frames[window.__FRAME])
      return Promise.resolve(new Response(frames[window.__FRAME].slice().buffer, { status: 200 }));
    if (path === '/api/status')
      return inner(input, init).then(function (r) { return r.json(); }).then(function (d) {
        if (window.__STATUS) window.__STATUS(d);
        return new Response(JSON.stringify(d), { status: 200, headers: { 'Content-Type': 'application/json' } });
      });
    return inner(input, init);
  };
  window.__manualSeed = window.__SEED
    ? fetch('/api/settings', { method: 'POST', body: JSON.stringify(window.__SEED) }).then(function (r) { return r.json(); })
        .then(function (d) { if (d.errors && d.errors.length) throw new Error('seed rejected: ' + JSON.stringify(d.errors)); })
    : Promise.resolve();
  // helpers for the shot scripts
  window.$q = function (css) { return document.querySelector(css); };
  window.$field = function (key) { return document.querySelector('.field[data-key="' + key + '"]'); };
  window.$text = function (css, text) {
    return Array.prototype.filter.call(document.querySelectorAll(css), function (e) { return e.textContent.trim().indexOf(text) === 0; })[0];
  };
  // one box around two controls (for a callout that names a pair, such as the up and down arrows)
  window.$union = function (a, b) {
    return { getBoundingClientRect: function () {
      var p = a.getBoundingClientRect(), q = b.getBoundingClientRect();
      var l = Math.min(p.left, q.left), t = Math.min(p.top, q.top);
      return { left: l, top: t, width: Math.max(p.right, q.right) - l, height: Math.max(p.bottom, q.bottom) - t };
    } };
  };
  window.$type = function (el, value) {
    if (typeof el === 'string') el = document.querySelector(el);
    el.value = value; el.dispatchEvent(new Event('input', { bubbles: true })); el.dispatchEvent(new Event('change', { bubbles: true }));
  };
})();
</script>`;

function seededDemo() {
  let html = readFileSync(demoPath, 'utf8');
  const marker = '<script>\n/* W2MXL Shack Board setup page.';
  const at = html.lastIndexOf(marker);
  if (at < 0) throw new Error('shots.mjs: the app script was not found in ' + demoPath + ' (did app.js change its first line?)');
  const end = html.indexOf('</script>', at);
  const app = html.slice(at + '<script>'.length, end);
  html = html.slice(0, at) + HOOK + '\n<script>\nwindow.__manualSeed.then(function () {\n' + app + '\n});\n</script>' + html.slice(end + '</script>'.length);
  const out = join(workDir, 'setup-demo-seeded.html');
  writeFileSync(out, html);
  return pathToFileURL(resolve(out)).href;
}

// ---------------------------------------------------------------- callout drawing
const INK = '#111', GUT = 46, R = 13;   // gutter width and badge radius, in CSS px of the shot

// boxes: [{n, x, y, w, h, side}] in viewport px. Returns {svg, padL, padR, padT, padB}.
function overlay(boxes, vw, vh) {
  const sides = new Set(boxes.map((b) => b.side));
  const padL = sides.has('left') ? GUT : 0, padR = sides.has('right') ? GUT : 0;
  const padT = sides.has('top') ? GUT : 0, padB = sides.has('bottom') ? GUT : 0;
  const parts = [];
  // badge positions: in the gutter, level with the control; pushed apart when two would touch
  for (const side of ['left', 'right', 'top', 'bottom']) {
    const list = boxes.filter((b) => b.side === side);
    const vertical = side === 'left' || side === 'right';
    list.forEach((b) => { b.want = vertical ? b.y + (b.ay != null ? b.ay : b.h / 2) : b.x + (b.ax != null ? b.ax : b.w / 2); });
    list.sort((a, b) => a.want - b.want);
    const max = (vertical ? vh : vw) - R - 2, min = R + 2, gap = 2 * R + 6;
    list.forEach((b, i) => { b.pos = Math.max(min, Math.min(max, b.want)); if (i && b.pos - list[i - 1].pos < gap) b.pos = list[i - 1].pos + gap; });
    for (let i = list.length - 1; i >= 0; i--) {   // if the last ones ran off the end, push back up
      const lim = i === list.length - 1 ? max : list[i + 1].pos - gap;
      if (list[i].pos > lim) list[i].pos = lim;
    }
  }
  for (const b of boxes) {
    const bx = padL + b.x, by = padT + b.y;   // the control, in picture coordinates
    let cx, cy, tx, ty;
    if (b.side === 'left') { cx = GUT / 2 - 2; cy = padT + b.pos; tx = bx - 1; ty = padT + b.want; }
    else if (b.side === 'right') { cx = padL + vw + GUT / 2 + 2; cy = padT + b.pos; tx = bx + b.w + 1; ty = padT + b.want; }
    else if (b.side === 'top') { cx = padL + b.pos; cy = GUT / 2 - 2; tx = padL + b.want; ty = by - 1; }
    else { cx = padL + b.pos; cy = padT + vh + GUT / 2 + 2; tx = padL + b.want; ty = by + b.h + 1; }
    // outline of the control
    parts.push(`<rect x="${bx - 3}" y="${by - 3}" width="${b.w + 6}" height="${b.h + 6}" rx="9" fill="none" stroke="#000" stroke-width="5"/>`);
    parts.push(`<rect x="${bx - 3}" y="${by - 3}" width="${b.w + 6}" height="${b.h + 6}" rx="9" fill="none" stroke="#fff" stroke-width="2.5"/>`);
    // leader: from the badge edge to the control edge, white halo under a dark line, arrowhead at the control
    const dx = tx - cx, dy = ty - cy, len = Math.hypot(dx, dy) || 1, ux = dx / len, uy = dy / len;
    const sx = cx + ux * R, sy = cy + uy * R, hx = tx - ux * 9, hy = ty - uy * 9;
    const head = `${tx},${ty} ${hx - uy * 5.5},${hy + ux * 5.5} ${hx + uy * 5.5},${hy - ux * 5.5}`;
    parts.push(`<line x1="${sx}" y1="${sy}" x2="${hx}" y2="${hy}" stroke="#fff" stroke-width="6" stroke-linecap="round"/>`);
    parts.push(`<polygon points="${head}" fill="#fff" stroke="#fff" stroke-width="4" stroke-linejoin="round"/>`);
    parts.push(`<line x1="${sx}" y1="${sy}" x2="${hx}" y2="${hy}" stroke="${INK}" stroke-width="2.5" stroke-linecap="round"/>`);
    parts.push(`<polygon points="${head}" fill="${INK}"/>`);
    parts.push(`<circle cx="${cx}" cy="${cy}" r="${R}" fill="${INK}" stroke="#fff" stroke-width="2"/>`);
    parts.push(`<text x="${cx}" y="${cy + 5.5}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="16" font-weight="700" fill="#fff">${b.n}</text>`);
  }
  return { svg: parts.join(''), padL, padR, padT, padB };
}

async function compose(browser, png, boxes, vw, vh, scale, frameRadius = 0) {
  const o = overlay(boxes, vw, vh);
  const W = o.padL + vw + o.padR, H = o.padT + vh + o.padB;
  const html = `<!doctype html><html><body style="margin:0;background:#fff">
<div style="position:relative;width:${W}px;height:${H}px;overflow:hidden">
<img id="shot" src="data:image/png;base64,${png.toString('base64')}" style="position:absolute;left:${o.padL}px;top:${o.padT}px;width:${vw}px;height:${vh}px;border-radius:${frameRadius}px">
<div style="position:absolute;left:${o.padL}px;top:${o.padT}px;width:${vw}px;height:${vh}px;box-sizing:border-box;border:1px solid #777;border-radius:${frameRadius}px"></div>
<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" style="position:absolute;left:0;top:0">${o.svg}</svg>
</div></body></html>`;
  const page = await browser.newPage();
  await page.viewport(W, H, scale);
  const tmp = join(workDir, 'compose.html');
  writeFileSync(tmp, html);
  await page.goto(pathToFileURL(resolve(tmp)).href);
  await page.eval(`document.getElementById('shot').decode()`);
  const out = await page.screenshot();
  await page.close();
  return out;
}

// ---------------------------------------------------------------- one shot
async function boxesFor(page, callouts) {
  const boxes = [];
  for (const c of callouts || []) {
    const r = await page.eval(`(function(){ var e = ${c.el}; if (!e) return null; var r = e.getBoundingClientRect(); return {x:r.left,y:r.top,w:r.width,h:r.height}; })()`);
    if (!r) throw new Error(`callout ${c.n}: element not found: ${c.el}`);
    boxes.push({ ...c, ...r });
  }
  return boxes;
}

async function takeShot(browser, url, shot) {
  const page = await browser.newPage();
  const { w, h, scale = 2 } = shot;
  await page.viewport(w, h, scale, w < 600);
  const init = [
    `window.__SEED = ${JSON.stringify(shot.seed || null)};`,
    `window.__FRAME = ${JSON.stringify(shot.frame || 'clock')};`,
    `window.__STATUS = ${shot.status || 'null'};`,
    shot.snoozeNudge ? `try { localStorage.setItem('sb.pwNudgeUntil', String(Date.now() + 864e5)); } catch (e) {}` : '',
  ].join('\n');
  await page.send('Page.addScriptToEvaluateOnNewDocument', { source: init });
  await page.goto(url + (shot.hash || ''));
  // wait for the tabs: the app has loaded its settings
  for (let i = 0; i < 100; i++) { if (await page.eval(`!!document.getElementById('tab_station')`)) break; await sleep(50); }
  if (shot.tab) await page.eval(`document.getElementById('tab_${shot.tab}').click()`);
  await sleep(700);   // first preview frame and status line
  for (const step of shot.steps || []) { await page.eval(`(function(){ ${step} })()`); await sleep(250); }
  if (shot.scrollTo) {
    await page.eval(`(function(){ var e = ${shot.scrollTo}; var y = e.getBoundingClientRect().top + window.scrollY - ${shot.scrollPad == null ? 10 : shot.scrollPad}; window.scrollTo(0, Math.max(0, y)); })()`);
  } else {
    await page.eval(`window.scrollTo(0, ${shot.scrollY || 0})`);
  }
  await sleep(shot.wait || 350);
  for (const step of shot.late || []) { await page.eval(`(function(){ ${step} })()`); await sleep(250); }
  const boxes = await boxesFor(page, shot.callouts);
  if (process.env.MANUAL_DEBUG) console.log(shot.name, boxes.map((b) => `${b.n}: y ${Math.round(b.y)}..${Math.round(b.y + b.h)} x ${Math.round(b.x)}..${Math.round(b.x + b.w)}`).join(' | '));
  for (const b of boxes) {
    if (b.w < 2 || b.h < 2 || b.y < -1 || b.y + b.h > h + 1 || b.x < -1 || b.x + b.w > w + 1) {
      problems.push(`${shot.name}: callout ${b.n} (${b.el}) is outside the ${w}x${h} picture: y ${Math.round(b.y)}..${Math.round(b.y + b.h)}, x ${Math.round(b.x)}..${Math.round(b.x + b.w)}`);
    }
  }
  const png = await page.screenshot();
  await page.close();
  const out = await compose(browser, png, boxes, w, h, scale, shot.radius || 0);
  writeFileSync(join(outDir, shot.name + '.png'), out);
  return boxes.length;
}

// The Wi-Fi setup pages are served by the board itself (the WiFiManager library) and are not part of the demo.
// These are illustrations rebuilt from that library's page text and layout, with made-up network names.
async function takePortalShot(browser, shot) {
  const page = await browser.newPage();
  await page.viewport(shot.w, shot.h, shot.scale || 2, true);
  const tmp = join(workDir, 'portal.html');
  writeFileSync(tmp, shot.html);
  await page.goto(pathToFileURL(resolve(tmp)).href);
  await sleep(200);
  const boxes = await boxesFor(page, shot.callouts);
  const png = await page.screenshot();
  await page.close();
  const out = await compose(browser, png, boxes, shot.w, shot.h, shot.scale || 2, 0);
  writeFileSync(join(outDir, shot.name + '.png'), out);
}

const problems = [];
const browser = await launch();
try {
  const url = seededDemo();
  let n = 0;
  for (const shot of SHOTS) {
    if (only.length && !only.includes(shot.name)) continue;
    await takeShot(browser, url, shot);
    n++;
  }
  for (const shot of PORTAL_SHOTS) {
    if (only.length && !only.includes(shot.name)) continue;
    await takePortalShot(browser, shot);
    n++;
  }
  console.log(`shots.mjs: wrote ${n} screenshots to ${outDir}`);
} finally {
  await browser.close();
}
if (problems.length) { console.error('shots.mjs: callouts that miss their picture:\n  ' + problems.join('\n  ')); process.exit(1); }
process.exit(0);
