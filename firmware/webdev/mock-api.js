/* Offline mock of the board's /api, for developing and demoing the setup page without hardware.
   Load this BEFORE app.js. It patches window.fetch for /api/* and keeps everything in memory.
   Rules mirror docs/ARCHITECTURE.md section 3. Set window.mockApi.offline = true (or add #offline
   to the URL) to see the "can't reach the board" state. */
(function () {
'use strict';
var realFetch = window.fetch.bind(window);
var api = window.mockApi = { offline: /offline/.test(location.hash) };
var CAP = 90;           // hardware brightness cap
var FW = '0.1.0', CHANNEL = 'stable';
var t0 = Date.now();

var schemaP = window.__MOCK_SCHEMA__ ? Promise.resolve(window.__MOCK_SCHEMA__)
  : realFetch('schema.json').then(function (r) { return r.json(); });
var framesP = ('__MOCK_FRAMES__' in window) ? Promise.resolve(window.__MOCK_FRAMES__)
  : realFetch('frames.json').then(function (r) { return r.ok ? r.json() : null; }).catch(function () { return null; });
var frames = null;
var framesReady = framesP.then(function (f) {
  frames = f && f.frames && f.frames.length ? f.frames.map(function (x) {
    var bin = atob(x.rgb565), u = new Uint8Array(bin.length);
    for (var i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
    return { name: x.name, screen: x.screen, main: x.main !== false, page: typeof x.page === 'number' ? x.page : null,
      pulse: !!x.pulse, rx: !!x.rx, ms: x.ms || 0, data: u };
  }) : null;
  // The registered screens come from the firmware itself (sb-sim --dump-frames), so the mock never drifts.
  if (f && f.screens && f.screens.length) {
    SCREENS = f.screens.map(function (m) { return { id: m.id, title: m.title, tier: m.tier, defaultDwell: m.defaultDwell, optionsSchema: m.optionsSchema, available: m.available }; });
    settings.screens = f.screens.map(function (m, i) { return { id: m.id, enabled: m.enabledByDefault !== false, order: i, dwell: m.defaultDwell, options: {} }; });
  }
});

function clone(o) { return JSON.parse(JSON.stringify(o)); }

/* ----- registered screens (replaced by frames.json "screens" when it loads) ----- */
var SCREENS = [
  { id: 'clock', title: 'Clock', tier: 3, defaultDwell: 20, optionsSchema: '[]', available: true },
  { id: 'boot', title: 'Power-on greeting', tier: 3, defaultDwell: 8, optionsSchema: '[]', available: true }
];

/* ----- settings, with defaults for every SPEC section 7 key ----- */
var settings = {
  v: 1,
  station: { call: 'W2MXL', prevCalls: ['WN2MXL', 'WA2MXL'], licensedDate: '1969-01-01', name: '', grid: '', tz: 'America/New_York', clock24: false, bigTime: 'utc', hostname: 'w2mxl' },
  location: { lat: '', lon: '', units: 'us', nwsAlerts: true, imagingCloudMax: 30 },
  screens: [
    { id: 'clock', enabled: true, order: 0, dwell: 20, options: {} },
    { id: 'boot', enabled: false, order: 1, dwell: 8, options: {} }
  ],
  wsjtx: { enabled: true, mode: 'multicast', addr: '224.0.0.1', port: 2237, highlightCall: '', watchCalls: [], watchDxcc: [], watchGrids: [], compactDecodes: false },
  logbook: { source: 'manual', startTotal: 0, startConfirmed: 0, milestone: 10000, showConfirmed: true, countWsjtx: true, qrzKey: '' },
  spots: { potaEnabled: true, dxEnabled: true, bands: ['40', '30', '20', '17', '15', '12', '10'], modes: ['CW', 'SSB', 'DATA'], potaWatch: [], dxWatchCalls: [], dxWatchDxcc: [], maxSpotAgeMin: 15, hideRbn: false },
  nets: { list: [
    { name: 'Club net', day: 'wed', time: '20:00', freq: '146.940', offset: '-', tone: '100.0' },
    { name: 'Sunday 80 m net', day: 'sun', time: '08:00', freq: '3.950', offset: 'none', tone: '' }
  ], alertMin: 5 },
  contests: { builtin: true, own: [] },
  events: {},
  display: { brightDay: 90, brightNight: 38, quietStart: '22:00', quietEnd: '07:00', quietAlerts: 'show', clockStyle: 'callsign', theme: 'amber', scrollSpeed: 5, customText: [] },
  alerts: { kThreshold: 5, flareClass: 'M', chime: true, volume: 50, chimeCalling: true, chimeWatch: true, chimeNet: true, chimeSevere: true, chimeMilestone: true }, messages: {},
  system: { updateChannel: 'stable', pagePassword: '' }
};
var testPattern = false, demo = false, showNow = null;

/* ----- validation (returns {value} or {err}) ----- */
function isDate(s) { if (!/^\d{4}-\d{2}-\d{2}$/.test(s)) return false; var d = new Date(s + 'T00:00:00Z'); return !isNaN(d) && d.toISOString().slice(0, 10) === s; }
function isTime(s) { return /^([01]\d|2[0-3]):[0-5]\d$/.test(s); }
function isCall(s) { return typeof s === 'string' && /^[A-Z0-9\/]{3,10}$/.test(s); }
function isInt(v) { return typeof v === 'number' && isFinite(v) && Math.floor(v) === v; }
var tzList = [];
// Generic schema rule with the firmware's messages (core/settings.cpp validateValue), for the newer sections.
function schemaVal(d, v) {
  var L = d.label;
  switch (d.type) {
    case 'string':
      if (typeof v !== 'string') return L + ' must be text.';
      if (d.minLen === 1 && v.length === 0) return L + ' cannot be empty.';
      if (d.minLen != null && v.length < d.minLen) return L + ' must be at least ' + d.minLen + ' characters.';
      if (d.maxLen != null && v.length > d.maxLen) return L + ' can be at most ' + d.maxLen + ' characters.';
      if (d.pattern && !new RegExp(d.pattern).test(v)) return L + ' has characters or a format that is not allowed here.';
      return '';
    case 'bool': return typeof v === 'boolean' ? '' : L + ' must be on or off.';
    case 'int':
      if (!isInt(v)) return L + ' must be a whole number.';
      return v >= d.min && v <= d.max ? '' : L + ' must be from ' + d.min + ' to ' + d.max + '.';
    case 'enum': return (d.enum || []).some(function (o) { return (o.v || o) === v; }) ? '' : L + ': pick one of the choices in the list.';
    case 'time': return typeof v === 'string' && isTime(v) ? '' : L + ': use a time like 22:00.';
    case 'utcdatetime': return typeof v === 'string' && /^\d{4}-\d{2}-\d{2}T([01]\d|2[0-3]):[0-5]\dZ$/.test(v) && isDate(v.slice(0, 10)) ? '' : L + ': use a UTC date and time like 2026-12-19T14:00Z.';
    case 'secret': return typeof v === 'string' && (d.maxLen == null || v.length <= d.maxLen) ? '' : L + ' can be at most ' + d.maxLen + ' characters.';
    case 'multi':
      if (!Array.isArray(v)) return L + ' must be a list.';
      for (var m = 0; m < v.length; m++) if (!(d.enum || []).some(function (o) { return o.v === v[m]; })) return L + ': pick only from the choices shown.';
      return '';
    case 'table':
      if (!Array.isArray(v)) return L + ' must be a list.';
      if (d.maxItems != null && v.length > d.maxItems) return L + ': no more than ' + d.maxItems + ' entries.';
      for (var r = 0; r < v.length; r++) {
        var row = v[r];
        if (!row || typeof row !== 'object' || Array.isArray(row)) return L + ': row ' + (r + 1) + ' must be a group of values.';
        for (var ck in d.columns) {
          var cd = d.columns[ck], cv = row[ck] === undefined ? cd.default : row[ck];
          var cm = schemaVal(cd, cv);
          if (cm) return L + ', row ' + (r + 1) + ': ' + cm;
          if (cd.afterKey && !(cv > (row[cd.afterKey] === undefined ? '' : row[cd.afterKey]))) return L + ', row ' + (r + 1) + ': ' + cd.label + ' must be after ' + d.columns[cd.afterKey].label + '.';
        }
      }
      return '';
    case 'calls': case 'strings':
      if (!Array.isArray(v)) return L + ' must be a list.';
      if (d.maxItems != null && v.length > d.maxItems) return L + ': no more than ' + d.maxItems + ' entries.';
      for (var i = 0; i < v.length; i++) {
        if (typeof v[i] !== 'string') return L + ': entry ' + (i + 1) + ' must be text.';
        var e = d.upper || d.type === 'calls' ? v[i].toUpperCase() : v[i];
        if (d.type === 'calls' && !/^[A-Z0-9\/]{3,10}$/.test(e)) return L + ': "' + e + '" is not a call sign (3 to ' + (d.itemMaxLen || 10) + ' letters, numbers or /).';
        if (d.type === 'strings' && d.itemMaxLen != null && e.length > d.itemMaxLen) return L + ': entry ' + (i + 1) + ' is longer than ' + d.itemMaxLen + ' characters.';
        if (d.type === 'strings' && d.pattern && !new RegExp(d.pattern).test(e)) return L + ': "' + e + '" is not in the right form.';
      }
      return '';
  }
  return '';
}
function ctxVal(section, key, v, cur, schema) {
  var k = section + '.' + key, d = (schema[section] || {})[key];
  var bad = function (m) { return { err: { key: k, msg: m } }; };
  switch (k) {
    case 'station.call': return typeof v === 'string' && isCall(v) ? { value: v } : bad('Use 3 to 10 capital letters or numbers (a slash is allowed).');
    case 'station.prevCalls':
      if (!Array.isArray(v) || v.length > 6) return bad('Give a list of up to 6 call signs.');
      for (var i = 0; i < v.length; i++) if (!isCall(v[i])) return bad('"' + v[i] + '" is not a valid call sign (3 to 10 capital letters or numbers).');
      return { value: v };
    case 'station.licensedDate': return typeof v === 'string' && isDate(v) ? { value: v } : bad('Pick a real date.');
    case 'station.name': return typeof v === 'string' && v.length <= 24 ? { value: v } : bad('Keep your name to 24 characters or fewer.');
    case 'station.grid': return typeof v === 'string' && /^([A-Za-z]{2}[0-9]{2}([A-Za-z]{2})?)?$/.test(v) ? { value: v } : bad('A grid square looks like FN20 or FN20ab. Leave it empty if unsure.');
    case 'station.tz': return tzList.indexOf(v) >= 0 ? { value: v } : bad('Pick a time zone from the list.');
    case 'station.clock24': return typeof v === 'boolean' ? { value: v } : bad('Must be on or off.');
    case 'station.bigTime': return v === 'utc' || v === 'local' ? { value: v } : bad('Choose UTC or Local.');
    case 'station.hostname': return typeof v === 'string' && /^[a-z0-9-]{1,24}$/.test(v) ? { value: v } : bad('Use 1 to 24 small letters, numbers or dashes.');
    case 'display.brightDay': return isInt(v) && v >= 1 && v <= 255 ? { value: Math.min(v, CAP) } : bad('Brightness must be 1 to 255.');
    case 'display.brightNight': return isInt(v) && v >= 1 && v <= 255 ? { value: v } : bad('Brightness must be 1 to 255.');
    case 'display.quietStart': case 'display.quietEnd': return typeof v === 'string' && isTime(v) ? { value: v } : bad('Pick a time like 22:00.');
    case 'display.quietAlerts': return ['show', 'chime', 'mute'].indexOf(v) >= 0 ? { value: v } : bad('Choose one of the three choices.');
    case 'display.clockStyle': return v === 'callsign' || v === 'big' ? { value: v } : bad('Choose call sign on top or giant time.');
    case 'display.theme': return ['amber', 'green', 'white'].indexOf(v) >= 0 ? { value: v } : bad('Choose amber, green or white.');
    case 'display.scrollSpeed': return isInt(v) && v >= 1 && v <= 10 ? { value: v } : bad('Speed must be 1 to 10.');
    case 'display.customText':
      if (!Array.isArray(v) || v.length > 8) return bad('You can have up to 8 messages.');
      for (var j = 0; j < v.length; j++) if (typeof v[j] !== 'string' || v[j].length > 64) return bad('Message ' + (j + 1) + ' is too long (64 characters at most).');
      return { value: v };
    case 'system.updateChannel': return v === 'stable' || v === 'beta' ? { value: v } : bad('Choose stable or beta.');
    case 'system.pagePassword':
      if (typeof v !== 'string' || v.length > 32) return bad('The password can be up to 32 characters.');
      return { value: v === 'set' ? cur : v };
  }
  if (d && d.type === 'secret') { var sm = schemaVal(d, v); return sm ? bad(sm) : { value: v === 'set' ? cur : v }; }
  if (d && d.type === 'table' && Array.isArray(v)) {   // rows keep only their known columns, missing ones take the default
    var tm = schemaVal(d, v);
    if (tm) return bad(tm);
    return { value: v.map(function (row) { var o = {}; for (var c in d.columns) o[c] = row[c] === undefined ? d.columns[c].default : row[c]; return o; }) };
  }
  if (d && d.type === 'multi' && Array.isArray(v)) {
    var mm = schemaVal(d, v);
    return mm ? bad(mm) : { value: v.filter(function (x, i) { return v.indexOf(x) === i; }) };
  }
  if ((section === 'location' || section === 'alerts' || section === 'wsjtx' || section === 'logbook' || section === 'spots' || section === 'nets' || section === 'contests') && d) {
    if (d.upper && typeof v === 'string') v = v.toUpperCase();
    if (d.upper && Array.isArray(v)) v = v.map(function (x) { return typeof x === 'string' ? x.toUpperCase() : x; });
    var m = schemaVal(d, v); return m ? bad(m) : { value: v };
  }
  return { value: v }; // later-phase keys: accepted as is
}
function validateScreens(arr) {
  var errs = [], out = [];
  if (!Array.isArray(arr)) return { errs: [{ key: 'screens', msg: 'Screens must be a list.' }] };
  arr.forEach(function (s, i) {
    var p = 'screens[' + i + '].';
    if (!s || typeof s.id !== 'string') { errs.push({ key: p + 'id', msg: 'Screen needs an id.' }); return; }
    var o = { id: s.id, enabled: s.enabled, order: s.order, dwell: s.dwell, options: s.options || {} };
    if (typeof o.enabled !== 'boolean') errs.push({ key: p + 'enabled', msg: 'Must be on or off.' });
    if (!isInt(o.order)) errs.push({ key: p + 'order', msg: 'Order must be a whole number.' });
    if (!isInt(o.dwell) || o.dwell < 3 || o.dwell > 120) errs.push({ key: p + 'dwell', msg: 'Seconds on screen must be 3 to 120.' });
    out.push(o);
  });
  if (!errs.length) {
    SCREENS.forEach(function (m) { if (!out.some(function (o) { return o.id === m.id; })) out.push({ id: m.id, enabled: true, order: out.length, dwell: m.defaultDwell, options: {} }); });
    out.sort(function (a, b) { return a.order - b.order; });
  }
  return { errs: errs, value: out };
}
// Deep-merge body into a copy of settings. atomic: any error rejects the whole POST.
function applySettings(body, schema, atomic) {
  var next = clone(settings), errors = [];
  if (!body || typeof body !== 'object' || Array.isArray(body)) return { errors: [{ key: '', msg: 'Settings must be a JSON object.' }], settings: settings };
  Object.keys(body).forEach(function (sec) {
    var v = body[sec];
    if (sec === 'screens') { var r = validateScreens(v); if (r.errs.length) errors = errors.concat(r.errs); else next.screens = r.value; return; }
    if (sec === 'v') return;
    if (v && typeof v === 'object' && !Array.isArray(v) && next[sec] && typeof next[sec] === 'object') {
      Object.keys(v).forEach(function (key) {
        var r = ctxVal(sec, key, v[key], next[sec][key], schema);
        if (r.err) errors.push(r.err); else next[sec][key] = r.value;
      });
    } else next[sec] = v; // unknown sections are preserved
  });
  // cross-field rule
  if (next.display.brightNight > next.display.brightDay) {
    errors.push({ key: 'display.brightNight', msg: 'Night brightness cannot be brighter than daytime (' + next.display.brightDay + ').' });
  }
  var la = next.location.lat || '', lo = next.location.lon || '';
  var locErr = errors.some(function (e) { return e.key === 'location.lat' || e.key === 'location.lon'; });
  if (!la !== !lo && !locErr) errors.push({ key: la ? 'location.lon' : 'location.lat', msg: 'Fill in both latitude and longitude, or leave both empty to use your grid square.' });
  if (errors.length && atomic) return { errors: errors, settings: settings };
  settings = next;
  return { errors: errors, settings: settings };
}
function masked() {
  var s = clone(settings);
  s.system.pagePassword = settings.system.pagePassword ? 'set' : '';
  s.logbook.qrzKey = settings.logbook.qrzKey ? 'set' : '';
  return s;
}

/* ----- rotation (what is "on the board"), mirroring core/rotation + registry paging ----- */
var PAGE_MIN_MS = 4000, DEMO_DWELL_MS = 6000, PULSE_FOR_MS = 10000;
// The frames a screen shows in turn: its page frames (sb-sim --dump-frames "page"), sorted by page.
function pageFrames(id) {
  if (!frames) return [];
  return frames.filter(function (f) { return f.screen === id && f.page !== null && !f.pulse && !f.rx; })
    .sort(function (a, b) { return a.page - b.page; });
}
function sequenceMs(pf) { return pf.reduce(function (a, f) { return a + f.ms; }, 0); }   // the boot greeting
// How long a screen stays: pages split the dwell, at least 4 s a page; one page keeps its dwell.
function screenMs(id, dwellMs) {
  var pf = pageFrames(id);
  if (pf.length && pf[0].ms) return sequenceMs(pf);
  var n = Math.max(1, pf.length);
  return n === 1 ? dwellMs : Math.max(Math.floor(dwellMs / n), PAGE_MIN_MS) * n;
}
function dwellOf(id) {
  var c = settings.screens.filter(function (x) { return x.id === id; })[0];
  return (c ? c.dwell : 8) * 1000;
}
// { id, ms: time on this screen, dwell: ms }
function currentScreen() {
  var now = Date.now();
  if (showNow && now < showNow.until) return { id: showNow.id, ms: now - showNow.since, dwell: dwellOf(showNow.id) };
  if (demo) {
    var names = SCREENS.map(function (s) { return s.id; }).filter(function (id) { return !frames || frames.some(function (f) { return f.screen === id; }); });
    var steps = names.map(function (id) { return id === 'boot' ? screenMs(id, 0) + 1000 : screenMs(id, DEMO_DWELL_MS); });
    var tot = steps.reduce(function (a, b) { return a + b; }, 0), td = (now - t0) % Math.max(1, tot);
    for (var j = 0; j < names.length; j++) { if (td < steps[j]) return { id: names[j], ms: td, dwell: DEMO_DWELL_MS }; td -= steps[j]; }
  }
  var list = settings.screens.filter(function (s) { return s.enabled; });
  if (!list.length) return { id: 'clock', ms: now - t0, dwell: 20000 };
  var lens = list.map(function (s) { return screenMs(s.id, s.dwell * 1000); });
  var total = lens.reduce(function (a, b) { return a + b; }, 0), t = (now - t0) % total;
  for (var i = 0; i < list.length; i++) { if (t < lens[i]) return { id: list[i].id, ms: t, dwell: list[i].dwell * 1000 }; t -= lens[i]; }
  return { id: list[0].id, ms: 0, dwell: list[0].dwell * 1000 };
}

/* ----- placeholder frame (used when frames.json is absent) ----- */
var G = {
  '0': '111/101/101/101/111', '1': '010/110/010/010/111', '2': '111/001/111/100/111', '3': '111/001/111/001/111', '4': '101/101/111/001/001',
  '5': '111/100/111/001/111', '6': '111/100/111/101/111', '7': '111/001/001/001/001', '8': '111/101/111/101/111', '9': '111/101/111/001/111',
  A: '010/101/111/101/101', B: '110/101/110/101/110', C: '011/100/100/100/011', D: '110/101/101/101/110', E: '111/100/110/100/111', F: '111/100/110/100/100',
  G: '011/100/101/101/011', H: '101/101/111/101/101', I: '111/010/010/010/111', J: '001/001/001/101/010', K: '101/101/110/101/101', L: '100/100/100/100/111',
  M: '101/111/111/101/101', N: '110/101/101/101/101', O: '010/101/101/101/010', P: '110/101/110/100/100', Q: '010/101/101/110/011', R: '110/101/110/101/101',
  S: '011/100/010/001/110', T: '111/010/010/010/010', U: '101/101/101/101/111', V: '101/101/101/101/010', W: '101/101/111/111/101', X: '101/101/010/101/101',
  Y: '101/101/010/010/010', Z: '111/001/010/100/111', ':': '000/010/000/010/000', '-': '000/000/111/000/000', ' ': '000/000/000/000/000'
};
function px(buf, x, y, r, g, b) {
  if (x < 0 || y < 0 || x > 63 || y > 31) return;
  var v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3), i = (y * 64 + x) * 2;
  buf[i] = v & 255; buf[i + 1] = v >> 8;
}
function rect(buf, x, y, w, h, c) { for (var j = 0; j < h; j++) for (var i = 0; i < w; i++) px(buf, x + i, y + j, c[0], c[1], c[2]); }
function text(buf, str, x, y, sc, c) {
  for (var n = 0; n < str.length; n++) {
    var g = (G[str[n].toUpperCase()] || G[' ']).split('/');
    for (var r = 0; r < 5; r++) for (var q = 0; q < 3; q++) if (g[r][q] === '1') rect(buf, x + q * sc, y + r * sc, sc, sc, c);
    x += 4 * sc;
  }
}
function theme() { return { amber: [255, 150, 0], green: [0, 210, 70], white: [230, 230, 230] }[settings.display.theme]; }
function placeholder(screen) {
  var buf = new Uint8Array(4096), now = new Date(), th = theme();
  if (testPattern) {
    var cols = [[255, 0, 0], [0, 255, 0], [0, 0, 255], [255, 255, 255]];
    for (var y = 0; y < 32; y++) for (var x = 0; x < 64; x++) { var c = cols[Math.floor(x / 16)], f = (y + 1) / 32; px(buf, x, y, c[0] * f, c[1] * f, c[2] * f); }
    return buf;
  }
  rect(buf, 0, 0, 64, 7, [10, 30, 90]);
  text(buf, settings.station.call, 2, 1, 1, th);
  if (screen === 'boot') {
    text(buf, 'LICENSED', 4, 11, 2, [255, 205, 0]); text(buf, settings.station.licensedDate.slice(0, 4), 18, 22, 2, th);
  } else {
    var hh = ('0' + now.getUTCHours()).slice(-2), mm = ('0' + now.getUTCMinutes()).slice(-2);
    text(buf, hh + ':' + mm, 4, 10, 3, th);
    var on = Math.floor(now.getTime() / 500) % 2; if (on) rect(buf, 28, 12, 2, 2, [0, 0, 0]);
    text(buf, 'UTC', 2, 26, 1, [140, 140, 140]);
    text(buf, 'MOCK', 44, 26, 1, [140, 140, 140]);
  }
  return buf;
}
// The frame for this moment: the page (or boot stage) for the time on screen, and the dim half of an alert pulse
// during the first 10 s (600 ms full, 400 ms dim).
function currentFrame() {
  var cur = currentScreen(), s = cur.id;
  if (frames) {
    if (testPattern) {
      var tp = pageFrames('test');
      if (tp.length) return tp[Math.floor((Date.now() - testPattern) / 5000) % tp.length].data;
      return placeholder(s);
    }
    var pf = pageFrames(s);
    if (pf.length) {
      var f = pf[0];
      if (pf[0].ms) {   // timed sequence: holds the last frame
        var t = cur.ms;
        for (var i = 0; i < pf.length; i++) { f = pf[i]; if (t < pf[i].ms) break; t -= pf[i].ms; }
        return f.data;
      }
      var pageMs = pf.length === 1 ? cur.dwell : Math.max(Math.floor(cur.dwell / pf.length), PAGE_MIN_MS);
      f = pf[Math.floor(cur.ms / pageMs) % pf.length];
      // ON AIR between his transmissions in the fake QSO: the steady 35 % banner, no pulse
      if (s === 'onair' && wsjtxReceiving()) {
        var rx = frames.filter(function (x) { return x.screen === s && x.rx && x.page === f.page; })[0];
        if (rx) return rx.data;
      }
      if (cur.ms < PULSE_FOR_MS && cur.ms % 1000 >= 600) {
        var dim = frames.filter(function (x) { return x.screen === s && x.pulse && x.page === f.page; })[0];
        if (dim) return dim.data;
      }
      return f.data;
    }
    var m = frames.filter(function (x) { return x.screen === s && x.main; });
    if (m.length) return m[0].data;
    return frames[Math.floor(Date.now() / 1500) % frames.length].data;
  }
  return placeholder(s);
}

/* ----- feeds (/api/status "feeds", same shape and words as core feedsStatusJson) ----- */
var FEED_POLL = { wx: 600, alerts: 180, bands: 3600, space: 900, pota: 60, dx: 60 };
function feeds() {
  var up = Math.floor((Date.now() - t0) / 1000), out = {};
  var located = !!(settings.station.grid || settings.location.lat);
  var sp = settings.spots, picked = sp.bands.length > 0 && sp.modes.length > 0;
  Object.keys(FEED_POLL).forEach(function (k) {
    var f = { ok: true, ageS: 40 + up % FEED_POLL[k], stale: false, err: '' };
    if (k === 'pota' || k === 'dx') {   // spots listed by the relay / fresh enough to show
      var on = k === 'pota' ? sp.potaEnabled : sp.dxEnabled;
      f = on && picked ? { ok: true, ageS: up % 60, stale: false, spots: 20, fresh: k === 'pota' ? 14 : 18, err: '' }
        : { ok: false, ageS: null, stale: false, spots: 0, fresh: 0, err: on ? 'no band or mode picked' : 'turned off' };
    }
    else if (k === 'alerts' && !settings.location.nwsAlerts) f = { ok: false, ageS: null, stale: false, err: 'turned off' };
    else if ((k === 'wx' || k === 'alerts') && !located) f = { ok: false, ageS: null, stale: false, err: 'no location set' };
    out[k] = f;
  });
  return out;
}

/* ----- WSJT-X (/api/status "wsjtx", same shape as core wsjtxStatusJson): the demo works a QSO on 20 m FT8 for 90 s
   of every 120: Enable TX on, transmitting 15 s of every 30 (ON AIR holds, dim while receiving); then 30 s idle ----- */
function wsjtxQso() {
  var up = Math.floor((Date.now() - t0) / 1000), qso = up % 120 < 90;
  // on the air from his first transmission (15 s into the window) until Enable TX goes off
  return { up: up, txEnabled: qso, transmitting: qso && Math.floor(up / 15) % 2 === 1, onAir: qso && up % 120 >= 15 };
}
function wsjtxReceiving() { var q = wsjtxQso(); return settings.wsjtx.enabled && q.onAir && !q.transmitting; }
function wsjtxStatus() {
  var w = settings.wsjtx, q = wsjtxQso(), up = q.up, on = w.enabled;
  var listen = !on ? '' : w.mode === 'unicast' ? 'unicast 192.168.1.57:' + w.port : w.addr + ':' + w.port;
  return { enabled: on, listen: listen, active: on, client: on ? 'WSJT-X' : '', mode: on ? 'FT8' : '', band: on ? '20M' : '',
    dialHz: on ? 14074000 : 0, transmitting: on && q.transmitting, txEnabled: on && q.txEnabled, onAir: on && q.onAir,
    lastDecodeAgeS: on ? up % 15 : null,
    clients: on ? 1 : 0, decodes: on ? 23 : 0, packets: on ? 140 + up : 0, bad: 0, lastError: '', lastPacketAgeS: on ? 0 : null, logged: 1 };
}

/* ----- router ----- */
function json(obj, status) { return new Response(JSON.stringify(obj), { status: status || 200, headers: { 'Content-Type': 'application/json' } }); }
function route(method, path, body, schema) {
  var m;
  if (method === 'GET') {
    if (path === '/api/settings') return json(masked());
    if (path === '/api/schema') return json(schema);
    if (path === '/api/screens') return json(SCREENS);
    if (path === '/api/status') return json({
      fw: FW, channel: settings.system.updateChannel, uptimeS: Math.floor((Date.now() - t0) / 1000),
      wifi: { ssid: 'HomeNetwork', rssi: -58, ip: '192.168.1.57' }, time: { source: 'ntp', epoch: Math.floor(Date.now() / 1000) },
      screen: currentScreen().id, demo: demo, testPattern: !!testPattern, safeMode: false, feeds: feeds(), wsjtx: wsjtxStatus(), audio: { ok: true, lastError: '' }, heapFree: 142000, heap: { internalFree: 142000, internalLargest: 98304, internalMinFree: 120000, psramFree: 16100000, psramLargest: 15990784, tlsInPsram: true }, selfHealRestarts: 0
    });
    if (path === '/api/frame') return new Response(currentFrame().slice().buffer, { status: 200, headers: { 'Content-Type': 'application/octet-stream' } });
    if (path === '/api/backup') { var b = clone(settings); delete b.system.pagePassword; delete b.logbook.qrzKey; return new Response(JSON.stringify(b, null, 2), { status: 200, headers: { 'Content-Type': 'application/json', 'Content-Disposition': 'attachment; filename=shack-board-settings.json' } }); }
  } else if (method === 'POST') {
    if (path === '/api/settings') { var r = applySettings(body, schema, true); return json({ ok: !r.errors.length, errors: r.errors, settings: masked() }); }
    if (path === '/api/restore') {
      // restore keeps secrets the backup omits; invalid keys are skipped and reported
      var keep = { pw: settings.system.pagePassword, qrz: settings.logbook.qrzKey };
      var r2 = applySettings(body, schema, false);
      settings.system.pagePassword = body && body.system && 'pagePassword' in body.system ? settings.system.pagePassword : keep.pw;
      settings.logbook.qrzKey = body && body.logbook && 'qrzKey' in body.logbook ? settings.logbook.qrzKey : keep.qrz;
      return json({ ok: !r2.errors.length, errors: r2.errors, settings: masked() });
    }
    if ((m = path.match(/^\/api\/screen\/([^/]+)\/show$/))) {
      var id = decodeURIComponent(m[1]), sc = settings.screens.filter(function (s) { return s.id === id; })[0];
      if (!sc) return json({ ok: false, error: 'unknown screen' }, 404);
      showNow = { id: id, since: Date.now(), until: Date.now() + screenMs(id, sc.dwell * 1000) }; return json({ ok: true });
    }
    if (path === '/api/demo') { demo = !!(body && body.on); return json({ ok: true, on: demo }); }
    if (path === '/api/test-pattern') { testPattern = body && body.on ? Date.now() : false; return json({ ok: true, on: !!testPattern }); }
    if (path === '/api/update/check') return json({ started: true });
    if (path === '/api/chime-test') {
      var cv = body && body.volume;
      if (cv !== undefined && cv !== null && !(typeof cv === 'number' && cv % 1 === 0 && cv >= 0 && cv <= 100)) return json({ ok: false, error: 'Volume must be a whole number from 0 to 100.' }, 400);
      if (window.__MOCK_NO_SPEAKER__) return json({ ok: false, error: 'The speaker is not working on this board.' }, 503);
      (window.__MOCK_CHIMES__ = window.__MOCK_CHIMES__ || []).push(cv === undefined ? settings.alerts.volume : cv);
      return json({ ok: true });
    }
    if (path === '/api/reboot') return json({ ok: true });
    if (path === '/api/factory-reset') return body && body.confirm === 'RESET' ? json({ ok: true }) : json({ ok: false, error: 'confirm must be RESET' }, 400);
  }
  return json({ ok: false, error: 'not found' }, 404);
}

window.fetch = function (input, init) {
  var url = typeof input === 'string' ? input : input.url, path;
  try { path = new URL(url, location.href).pathname; } catch (e) { return realFetch(input, init); }
  if (path.indexOf('/api/') !== 0) return realFetch(input, init);
  var method = ((init && init.method) || (typeof input !== 'string' && input.method) || 'GET').toUpperCase();
  var body = null;
  if (init && init.body) { try { body = JSON.parse(init.body); } catch (e) { return Promise.resolve(json({ ok: false, error: 'bad json' }, 400)); } }
  if (api.offline) return new Promise(function (_, rej) { setTimeout(function () { rej(new TypeError('Failed to fetch')); }, 300); });
  return Promise.all([schemaP, framesReady]).then(function (r) {
    var schema = r[0];
    tzList = (schema.station.tz.enum || []).map(function (o) { return o.v || o; });
    return new Promise(function (res) { setTimeout(function () { res(route(method, path, body, schema)); }, 20 + Math.random() * 60); });
  });
};
})();
