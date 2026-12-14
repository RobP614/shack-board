#include "demo.h"

uint32_t DemoMode::stepMs(const ScreenDef *d, const ScreenCtx &c) {
  if (d == &SCREEN_BOOT) return bootDurationMs(c.s) + 1000;
  const uint32_t t = screenMsFor(DEMO_DWELL_MS, screenPages(d, c)), min = screenMinMs(d, c);
  return t > min ? t : min;
}

ScreenPick DemoMode::update(uint32_t nowMs, const Settings &s, const DataStore &data, Clock &clockOut) {
  clockOut.epoch = fakeEpoch(nowMs);
  clockOut.source = TimeSource::Ntp;
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  const ScreenCtx probe{s, clockOut, data, 0, true};
  for (;;) {
    const ScreenDef *d = all[idx_ % n];
    const uint32_t step = stepMs(d, probe);
    const uint32_t el = nowMs - stepStart_;
    if (el < step) return {d, el, d == &SCREEN_BOOT ? 0 : pageAt(el, DEMO_DWELL_MS, screenPages(d, probe))};
    stepStart_ += step;
    idx_ = (idx_ + 1) % n;
  }
}

#include <stdio.h>
#include <string.h>

#include <new>

// Spot fixtures (Phase 4): the first POTA and DX spots and the two watch alerts are the v2.py mockup inputs. `ageS` is
// re-applied by demoRefresh so the ages stay put while the fake clock runs.
static const struct {
  const char *call, *ref, *st, *mode;
  uint32_t khz10;
  int ageS;
} DEMO_POTA[] = {{"N1ABC", "US-1234", "NY", "CW", 140620, 60},
                 {"K3CBK", "US-2549", "MS", "CW", 140420, 300},
                 {"KG7PRD", "US-4398", "ID", "SSB", 143370, 420}};
static const struct {
  const char *call, *country, *band, *mode;
  uint32_t khz10;
  int ageS;
} DEMO_DX[] = {{"JA1XYZ", "Japan", "20M", "CW", 140250, 180},
               {"CX1RK", "Uruguay", "10M", "SSB", 285150, 600},
               {"SV9MBH", "Crete", "80M", "CW", 35150, 900}};
static const int DEMO_POTA_WATCH_AGE_S = 60, DEMO_DX_WATCH_AGE_S = 0;   // pota_watch: N1ABC (call); dx_watch: VP8PJ

static void demoSpots(DataStore &d) {
  new (&d.pota) SpotList();   // in place: no temporaries on the loop task's stack
  new (&d.dx) SpotList();
  new (&d.ev) BoardEvents();
  for (const auto &x : DEMO_POTA) {
    Spot &s = d.pota.s[d.pota.n++];
    snprintf(s.call, sizeof s.call, "%s", x.call);
    snprintf(s.ref, sizeof s.ref, "%s", x.ref);
    snprintf(s.tag, sizeof s.tag, "%s", x.st);
    snprintf(s.mode, sizeof s.mode, "%s", x.mode);
    s.freqKhz10 = x.khz10;
  }
  for (const auto &x : DEMO_DX) {
    Spot &s = d.dx.s[d.dx.n++];
    snprintf(s.call, sizeof s.call, "%s", x.call);
    countryShort(x.country, s.country, sizeof s.country);
    snprintf(s.tag, sizeof s.tag, "%s", x.band);
    snprintf(s.mode, sizeof s.mode, "%s", x.mode);
    s.freqKhz10 = x.khz10;
  }
  SpotAlert &pw = d.ev.potaWatch;
  pw.active = true;
  pw.spot = d.pota.s[0];
  pw.park = false;
  SpotAlert &dw = d.ev.dxWatch;
  dw.active = true;
  Spot &v = dw.spot;
  snprintf(v.call, sizeof v.call, "VP8PJ");
  countryShort("South Orkney Islands", v.country, sizeof v.country);
  snprintf(v.tag, sizeof v.tag, "20M");
  snprintf(v.mode, sizeof v.mode, "CW");
  v.freqKhz10 = 140230;
}

void demoFeedData(DataStore &d, int64_t epoch) {
  // member by member (DataStore holds the ~6 KB WSJT-X state; no temporary on the loop task's stack)
  d.wx = WxData();
  d.alerts = AlertsData();
  d.bands = BandsData();
  d.space = SpaceData();
  for (FeedState &f : d.feed) f = FeedState();
  demoWsjtx(d.wsjtx, 0);
  demoSpots(d);
  WxData &w = d.wx;
  w.cur.have = w.cur.haveT = w.cur.haveRh = w.cur.haveWind = true;
  w.cur.t = 34;
  w.cur.feels = 27;
  w.cur.rh = 71;
  w.cur.wind = 12;
  w.cur.gust = 20;
  snprintf(w.cur.dir, sizeof w.cur.dir, "WNW");
  w.cur.code = 61;
  w.cur.day = true;
  static const struct {
    const char *dow;
    float hi, lo;
    int code;
  } days[3] = {{"MON", 38, 27, 0}, {"TUE", 33, 22, 3}, {"WED", 41, 30, 61}};
  for (int i = 0; i < 3; i++) {
    WxDaily &dd = w.daily[i];
    snprintf(dd.dow, sizeof dd.dow, "%s", days[i].dow);
    dd.haveHi = dd.haveLo = true;
    dd.hi = days[i].hi;
    dd.lo = days[i].lo;
    dd.code = days[i].code;
    dd.pop = days[i].code == 61 ? 80 : 0;
  }
  w.nDaily = 3;
  static const int8_t cloud[NIGHT_HOURS] = {20, 15, 12, 10, 12, 12, 10, 12, 14, 12, 10, 15, 20};
  memcpy(w.cloud, cloud, sizeof cloud);
  w.nCloud = NIGHT_HOURS;
  w.cloudAvg = 13;
  w.utcOffset = -5 * 3600;
  w.haveOffset = true;

  AlertsData &a = d.alerts;
  a.n = 1;
  snprintf(a.a[0].event, sizeof a.a[0].event, "WINTER STORM WARNING");
  a.a[0].sev = 3;
  snprintf(a.a[0].urg, sizeof a.a[0].urg, "Expected");
  a.a[0].onset = DEMO_EPOCH - 3600;
  a.a[0].ends = 1796770800;   // 2026-12-08 18:00 EST (Tuesday)

  BandsData &b = d.bands;
  b.sfi = 152;
  b.a = 8;
  b.k = 2;
  memcpy(b.day, "GGFP", 4);
  memcpy(b.night, "GFPP", 4);

  SpaceData &s = d.space;
  s.kp = 6.3f;
  s.kpMax24 = 6.7f;
  snprintf(s.xray, sizeof s.xray, "M1.2");
  snprintf(s.xrayMax6h, sizeof s.xrayMax6h, "M2.4");
  s.g = 2;
  s.r = 1;
  demoRefresh(d, epoch);
}

void demoRefresh(DataStore &d, int64_t epoch) {
  d.wx.ts = d.alerts.ts = d.bands.ts = d.space.ts = d.bands.updated = d.pota.ts = d.dx.ts = epoch;
  for (int i = 0; i < d.pota.n && i < (int)(sizeof DEMO_POTA / sizeof DEMO_POTA[0]); i++)
    d.pota.s[i].time = epoch - DEMO_POTA[i].ageS;
  for (int i = 0; i < d.dx.n && i < (int)(sizeof DEMO_DX / sizeof DEMO_DX[0]); i++) d.dx.s[i].time = epoch - DEMO_DX[i].ageS;
  d.ev.potaWatch.spot.time = epoch - DEMO_POTA_WATCH_AGE_S;
  d.ev.dxWatch.spot.time = epoch - DEMO_DX_WATCH_AGE_S;
  for (FeedState &f : d.feed) {
    f.ok = true;
    f.lastOkEpoch = epoch;
  }
}

void demoWsjtx(WsjtxState &w, uint32_t nowMs) {
  w.reset();
  WsjtxClient &c = w.clients[0];
  c.used = c.heard = c.haveStatus = true;
  snprintf(c.id, sizeof c.id, "WSJT-X");
  c.lastMs = c.statusMs = c.txStartMs = nowMs;
  c.st.dialHz = 14074000;
  snprintf(c.st.mode, sizeof c.st.mode, "FT8");
  snprintf(c.st.deCall, sizeof c.st.deCall, "W2MXL");
  c.st.txEnabled = c.st.transmitting = c.st.decoding = true;
  c.st.fields = 21;
  snprintf(c.band, sizeof c.band, "20M");
  static const struct {
    const char *text;
    int snr;
    DecodeClass cls;
  } rows[] = {{"CQ JA1XYZ PM95", -12, DecodeClass::Cq},
              {"W2MXL K9ABC -12", -7, DecodeClass::Me},
              {"CQ DX EA8AB IL18", 3, DecodeClass::Watch},
              {"K1ABC W9XYZ R-07", -10, DecodeClass::Other}};
  for (const auto &x : rows) {
    WsjtxDecodeRow r;
    r.ms = nowMs;
    r.snr = (int16_t)x.snr;
    snprintf(r.band, sizeof r.band, "20M");
    snprintf(r.mode, sizeof r.mode, "~");
    snprintf(r.text, sizeof r.text, "%s", x.text);
    parseFtMessage(r.text, r.msg);
    r.cls = x.cls;
    w.addDecodeRow(r);
  }
  w.callingSeq = 1;
  w.callingMs = nowMs;
  snprintf(w.callingCall, sizeof w.callingCall, "K9ABC");
  w.callingSnr = -7;
  w.loggedSeq = w.loggedCount = 1;
  w.logged.ms = nowMs;
  snprintf(w.logged.call, sizeof w.logged.call, "K9ABC");
  snprintf(w.logged.grid, sizeof w.logged.grid, "EN52");
  snprintf(w.logged.band, sizeof w.logged.band, "20M");
  snprintf(w.logged.mode, sizeof w.logged.mode, "FT8");
  w.logged.hz = 14075512;
}
