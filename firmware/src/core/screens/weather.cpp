// Weather now + forecast: tools/mockups/ham.py weather_now() / forecast() (assets/mockups/raw/weather_now_raw.png,
// forecast_raw.png). Data: /v1/wx (cur, daily). Units follow the request the data came from (location.units).
#include <math.h>
#include <stdio.h>

#include "../colors.h"
#include "views.h"

static void fmtTemp(float t, char *out, size_t n) { snprintf(out, n, "%d", (int)lroundf(t)); }

// ---------------------------------------------------------------- weather_now
bool buildWeatherNow(const ScreenCtx &c, WeatherNowView &v) {
  const WxData &w = c.data.wx;
  if (!w.cur.have) return false;
  v.icon = wmoKind(w.cur.code, w.cur.day);
  fmtTemp(w.cur.t, v.temp, sizeof v.temp);
  snprintf(v.unit, sizeof v.unit, "%s", w.siUnits ? "C" : "F");
  if (c.now.valid()) fmtLocal(c.s, c.now.epoch, v.time, sizeof v.time);
  else snprintf(v.time, sizeof v.time, "--:--");
  if (!w.cur.haveWind) snprintf(v.wind, sizeof v.wind, "WIND --");
  else if (w.cur.dir[0]) snprintf(v.wind, sizeof v.wind, "%s %d", w.cur.dir, (int)lroundf(w.cur.wind));
  else snprintf(v.wind, sizeof v.wind, "WIND %d", (int)lroundf(w.cur.wind));
  if (w.cur.haveRh) snprintf(v.rh, sizeof v.rh, "RH %d", (int)lroundf(w.cur.rh));
  else snprintf(v.rh, sizeof v.rh, "RH --");
  return true;
}

void drawWeatherNow(Frame &f, const WeatherNowView &v) {
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NAVY);
  drawText(f, "WX NOW", 1, 1, COLOR_WHITE);
  drawTextRight(f, v.time, 62, 1, COLOR_GRAY);
  drawIcon(f, findIcon(WX_ICONS, WX_ICON_COUNT, v.icon), 3, 10);
  const int x = drawText(f, v.temp, 22, 9, COLOR_WHITE, FONT_F5, 2);
  drawText(f, v.unit, x + 1, 9, COLOR_GRAY);
  drawText(f, v.wind, 1, 27, COLOR_GRAY);
  drawTextRight(f, v.rh, 62, 27, COLOR_GRAY);
}

static bool weatherAvailable(const ScreenCtx &c) {
  double la, lo;
  if (c.demo) return true;
  return ctxLocation(c, la, lo) && dataFresh(c.data, FEED_WX, c.now.epoch) && c.data.wx.cur.have;
}

static void weatherRender(Frame &f, const ScreenCtx &c) {
  WeatherNowView v;
  if (!buildWeatherNow(c, v)) {
    f.clear();
    drawTextCentered(f, "NO WEATHER YET", 13, COLOR_GRAY);
    return;
  }
  drawWeatherNow(f, v);
}

const ScreenDef SCREEN_WEATHER_NOW = {"weather_now", "Weather now", Tier::Ambient, 8, weatherAvailable, weatherRender, "[]"};

// ---------------------------------------------------------------- forecast
bool buildForecast(const ScreenCtx &c, ForecastView &v) {
  const WxData &w = c.data.wx;
  v.n = w.nDaily;
  for (int i = 0; i < v.n; i++) {
    const WxDaily &d = w.daily[i];
    ForecastDay &o = v.day[i];
    snprintf(o.dow, sizeof o.dow, "%s", d.dow);
    if (d.haveHi) fmtTemp(d.hi, o.hi, sizeof o.hi);
    else snprintf(o.hi, sizeof o.hi, "--");
    if (d.haveLo) fmtTemp(d.lo, o.lo, sizeof o.lo);
    else snprintf(o.lo, sizeof o.lo, "--");
    o.kind = wmoForecastKind(d.code);
  }
  return v.n > 0;
}

void drawForecast(Frame &f, const ForecastView &v) {
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NAVY);
  drawTextCentered(f, "FORECAST", 1, COLOR_WHITE);
  for (int i = 0; i < v.n && i < 3; i++) {
    const int cx = 11 + i * 21;
    drawTextCentered(f, v.day[i].dow, 9, COLOR_GRAY, FONT_F3, 1, cx);
    drawIcon(f, findIcon(FC_ICONS, FC_ICON_COUNT, v.day[i].kind), cx, 15);
    drawTextCentered(f, v.day[i].hi, 21, COLOR_WHITE, FONT_F3, 1, cx);
    drawTextCentered(f, v.day[i].lo, 27, COLOR_TEAL, FONT_F3, 1, cx);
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
  drawForecast(f, v);
}

const ScreenDef SCREEN_FORECAST = {"forecast", "Forecast", Tier::Ambient, 8, forecastAvailable, forecastRender, "[]"};
