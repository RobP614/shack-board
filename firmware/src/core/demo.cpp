#include "demo.h"

uint32_t DemoMode::stepMs(const ScreenDef *d, const ScreenCtx &c) {
  return d == &SCREEN_BOOT ? bootDurationMs(c.s) + 1000 : screenMsFor(DEMO_DWELL_MS, screenPages(d, c));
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

void demoFeedData(DataStore &d, int64_t epoch) {
  d = DataStore();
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
  d.wx.ts = d.alerts.ts = d.bands.ts = d.space.ts = d.bands.updated = epoch;
  for (FeedState &f : d.feed) {
    f.ok = true;
    f.lastOkEpoch = epoch;
  }
}
