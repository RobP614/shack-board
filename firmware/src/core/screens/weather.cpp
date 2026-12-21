// Weather now + forecast: tools/mockups/v2.py weather_now() / forecast(). Data: /v1/wx (cur, daily). Units follow
// the request the data came from (location.units).
//   weather_now: 28x20 icon (2x), temperature in B16 (B12 when wider than 23 px), degree + unit in grey (dropped
//                when the number is too wide); bottom row page 1 wind ("WNW 12 G24" with gusts at least 5 above
//                the wind), page 2 feels-like when 3 or more from the temperature, else humidity.
//   forecast   : one row per day: day, icon, high, low (a row whose high is wider than 12 px drops its icon);
//                page 2 (when the relay sent any): rain icon (snow on a snow day) and chance of precipitation.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

constexpr int WX_GUST_MIN_DIFF = 5;    // gusts shown when at least this much above the wind (mph or km/h)
constexpr int WX_FEELS_MIN_DIFF = 3;   // feels-like shown when at least this far from the temperature

static void fmtTemp(float t, char *out, size_t n) { snprintf(out, n, "%d", (int)lroundf(t)); }
static int floorDiv2(int v) { return v >= 0 ? v / 2 : -((-v + 1) / 2); }   // Python v // 2

void drawNotice(Frame &f, const char *l1, const char *l2) {   // "NO WEATHER" / "YET": data not there yet
  f.clear();
  drawTextCentered(f, l1, l2 ? 7 : 12, COLOR_GRAY);
  if (l2) drawTextCentered(f, l2, 18, COLOR_GRAY);
}

// ---------------------------------------------------------------- weather_now
bool buildWeatherNow(const ScreenCtx &c, WeatherNowView &v) {
  const WxData &w = c.data.wx;
  if (!w.cur.have) return false;
  v.icon = wmoKind(w.cur.code, w.cur.day);
  fmtTemp(w.cur.t, v.temp, sizeof v.temp);
  snprintf(v.unit, sizeof v.unit, "%s", w.siUnits ? "C" : "F");
  // "WNW 12 MPH" -> "WNW 12" (a 3-digit speed); no direction: "WIND 12 MPH"; no wind: "WIND --"
  char a[24], b[24];
  const int spd = (int)lroundf(w.cur.wind);
  const char *dir = w.cur.dir[0] ? w.cur.dir : "WIND";
  if (!w.cur.haveWind) {
    snprintf(v.wind, sizeof v.wind, "WIND --");
  } else {
    char g[24];
    const int gust = w.cur.haveGust ? (int)lroundf(w.cur.gust) : -1;
    snprintf(g, sizeof g, "%s %d G%d", dir, spd, gust);   // gusts: the unit drops ("WNW 12 G24")
    snprintf(a, sizeof a, "%s %d %s", dir, spd, w.siUnits ? "KPH" : "MPH");
    snprintf(b, sizeof b, "%s %d", dir, spd);
    if (gust >= spd + WX_GUST_MIN_DIFF && textWidth(g) <= TEXT_W) {
      snprintf(v.wind, sizeof v.wind, "%s", g);
    } else {
      const char *cands[] = {a, b};
      pickFit(cands, 2, v.wind, sizeof v.wind);
    }
  }
  const int t = (int)lroundf(w.cur.t), feels = (int)lroundf(w.cur.feels);
  if (w.cur.haveFeels && abs(feels - t) >= WX_FEELS_MIN_DIFF) snprintf(v.rh, sizeof v.rh, "FEELS %d", feels);
  else if (w.cur.haveRh) snprintf(v.rh, sizeof v.rh, "HUMID %d%%", (int)lroundf(w.cur.rh));
  else snprintf(v.rh, sizeof v.rh, "HUMID --");
  return true;
}

void drawWeatherNow(Frame &f, const WeatherNowView &v, int page) {
  f.clear();
  drawIcon(f, findIcon(WX_ICONS, WX_ICON_COUNT, v.icon), 1, 1, 2);
  const bool b16 = textWidth(v.temp, FONT_B16, 1, 2) <= 23;
  const Font &font = b16 ? FONT_B16 : FONT_B12;
  const int sp = b16 ? 2 : 1;
  int wt = textWidth(v.temp, font, 1, sp) + 2 + 2 + 1 + 5;
  const bool withUnit = wt <= 34;
  if (!withUnit) wt = textWidth(v.temp, font, 1, sp);
  int x = 30 + floorDiv2(34 - wt);
  x = drawText(f, v.temp, x, 2, COLOR_WHITE, font, 1, sp);
  if (withUnit) {
    char u[4];
    snprintf(u, sizeof u, "*%s", v.unit);
    drawText(f, u, x, 2, COLOR_GRAY);
  }
  drawTextCentered(f, page == 0 ? v.wind : v.rh, 23, COLOR_WHITE);
}

static bool weatherAvailable(const ScreenCtx &c) {
  double la, lo;
  if (c.demo) return true;
  return ctxLocation(c, la, lo) && dataFresh(c.data, FEED_WX, c.now.epoch) && c.data.wx.cur.have;
}

static void weatherRender(Frame &f, const ScreenCtx &c) {
  WeatherNowView v;
  if (!buildWeatherNow(c, v)) return drawNotice(f, "NO WEATHER", "YET");
  drawWeatherNow(f, v, c.page);
}

static int twoPages(const ScreenCtx &) { return 2; }

const ScreenDef SCREEN_WEATHER_NOW = {"weather_now", "Weather now", Tier::Ambient, 8, weatherAvailable, weatherRender,
                                      "[]", twoPages};

// ---------------------------------------------------------------- forecast
constexpr int FC_ICON_X = 22, FC_HI_R = 48, FC_LO_R = 62;   // v2.py

bool buildForecast(const ScreenCtx &c, ForecastView &v) {
  const WxData &w = c.data.wx;
  v.n = w.nDaily < 3 ? w.nDaily : 3;
  for (int i = 0; i < v.n; i++) {
    const WxDaily &d = w.daily[i];
    ForecastDay &o = v.day[i];
    snprintf(o.dow, sizeof o.dow, "%s", d.dow);
    if (d.haveHi) fmtTemp(d.hi, o.hi, sizeof o.hi);
    else snprintf(o.hi, sizeof o.hi, "--");
    if (d.haveLo) fmtTemp(d.lo, o.lo, sizeof o.lo);
    else snprintf(o.lo, sizeof o.lo, "--");
    o.kind = wmoForecastKind(d.code);
    if (d.pop >= 0) {
      snprintf(o.pop, sizeof o.pop, "%d%%", d.pop > 100 ? 100 : d.pop);
      v.havePop = true;
    }
  }
  return v.n > 0;
}

void drawForecast(Frame &f, const ForecastView &v, int page) {
  f.clear();
  for (int i = 0; i < v.n && i < 3; i++) {
    const ForecastDay &d = v.day[i];
    const int y = 1 + i * 11;
    drawText(f, d.dow, 1, y, COLOR_GRAY);
    if (page == 1) {   // chance of precipitation
      drawIcon(f, findIcon(WX_ICONS, WX_ICON_COUNT, strcmp(d.kind, "snow") ? "rain" : "snow"), FC_ICON_X, y - 1);
      drawTextRight(f, d.pop, FC_LO_R, y, COLOR_WHITE);
      continue;
    }
    if (FC_HI_R + 1 - textWidth(d.hi) >= FC_ICON_X + ICON_W + 1)
      drawIcon(f, findIcon(WX_ICONS, WX_ICON_COUNT, d.kind), FC_ICON_X, y - 1);
    drawTextRight(f, d.hi, FC_HI_R, y, COLOR_WHITE);
    drawTextRight(f, d.lo, FC_LO_R, y, COLOR_TEAL);
  }
}

static bool forecastAvailable(const ScreenCtx &c) {
  double la, lo;
  if (c.demo) return true;
  return ctxLocation(c, la, lo) && dataFresh(c.data, FEED_WX, c.now.epoch) && c.data.wx.nDaily > 0;
}

static void forecastRender(Frame &f, const ScreenCtx &c) {
  ForecastView v;
  buildForecast(c, v);
  drawForecast(f, v, c.page);
}

static int forecastPages(const ScreenCtx &c) {
  ForecastView v;
  buildForecast(c, v);
  return v.havePop ? 2 : 1;
}

const ScreenDef SCREEN_FORECAST = {"forecast", "Forecast", Tier::Ambient, 8, forecastAvailable, forecastRender, "[]",
                                   forecastPages};
