// Minimal Chrome DevTools Protocol client for the manual build: no npm packages, only Node 22+ (built-in WebSocket)
// and a local Google Chrome. Starts headless Chrome on a throwaway profile, opens one tab, and exposes send().
import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const CANDIDATES = [
  process.env.CHROME,
  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  '/Applications/Chromium.app/Contents/MacOS/Chromium',
  '/usr/bin/google-chrome',
  '/usr/bin/chromium',
  '/usr/bin/chromium-browser',
].filter(Boolean);

export function findChrome() {
  for (const p of CANDIDATES) if (existsSync(p)) return p;
  throw new Error('Chrome not found. Set CHROME=/path/to/chrome.');
}

export async function launch() {
  const profile = mkdtempSync(join(process.env.MANUAL_TMP || tmpdir(), 'sb-manual-chrome-'));
  const proc = spawn(findChrome(), [
    '--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`, '--no-first-run',
    '--no-default-browser-check', '--disable-extensions', '--hide-scrollbars', '--mute-audio',
    '--force-color-profile=srgb', '--font-render-hinting=none', '--disable-background-networking',
    '--allow-file-access-from-files', 'about:blank',
  ], { stdio: ['ignore', 'ignore', 'pipe'] });

  const wsUrl = await new Promise((resolve, reject) => {
    let buf = '';
    const timer = setTimeout(() => reject(new Error('Chrome did not start in 20 s')), 20000);
    proc.stderr.on('data', (d) => {
      buf += d;
      const m = buf.match(/DevTools listening on (ws:\/\/\S+)/);
      if (m) { clearTimeout(timer); resolve(m[1]); }
    });
    proc.on('exit', (c) => { clearTimeout(timer); reject(new Error('Chrome exited early, code ' + c)); });
  });

  const ws = new WebSocket(wsUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = () => rej(new Error('DevTools socket failed')); });
  let nextId = 1;
  const pending = new Map();
  const listeners = [];
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id && pending.has(msg.id)) {
      const { resolve, reject } = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.error) reject(new Error(msg.error.message + (msg.error.data ? ': ' + msg.error.data : '')));
      else resolve(msg.result);
    } else if (msg.method) {
      for (const l of listeners) l(msg);
    }
  };
  const raw = (method, params = {}, sessionId) => new Promise((resolve, reject) => {
    const id = nextId++;
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params, sessionId }));
  });

  async function newPage() {
    const { targetId } = await raw('Target.createTarget', { url: 'about:blank' });
    const { sessionId } = await raw('Target.attachToTarget', { targetId, flatten: true });
    const send = (method, params) => raw(method, params, sessionId);
    await send('Page.enable');
    await send('Runtime.enable');
    const page = {
      send,
      // Wait for one event on this tab.
      once(method, timeoutMs = 30000) {
        return new Promise((resolve, reject) => {
          const t = setTimeout(() => reject(new Error('timeout waiting for ' + method)), timeoutMs);
          const l = (msg) => {
            if (msg.sessionId === sessionId && msg.method === method) {
              clearTimeout(t);
              listeners.splice(listeners.indexOf(l), 1);
              resolve(msg.params);
            }
          };
          listeners.push(l);
        });
      },
      async goto(url) {
        const loaded = page.once('Page.loadEventFired');
        await send('Page.navigate', { url });
        await loaded;
      },
      // Evaluate an expression (may be a promise) in the page and return its JSON value.
      async eval(expression) {
        const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
        if (r.exceptionDetails) {
          const d = r.exceptionDetails;
          throw new Error('page script failed: ' + (d.exception && d.exception.description || d.text));
        }
        return r.result.value;
      },
      async viewport(width, height, scale = 1, mobile = false) {
        await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: scale, mobile });
      },
      async screenshot(clip) {
        const p = { format: 'png', captureBeyondViewport: false };
        if (clip) p.clip = { ...clip, scale: 1 };
        const r = await send('Page.captureScreenshot', p);
        return Buffer.from(r.data, 'base64');
      },
      async close() { await raw('Target.closeTarget', { targetId }); },
    };
    return page;
  }

  // Never waits on Chrome: Browser.close may not answer before the socket drops, and a child that is slow to exit
  // must not keep the build hanging.
  async function close() {
    raw('Browser.close').catch(() => {});
    await new Promise((r) => setTimeout(r, 400));
    try { ws.close(); } catch (e) { /* ignore */ }
    try { proc.kill('SIGKILL'); } catch (e) { /* ignore */ }
    try { proc.stderr.destroy(); } catch (e) { /* ignore */ }
    proc.unref();
    await new Promise((r) => setTimeout(r, 200));
    try { rmSync(profile, { recursive: true, force: true }); } catch (e) { /* ignore */ }
  }

  return { newPage, close };
}

export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
