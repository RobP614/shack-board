// POTA and DX spot screens (Phase 4): tools/mockups/v2.py pota(), pota_watch(), dx_spot(), dx_watch();
// docs/LEGIBILITY.md "Phase 4 screens".
//   pota, dx_spot          tier 2, in the rotation only while the feed has fresh spots (spots.maxSpotAgeMin, feed data
//                          under 15 min old). One spot per turn: watched spots first, then newest, no repeats until
//                          every fresh spot has had a turn (core/events.h SpotCycle). Page 1 the station, page 2 the
//                          park (POTA) or the country and spot age (DX).
//   pota_watch, dx_watch   tier 1, a watched spot (spots.potaWatch parks / wsjtx.watchCalls; wsjtx.watchCalls /
//                          spots.dxWatchDxcc prefixes) raised once per spot by core/events.cpp. The same layout under
//                          the magenta watch bar with the star; the bar pulses on both pages for the first 10 s; the
//                          watched item is magenta. They do not preempt ON AIR: one that arrives during a QSO waits and
//                          shows when the hold ends, if the spot is still fresh. Chime: Watch, when it first shows.
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

static int64_t nowEpoch(const ScreenCtx &c) { return c.now.valid() ? c.now.epoch : 0; }

// ---------------------------------------------------------------- pota
void potaViewFrom(const Spot &s, PotaView &v) {
  snprintf(v.ref, sizeof v.ref, "%s", s.ref);
  fitDxCall(s.call, v.call, sizeof v.call);
  snprintf(v.st, sizeof v.st, "%s", s.tag);
  spotFreqText(s.freqKhz10, v.freq, sizeof v.freq);
  snprintf(v.mode, sizeof v.mode, "%s", s.mode);
}

// The spot a spot screen shows: the alert's spot, or this turn's spot (or, before the first turn / for "show now",
// the first in screen order). Demo mode: the fixture's first spot (or its alert).
static const Spot *spotFor(const ScreenCtx &c, SpotKind k, bool alert, const SpotAlert **alertOut) {
  const BoardEvents &ev = c.data.ev;
  const SpotAlert &a = k == SpotKind::Pota ? ev.potaWatch : ev.dxWatch;
  if (alertOut) *alertOut = &a;
  const SpotList &l = spotList(c.data, k);
  const int64_t now = nowEpoch(c);
  if (alert) {
    if (a.active || c.demo) return &a.spot;
  } else {
    const SpotCycle &cy = k == SpotKind::Pota ? ev.potaCycle : ev.dxCycle;
    if (c.demo) return l.n ? &l.s[0] : nullptr;
    if (cy.have && spotFresh(cy.cur, now, c.s.maxSpotAgeMin)) return &cy.cur;
  }
  const Spot *o[SPOTS_MAX];
  const int n = freshSpots(c.data, c.s, k, now, o);
  for (int i = 0; i < n; i++)
    if (!alert || spotWatched(k, *o[i], c.s)) return o[i];
  return nullptr;
}

bool buildPota(const ScreenCtx &c, PotaView &v, bool alert) {
  const SpotAlert *a = nullptr;
  const Spot *s = spotFor(c, SpotKind::Pota, alert, &a);
  if (!s) return false;
  potaViewFrom(*s, v);
  v.primary = themeColor(c.s.theme);
  if (alert) {
    bool park = a->park;
    if (s != &a->spot) potaWatched(*s, c.s, &park);   // shown without a raised alert ("show now")
    v.watch = park ? WatchHit::Park : WatchHit::Call;
    v.bright = pulseBright(c.msInScreen);
  }
  return true;
}

void drawPota(Frame &f, const PotaView &v, int page) {
  f.clear();
  const bool p2 = page % 2 == 1;
  if (v.watch != WatchHit::None) {
    drawWatchBar(f, "POTA", v.st, v.bright);
  } else {
    drawBar(f, COLOR_GREEN35);
    drawText(f, "POTA", 1, ROW0, COLOR_WHITE);
    drawTextRight(f, v.st, 62, ROW0, COLOR_WHITE);
  }
  const bool hit = (v.watch == WatchHit::Call && !p2) || (v.watch == WatchHit::Park && p2);
  drawTextCentered(f, p2 ? v.ref : v.call, ROW1, hit ? COLOR_MAGENTA : p2 ? COLOR_GREEN : COLOR_WHITE);
  drawFreqMode(f, v.freq, v.mode, ROW2, v.primary);
}

static int twoPages(const ScreenCtx &) { return 2; }

static bool potaAvailable(const ScreenCtx &c) {
  if (c.demo) return true;
  const Spot *o[SPOTS_MAX];
  return freshSpots(c.data, c.s, SpotKind::Pota, nowEpoch(c), o) > 0;
}

static void potaRender(Frame &f, const ScreenCtx &c) {
  PotaView v;
  if (!buildPota(c, v, false)) return drawNotice(f, "NO POTA", "SPOTS");
  drawPota(f, v, c.page);
}

const ScreenDef SCREEN_POTA = {"pota", "Parks on the Air spots", Tier::Live, 8, potaAvailable, potaRender, "[]",
                               twoPages};

// Alert slot still up: not shown yet, or shown for less than its time; and the spot still fresh.
static bool alertLive(const ScreenCtx &c, const ScreenDef &def, const SpotAlert &a) {
  if (!a.active || !spotFresh(a.spot, nowEpoch(c), c.s.maxSpotAgeMin)) return false;
  return !a.shown || c.nowMs - a.shownMs < alertShowMs(def, c);
}

static bool potaWatchAvailable(const ScreenCtx &c) {
  return c.demo || alertLive(c, SCREEN_POTA_WATCH, c.data.ev.potaWatch);
}

static void potaWatchRender(Frame &f, const ScreenCtx &c) {
  PotaView v;
  if (!buildPota(c, v, true)) return drawNotice(f, "NO WATCHED", "POTA SPOT");
  drawPota(f, v, c.page);
}

const ScreenDef SCREEN_POTA_WATCH = {"pota_watch", "Watched POTA park or station", Tier::Alert, 10, potaWatchAvailable,
                                     potaWatchRender, "[]", twoPages};

// ---------------------------------------------------------------- dx
void dxViewFrom(const Spot &s, int64_t now, DxView &v) {
  fitDxCall(s.call, v.call, sizeof v.call);
  snprintf(v.country, sizeof v.country, "%s", s.country);   // fitted when parsed (countryShort)
  spotFreqText(s.freqKhz10, v.freq, sizeof v.freq);
  snprintf(v.mode, sizeof v.mode, "%s", s.mode);
  snprintf(v.band, sizeof v.band, "%s", s.tag);
  const int64_t age = now > s.time ? (now - s.time) / 60 : 0;
  spotAgeText((int)(age > 100000 ? 100000 : age), v.age, sizeof v.age);
}

bool buildDx(const ScreenCtx &c, DxView &v, bool alert) {
  const Spot *s = spotFor(c, SpotKind::Dx, alert, nullptr);
  if (!s) return false;
  dxViewFrom(*s, nowEpoch(c), v);
  v.primary = themeColor(c.s.theme);
  if (alert) {
    v.watch = true;
    v.bright = pulseBright(c.msInScreen);
  }
  return true;
}

void drawDx(Frame &f, const DxView &v, int page) {
  f.clear();
  const bool p2 = page % 2 == 1;
  if (v.watch) {
    drawWatchBar(f, "DX", v.band, v.bright);
  } else {
    drawBar(f, COLOR_NAVY);
    drawText(f, "DX", 1, ROW0, COLOR_WHITE);
    if (v.band[0]) drawTextRight(f, v.band, 62, ROW0, COLOR_WHITE);
  }
  if (!p2) {
    drawTextCentered(f, v.call, ROW1, v.watch ? COLOR_MAGENTA : COLOR_WHITE);
    drawFreqMode(f, v.freq, v.mode, ROW2, v.primary);
  } else {
    drawTextCentered(f, v.country, ROW1, COLOR_TEAL);
    drawTextCentered(f, v.age, ROW2, COLOR_GRAY);
  }
}

static bool dxAvailable(const ScreenCtx &c) {
  if (c.demo) return true;
  const Spot *o[SPOTS_MAX];
  return freshSpots(c.data, c.s, SpotKind::Dx, nowEpoch(c), o) > 0;
}

static void dxRender(Frame &f, const ScreenCtx &c) {
  DxView v;
  if (!buildDx(c, v, false)) return drawNotice(f, "NO DX", "SPOTS");
  drawDx(f, v, c.page);
}

const ScreenDef SCREEN_DX_SPOT = {"dx_spot", "DX cluster spots", Tier::Live, 8, dxAvailable, dxRender, "[]", twoPages};

static bool dxWatchAvailable(const ScreenCtx &c) { return c.demo || alertLive(c, SCREEN_DX_WATCH, c.data.ev.dxWatch); }

static void dxWatchRender(Frame &f, const ScreenCtx &c) {
  DxView v;
  if (!buildDx(c, v, true)) return drawNotice(f, "NO WATCHED", "DX SPOT");
  drawDx(f, v, c.page);
}

const ScreenDef SCREEN_DX_WATCH = {"dx_watch", "Watched DX station or country", Tier::Alert, 10, dxWatchAvailable,
                                   dxWatchRender, "[]", twoPages};
