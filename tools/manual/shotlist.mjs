// The manual's screenshots: what to seed, where to scroll, and which controls get a numbered callout.
// Sample data only. The demo's own defaults (Wi-Fi "HomeNetwork", address 192.168.1.57) are made up; the values
// below match the board pictures elsewhere in the manual (the firmware's demo data).

// The software version the manual applies to (cover and About this manual), shown in the status line of the pictures.
const SOFTWARE = '0.2.5';

// Settings as they are after the first-time setup chapter.
export const SAMPLE = {
  station: { grid: 'FN20' },
  wsjtx: { watchCalls: ['EA8AB'], watchDxcc: ['JA', 'VP8'], watchGrids: ['IL18'] },
  logbook: { startTotal: 1234, startConfirmed: 567 },
  spots: { potaEnabled: true, dxEnabled: true, potaWatch: ['US-1234'], dxWatchDxcc: ['VP8'] },
  nets: { list: [{ name: 'ARES NET', day: 'wed', time: '20:00', freq: '146.940', offset: '-', tone: '100.0' }] },
  system: { pagePassword: 'sample-only' },
};
// The same without the nets (the chapter adds one).
const NO_NET = { ...SAMPLE, nets: { list: [] } };

// /api/status as it looks on a board that has just joined Wi-Fi and has no location and no WSJT-X yet.
const FRESH = `function (d) {
  d.screen = 'clock'; d.fw = '${SOFTWARE}';
  d.wsjtx.active = false; d.wsjtx.lastPacketAgeS = null; d.wsjtx.lastDecodeAgeS = null;
  d.feeds.bands.ageS = 50; d.feeds.space.ageS = 50; d.feeds.pota.ageS = 20; d.feeds.dx.ageS = 20;
}`;
// A board in everyday use: every feed fresh, WSJT-X running on 20 m FT8, not transmitting.
const RUNNING = `function (d) {
  d.screen = 'clock'; d.fw = '${SOFTWARE}';
  d.feeds.wx.ageS = 240; d.feeds.alerts.ageS = 60; d.feeds.bands.ageS = 1500; d.feeds.space.ageS = 420;
  d.feeds.pota.ageS = 20; d.feeds.dx.ageS = 20;
  d.wsjtx.transmitting = false; d.wsjtx.onAir = false; d.wsjtx.lastDecodeAgeS = 8;
}`;

const P = 390;   // phone width in CSS px
const NOSTICK = `var s = document.createElement('style'); s.textContent = '.savebar{position:static!important;margin:14px 0 0!important;padding:0!important;background:none!important}'; document.head.appendChild(s);`;

const f = (key) => `$field('${key}')`;

export const SHOTS = [
  // ---- chapter 3: the main page, first visit
  {
    name: 'main-first', w: P, h: 928, status: FRESH,
    callouts: [
      { n: 1, el: `$q('#preview')`, side: 'left' },
      { n: 2, el: `$q('#statusLine')`, side: 'left' },
      { n: 3, el: `$q('#volRow')`, side: 'left' },
      { n: 4, el: `$q('#pwNudge')`, side: 'left' },
      { n: 5, el: `$q('#tabs')`, side: 'left' },
    ],
  },
  { name: 'main-desktop', w: 1000, h: 762, scale: 1.5, seed: SAMPLE, status: RUNNING },
  // ---- page password
  {
    name: 'password-set', w: P, h: 722, status: FRESH, tab: 'system',
    steps: [NOSTICK, `$q('#pwSet').click();`, `$type('#pwInput', 'sample-only');`, `$q('#pwInput').blur();`],
    scrollTo: `$text('h2', 'Page password')`,
    callouts: [
      { n: 1, el: `$q('#pwInput')`, side: 'left' },
      { n: 2, el: `$text('#panel .savebar button', 'Save')`, side: 'left' },
    ],
  },
  // ---- Station
  {
    name: 'station-calls', w: P, h: 470, status: FRESH, tab: 'station', snoozeNudge: true, steps: [NOSTICK],
    scrollTo: f('call'),
    callouts: [
      { n: 1, el: `$q('#f_call')`, side: 'left' },
      { n: 2, el: `$field('prevCalls').querySelector('.list')`, side: 'left', ay: 50 },
    ],
  },
  {
    name: 'station-grid', w: P, h: 745, status: FRESH, tab: 'station', snoozeNudge: true,
    steps: [NOSTICK, `$type('#f_grid', 'FN20');`],
    scrollTo: f('grid'),
    callouts: [
      { n: 1, el: `$q('#f_grid')`, side: 'left' },
      { n: 2, el: `$q('#f_tz')`, side: 'left' },
      { n: 3, el: `$field('clock24').querySelector('.switch')`, side: 'left' },
      { n: 4, el: `$field('bigTime').querySelector('.seg')`, side: 'left' },
    ],
  },
  // ---- Location
  {
    name: 'location', w: P, h: 880, seed: { station: { grid: 'FN20' } }, status: FRESH, tab: 'location', snoozeNudge: true,
    steps: [NOSTICK], scrollTo: `$text('h2', 'Where the board is')`,
    callouts: [
      { n: 1, el: `$q('#f_lat')`, side: 'left' },
      { n: 2, el: `$q('#f_lon')`, side: 'left' },
      { n: 3, el: `$text('button', 'Use my grid square')`, side: 'left' },
      { n: 4, el: `$field('units').querySelector('.seg')`, side: 'left' },
    ],
  },
  {
    name: 'location-weather', w: P, h: 770, seed: { station: { grid: 'FN20' } }, status: FRESH, tab: 'location', snoozeNudge: true,
    steps: [NOSTICK], scrollTo: f('nwsLevel'),
    callouts: [
      { n: 1, el: `$field('nwsLevel').querySelector('.seg')`, side: 'left' },
      { n: 2, el: `$q('#f_imagingCloudMax')`, side: 'left' },
      { n: 3, el: `$text('#panel .savebar button', 'Save')`, side: 'left' },
    ],
  },
  // ---- WSJT-X
  {
    name: 'wsjtx-now', w: P, h: 298, seed: SAMPLE, status: RUNNING, tab: 'wsjtx', steps: [NOSTICK],
    scrollTo: `$text('h2', 'Right now')`,
    callouts: [
      { n: 1, el: `$text('.kv dt', 'Hearing WSJT-X').nextElementSibling`, side: 'right' },
      { n: 2, el: `$text('.kv dt', 'This board').nextElementSibling`, side: 'right' },
    ],
  },
  {
    name: 'wsjtx-watch', w: P, h: 1120, seed: SAMPLE, status: RUNNING, tab: 'wsjtx', steps: [NOSTICK],
    scrollTo: `$text('h2', 'What to point out')`,
    callouts: [
      { n: 1, el: `$q('#f_highlightCall')`, side: 'left' },
      { n: 2, el: `$field('watchCalls').querySelector('.list')`, side: 'left', ay: 26 },
      { n: 3, el: `$field('watchDxcc').querySelector('.list')`, side: 'left', ay: 26 },
    ],
  },
  // ---- Logbook
  {
    name: 'logbook', w: P, h: 912, seed: { station: { grid: 'FN20' } }, status: RUNNING, tab: 'logbook', snoozeNudge: true,
    steps: [NOSTICK, `$type('#f_startTotal', '1234');`, `$type('#f_startConfirmed', '567');`],
    scrollTo: `$text('h2', 'Where you are today')`,
    callouts: [
      { n: 1, el: `$q('#f_startTotal')`, side: 'left' },
      { n: 2, el: `$q('#f_startConfirmed')`, side: 'left' },
      { n: 3, el: `$q('#f_milestone')`, side: 'left' },
      { n: 4, el: `$text('#panel .savebar button', 'Save')`, side: 'left' },
    ],
  },
  // ---- Spots
  {
    name: 'spots-show', w: P, h: 1010, seed: SAMPLE, status: RUNNING, tab: 'spots', steps: [NOSTICK],
    scrollTo: f('potaEnabled'),
    callouts: [
      { n: 1, el: `$field('potaEnabled').querySelector('.switch')`, side: 'left' },
      { n: 2, el: `$field('dxEnabled').querySelector('.switch')`, side: 'left' },
      { n: 3, el: `$field('bands').querySelector('.chips')`, side: 'left' },
    ],
  },
  {
    name: 'spots-watch', w: P, h: 950, seed: SAMPLE, status: RUNNING, tab: 'spots', steps: [NOSTICK],
    scrollTo: `$text('h2', 'What to point out')`,
    callouts: [
      { n: 1, el: `$field('potaWatch').querySelector('.list')`, side: 'left', ay: 26 },
      { n: 2, el: `$field('dxWatchDxcc').querySelector('.list')`, side: 'left', ay: 26 },
      { n: 3, el: `$text('p.help', 'Call signs to watch for')`, side: 'left' },
      { n: 4, el: `$text('#panel .savebar button', 'Save')`, side: 'left' },
    ],
  },
  // ---- Nets
  {
    name: 'nets', w: P, h: 792, seed: NO_NET, status: RUNNING, tab: 'nets',
    steps: [
      NOSTICK, `$text('button', '+ Add a net').click();`,
      `$type('#f_list_0_name', 'ARES NET');`, `$type('#f_list_0_day', 'wed');`, `$type('#f_list_0_time', '20:00');`,
      `$type('#f_list_0_freq', '146.940');`, `$text('.rowcard .seg button', 'Minus').click();`,
      `$type('#f_list_0_tone', '100.0');`, `document.activeElement.blur();`,
    ],
    scrollTo: `$text('h2', 'Nets')`,
    callouts: [
      { n: 1, el: `$q('#f_list_0_name')`, side: 'left' },
      { n: 2, el: `$q('#f_list_0_day')`, side: 'left' },
      { n: 3, el: `$q('#f_list_0_time')`, side: 'left' },
      { n: 4, el: `$q('#f_list_0_freq')`, side: 'left' },
      { n: 5, el: `$q('.rowcard .seg')`, side: 'left' },
      { n: 6, el: `$q('#f_list_0_tone')`, side: 'left' },
    ],
  },
  {
    name: 'nets-save', w: P, h: 860, seed: SAMPLE, status: RUNNING, tab: 'nets', steps: [NOSTICK],
    scrollTo: f('alertMin'),
    callouts: [
      { n: 1, el: `$q('#f_alertMin')`, side: 'left' },
      { n: 2, el: `$text('h2', 'Contests')`, side: 'left' },
      { n: 3, el: `$text('#panel .savebar button', 'Save')`, side: 'left' },
    ],
  },
  // ---- Screens
  {
    name: 'screens-card', w: P, h: 262, seed: SAMPLE, status: RUNNING, tab: 'screens', steps: [NOSTICK],
    scrollTo: `$text('.screen h3', 'Weather now').closest('.screen')`, scrollPad: 12,
    callouts: [
      { n: 1, el: `$union($q('[aria-label="Move Weather now up"]'), $q('[aria-label="Move Weather now down"]'))`, side: 'right' },
      { n: 2, el: `$text('.screen h3', 'Weather now').closest('.screen').querySelector('.switch')`, side: 'left' },
      { n: 3, el: `$text('.screen h3', 'Weather now').closest('.screen').querySelector('.stepper')`, side: 'right' },
      { n: 4, el: `$text('.screen h3', 'Weather now').closest('.screen').querySelector('div > .btn:not(.small)')`, side: 'left' },
    ],
  },
  {
    name: 'screens-group', w: P, h: 450, seed: SAMPLE, status: RUNNING, tab: 'screens', steps: [NOSTICK],
    scrollTo: `$text('h2', 'Radio conditions')`, scrollPad: 12,
    callouts: [
      { n: 1, el: `$text('h2', 'Radio conditions')`, side: 'left' },
      { n: 2, el: `$text('.screen h3', 'Space weather alert').nextElementSibling`, side: 'left' },
      { n: 3, el: `$union($q('[aria-label="Move Space weather alert up"]'), $q('[aria-label="Move Space weather alert down"]'))`, side: 'right' },
    ],
  },
  // ---- Display
  {
    name: 'display-brightness', w: P, h: 650, seed: SAMPLE, status: RUNNING, tab: 'display', steps: [NOSTICK],
    scrollTo: f('brightDay'),
    callouts: [
      { n: 1, el: `$q('#f_brightDay')`, side: 'left' },
      { n: 2, el: `$q('#f_brightNight')`, side: 'left' },
    ],
  },
  {
    name: 'display-messages', w: P, h: 820, seed: { ...SAMPLE, display: { customText: ['CLUB NET WEDNESDAY AT 8 PM', '73 TO ALL'] } },
    status: RUNNING, tab: 'display', steps: [NOSTICK],
    scrollTo: f('customText'),
    callouts: [
      { n: 1, el: `$field('customText').querySelector('.list')`, side: 'left', ay: 26 },
      { n: 2, el: `$q('#f_scrollSpeed')`, side: 'left' },
    ],
  },
  // ---- chimes
  {
    name: 'volume-row', w: P, h: 120, seed: SAMPLE, status: RUNNING, steps: [NOSTICK], scrollTo: `$q('#volRow')`, scrollPad: 6,
    callouts: [
      { n: 1, el: `$q('#volSlider')`, side: 'bottom' },
      { n: 2, el: `$q('#volVal')`, side: 'bottom' },
      { n: 3, el: `$q('#volTest')`, side: 'bottom' },
    ],
  },
  {
    name: 'alerts-chimes', w: P, h: 700, seed: SAMPLE, status: RUNNING, tab: 'alerts', steps: [NOSTICK],
    scrollTo: `$text('h2', 'Chimes')`,
    callouts: [
      { n: 1, el: `$field('chime').querySelector('.switch')`, side: 'left' },
      { n: 2, el: `$q('#f_volume')`, side: 'left' },
      { n: 3, el: `$text('button', 'Test chime')`, side: 'left' },
    ],
  },
  {
    name: 'alerts-silent', w: P, h: 590, seed: SAMPLE, status: RUNNING, tab: 'alerts', steps: [NOSTICK],
    scrollTo: `$text('h2', 'Silent hours')`,
    callouts: [
      { n: 1, el: `$q('#f_silentStart')`, side: 'left' },
      { n: 2, el: `$q('#f_silentEnd')`, side: 'left' },
      { n: 3, el: `$text('#panel .savebar button', 'Save')`, side: 'left' },
    ],
  },
  // ---- System tools
  {
    name: 'system-backup', w: P, h: 388, seed: SAMPLE, status: RUNNING, tab: 'system', steps: [NOSTICK],
    scrollTo: `$text('h2', 'Tools')`,
    callouts: [
      { n: 1, el: `$text('button', 'Download backup')`, side: 'left' },
      { n: 2, el: `$text('button', 'Restore from a backup file')`, side: 'left' },
    ],
  },
  {
    name: 'system-checks', w: P, h: 660, seed: SAMPLE, status: RUNNING, tab: 'system', steps: [NOSTICK],
    scrollTo: `$text('.lbl', 'Checks').closest('.field')`,
    callouts: [
      { n: 1, el: `$text('button', 'Demo mode')`, side: 'left' },
      { n: 2, el: `$text('button', 'Test pattern')`, side: 'left' },
      { n: 3, el: `$text('button', 'Restart the board')`, side: 'left' },
    ],
  },
  {
    name: 'system-reset', w: P, h: 1090, seed: SAMPLE, status: RUNNING, tab: 'system', steps: [NOSTICK],
    scrollTo: `$text('.lbl', 'Factory reset').closest('.field')`,
    callouts: [
      { n: 1, el: `$q('input[placeholder="Type RESET"]')`, side: 'left' },
      { n: 2, el: `$text('button', 'Erase everything and restart')`, side: 'left' },
    ],
  },
  // ---- saving, and the two states worth recognising
  {
    name: 'unsaved', w: P, h: 520, seed: SAMPLE, status: RUNNING, tab: 'logbook',
    steps: [`$type('#f_milestone', '12000');`, `document.activeElement.blur();`],
    scrollTo: `$q('#tabs')`,
    callouts: [
      { n: 1, el: `$q('#tab_logbook .dot')`, side: 'top' },
      { n: 2, el: `$q('#panel .savebar')`, side: 'left' },
    ],
  },
  {
    // the page was open and working, then the board dropped off the network
    name: 'offline', w: P, h: 170, seed: SAMPLE, status: RUNNING, steps: [`window.mockApi.offline = true;`], wait: 3200,
    callouts: [{ n: 1, el: `$q('#offline')`, side: 'left' }],
  },
];

// ---------------------------------------------------------------- the Wi-Fi setup pages (illustrations)
// Text and layout follow the WiFiManager library the firmware uses (v2.0.17: wm_strings_en.h); the title and the
// network name are the firmware's own (hal/net.cpp, config.h). Network names in the list are made up.
const PORTAL_CSS = `
body{margin:0;background:#fff;color:#000;text-align:center;font-family:verdana,sans-serif;font-size:16px}
div,input{padding:5px;font-size:1em;margin:5px 0;box-sizing:border-box}
input,button,.msg{border-radius:.3rem;width:100%}
input{border:1px solid #767676}
input[type=checkbox]{width:auto}
button{border:0;background-color:#1fa3ec;color:#fff;line-height:2.4rem;font-size:1.2rem;width:100%;font-family:verdana,sans-serif}
.wrap{text-align:left;display:inline-block;min-width:260px;max-width:500px;width:330px;padding-top:14px}
a{color:#000;font-weight:700;text-decoration:none}
.q{height:16px;margin:0;padding:0 5px;text-align:right;min-width:38px;float:right;font-size:12px;color:#000}
.msg{padding:20px;margin:20px 0;border:1px solid #eee;border-left-width:5px;border-left-color:#777}
h1{font-size:2em;margin:.5em 0}h3{font-size:1.17em;margin:.8em 0}
.bar{display:inline-block;width:3px;margin-left:1px;background:#000;vertical-align:bottom}
.bar.off{background:#ccc}
`;
const bars = (n) => [5, 8, 11, 14].map((h, i) => `<span class="bar${i < n ? '' : ' off'}" style="height:${h}px"></span>`).join('');
const net = (ssid, n, id) => `<div><a href="#p"${id ? ` id="${id}"` : ''}>${ssid}</a><div class="q" style="padding:0 5px;margin:0">&#128274; ${bars(n)}</div></div>`;
const portalPage = (body) => `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><style>${PORTAL_CSS}</style></head><body><div class="wrap">${body}</div></body></html>`;

export const PORTAL_SHOTS = [
  {
    name: 'portal-menu', w: 360, h: 330,
    html: portalPage(`<h1>W2MXL Shack Board</h1><h3>W2MXL-BOARD</h3>
<form><button id="cfg" type="button">Configure WiFi</button></form><br/>
<div class="msg">No AP set</div>`),
    callouts: [{ n: 1, el: `document.getElementById('cfg')`, side: 'left' }],
  },
  {
    name: 'portal-wifi', w: 360, h: 560,
    html: portalPage(`${net('HomeNetwork', 4, 'n1')}${net('HomeNetwork-Guest', 3)}${net('Maple Street 12', 2)}${net('PrinterSetup-4F', 1)}
<form><label for="s">SSID</label><input id="s" value="HomeNetwork"><br/><label for="p">Password</label><input id="p" type="password" value="samplepass"><input type="checkbox" id="showpass"> <label for="showpass">Show Password</label><br/>
<br/><br/><button id="save" type="button">Save</button></form>
<br/><form><button type="button">Refresh</button></form>
<div class="msg">No AP set</div>`),
    callouts: [
      { n: 1, el: `document.getElementById('n1')`, side: 'left' },
      { n: 2, el: `document.getElementById('p')`, side: 'left' },
      { n: 3, el: `document.getElementById('save')`, side: 'left' },
    ],
  },
];
