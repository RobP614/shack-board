/* W2MXL Shack Board setup page. Vanilla JS, no build step, no network except the board's own /api. */
(function () {
'use strict';

/* ---------- helpers ---------- */
function h(tag, attrs) {
  var e = document.createElement(tag);
  if (attrs) for (var k in attrs) {
    var v = attrs[k];
    if (v == null || v === false) continue;
    if (k === 'class') e.className = v;
    else if (k.slice(0, 2) === 'on') e.addEventListener(k.slice(2), v);
    else if (k === 'text') e.textContent = v;
    else e.setAttribute(k, v === true ? '' : v);
  }
  for (var i = 2; i < arguments.length; i++) {
    var c = arguments[i];
    if (c == null || c === false) continue;
    e.appendChild(typeof c === 'string' ? document.createTextNode(c) : c);
  }
  return e;
}
function $(id) { return document.getElementById(id); }
function clone(o) { return JSON.parse(JSON.stringify(o)); }
function same(a, b) { return JSON.stringify(a) === JSON.stringify(b); }

var toastTimer;
function toast(msg, isErr) {
  var t = $('toast');
  t.textContent = msg;
  t.className = 'toast' + (isErr ? ' err' : '');
  t.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(function () { t.hidden = true; }, isErr ? 7000 : 3500);
}

/* ---------- board connection ---------- */
var fails = 0;
function setReach(ok, why) {
  fails = ok ? 0 : fails + 1;
  var off = fails >= 2;
  $('offline').hidden = !off;
  if (off && why) $('offlineMsg').textContent = why;
  updateNudge();
  volRowUpdate(false);
}
// Returns {ok, status, data}. Throws only when the board cannot be reached.
function api(method, path, body, raw) {
  var opt = { method: method, cache: 'no-store' };
  if (body !== undefined) { opt.headers = { 'Content-Type': 'application/json' }; opt.body = JSON.stringify(body); }
  return fetch(path, opt).then(function (r) {
    if (r.status === 401) toast('This board has a page password, and the board did not accept this change. Close this browser tab, open the board\'s address again, and sign in when the browser asks (user name: admin).', true);
    if (raw) return r.arrayBuffer().then(function (b) { return { ok: r.ok, status: r.status, data: b }; });
    return r.text().then(function (t) {
      var d = null; try { d = t ? JSON.parse(t) : null; } catch (e) { d = null; }
      return { ok: r.ok, status: r.status, data: d, text: t };
    });
  });
}

/* ---------- state ---------- */
var S = { schema: null, settings: null, screens: null, status: null, tab: null, view: null };

/* ---------- chime test (shared by the main-page volume row and the Alerts tab) ---------- */
// Plays the test chime at `vol` (0-100) without saving it. cb(kind): 'ok' | 'nospeaker' | 'unsupported' | 'fail' | 'offline'.
function chimeTest(vol, cb) {
  api('POST', '/api/chime-test', { volume: vol }).then(function (r) {
    cb(r.status === 501 ? 'unsupported' : r.status === 503 ? 'nospeaker' : r.ok ? 'ok' : 'fail');
  }, function () { cb('offline'); });
}
var CHIME_MSG = {
  unsupported: 'The chime is not built into this board yet.',
  nospeaker: 'The speaker is not working. Check that it is plugged into the board.',
  fail: 'The board would not play the chime.',
  offline: 'Could not reach the board.'
};

/* ---------- chime volume row on the main page ---------- */
var volSaving = false, speakerBad = false;
function savedVolume() { var a = S.settings && S.settings.alerts; return a && typeof a.volume === 'number' ? a.volume : 50; }
function volRowUpdate(fromSettings) {
  var row = $('volRow'); if (!row) return;
  var al = S.settings && S.settings.alerts;
  row.hidden = !al || fails >= 2;
  if (!al) return;
  var sl = $('volSlider');
  if (fromSettings && !volSaving && document.activeElement !== sl) { sl.value = savedVolume(); $('volVal').textContent = sl.value; }
  var audioBad = speakerBad || (S.status && S.status.audio && S.status.audio.ok === false);
  var note = $('volNote');
  var msg = audioBad ? 'Speaker not working — check it is plugged in' : al.chime === false ? 'Chimes are off (Alerts tab)' : '';
  note.textContent = msg; note.hidden = !msg; note.className = 'help' + (audioBad ? ' warn' : '');
}
function volRowInit() {
  var sl = $('volSlider'), val = $('volVal');
  sl.addEventListener('input', function () { val.textContent = sl.value; });
  function play() {
    chimeTest(parseInt(sl.value, 10), function (k) {
      if (k === 'ok') { speakerBad = false; volRowUpdate(false); return; }
      if (k === 'nospeaker') { speakerBad = true; volRowUpdate(false); return; }
      toast(CHIME_MSG[k], true);
    });
  }
  sl.addEventListener('change', function () {
    var v = parseInt(sl.value, 10);
    play();
    volSaving = true;
    api('POST', '/api/settings', { alerts: { volume: v } }).then(function (r) {
      volSaving = false;
      var d = r.data;
      if (d && d.settings && !(d.errors || []).length) {
        S.settings = d.settings;
        if (S.view && S.view.external) S.view.external('alerts', 'volume', d.settings.alerts.volume);
        volRowUpdate(true);
        toast('Saved — on the board now');
      } else { toast('Not saved. The board did not accept that volume.', true); }
    }, function () { volSaving = false; toast('Could not reach the board. The volume was not saved.', true); });
  });
  $('volTest').addEventListener('click', play);
}

/* ---------- page password nudge ---------- */
// Shown only while the board is reachable and reports no page password. "Not now" hides it for 30 days.
function nudgeSnoozed() { try { return Number(localStorage.getItem('sb.pwNudgeUntil')) > Date.now(); } catch (e) { return false; } }
function updateNudge() {
  var el = $('pwNudge'); if (!el) return;
  var pw = S.settings && S.settings.system && S.settings.system.pagePassword;
  el.hidden = !(pw === '' && fails < 2 && !nudgeSnoozed());
}
function nudgeSetOne() {
  if (S.tab !== 'system') { showTab('system'); if (S.tab !== 'system') return; }
  var b = $('pwSet'); if (b) b.click();
  var i = $('pwInput') || b; if (i) { i.scrollIntoView({ block: 'center' }); i.focus(); }
}
function nudgeLater(ev) {
  ev.preventDefault();
  try { localStorage.setItem('sb.pwNudgeUntil', String(Date.now() + 30 * 86400000)); } catch (e) {}
  updateNudge();
}
$('pwSetBtn').addEventListener('click', nudgeSetOne);
$('pwLater').addEventListener('click', nudgeLater);

/* ---------- live preview ---------- */
var cv = $('preview'), cx = cv.getContext('2d'), SC = 10;
function drawFrame(buf) {
  var d = new DataView(buf), i, x, y;
  cx.fillStyle = '#000'; cx.fillRect(0, 0, 640, 320);
  var R = SC * 0.42;
  for (y = 0; y < 32; y++) for (x = 0; x < 64; x++) {
    var v = d.getUint16((y * 64 + x) * 2, true);
    var r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); b = (b << 3) | (b >> 2);
    if (r + g + b < 6) { cx.fillStyle = '#0d0d0d'; } else { cx.fillStyle = 'rgb(' + r + ',' + g + ',' + b + ')'; }
    cx.beginPath(); cx.arc(x * SC + SC / 2, y * SC + SC / 2, R, 0, 6.2832); cx.fill();
  }
}
var frameBusy = false;
function framePoll() {
  if (document.hidden || frameBusy) return;
  frameBusy = true;
  api('GET', '/api/frame', undefined, true).then(function (r) {
    frameBusy = false;
    if (r.ok && r.data.byteLength === 4096) { setReach(true); drawFrame(r.data); } else setReach(false);
  }, function () { frameBusy = false; setReach(false, 'Check that it is plugged in and on your Wi-Fi. Trying again every few seconds.'); });
}
setInterval(framePoll, 500);

/* ---------- status line ---------- */
var statusListeners = [];
function screenTitle(id) {
  var s = (S.screens || []).filter(function (x) { return x.id === id; })[0];
  return s ? s.title : id;
}
function signalWord(rssi) { return rssi > -60 ? 'strong' : rssi > -75 ? 'good' : 'weak'; }
function renderStatusLine() {
  var st = S.status, el = $('statusLine');
  if (!st) return;
  var bits = [];
  var w = st.wifi || {};
  bits.push(h('span', null, 'Wi-Fi: ', h('b', null, w.ssid ? w.ssid + ' (' + signalWord(w.rssi) + ')' : 'not connected')));
  var src = st.time && st.time.source;
  bits.push(h('span', null, 'Time: ', h('b', null, src === 'ntp' ? 'from the internet' : src === 'rtc' ? 'from the clock chip' : 'not set yet')));
  bits.push(h('span', null, 'Software: ', h('b', null, 'v' + st.fw + (st.channel === 'beta' ? ' beta' : ''))));
  bits.push(h('span', null, 'Showing: ', h('b', null, screenTitle(st.screen))));
  feedBits(st.feeds).forEach(function (b) { bits.push(b); });
  var wj = st.wsjtx;
  if (wj && wj.active) bits.push(h('span', null, 'WSJT-X: ', h('b', null, wsjtxWords(wj))));
  if (st.demo) bits.push(h('span', { class: 'warn' }, 'Demo mode is on'));
  var relayNote = Object.keys(st.feeds || {}).some(function (k) { return /relay/.test((st.feeds[k] || {}).err || ''); });
  if (st.safeMode) bits.push(h('span', { class: 'warn' }, 'Safe mode (the board had trouble starting)'));
  el.textContent = '';
  bits.forEach(function (b, i) { if (i) el.appendChild(document.createTextNode('  ·  ')); el.appendChild(b); });
  if (relayNote) el.appendChild(h('span', { class: 'relaynote' }, 'The relay is a small internet service run for this board that collects the weather, band and spot data and sends the board a short summary (System tab, Where the data comes from).'));
}
// One bit per feed that is switched on, e.g. "Weather: 4 min old". Feeds the settings turned off are left out.
var FEED_NAMES = { wx: 'Weather', alerts: 'Alerts', bands: 'Bands', space: 'Space weather', pota: 'POTA', dx: 'DX' };
function ageWords(s) { return s < 90 ? 'just now' : s < 5400 ? Math.round(s / 60) + ' min old' : s < 172800 ? Math.round(s / 3600) + ' h old' : Math.round(s / 86400) + ' days old'; }
function feedBits(feeds) {
  var out = [];
  Object.keys(FEED_NAMES).forEach(function (k) {
    var f = feeds && feeds[k];
    if (!f || f.err === 'turned off') return;
    var have = typeof f.ageS === 'number', txt = have ? ageWords(f.ageS) : (f.err || 'no data yet');
    if (f.stale) txt += ' (source is late)';
    if (f.ok && typeof f.fresh === 'number') txt = f.fresh + (f.fresh === 1 ? ' spot, ' : ' spots, ') + txt;   // POTA / DX
    if (!f.ok && f.err && have) txt += ' (' + f.err + ')';
    out.push(h('span', { class: f.ok ? null : 'warn' }, FEED_NAMES[k] + ': ', h('b', null, txt)));
  });
  return out;
}
function statusPoll() {
  return api('GET', '/api/status').then(function (r) {
    if (r.ok && r.data) { setReach(true); S.status = r.data; renderStatusLine(); volRowUpdate(false); statusListeners.forEach(function (f) { f(r.data); }); }
    else setReach(false);
  }, function () { setReach(false, 'Check that it is plugged in and on your Wi-Fi. Trying again every few seconds.'); });
}
setInterval(function () { if (!document.hidden) statusPoll(); }, 5000);
document.addEventListener('visibilitychange', function () { if (!document.hidden) { framePoll(); statusPoll(); } });

/* ---------- field controls (one per schema type; override per key in KEY_CONTROLS) ---------- */
// A control gets ctx {def, key, value, set(v), err(msg)} and returns a DOM node.
function listEditor(ctx) {
  var def = ctx.def, items = (ctx.value || []).slice(), box = h('div', { class: 'list' });
  var upper = def.type === 'calls' || def.upper, keep = def.type === 'calls' ? /[^A-Z0-9\/]/g : def.charset ? new RegExp('[^' + def.charset + ']', 'g') : /[^A-Z0-9]/g;
  function commit() { ctx.set(items.filter(function (x) { return x !== ''; }).slice()); }
  function draw() {
    box.textContent = '';
    items.forEach(function (v, i) {
      var inp = h('input', { type: 'text', value: v, maxlength: def.itemMaxLen, placeholder: def.placeholder, autocapitalize: upper ? 'characters' : 'sentences', autocomplete: 'off', 'aria-label': def.label + ' ' + (i + 1) });
      inp.addEventListener('input', function () { if (upper) { var p = inp.selectionStart; inp.value = inp.value.toUpperCase().replace(keep, ''); try { inp.setSelectionRange(p, p); } catch (e) {} } items[i] = inp.value; commit(); });
      box.appendChild(h('div', { class: 'item' }, inp,
        h('button', { class: 'btn small danger', type: 'button', 'aria-label': 'Remove', onclick: function () { items.splice(i, 1); commit(); draw(); } }, 'Remove')));
    });
    if (items.length < (def.maxItems || 99))
      box.appendChild(h('button', { class: 'btn', type: 'button', onclick: function () { items.push(''); draw(); var l = box.querySelectorAll('input'); l[l.length - 1].focus(); } }, def.addLabel || (upper ? '+ Add a call sign' : '+ Add a message')));
    else box.appendChild(h('p', { class: 'note' }, 'That is the most you can have (' + def.maxItems + ').'));
  }
  draw();
  return box;
}
function segmented(ctx, opts) {
  var wrap = h('div', { class: 'seg', role: 'group' });
  function draw() {
    wrap.textContent = '';
    opts.forEach(function (o) {
      wrap.appendChild(h('button', { type: 'button', 'aria-pressed': ctx.value === o.v ? 'true' : 'false', onclick: function () { ctx.set(o.v); ctx.value = o.v; draw(); } }, o.l));
    });
    ((ctx.def && ctx.def.soon) || []).forEach(function (l) { wrap.appendChild(h('button', { type: 'button', disabled: true, 'aria-pressed': 'false' }, l + ' (coming later)')); });
  }
  draw();
  return wrap;
}
function enumOpts(def) { return (def.enum || []).map(function (o) { return typeof o === 'string' ? { v: o, l: o } : o; }); }

var TYPE_CONTROLS = {
  string: function (c) {
    var d = c.def;
    var inp = h('input', { type: 'text', value: c.value || '', maxlength: d.maxLen, placeholder: d.placeholder, autocomplete: 'off', autocapitalize: d.upper ? 'characters' : 'off', autocorrect: 'off', spellcheck: 'false', id: 'f_' + c.key });
    inp.addEventListener('input', function () {
      if (d.upper) inp.value = inp.value.toUpperCase();
      if (d.lower) inp.value = inp.value.toLowerCase();
      c.set(inp.value);
    });
    return inp;
  },
  bool: function (c) {
    var cb = h('input', { type: 'checkbox', id: 'f_' + c.key });
    cb.checked = !!c.value;
    var txt = h('span', { class: 'on', text: cb.checked ? 'On' : 'Off' });
    cb.addEventListener('change', function () { txt.textContent = cb.checked ? 'On' : 'Off'; c.set(cb.checked); });
    return h('label', { class: 'switch' }, cb, h('span', { class: 'track' }), txt);
  },
  int: function (c) {
    var d = c.def, max = d.cap || d.max;
    if (d.slider) {
      var rng = h('input', { type: 'range', min: d.min, max: max, step: 1, value: c.value, id: 'f_' + c.key });
      var out = h('span', { class: 'rangeval', text: String(c.value) });
      rng.addEventListener('input', function () { out.textContent = rng.value; c.set(parseInt(rng.value, 10)); });
      return h('div', null, h('div', { class: 'row nowrap' }, h('div', { class: 'grow' }, rng), out),
        d.lowLabel ? h('div', { class: 'rangelab' }, h('span', null, d.lowLabel), h('span', null, d.highLabel)) : null);
    }
    var n = h('input', { type: 'number', inputmode: 'numeric', min: d.min, max: d.max, value: c.value, id: 'f_' + c.key });
    n.addEventListener('input', function () { c.set(n.value === '' ? '' : parseInt(n.value, 10)); });
    return n;
  },
  enum: function (c) {
    var o = enumOpts(c.def);
    if (o.length <= 3 || c.def.soon) return segmented(c, o);
    var sel = h('select', { id: 'f_' + c.key });
    o.forEach(function (x) { var op = h('option', { value: x.v, text: x.l }); if (x.v === c.value) op.selected = true; sel.appendChild(op); });
    sel.addEventListener('change', function () { c.set(sel.value); });
    return sel;
  },
  date: function (c) { var i = h('input', { type: 'date', value: c.value || '', id: 'f_' + c.key }); i.addEventListener('input', function () { c.set(i.value); }); return i; },
  time: function (c) { var i = h('input', { type: 'time', value: c.value || '', id: 'f_' + c.key }); i.addEventListener('input', function () { c.set(i.value); }); return i; },
  calls: listEditor,
  strings: listEditor,
  utcdatetime: function (c) {
    var inp = h('input', { type: 'text', value: c.value || '', maxlength: 17, placeholder: c.def.placeholder, autocomplete: 'off', autocapitalize: 'characters', autocorrect: 'off', spellcheck: 'false', id: 'f_' + c.key });
    inp.addEventListener('input', function () { inp.value = inp.value.toUpperCase(); c.set(inp.value); });
    return inp;
  },
  multi: function (c) {
    // Tap-to-toggle choices (bands, modes). The value is the list of chosen values, in the schema's order.
    var wrap = h('div', { class: 'chips', role: 'group', 'aria-label': c.def.label }), opts = enumOpts(c.def), on = (c.value || []).slice();
    function draw() {
      wrap.textContent = '';
      opts.forEach(function (o) {
        var sel = on.indexOf(o.v) >= 0;
        wrap.appendChild(h('button', { type: 'button', class: 'chip-btn', 'aria-pressed': sel ? 'true' : 'false', onclick: function () {
          on = opts.map(function (x) { return x.v; }).filter(function (v) { return v === o.v ? !sel : on.indexOf(v) >= 0; });
          c.set(on.slice()); draw();
        } }, o.l));
      });
    }
    draw();
    return wrap;
  },
  table: function (c) {
    // An editable table: one card per row, with Add / Remove. Each cell is the control for its column's type.
    var def = c.def, cols = Object.keys(def.columns), rows = clone(c.value || []), box = h('div', { class: 'table' });
    function commit() { c.set(clone(rows)); }
    function blank() { var r = {}; cols.forEach(function (k) { r[k] = clone(def.columns[k].default); }); return r; }
    function draw() {
      box.textContent = '';
      rows.forEach(function (row, i) {
        var card = h('div', { class: 'rowcard' });
        card.appendChild(h('div', { class: 'row nowrap' }, h('b', { class: 'grow' }, (def.itemLabel || 'Row') + ' ' + (i + 1)),
          h('button', { class: 'btn small danger', type: 'button', 'aria-label': 'Remove ' + (def.itemLabel || 'row') + ' ' + (i + 1), onclick: function () { rows.splice(i, 1); commit(); draw(); } }, 'Remove')));
        cols.forEach(function (k) {
          var cd = def.columns[k], key = c.key + '_' + i + '_' + k;
          var ctl = (TYPE_CONTROLS[cd.type] || TYPE_CONTROLS.string)({ def: cd, key: key, value: row[k], orig: row[k], set: function (v) { row[k] = v; commit(); } });
          var segLike = cd.type === 'bool' || (cd.type === 'enum' && enumOpts(cd).length <= 3);
          card.appendChild(h('div', { class: 'cell' }, segLike ? h('div', { class: 'lbl small' }, cd.label) : h('label', { for: 'f_' + key }, cd.label), ctl));
        });
        box.appendChild(card);
      });
      if (rows.length < (def.maxItems || 99))
        box.appendChild(h('button', { class: 'btn', type: 'button', onclick: function () { rows.push(blank()); commit(); draw(); var l = box.querySelectorAll('.rowcard:last-of-type input[type=text]'); if (l.length) l[0].focus(); } }, def.addLabel || '+ Add'));
      else box.appendChild(h('p', { class: 'note' }, 'That is the most you can have (' + def.maxItems + ').'));
    }
    draw();
    return box;
  },
  secret: function (c) {
    // Write-only. The board only ever says "set" or "". Sending "set" back keeps the old one.
    var box = h('div', { class: 'stack' });
    function draw() {
      box.textContent = '';
      var isSet = c.value === 'set';
      if (isSet) {
        box.appendChild(h('div', { class: 'row' }, h('b', null, 'A password is set'),
          h('button', { class: 'btn small', type: 'button', onclick: function () { edit(); } }, 'Change'),
          h('button', { class: 'btn small danger', type: 'button', onclick: function () { c.set(''); c.value = ''; draw(); } }, 'Remove')));
      } else if (c.value === '') {
        box.appendChild(h('div', { class: 'row' }, h('b', null, 'No password'), h('button', { class: 'btn small', type: 'button', id: 'pwSet', onclick: edit }, 'Set a password')));
      }
    }
    function edit() {
      box.textContent = '';
      var inp = h('input', { type: 'password', id: 'pwInput', maxlength: c.def.maxLen, autocomplete: 'new-password', placeholder: 'Type the new password' });
      inp.addEventListener('input', function () { c.set(inp.value === '' ? c.orig : inp.value); });
      box.appendChild(inp);
      box.appendChild(h('button', { class: 'btn small', type: 'button', onclick: function () { c.set(c.orig); c.value = c.orig; draw(); } }, 'Cancel'));
      inp.focus();
    }
    draw();
    return box;
  }
};
// Custom control for one specific field, e.g. KEY_CONTROLS['station.tz'] = function (ctx) {...}
var KEY_CONTROLS = {};

/* ---------- generic form tab ---------- */
// A tab is one entry here. kind 'form' builds from /api/schema; others have their own render().
function FormView(tab) {
  var self = this;
  var section = tab.section;
  var sdef = S.schema[section] || {};
  var base = clone(S.settings[section] || {});
  var values = clone(base);
  var errs = {};
  var root = h('div');
  var fieldEls = {};
  var saveBtn, note, general;
  self.dirty = function () { return !same(values, base); };
  self.root = root;

  // Another part of the page saved `key` (the main-page volume row): follow it, but never overwrite an unsaved edit of that field.
  self.external = function (sec, key, v) {
    if (sec !== section || !(key in base)) return;
    var untouched = same(values[key], base[key]);
    base[key] = v;
    if (untouched) { values[key] = v; rebuild(); }
    markDirty();
  };

  // tab.anyDirty / tab.onDirty: set by CombinedView, whose parts share one Save button and one note.
  function refreshNote() { if (saveBtn) note.textContent = (tab.anyDirty ? tab.anyDirty() : self.dirty()) ? 'You have changes that are not saved yet.' : ''; }
  self.refreshNote = refreshNote;
  function markDirty() { refreshNote(); updateDot(); if (tab.onDirty) tab.onDirty(); }

  function field(key) {
    var d = sdef[key];
    var ctx = {
      def: d, key: key, value: values[key], orig: base[key],
      set: function (v) { values[key] = v; delete errs[key]; setErr(key, ''); markDirty(); }
    };
    var ctl = (KEY_CONTROLS[section + '.' + key] || TYPE_CONTROLS[d.type] || TYPE_CONTROLS.string)(ctx);
    var multi = d.type === 'calls' || d.type === 'strings' || d.type === 'secret' || d.type === 'multi' || d.type === 'table' || (d.type === 'enum' && (enumOpts(d).length <= 3 || d.soon)) || d.type === 'bool';
    var wrap = h('div', { class: 'field', 'data-key': key },
      multi ? h('div', { class: 'lbl' }, d.label) : h('label', { for: 'f_' + key }, d.label),
      d.help ? h('p', { class: 'help' }, d.help) : null,
      ctl, h('div', { class: 'err', role: 'alert' }));
    fieldEls[key] = wrap;
    return wrap;
  }
  function setErr(key, msg) {
    var w = fieldEls[key];
    if (!w) return false;
    w.querySelector('.err').textContent = msg;
    w.classList.toggle('bad', !!msg);
    return true;
  }
  function showErrors(list) {
    var first = null, other = [];
    Object.keys(fieldEls).forEach(function (k) { setErr(k, ''); });
    list.forEach(function (e) {
      var k = String(e.key).split('.').pop();
      if (setErr(k, e.msg)) { errs[k] = e.msg; if (!first) first = fieldEls[k]; } else other.push(e.key + ': ' + e.msg);
    });
    general.textContent = other.join('  ');
    if (first) first.scrollIntoView({ block: 'center', behavior: 'smooth' });
  }
  // The board's reply to a save (d.settings, and `errors` for this section): take its values, mark the problems.
  function applyReply(d, errors) {
    if (d.settings) {
      S.settings = d.settings; updateNudge(); volRowUpdate(true);
      base = clone(d.settings[section] || {});
      // keep what was typed for fields with problems, take the board's value for the rest
      Object.keys(base).forEach(function (k) { if (!errors.some(function (e) { return String(e.key).split('.').pop() === k; })) values[k] = clone(base[k]); });
    }
    showErrors(errors);
    if (!errors.length) rebuild();
    markDirty();
    if (S.settings.station) $('callTitle').textContent = S.settings.station.call || '';
  }
  self.section = section;
  self.payload = function () { return clone(values); };
  self.applyReply = applyReply;
  function busy(b) { saveBtn.disabled = b; saveBtn.textContent = b ? 'Saving...' : 'Save'; }
  self.busy = busy;
  function save() {
    if (tab.sharedSave) { tab.sharedSave(); return; }
    var body = {}; body[section] = clone(values);
    busy(true);
    api('POST', '/api/settings', body).then(function (r) {
      busy(false);
      var d = r.data;
      if (!d) { toast('The board did not understand that. Nothing was saved.', true); return; }
      var errors = d.errors || [];
      applyReply(d, errors);
      if (errors.length) toast('Not saved. Please fix the items marked in red.', true);
      else toast('Saved — on the board now');
    }, function () { busy(false); toast('Could not reach the board. Nothing was saved. Try again.', true); });
  }
  function rebuild() { // redraw controls after a successful save (e.g. secret shows "set")
    var old = root, parent = old.parentNode;
    build();
    if (parent) parent.replaceChild(root, old);
  }
  function build() {
    root = h('div'); self.root = root; fieldEls = {};
    general = h('div', { class: 'err', role: 'alert' });
    note = h('span', { class: 'dirtynote' });
    saveBtn = h('button', { class: 'btn primary', type: 'button', onclick: save }, 'Save');
    var bar = h('div', { class: 'savebar' }, saveBtn, note);
    var lctx = { field: field, bar: tab.noBar ? null : bar, general: general, root: root, section: section, values: values };
    var nodes = tab.layout ? tab.layout(lctx) : Object.keys(sdef).filter(function (k) { return !sdef[k].hidden; }).map(field).concat([general, bar]);
    nodes.forEach(function (n) { root.appendChild(n); });
    return root;
  }
  build();
}

/* ---------- a tab made of several form sections, with one Save button (the last part's) for all of them ---------- */
function CombinedView(tab) {
  var self = this, root = h('div'), parts = [];
  function anyDirty() { return parts.some(function (v) { return v.dirty(); }); }
  function onDirty() { parts.forEach(function (v) { v.refreshNote(); }); }
  function sharedSave() {
    var body = {}, last = parts[parts.length - 1];
    parts.forEach(function (v) { body[v.section] = v.payload(); });
    last.busy(true);
    api('POST', '/api/settings', body).then(function (r) {
      last.busy(false);
      var d = r.data;
      if (!d) { toast('The board did not understand that. Nothing was saved.', true); return; }
      var errors = d.errors || [], mine = function (v) {
        return errors.filter(function (e) {
          var sec = String(e.key).split('.')[0];
          return sec === v.section || (v === last && !parts.some(function (o) { return o.section === sec; }));
        });
      };
      parts.forEach(function (v) { v.applyReply(d, mine(v)); });
      if (errors.length) toast('Not saved. Please fix the items marked in red.', true);
      else toast('Saved — on the board now');
    }, function () { last.busy(false); toast('Could not reach the board. Nothing was saved. Try again.', true); });
  }
  parts = tab.parts.map(function (p, i) {
    var t = Object.assign({}, p, { anyDirty: anyDirty, onDirty: onDirty, sharedSave: sharedSave, noBar: i < tab.parts.length - 1 });
    return new FormView(t);
  });
  parts.forEach(function (v) { root.appendChild(v.root); });
  self.root = root;
  self.dirty = anyDirty;
}

/* ---------- Screens tab ---------- */
function ScreensView() {
  var self = this;
  var sd = S.schema.screens || {};
  function merge() {
    var saved = clone(S.settings.screens || []), meta = S.screens || [];
    var rows = saved.map(function (s) { return Object.assign({ options: {} }, s); });
    meta.forEach(function (m) { if (!rows.some(function (r) { return r.id === m.id; })) rows.push({ id: m.id, enabled: true, order: rows.length, dwell: m.defaultDwell || 8, options: {} }); });
    rows.sort(function (a, b) { return (grp(a.id) - grp(b.id)) || (a.order - b.order); });
    rows.forEach(function (r, i) { r.order = i; });
    return rows;
  }
  // the board's group for a screen (it goes through the groups in this order); unknown ids last
  function grp(id) { var m = (S.screens || []).filter(function (x) { return x.id === id; })[0]; return m && typeof m.group === 'number' ? m.group : 99; }
  var base = merge(), rows = clone(base);
  var root = h('div'), list = h('div'), saveBtn, note;
  self.root = root;
  self.dirty = function () { return !same(rows, base); };
  function meta(id) { return (S.screens || []).filter(function (m) { return m.id === id; })[0]; }
  function mark() { note.textContent = self.dirty() ? 'You have changes that are not saved yet.' : ''; updateDot(); }
  function move(i, d) { var j = i + d; if (j < 0 || j >= rows.length || grp(rows[j].id) !== grp(rows[i].id)) return; var t = rows[i]; rows[i] = rows[j]; rows[j] = t; rows.forEach(function (r, k) { r.order = k; }); draw(); mark(); }
  function draw() {
    list.textContent = '';
    var lastGroup = null;
    rows.forEach(function (r, i) {
      var m = meta(r.id);
      if (!m) return; // unknown ids are kept in the file but not shown
      if (m.group !== lastGroup) { lastGroup = m.group; list.appendChild(h('h2', { class: 'group' }, m.groupTitle || 'Other')); }
      var first = i === 0 || grp(rows[i - 1].id) !== grp(r.id), last = i === rows.length - 1 || grp(rows[i + 1].id) !== grp(r.id);
      var cb = h('input', { type: 'checkbox', id: 'en_' + r.id }); cb.checked = r.enabled;
      var onTxt = h('span', { class: 'on', text: r.enabled ? 'In rotation' : 'Skipped' });
      var card = h('div', { class: 'screen' + (r.enabled ? '' : ' off') });
      cb.addEventListener('change', function () { r.enabled = cb.checked; onTxt.textContent = r.enabled ? 'In rotation' : 'Skipped'; card.classList.toggle('off', !r.enabled); mark(); });
      var dw = h('input', { type: 'number', inputmode: 'numeric', min: 3, max: 120, value: r.dwell, 'aria-label': 'Seconds for ' + m.title });
      function setDwell(v) { v = Math.max(sd.dwell ? sd.dwell.min : 3, Math.min(sd.dwell ? sd.dwell.max : 120, v)); r.dwell = v; dw.value = v; mark(); }
      dw.addEventListener('change', function () { var v = parseInt(dw.value, 10); setDwell(isNaN(v) ? r.dwell : v); });
      card.appendChild(h('div', { class: 'row nowrap' },
        h('div', { class: 'grow' }, h('h3', null, m.title), h('div', { class: 'meta' }, m.available === false ? 'No fresh data right now, so it is skipped' : (m.tier === 1 ? 'Alert screen' : m.tier === 2 ? 'Live screen' : m.interrupts ? 'Regular screen; comes up at once when there is something new' : 'Regular screen'))),
        h('button', { class: 'btn small', type: 'button', 'aria-label': 'Move ' + m.title + ' up', disabled: first, onclick: function () { move(i, -1); } }, '▲'),
        h('button', { class: 'btn small', type: 'button', 'aria-label': 'Move ' + m.title + ' down', disabled: last, onclick: function () { move(i, 1); } }, '▼')));
      card.appendChild(h('div', { class: 'row', style: 'margin-top:10px;justify-content:space-between' },
        h('label', { class: 'switch' }, cb, h('span', { class: 'track' }), onTxt),
        h('div', { class: 'stepper' }, h('span', { class: 'note' }, 'Seconds'),
          h('button', { class: 'btn small', type: 'button', 'aria-label': 'Fewer seconds', onclick: function () { setDwell(r.dwell - 1); } }, '−'), dw,
          h('button', { class: 'btn small', type: 'button', 'aria-label': 'More seconds', onclick: function () { setDwell(r.dwell + 1); } }, '+'))));
      card.appendChild(h('div', { style: 'margin-top:10px' }, h('button', { class: 'btn', type: 'button', onclick: function (ev) {
        var b = ev.currentTarget; b.disabled = true;
        api('POST', '/api/screen/' + encodeURIComponent(r.id) + '/show', {}).then(function (x) { b.disabled = false; if (x.ok) { toast('Showing "' + m.title + '" on the board now'); statusPoll(); } else toast('The board could not show that screen.', true); }, function () { b.disabled = false; toast('Could not reach the board.', true); });
      } }, 'Show on board now')));
      list.appendChild(card);
    });
  }
  function save() {
    rows.forEach(function (r, i) { r.order = i; });
    saveBtn.disabled = true; saveBtn.textContent = 'Saving...';
    api('POST', '/api/settings', { screens: clone(rows) }).then(function (r) {
      saveBtn.disabled = false; saveBtn.textContent = 'Save';
      var d = r.data;
      if (!d) { toast('The board did not understand that. Nothing was saved.', true); return; }
      if (d.errors && d.errors.length) { toast('Not saved: ' + d.errors.map(function (e) { return e.msg; }).join(' '), true); return; }
      if (d.settings) S.settings = d.settings;
      updateNudge();
      base = merge(); rows = clone(base); draw(); mark();
      toast('Saved — on the board now');
    }, function () { saveBtn.disabled = false; saveBtn.textContent = 'Save'; toast('Could not reach the board. Nothing was saved. Try again.', true); });
  }
  saveBtn = h('button', { class: 'btn primary', type: 'button', onclick: save }, 'Save');
  note = h('span', { class: 'dirtynote' });
  root.appendChild(h('p', { class: 'help' }, 'These are the screens the board goes through, in this order: the Station screens first, then Weather and sky, Radio conditions, On the air (WSJT-X), and Spots and events. Use the arrows to move a screen up or down within its group. Switch a screen off to skip it. Alert screens come up over the others when something happens; they are in the list so that you can switch them off or change their seconds. "Show on board now" lets you look at one right away. To keep the screen that is on the panel, press the button labelled BOOT on the controller board twice quickly (the second press within 0.4 seconds of letting go of the first). The panel shows PINNED for 2 seconds and then keeps that screen for up to 1 hour. Alerts still come up over it, and the pinned screen comes back after them. Press BOOT twice quickly again to go back to the rotation (the panel shows UNPINNED). The pin also ends when the screen has nothing left to show.'));
  root.appendChild(list);
  root.appendChild(h('div', { class: 'savebar' }, saveBtn, note));
  draw();
}

/* ---------- System tab ---------- */
function systemLayout(L) {
  var st = S.status || {};
  L.bar.classList.add('static');
  var fw = h('dd', { id: 'sysFw' }), ch = h('dd', { id: 'sysCh' }), addrName = h('dd'), addrIp = h('dd');
  function paint(s) {
    fw.textContent = 'v' + (s.fw || '?'); ch.textContent = s.channel === 'beta' ? 'Beta (test versions)' : 'Stable';
    addrName.textContent = 'http://' + ((S.settings.station && S.settings.station.hostname) || 'w2mxl') + '.local';
    addrIp.textContent = (s.wifi && s.wifi.ip) ? 'http://' + s.wifi.ip : 'not connected';
  }
  paint(st);
  var cb = function (s) { if (fw.isConnected) paint(s); else statusListeners.splice(statusListeners.indexOf(cb), 1); };
  statusListeners.push(cb);

  function toggleBtn(label, path, key) {
    var on = !!st[key], b = h('button', { class: 'btn', type: 'button' });
    function paintB() { b.textContent = label + ': ' + (on ? 'ON \u2014 tap to turn off' : 'off \u2014 tap to turn on'); b.className = 'btn' + (on ? ' primary' : ''); }
    paintB();
    b.addEventListener('click', function () {
      b.disabled = true;
      api('POST', path, { on: !on }).then(function (r) { b.disabled = false; if (r.ok) { on = !on; paintB(); statusPoll(); } else toast('The board would not do that.', true); }, function () { b.disabled = false; toast('Could not reach the board.', true); });
    });
    var f = function (s) { if (!b.isConnected) { statusListeners.splice(statusListeners.indexOf(f), 1); return; } if (typeof s[key] === 'boolean' && s[key] !== on) { on = s[key]; paintB(); } };
    statusListeners.push(f);
    return b;
  }
  function download() {
    api('GET', '/api/backup').then(function (r) {
      if (!r.ok) { toast('Could not get the backup.', true); return; }
      var a = h('a', { href: URL.createObjectURL(new Blob([r.text], { type: 'application/json' })), download: 'shack-board-settings.json' });
      document.body.appendChild(a); a.click(); a.remove();
      toast('Backup saved to your downloads. The page password is not included.');
    }, function () { toast('Could not reach the board.', true); });
  }
  var file = h('input', { type: 'file', accept: '.json,application/json', hidden: true });
  file.addEventListener('change', function () {
    var f = file.files[0]; if (!f) return;
    if (!confirm('Replace the board settings with the ones in "' + f.name + '"?')) { file.value = ''; return; }
    var rd = new FileReader();
    rd.onload = function () {
      var obj; try { obj = JSON.parse(rd.result); } catch (e) { toast('That file is not a settings backup.', true); return; }
      api('POST', '/api/restore', obj).then(function (r) {
        var d = r.data || {};
        if (d.errors && d.errors.length) toast('Restored, but ' + d.errors.length + ' item(s) were not valid and were left alone.', true);
        else if (r.ok) toast('Settings restored — on the board now');
        else toast('The board did not accept that file.', true);
        reloadAll();
      }, function () { toast('Could not reach the board.', true); });
    };
    rd.readAsText(f); file.value = '';
  });
  var resetIn = h('input', { type: 'text', placeholder: 'Type RESET', autocomplete: 'off', autocapitalize: 'characters' });
  var resetBtn = h('button', { class: 'btn danger', type: 'button', disabled: true, onclick: function () {
    api('POST', '/api/factory-reset', { confirm: 'RESET' }).then(function () { toast('Erasing and restarting. The board will start its Wi-Fi setup again.'); }, function () { toast('Could not reach the board.', true); });
  } }, 'Erase everything and restart');
  resetIn.addEventListener('input', function () { resetBtn.disabled = resetIn.value.trim() !== 'RESET'; });

  return [
    h('h2', null, "This board's address"),
    h('div', { class: 'field' }, h('dl', { class: 'kv' }, h('dt', null, 'Name'), addrName, h('dt', null, 'IP address'), addrIp),
      h('p', { class: 'help' }, 'Either address opens this page from a phone or computer on the same Wi-Fi network as the board. The panel shows both for 10 seconds after the board connects to Wi-Fi at power-on. To show them again, press the button labelled BOOT on the controller board once and let go within 1 second. They come up 0.4 seconds after you let go (a second press in that time pins the screen instead; see the Screens tab). The name is set on the Station tab (Board name on my network).')),
    h('h2', null, 'Where the data comes from'),
    h('div', { class: 'field' }, h('p', { class: 'help' }, 'Weather, severe weather alerts, band conditions, space weather, and POTA and DX spots come through the relay: a small internet service run for this board. It collects the public feeds and sends the board a short summary. The board sends the relay only what those feeds need: its location rounded to two decimal places (about 1 km), the units, the spot bands and modes, whether to hide skimmer spots, the parks and country prefixes to watch for on the Spots tab, and the Stations to watch on the WSJT-X tab. To check for software updates it also sends the update type and its software version; the update file itself comes from GitHub. It does not send your call sign, your QSO total or the page password. WSJT-X decodes and logged contacts are not sent anywhere.')),
    h('h2', null, 'Software'),
    h('div', { class: 'field' }, h('dl', { class: 'kv' }, h('dt', null, 'Version'), fw, h('dt', null, 'Update type'), ch),
      h('p', { class: 'help' }, 'Check for update now looks at once for a newer version of the type chosen under Software updates. If there is one, the board downloads it, shows UPDATING on the panel, and restarts with the new version. If the new version does not show a screen and reach the relay within 20 minutes, the board goes back to the version before it.'),
      h('button', { class: 'btn', type: 'button', onclick: function (ev) {
        var b = ev.currentTarget; b.disabled = true;
        api('POST', '/api/update/check', {}).then(function () { b.disabled = false; toast('Checking for a new version. If there is one, the board installs it and restarts.'); }, function () { b.disabled = false; toast('Could not reach the board.', true); });
      } }, 'Check for update now')),
    L.field('updateChannel'),
    h('h2', null, 'Page password'),
    L.field('pagePassword'),
    L.general, L.bar,
    h('h2', null, 'Tools'),
    h('div', { class: 'field stack' },
      h('div', { class: 'lbl' }, 'Back up your settings'),
      h('p', { class: 'help' }, 'Saves all your settings to a file on this phone or computer. The file also holds your QSO total, including the contacts WSJT-X added. Restoring the file sets Your QSO total today (Logbook tab) to that number. The page password is not included.'),
      h('button', { class: 'btn', type: 'button', onclick: download }, 'Download backup'),
      h('button', { class: 'btn', type: 'button', onclick: function () { file.click(); } }, 'Restore from a backup file'), file),
    h('div', { class: 'field stack' },
      h('div', { class: 'lbl' }, 'Checks'),
      h('p', { class: 'help' }, 'Demo mode shows every screen in turn with sample data in place of your own. The test pattern shows a fixed picture for checking the panel: a green dot in the top-left corner and a blue one in the top-right, thin and thick line samples, small text, and color bars along the bottom (from the left: red, green, blue, white, amber, yellow, teal, navy). Each one stays on until you tap its button again, use Show on board now on the Screens tab, or restart the board.'),
      toggleBtn('Demo mode', '/api/demo', 'demo'), toggleBtn('Test pattern', '/api/test-pattern', 'testPattern')),
    h('div', { class: 'field stack' },
      h('div', { class: 'lbl' }, 'Restart'),
      h('p', { class: 'help' }, 'Restarts the board. Your settings are kept. It takes about 30 seconds.'),
      h('button', { class: 'btn', type: 'button', onclick: function () {
        if (!confirm('Restart the board now?')) return;
        api('POST', '/api/reboot', {}).then(function () { toast('Restarting. This page will reconnect by itself.'); }, function () { toast('Could not reach the board.', true); });
      } }, 'Restart the board')),
    h('div', { class: 'field stack' },
      h('div', { class: 'lbl' }, 'Factory reset'),
      h('p', { class: 'help' }, 'Erases all your settings and the saved Wi-Fi, then restarts. You will have to set the board up again from the start. To go ahead, type RESET in capital letters. To change only the Wi-Fi network (for example after a new router), there are two ways that keep all settings: hold down BOOT for 5 seconds (this also clears the page password), or turn the board off and on 3 times in a row, leaving it on each time until the panel lights up and turning it off within 10 seconds of turning it on. On the third time the panel shows WIFI RESET, POWERED ON, 3 TIMES for 3 seconds; the board then forgets its saved Wi-Fi network (the page password is kept) and restarts in Wi-Fi setup. Each power-on counts when the board stays on for at least 2 seconds and is turned off again before 10 seconds. Staying on for 10 seconds or more starts the count again from zero, and so does a restart for an update or a restart the board does by itself. If a network chosen in Wi-Fi setup does not connect (for example the password was mistyped, or the network is 5 GHz only; the board uses 2.4 GHz), the board keeps it saved and Wi-Fi setup stays open. After a restart, the board tries that network and opens Wi-Fi setup again if it has not connected 2 minutes after the start. The panel then shows WIFI FAILED, CHECK THE, PASSWORD before the Wi-Fi setup pages. When no phone or computer has been joined to W2MXL-BOARD for 5 minutes, or 15 minutes after Wi-Fi setup opened, the board closes Wi-Fi setup, tries the saved network again for 2 minutes, and repeats this until the network connects. Once a network has connected, the board does not open Wi-Fi setup for it again: if it drops (a router restart or a power cut), the board keeps trying it.'),
      resetIn, resetBtn)
  ];
}

/* ---------- Location tab ---------- */
// Middle of a Maidenhead grid square (same math as core/astro gridToLatLon). null if it is not a grid square.
function gridCenter(g) {
  g = String(g || '').toUpperCase();
  if (!/^[A-R]{2}[0-9]{2}([A-X]{2})?$/.test(g)) return null;
  var lon = (g.charCodeAt(0) - 65) * 20 - 180 + (+g[2]) * 2, lat = (g.charCodeAt(1) - 65) * 10 - 90 + (+g[3]);
  if (g.length === 6) { lon += (g.charCodeAt(4) - 65) / 12 + 1 / 24; lat += (g.charCodeAt(5) - 65) / 24 + 1 / 48; }
  else { lon += 1; lat += 0.5; }
  return { lat: lat, lon: lon };
}
function locationLayout(L) {
  var grid = (S.settings.station || {}).grid || '', c = gridCenter(grid);
  var where = h('p', { class: 'help' }, c ? 'Your grid square ' + grid.toUpperCase() + ' is centered at ' + c.lat.toFixed(2) + ', ' + c.lon.toFixed(2) + '.'
    : 'No grid square is set yet. Enter it on the Station tab, or type your latitude and longitude above.');
  var useGrid = h('button', { class: 'btn', type: 'button', disabled: !c, onclick: function () {
    ['lat', 'lon'].forEach(function (k) { var i = $('f_' + k); if (i) { i.value = ''; i.dispatchEvent(new Event('input')); } });
    toast('Using your grid square. Tap Save to keep it.');
  } }, 'Use my grid square');
  return [
    h('h2', null, 'Where the board is'),
    L.field('lat'), L.field('lon'),
    h('div', { class: 'field stack' }, where, useGrid),
    h('h2', null, 'Weather'),
    L.field('units'), L.field('nwsAlerts'), L.field('nwsLevel'), L.field('imagingCloudMax'),
    L.general, L.bar
  ];
}

/* ---------- WSJT-X tab ---------- */
function wsjtxWords(w) {
  var mhz = w.dialHz ? (w.dialHz / 1e6).toFixed(3) + ' MHz ' : '';
  return [w.mode, w.band].filter(Boolean).join(' ') + (mhz ? ' (' + mhz.trim() + ')' : '') + (w.transmitting ? ', on the air' : '');
}
// Live: is WSJT-X reaching the board, and what is it doing (GET /api/status "wsjtx", polled every 5 s).
function wsjtxLayout(L) {
  var heard = h('dd'), doing = h('dd'), dec = h('dd'), lis = h('dd'), ip = h('dd'), tip = h('p', { class: 'help' });
  function paint(s) {
    var w = s.wsjtx || {};
    ip.textContent = (s.wifi && s.wifi.ip) || '?';
    lis.textContent = w.enabled === false ? 'off' : w.listen ? (w.listen.indexOf('unicast') === 0 ? 'port ' + w.listen.split(':').pop() + ' (straight to this board)' : w.listen) : 'not listening yet (waiting for Wi-Fi)';
    heard.textContent = w.active ? 'Yes' + (w.client && w.client !== 'WSJT-X' ? ' (' + w.client + ')' : '') : typeof w.lastPacketAgeS === 'number' ? 'Not for ' + ageWords(w.lastPacketAgeS).replace(' old', '') : 'Not yet';
    heard.className = w.active ? '' : 'warn';
    doing.textContent = w.active ? wsjtxWords(w) || 'running' : '—';
    dec.textContent = typeof w.lastDecodeAgeS === 'number' ? 'Last one ' + ageWords(w.lastDecodeAgeS).replace(' old', ' ago') : 'None yet';
    tip.textContent = w.active || w.enabled === false ? '' : 'Nothing heard from WSJT-X yet. Check the Reporting settings below in WSJT-X, and that the computer is on the same home network as the board.';
  }
  paint(S.status || {});
  var cb = function (s) { if (heard.isConnected) paint(s); else statusListeners.splice(statusListeners.indexOf(cb), 1); };
  statusListeners.push(cb);
  return [
    h('h2', null, 'Right now'),
    h('div', { class: 'field' }, h('dl', { class: 'kv' }, h('dt', null, 'Hearing WSJT-X'), heard, h('dt', null, 'Mode and band'), doing,
      h('dt', null, 'Decodes'), dec, h('dt', null, 'Listening on'), lis, h('dt', null, "This board's address"), ip), tip),
    h('h2', null, 'Connection'),
    L.field('enabled'), L.field('mode'), L.field('addr'), L.field('port'),
    h('h2', null, 'What to point out'),
    L.field('highlightCall'), L.field('watchCalls'), L.field('watchDxcc'), L.field('watchGrids'),
    h('h2', null, 'Decodes screen'),
    L.field('compactDecodes'),
    L.general, L.bar
  ];
}

/* ---------- Logbook / Spots / Nets / Alerts tabs ---------- */
function logbookLayout(L) {
  return [
    h('h2', null, 'Where the count comes from'),
    L.field('source'), L.field('countWsjtx'),
    h('h2', null, 'Where you are today'),
    L.field('startTotal'), L.field('startConfirmed'), L.field('showConfirmed'),
    h('h2', null, 'Your next goal'),
    L.field('milestone'),
    L.general, L.bar
  ];   // qrzKey is kept in the settings for a later update and is not shown
}
function spotsLayout(L) {
  return [
    h('h2', null, 'What to show'),
    L.field('potaEnabled'), L.field('dxEnabled'), L.field('bands'), L.field('modes'), L.field('maxSpotAgeMin'), L.field('hideRbn'),
    h('h2', null, 'What to point out'),
    L.field('potaWatch'), L.field('dxWatchDxcc'),
    h('p', { class: 'help' }, 'Call signs to watch for, in spots and in WSJT-X decodes, are one list: Stations to watch on the WSJT-X tab.'),
    L.general, L.bar
  ];
}
function netsLayout(L) {   // no Save button of its own: the one under Contests saves both (CombinedView)
  return [h('h2', null, 'Nets'), L.field('list'), L.field('alertMin'), L.general];
}
function contestsLayout(L) {
  L.bar.classList.add('static');
  return [h('h2', null, 'Contests'), L.field('builtin'), L.field('own'), L.general, L.bar];
}
function alertsLayout(L) {
  var testBtn = h('button', { class: 'btn', type: 'button', onclick: function () {
    testBtn.disabled = true;
    var v = parseInt(L.values.volume, 10);
    chimeTest(isNaN(v) ? savedVolume() : v, function (k) {
      testBtn.disabled = false;
      if (k === 'ok') toast('Playing the chime now'); else toast(CHIME_MSG[k], true);
    });
  } }, 'Test chime');
  return [
    h('h2', null, 'Space weather'),
    L.field('kThreshold'), L.field('flareClass'),
    h('h2', null, 'Chimes'),
    L.field('chime'), L.field('volume'),
    h('div', { class: 'field stack' }, h('div', { class: 'lbl' }, 'Hear it'), h('p', { class: 'help' }, 'Plays the chime at the volume above so you can set it.'), testBtn),
    L.field('chimeCalling'), L.field('chimeWatch'), L.field('chimeNet'), L.field('chimeSevere'), L.field('chimeSpace'), L.field('chimeMilestone'),
    h('h2', null, 'Silent hours'),
    L.field('silentStart'), L.field('silentEnd'),
    L.general, L.bar
  ];
}

/* ---------- tab list: add a tab by adding one entry ---------- */
var TABS = [
  { id: 'station', title: 'Station', kind: 'form', section: 'station' },
  { id: 'location', title: 'Location', kind: 'form', section: 'location', layout: locationLayout },
  { id: 'wsjtx', title: 'WSJT-X', kind: 'form', section: 'wsjtx', layout: wsjtxLayout },
  { id: 'logbook', title: 'Logbook', kind: 'form', section: 'logbook', layout: logbookLayout },
  { id: 'spots', title: 'Spots', kind: 'form', section: 'spots', layout: spotsLayout },
  { id: 'nets', title: 'Nets', kind: 'combined', parts: [{ section: 'nets', layout: netsLayout }, { section: 'contests', layout: contestsLayout }] },
  { id: 'screens', title: 'Screens', kind: 'screens' },
  { id: 'display', title: 'Display', kind: 'form', section: 'display' },
  { id: 'alerts', title: 'Alerts', kind: 'form', section: 'alerts', layout: alertsLayout },
  { id: 'system', title: 'System', kind: 'form', section: 'system', layout: systemLayout }
];

function updateDot() {
  TABS.forEach(function (t) {
    var b = $('tab_' + t.id); if (!b) return;
    var d = S.view && S.tab === t.id && S.view.dirty();
    var dot = b.querySelector('.dot');
    if (d && !dot) b.appendChild(h('span', { class: 'dot', title: 'Not saved' }));
    if (!d && dot) dot.remove();
  });
}
function makeView(tab) { return tab.kind === 'screens' ? new ScreensView() : tab.kind === 'combined' ? new CombinedView(tab) : new FormView(tab); }
function showTab(id, force) {
  if (!force && S.view && S.view.dirty() && !confirm('You have changes that are not saved. Leave without saving them?')) return;
  S.tab = id;
  var tab = TABS.filter(function (t) { return t.id === id; })[0];
  TABS.forEach(function (t) { $('tab_' + t.id).setAttribute('aria-selected', t.id === id ? 'true' : 'false'); });
  var panel = $('panel'); panel.textContent = '';
  S.view = makeView(tab);
  panel.appendChild(S.view.root);
  updateDot();
  try { sessionStorage.setItem('tab', id); } catch (e) {}
}
window.addEventListener('beforeunload', function (e) { if (S.view && S.view.dirty()) { e.preventDefault(); e.returnValue = ''; } });

function buildTabs() {
  var nav = $('tabs'); nav.textContent = '';
  TABS.forEach(function (t) {
    nav.appendChild(h('button', { class: 'tab', id: 'tab_' + t.id, role: 'tab', type: 'button', onclick: function () { if (S.tab !== t.id) showTab(t.id); } }, t.title));
  });
}

/* ---------- start up ---------- */
var started = false;
function loadAll() {
  return Promise.all([api('GET', '/api/schema'), api('GET', '/api/settings'), api('GET', '/api/screens'), api('GET', '/api/status')]).then(function (r) {
    if (r.some(function (x) { return !x.ok || !x.data; })) throw new Error('bad reply');
    S.schema = r[0].data; S.settings = r[1].data; S.screens = r[2].data; S.status = r[3].data;
    setReach(true);
    updateNudge();
    renderStatusLine();
    volRowUpdate(true);
    $('callTitle').textContent = (S.settings.station && S.settings.station.call) || '';
  });
}
function reloadAll() { return loadAll().then(function () { showTab(S.tab || TABS[0].id, true); }, function () {}); }
function start() {
  loadAll().then(function () {
    if (!started) {
      started = true; buildTabs();
      var t; try { t = sessionStorage.getItem('tab'); } catch (e) {}
      showTab(TABS.some(function (x) { return x.id === t; }) ? t : TABS[0].id, true);
    }
    framePoll();
  }, function () {
    fails = 2; $('offline').hidden = false;
    $('offlineMsg').textContent = 'Check that it is plugged in and on your Wi-Fi. Trying again every few seconds.';
    setTimeout(start, 4000);
  });
}
volRowInit();
start();
})();
