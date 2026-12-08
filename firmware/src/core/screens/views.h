#pragma once
// Phase 2 screens: each one is split into build (data + settings + clock -> the strings and colors to show) and draw
// (pixels, a line-by-line port of the matching function in tools/mockups/ham.py). The golden tests draw the mockup
// inputs and compare with assets/mockups/raw/*.png; the build functions are tested on their own.
#include <stdint.h>

#include "../astro.h"
#include "../icons_gen.h"
#include "registry.h"

// ---- shared helpers ----
// Station location; demo mode falls back to the FN20 square center when none is set.
bool ctxLocation(const ScreenCtx &c, double &lat, double &lon);
// Local calendar day containing `epoch` (+ addDays) in the station time zone: [start, end) epochs.
struct LocalDay {
  int64_t start = 0, end = 0;
};
LocalDay localDay(const TzRule &tz, int64_t epoch, int addDays = 0);
SunDay sunDayCached(const LocalDay &d, double lat, double lon);   // small cache: screens redraw every 50 ms
void fmtLocal(const Settings &s, int64_t epoch, char *out, size_t n);   // "7:42P" / "19:42" in station.tz
const Icon *findIcon(const Icon *table, size_t n, const char *name);
void drawIcon(Frame &f, const Icon *icon, int x, int y, bool mirror = false);
// Greedy word wrap at maxW px (ham.py wrap), at most maxLines; returns the line count.
int wrapText(const char *s, char lines[][32], int maxLines, int maxW = 62);

// ---- weather_now (ham.py weather_now) ----
struct WeatherNowView {
  const char *icon = "cloudy";   // ham.py WX_KINDS
  char temp[8] = "", unit[2] = "F", time[8] = "", wind[16] = "", rh[12] = "";
};
bool buildWeatherNow(const ScreenCtx &c, WeatherNowView &v);
void drawWeatherNow(Frame &f, const WeatherNowView &v);

// ---- forecast ----
struct ForecastDay {
  char dow[4] = "", hi[6] = "", lo[6] = "";
  const char *kind = "cloudy";   // ham.py FC_KINDS
};
struct ForecastView {
  int n = 0;
  ForecastDay day[3];
};
bool buildForecast(const ScreenCtx &c, ForecastView &v);
void drawForecast(Frame &f, const ForecastView &v);

// ---- night_sky ----
struct NightSkyView {
  char cloud[16] = "", dark[20] = "", aurora[20] = "", go[20] = "";
  uint32_t cloudColor = 0, auroraColor = 0, bar = 0;
  int moon = 0;
  bool south = false;
};
// Tonight's cloud cover during astronomical darkness (-1 = unknown): the hourly values from the relay that overlap
// [darkStart, darkEnd]; the relay's whole-night average when none overlap; unknown when that is null too.
int nightCloudPercent(const WxData &w, int64_t darkStart, int64_t darkEnd);
bool buildNightSky(const ScreenCtx &c, NightSkyView &v);
void drawNightSky(Frame &f, const NightSkyView &v);

// ---- sun_moon (design in style) ----
struct SunMoonView {
  char rise[12] = "", set[12] = "", gray[24] = "", moon[20] = "";
  int moonIdx = 0;
  bool south = false;
};
bool buildSunMoon(const ScreenCtx &c, SunMoonView &v);
void drawSunMoon(Frame &f, const SunMoonView &v);

// ---- bands ----
struct BandsView {
  char sfi[6] = "--", k[4] = "-";
  char day[BAND_ROWS] = {0, 0, 0, 0}, night[BAND_ROWS] = {0, 0, 0, 0};   // 'G' 'F' 'P' or 0
};
bool buildBands(const ScreenCtx &c, BandsView &v);
void drawBands(Frame &f, const BandsView &v);

// ---- severe (design in style) ----
struct SevereView {
  char header[20] = "WEATHER ALERT", event[48] = "", when[24] = "";
  uint32_t color = 0, bar = 0;
  bool on = true;
};
int activeAlerts(const ScreenCtx &c, const WxAlert *out[3]);   // not expired, most severe first
bool buildSevere(const ScreenCtx &c, SevereView &v);
void drawSevere(Frame &f, const SevereView &v);

// ---- space (design in style) ----
struct SpaceView {
  char kp[12] = "", g[4] = "", storm[20] = "", flare[16] = "", r[4] = "", aurora[20] = "";
  uint32_t gColor = 0, stormColor = 0, rColor = 0, auroraColor = 0, bar = 0;
  bool on = true;
};
bool spaceAlertActive(const Settings &s, const SpaceData &d);   // Kp >= kThreshold or X-ray >= flareClass
bool buildSpace(const ScreenCtx &c, SpaceView &v);
void drawSpace(Frame &f, const SpaceView &v);

uint32_t auroraColor(Aurora a);   // unlikely / low gray, medium yellow, high green
constexpr uint32_t ALERT_FLASH_ON_MS = 600, ALERT_FLASH_PERIOD_MS = 1000;   // onair.gif timing
constexpr uint32_t ALERT_CYCLE_MS = 5000;   // several alerts take turns
