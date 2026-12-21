// Night sky and Sun and moon: tools/mockups/v2.py night_sky() / sun_moon(), two pages each. Sun and moon come from
// core/astro for the station location; cloud cover from /v1/wx night.cloud; aurora from /v1/space kp.
//   night_sky: page 1 verdict bar (IMAGING GO green, NO IMAGING red, IMAGING ? dark grey = no cloud data, never
//              GO), the clear hours in tonight's astronomical darkness still to come ("CLEAR 23-03" / "TOO CLOUDY"; without hourly
//              values the average "CLOUD 13%"), the darkness line; page 2 navy bar "MOON 27%", the moonrise or
//              moonset in the dark hours, aurora. GO = at least one clear hour (2026-12-20).
//   sun_moon : page 1 RISE / SET / GRAY (next grayline start, NOW while in one); page 2 moon disc, percent, phase
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

// ---------------------------------------------------------------- night_sky
int nightCloudPercent(const WxData &w, int64_t darkStart, int64_t darkEnd) {
  if (w.ts > 0 && w.haveOffset && darkEnd > darkStart) {
    // the relay's night: 18:00 local on the evening date (before 06:00 the night in progress), 13 hourly values
    const int64_t local = w.ts + w.utcOffset;
    int64_t day = local >= 0 ? local / 86400 : (local - 86399) / 86400;
    if ((local - day * 86400) / 3600 < 6) day--;
    const int64_t start = day * 86400 + 18 * 3600 - w.utcOffset;
    int sum = 0, count = 0;
    for (int i = 0; i < w.nCloud; i++) {
      if (w.cloud[i] < 0) continue;
      const int64_t t0 = start + (int64_t)i * 3600, t1 = t0 + 3600;
      if (t0 < darkEnd && t1 > darkStart) {
        sum += w.cloud[i];
        count++;
      }
    }
    if (count) return (sum + count / 2) / count;
  }
  return w.cloudAvg;
}

// The hourly grid the cloud values sit on: hourly.cloud from hourlyT0, else night.cloud from 18:00 local on the
// relay's evening date (before 06:00 the night in progress). Returns the count; t0 = start of value 0.
static int cloudGrid(const WxData &w, int64_t &t0, const int8_t *&vals) {
  if (w.nHourly > 0) {
    t0 = w.hourlyT0;
    vals = w.hourly;
    return w.nHourly;
  }
  if (w.ts <= 0 || !w.haveOffset) return 0;
  const int64_t local = w.ts + w.utcOffset;
  int64_t day = local >= 0 ? local / 86400 : (local - 86399) / 86400;
  if ((local - day * 86400) / 3600 < 6) day--;
  t0 = day * 86400 + 18 * 3600 - w.utcOffset;
  vals = w.cloud;
  return w.nCloud;
}

ClearHours clearHours(const WxData &w, int64_t darkStart, int64_t darkEnd, int maxCloud) {
  ClearHours r;
  int64_t t0 = 0;
  const int8_t *vals = nullptr;
  const int n = cloudGrid(w, t0, vals);
  if (!n || darkEnd <= darkStart) return r;
  int64_t runStart = 0;
  for (int i = 0; i < n; i++) {
    const int64_t a = t0 + (int64_t)i * 3600, b = a + 3600;
    if (b <= darkStart || a >= darkEnd) continue;
    const bool known = vals[i] >= 0, clear = known && vals[i] <= maxCloud;
    r.known |= known;
    if (!clear) {
      runStart = 0;
      continue;
    }
    r.clear++;
    if (!runStart) runStart = a;
    if (b - runStart > r.runEnd - r.runStart) {
      r.runStart = runStart;
      r.runEnd = b;
    }
  }
  return r;
}

bool moonEventIn(const Settings &s, double lat, double lon, int64_t from, int64_t to, int64_t &at, bool &rising,
                 bool &up) {
  at = 0;
  for (int k = 0; k < 2; k++) {   // the window is at most a night: it touches today and tomorrow
    const MoonDay md = moonDayCached(localDay(s.tzRule, from, k), lat, lon);
    if (md.rise >= from && md.rise < to && (!at || md.rise < at)) {
      at = md.rise;
      rising = true;
    }
    if (md.set >= from && md.set < to && (!at || md.set < at)) {
      at = md.set;
      rising = false;
    }
  }
  up = moonAltitude(from + (to - from) / 2, lat, lon) > 0;
  return at != 0;
}

bool buildNightSky(const ScreenCtx &c, NightSkyView &v) {
  double lat, lon;
  if (!ctxLocation(c, lat, lon) || !c.now.valid()) return false;
  const int64_t now = c.now.epoch;
  const SunDay yd = sunDayCached(localDay(c.s.tzRule, now, -1), lat, lon);
  const SunDay td = sunDayCached(localDay(c.s.tzRule, now, 0), lat, lon);
  const SunDay tm = sunDayCached(localDay(c.s.tzRule, now, 1), lat, lon);
  int64_t darkStart = 0, darkEnd = 0;
  char t[12], a[24], b[24];
  // the documented short forms: "DARK TIL 5:41A" (71 px) -> "UNTIL 5:41A", "NO FULL DARK" -> "NO DARK", ...
  auto until = [&](int64_t e) {
    fmtLocal(c.s, e, t, sizeof t);
    snprintf(a, sizeof a, "DARK TIL %s", t);
    snprintf(b, sizeof b, "UNTIL %s", t);
    const char *cands[] = {a, b};
    pickFit(cands, 2, v.dark, sizeof v.dark);
  };
  auto pick2 = [&](const char *x, const char *y) {
    const char *cands[] = {x, y};
    pickFit(cands, 2, v.dark, sizeof v.dark);
  };
  if (td.astroDawn && now < td.astroDawn) {   // small hours: the night in progress
    darkStart = yd.astroDusk;
    darkEnd = td.astroDawn;
    until(darkEnd);
  } else if (td.astroDusk) {
    darkStart = td.astroDusk;
    darkEnd = tm.astroDawn;
    if (now < darkStart) {
      fmtLocal(c.s, darkStart, t, sizeof t);
      snprintf(a, sizeof a, "DARK %s", t);
      pick2(a, t);
    } else if (darkEnd) {
      until(darkEnd);
    } else {
      pick2("DARK ALL NIGHT", "ALL NIGHT");
    }
  } else if (sunAltitude(now, lat, lon) < SUN_ASTRO_ALT) {
    pick2("DARK ALL DAY", "ALL DARK");
  } else {
    pick2("NO FULL DARK", "NO DARK");
  }

  const bool wxFresh = c.demo || dataFresh(c.data, FEED_WX, now);
  // the dark hours still to come (in the dark: from now on, so a clear spell that is over does not say GO)
  const ClearHours ch =
      wxFresh ? clearHours(c.data.wx, darkStart > now ? darkStart : now, darkEnd, c.s.imagingCloudMax) : ClearHours();
  const int cloud = wxFresh ? nightCloudPercent(c.data.wx, darkStart, darkEnd) : -1;
  if (ch.known) {   // hourly values in the dark: GO with at least one clear hour; the longest run, 24 h hours
    v.go = ch.clear > 0 ? 1 : 0;
    if (v.go) {
      const LocalTime a = tzLocal(c.s.tzRule, ch.runStart), b = tzLocal(c.s.tzRule, ch.runEnd);
      snprintf(v.cloud, sizeof v.cloud, "CLEAR %02d-%02d", a.hour, b.hour);
    } else {
      snprintf(v.cloud, sizeof v.cloud, "TOO CLOUDY");
    }
    v.cloudColor = v.go ? COLOR_GREEN : COLOR_RED;
  } else if (cloud >= 0) {   // no hourly values in the dark (no dark window tonight): the night's average
    v.go = cloud <= c.s.imagingCloudMax ? 1 : 0;
    snprintf(v.cloud, sizeof v.cloud, "CLOUD %d%%", cloud);
    v.cloudColor = v.go ? COLOR_GREEN : COLOR_RED;
  } else {   // unknown is never GO
    v.go = -1;
    snprintf(v.cloud, sizeof v.cloud, "CLOUD --");
    v.cloudColor = COLOR_GRAY;
  }
  const MoonPhase ph = moonPhase(now);
  snprintf(v.moon, sizeof v.moon, "MOON %d%%", (int)lround(ph.illum * 100));
  // moonrise / moonset in the dark hours still to come (no dark tonight, or it is over: the next 12 h)
  int64_t from = now, to = darkEnd;
  if (darkEnd > now) {
    if (darkStart > now) from = darkStart;
  } else {
    to = now + 12 * 3600;
  }
  int64_t at;
  bool rising, up;
  if (moonEventIn(c.s, lat, lon, from, to, at, rising, up)) {
    fmtLocal(c.s, at, t, sizeof t);
    snprintf(a, sizeof a, "%s %s", rising ? "RISES" : "SETS", t);
    snprintf(b, sizeof b, "%s %s", rising ? "RISE" : "SET", t);
    const char *cands[] = {a, b};
    pickFit(cands, 2, v.event, sizeof v.event);
  } else {
    snprintf(v.event, sizeof v.event, "%s", up ? "STAYS UP" : "STAYS DOWN");
  }
  const SpaceData &sp = c.data.space;
  if ((c.demo || dataFresh(c.data, FEED_SPACE, now)) && sp.kp >= 0) {
    auroraText(auroraChance(geomagneticLatitude(lat, lon), sp.kp), v.aurora, sizeof v.aurora, v.auroraColor);
  } else {
    snprintf(v.aurora, sizeof v.aurora, "AURORA --");
    v.auroraColor = COLOR_GRAY;
  }
  return true;
}

void drawNightSky(Frame &f, const NightSkyView &v, int page) {
  f.clear();
  if (page == 0) {
    drawBar(f, v.go < 0 ? COLOR_DGRAY : v.go ? COLOR_GREEN35 : COLOR_RED35);
    drawTextCentered(f, v.go < 0 ? "IMAGING ?" : v.go ? "IMAGING GO" : "NO IMAGING", ROW0, COLOR_WHITE);
    drawTextCentered(f, v.cloud, ROW1, v.cloudColor);
    drawTextCentered(f, v.dark, ROW2, COLOR_WHITE);
  } else {   // the moon
    drawBar(f, COLOR_NAVY);
    drawTextCentered(f, v.moon, ROW0, COLOR_MOON);
    drawTextCentered(f, v.event, ROW1, COLOR_WHITE);
    drawTextCentered(f, v.aurora, ROW2, v.auroraColor);
  }
}

static bool nightAvailable(const ScreenCtx &c) {
  double la, lo;
  return c.demo || (ctxLocation(c, la, lo) && c.now.valid());
}

static void nightRender(Frame &f, const ScreenCtx &c) {
  NightSkyView v;
  if (!buildNightSky(c, v)) return drawNotice(f, "SET YOUR", "GRID");
  drawNightSky(f, v, c.page);
}

static int twoPages(const ScreenCtx &) { return 2; }

const ScreenDef SCREEN_NIGHT_SKY = {"night_sky", "Night sky", Tier::Ambient, 8, nightAvailable, nightRender, "[]",
                                    twoPages};

// ---------------------------------------------------------------- sun_moon
bool buildSunMoon(const ScreenCtx &c, SunMoonView &v) {
  double lat, lon;
  if (!ctxLocation(c, lat, lon) || !c.now.valid()) return false;
  v.primary = themeColor(c.s.theme);
  const int64_t now = c.now.epoch;
  const SunDay td = sunDayCached(localDay(c.s.tzRule, now, 0), lat, lon);
  const SunDay tm = sunDayCached(localDay(c.s.tzRule, now, 1), lat, lon);
  const SunDay &show = (td.set && now > td.set) ? tm : td;   // after sunset: tomorrow's times
  if (show.rise) fmtLocal(c.s, show.rise, v.rise, sizeof v.rise);
  else snprintf(v.rise, sizeof v.rise, "--");
  if (show.set) fmtLocal(c.s, show.set, v.set, sizeof v.set);
  else snprintf(v.set, sizeof v.set, "--");

  // the grayline window in progress ("NOW") or next (its start): morning (civil dawn .. sun at +6), evening
  // (+6 .. civil dusk). v2 dropped the end time.
  const Window wins[4] = {{td.civilDawn, td.grayAmEnd}, {td.grayPmStart, td.civilDusk},
                          {tm.civilDawn, tm.grayAmEnd}, {tm.grayPmStart, tm.civilDusk}};
  snprintf(v.gray, sizeof v.gray, "NONE");
  for (const Window &w : wins)
    if (w.start && w.end && w.valid() && w.end > now) {
      if (w.start <= now) snprintf(v.gray, sizeof v.gray, "NOW");
      else fmtLocal(c.s, w.start, v.gray, sizeof v.gray);
      break;
    }

  const MoonPhase ph = moonPhase(now);
  const int pct = (int)lround(ph.illum * 100);
  v.frac = ph.illum;
  v.waxing = ph.waxing();
  v.south = lat < 0;
  snprintf(v.pct, sizeof v.pct, "%d%%", pct);
  snprintf(v.word, sizeof v.word, "%s", pct <= 0 ? "NEW" : pct >= 100 ? "FULL" : v.waxing ? "WAXING" : "WANING");
  return true;
}

void drawSunMoon(Frame &f, const SunMoonView &v, int page) {
  f.clear();
  if (page == 0) {
    const struct {
      int y;
      const char *label;
      uint32_t color;
      const char *value;
    } rows[3] = {{ROW0, "RISE", COLOR_YELLOW, v.rise}, {ROW1, "SET", v.primary, v.set}, {ROW2, "GRAY", COLOR_TEAL, v.gray}};
    for (const auto &r : rows) {
      drawText(f, r.label, 1, r.y, r.color);
      drawTextRight(f, r.value, 62, r.y, COLOR_WHITE);
    }
    return;
  }
  drawBar(f, COLOR_NAVY);
  drawTextCentered(f, "MOON", ROW0, COLOR_MOON);
  drawMoonDisc(f, 3, 12, v.frac, v.waxing, 18, v.south);
  drawText(f, v.pct, 26 + (36 - textWidth(v.pct)) / 2, 12, COLOR_WHITE);
  drawText(f, v.word, 24 + (39 - textWidth(v.word)) / 2, 23, COLOR_GRAY);
}

static bool sunMoonAvailable(const ScreenCtx &c) {
  double la, lo;
  return c.demo || (ctxLocation(c, la, lo) && c.now.valid());
}

static void sunMoonRender(Frame &f, const ScreenCtx &c) {
  SunMoonView v;
  if (!buildSunMoon(c, v)) return drawNotice(f, "SET YOUR", "GRID");
  drawSunMoon(f, v, c.page);
}

const ScreenDef SCREEN_SUN_MOON = {"sun_moon", "Sun and moon", Tier::Ambient, 8, sunMoonAvailable, sunMoonRender, "[]",
                                   twoPages};
