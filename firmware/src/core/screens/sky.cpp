// Night sky (tools/mockups/ham.py night_sky(), assets/mockups/raw/night_sky_raw.png) and Sun and moon (ham.py
// sun_moon(), design in style: assets/mockups/raw/sun_moon_raw.png). Sun and moon come from core/astro for the
// station location; cloud cover from /v1/wx night.cloud; aurora from /v1/space kp.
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

bool buildNightSky(const ScreenCtx &c, NightSkyView &v) {
  double lat, lon;
  if (!ctxLocation(c, lat, lon) || !c.now.valid()) return false;
  const int64_t now = c.now.epoch;
  const SunDay yd = sunDayCached(localDay(c.s.tzRule, now, -1), lat, lon);
  const SunDay td = sunDayCached(localDay(c.s.tzRule, now, 0), lat, lon);
  const SunDay tm = sunDayCached(localDay(c.s.tzRule, now, 1), lat, lon);
  int64_t darkStart = 0, darkEnd = 0;
  char t[12];
  if (td.astroDawn && now < td.astroDawn) {   // small hours: the night in progress
    darkStart = yd.astroDusk;
    darkEnd = td.astroDawn;
    fmtLocal(c.s, darkEnd, t, sizeof t);
    snprintf(v.dark, sizeof v.dark, "DARK TIL %s", t);
  } else if (td.astroDusk) {
    darkStart = td.astroDusk;
    darkEnd = tm.astroDawn;
    if (now < darkStart) {
      fmtLocal(c.s, darkStart, t, sizeof t);
      snprintf(v.dark, sizeof v.dark, "DARK %s", t);
    } else if (darkEnd) {
      fmtLocal(c.s, darkEnd, t, sizeof t);
      snprintf(v.dark, sizeof v.dark, "DARK TIL %s", t);
    } else {
      snprintf(v.dark, sizeof v.dark, "DARK ALL NIGHT");
    }
  } else if (sunAltitude(now, lat, lon) < SUN_ASTRO_ALT) {
    snprintf(v.dark, sizeof v.dark, "DARK ALL DAY");
  } else {
    snprintf(v.dark, sizeof v.dark, "NO FULL DARK");
  }

  const int cloud = (c.demo || dataFresh(c.data, FEED_WX, now)) ? nightCloudPercent(c.data.wx, darkStart, darkEnd) : -1;
  if (cloud >= 0) {
    const bool go = cloud <= c.s.imagingCloudMax;
    snprintf(v.cloud, sizeof v.cloud, "CLOUD %d%%", cloud);
    v.cloudColor = go ? COLOR_GREEN : COLOR_RED;
    v.bar = go ? COLOR_GO_BAR : COLOR_NOGO_BAR;
    snprintf(v.go, sizeof v.go, "%s", go ? "IMAGING: GO" : "IMAGING: NO GO");
  } else {   // unknown is never GO
    snprintf(v.cloud, sizeof v.cloud, "CLOUD --");
    v.cloudColor = COLOR_GRAY;
    v.bar = COLOR_DGRAY;
    snprintf(v.go, sizeof v.go, "NO CLOUD DATA");
  }

  const SpaceData &sp = c.data.space;
  if ((c.demo || dataFresh(c.data, FEED_SPACE, now)) && sp.kp >= 0) {
    const Aurora a = auroraChance(geomagneticLatitude(lat, lon), sp.kp);
    snprintf(v.aurora, sizeof v.aurora, "AURORA %s", auroraWord(a));
    v.auroraColor = auroraColor(a);
  } else {
    snprintf(v.aurora, sizeof v.aurora, "AURORA --");
    v.auroraColor = COLOR_GRAY;
  }
  v.moon = moonPhase(now).index;
  v.south = lat < 0;
  return true;
}

void drawNightSky(Frame &f, const NightSkyView &v) {
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NIGHT_HDR);
  drawTextCentered(f, "NIGHT SKY", 1, COLOR_WHITE);
  drawIcon(f, &MOON_ICONS[v.moon & 7], 56, 13, v.south);
  drawText(f, v.cloud, 1, 9, v.cloudColor);
  drawText(f, v.dark, 1, 15, COLOR_WHITE);
  drawText(f, v.aurora, 1, 21, v.auroraColor);
  f.rect(0, 26, 63, 31, v.bar);
  drawTextCentered(f, v.go, 27, COLOR_WHITE);
}

static bool nightAvailable(const ScreenCtx &c) {
  double la, lo;
  return c.demo || (ctxLocation(c, la, lo) && c.now.valid());
}

static void nightRender(Frame &f, const ScreenCtx &c) {
  NightSkyView v;
  if (!buildNightSky(c, v)) {
    f.clear();
    drawTextCentered(f, "SET YOUR GRID", 13, COLOR_GRAY);
    return;
  }
  drawNightSky(f, v);
}

const ScreenDef SCREEN_NIGHT_SKY = {"night_sky", "Night sky", Tier::Ambient, 8, nightAvailable, nightRender, "[]"};

// ---------------------------------------------------------------- sun_moon
// "4:03-5:06P" (12 h, one suffix when both match), "16:03-17:06" (24 h).
static void fmtWindow(const Settings &s, int64_t a, int64_t b, char *out, size_t n) {
  char x[12], y[12];
  fmtLocal(s, a, x, sizeof x);
  fmtLocal(s, b, y, sizeof y);
  const size_t lx = strlen(x), ly = strlen(y);
  if (!s.clock24 && lx && ly && x[lx - 1] == y[ly - 1]) x[lx - 1] = 0;
  snprintf(out, n, "%s-%s", x, y);
}

bool buildSunMoon(const ScreenCtx &c, SunMoonView &v) {
  double lat, lon;
  if (!ctxLocation(c, lat, lon) || !c.now.valid()) return false;
  const int64_t now = c.now.epoch;
  const SunDay td = sunDayCached(localDay(c.s.tzRule, now, 0), lat, lon);
  const SunDay tm = sunDayCached(localDay(c.s.tzRule, now, 1), lat, lon);
  const SunDay &show = (td.set && now > td.set) ? tm : td;   // after sunset: tomorrow's times
  if (show.rise) fmtLocal(c.s, show.rise, v.rise, sizeof v.rise);
  else snprintf(v.rise, sizeof v.rise, "--");
  if (show.set) fmtLocal(c.s, show.set, v.set, sizeof v.set);
  else snprintf(v.set, sizeof v.set, "--");

  // the grayline window in progress or next: morning (civil dawn .. sun at +6), evening (+6 .. civil dusk)
  const Window wins[4] = {{td.civilDawn, td.grayAmEnd}, {td.grayPmStart, td.civilDusk},
                          {tm.civilDawn, tm.grayAmEnd}, {tm.grayPmStart, tm.civilDusk}};
  snprintf(v.gray, sizeof v.gray, "NONE");
  for (const Window &w : wins)
    if (w.start && w.end && w.valid() && w.end > now) {
      fmtWindow(c.s, w.start, w.end, v.gray, sizeof v.gray);
      break;
    }

  const MoonPhase ph = moonPhase(now);
  const int pct = (int)lround(ph.illum * 100);
  if (pct <= 0) snprintf(v.moon, sizeof v.moon, "NEW");
  else if (pct >= 100) snprintf(v.moon, sizeof v.moon, "FULL");
  else snprintf(v.moon, sizeof v.moon, "%d%% %s", pct, ph.waxing() ? "WAXING" : "WANING");
  v.moonIdx = ph.index;
  v.south = lat < 0;
  return true;
}

void drawSunMoon(Frame &f, const SunMoonView &v) {
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NAVY);
  drawTextCentered(f, "SUN AND MOON", 1, COLOR_WHITE);
  drawIcon(f, &MOON_ICONS[v.moonIdx & 7], 56, 13, v.south);
  const struct {
    const char *label;
    uint32_t color;
    const char *value;
  } rows[4] = {{"RISE", COLOR_YELLOW, v.rise}, {"SET", COLOR_AMBER, v.set}, {"GRAY", COLOR_TEAL, v.gray},
               {"MOON", COLOR_MOON, v.moon}};
  for (int i = 0; i < 4; i++) {
    drawText(f, rows[i].label, 1, 9 + i * 6, rows[i].color);
    drawText(f, rows[i].value, 21, 9 + i * 6, COLOR_WHITE);
  }
}

static bool sunMoonAvailable(const ScreenCtx &c) {
  double la, lo;
  return c.demo || (ctxLocation(c, la, lo) && c.now.valid());
}

static void sunMoonRender(Frame &f, const ScreenCtx &c) {
  SunMoonView v;
  if (!buildSunMoon(c, v)) {
    f.clear();
    drawTextCentered(f, "SET YOUR GRID", 13, COLOR_GRAY);
    return;
  }
  drawSunMoon(f, v);
}

const ScreenDef SCREEN_SUN_MOON = {"sun_moon", "Sun and moon", Tier::Ambient, 8, sunMoonAvailable, sunMoonRender, "[]"};
