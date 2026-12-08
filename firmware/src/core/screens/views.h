#pragma once
// v2 screens (docs/LEGIBILITY.md, tools/mockups/v2.py). Each screen is split into build (data + settings + clock ->
// the strings and colors to show, already measured to fit) and draw (pixels: a line-by-line port of the matching
// function in v2.py, one call per page). The golden tests draw v2.py's inputs and compare with its frames; the build
// functions are tested on their own, including the fallbacks for text that does not fit.
#include <stdint.h>

#include "../astro.h"
#include "../icons_gen.h"
#include "registry.h"

// ---- the two layout grids (v2.py ROW, VAL_Y, SUB_Y) ----
constexpr int ROW0 = 1, ROW1 = 12, ROW2 = 23;   // text grid: three B8 rows; a header bar (y 0-9) may sit behind ROW0
constexpr int VAL_Y = 11, SUB_Y = 24;           // value grid: B12 value y 11-22, B8 line y 24-31
constexpr int TEXT_W = 62;                      // x 1..62: 1 px clear of both edges
constexpr uint32_t PULSE_ON_MS = 600, PULSE_PERIOD_MS = 1000;   // alerts pulse full <-> 35 % at 1 Hz ...
constexpr uint32_t PULSE_FOR_MS = 10000;                        // ... for their first 10 s on screen, then steady

// ---- shared helpers ----
bool ctxLocation(const ScreenCtx &c, double &lat, double &lon);   // demo mode falls back to the FN20 square center
struct LocalDay {
  int64_t start = 0, end = 0;
};
LocalDay localDay(const TzRule &tz, int64_t epoch, int addDays = 0);   // [start, end) of the local day (+ addDays)
SunDay sunDayCached(const LocalDay &d, double lat, double lon);       // small cache: screens redraw every 50 ms
void fmtLocal(const Settings &s, int64_t epoch, char *out, size_t n);   // "7:42P" / "19:42" in station.tz
void fmtLocalLong(const Settings &s, int64_t epoch, char *out, size_t n);   // "6:00 PM" / "18:00"
const Icon *findIcon(const Icon *table, size_t n, const char *name);
void drawIcon(Frame &f, const Icon *icon, int x, int y, int scale = 1);   // v2.py icon()
void drawBar(Frame &f, uint32_t color);                                   // v2.py bar(): y 0-9, full width
// v2.py moon_disc(): d x d disc at (x, y), illuminated fraction 0..1; the unlit part dark grey.
void drawMoonDisc(Frame &f, int x, int y, double frac, bool waxing, int d, bool south);
// First candidate that fits maxW px in B8 (the documented abbreviations, most complete first); if none does, the
// last one cut to fit with fitText. Returns the index used (n = cut).
int pickFit(const char *const *candidates, int n, char *out, size_t outN, int maxW = TEXT_W);
bool pulseBright(uint32_t msInScreen);   // false during the dim 400 ms of each second in the first 10 s
void auroraText(Aurora a, char *out, size_t n, uint32_t &color);   // "AURORA LOW", "NO AURORA", "AURORA HI", ...

// ---- clock (v2.py clock / clock_big) ----
struct ClockView {
  bool big = false;                        // display.clockStyle "big": clock_big
  char call[16] = "", time[8] = "", label[8] = "", sub[20] = "";
  uint32_t primary = 0;
};
void buildClock(const ScreenCtx &c, ClockView &v);
void drawClock(Frame &f, const ClockView &v);

// ---- boot (v2.py boot_stage / boot_end) ----
void drawBootStage(Frame &f, const char *const *calls, int n, int stage, uint32_t primary);
void drawBootEnd(Frame &f, const char *call, int year, uint32_t primary);

// ---- weather_now (2 pages: wind, humidity) ----
struct WeatherNowView {
  const char *icon = "cloudy";   // v2.py ICON_KINDS
  char temp[8] = "", unit[2] = "F", wind[24] = "", rh[16] = "";
};
bool buildWeatherNow(const ScreenCtx &c, WeatherNowView &v);
void drawWeatherNow(Frame &f, const WeatherNowView &v, int page);

// ---- forecast ----
struct ForecastDay {
  char dow[4] = "", hi[6] = "", lo[6] = "";
  const char *kind = "cloudy";
};
struct ForecastView {
  int n = 0;
  ForecastDay day[3];
};
bool buildForecast(const ScreenCtx &c, ForecastView &v);
void drawForecast(Frame &f, const ForecastView &v);

// ---- sun_moon (2 pages: rise / set / grayline, moon) ----
struct SunMoonView {
  char rise[12] = "", set[12] = "", gray[12] = "", pct[8] = "", word[8] = "";
  double frac = 0;
  bool waxing = true, south = false;
};
bool buildSunMoon(const ScreenCtx &c, SunMoonView &v);
void drawSunMoon(Frame &f, const SunMoonView &v, int page);

// ---- night_sky (2 pages: cloud + dark, moon + aurora) ----
struct NightSkyView {
  int go = -1;   // 1 GO, 0 NO IMAGING, -1 no cloud data (never GO)
  char cloud[16] = "", dark[20] = "", moon[16] = "", aurora[20] = "";
  uint32_t cloudColor = 0, auroraColor = 0;
};
// Tonight's cloud cover during astronomical darkness (-1 = unknown): the hourly values from the relay that overlap
// [darkStart, darkEnd]; the relay's whole-night average when none overlap; unknown when that is null too.
int nightCloudPercent(const WxData &w, int64_t darkStart, int64_t darkEnd);
bool buildNightSky(const ScreenCtx &c, NightSkyView &v);
void drawNightSky(Frame &f, const NightSkyView &v, int page);

// ---- bands (2 pages, the rating for now: day or night by the sun at the station) ----
struct BandsView {
  char sfi[6] = "--", k[4] = "-";
  bool day = true;
  char rating[BAND_ROWS] = {0, 0, 0, 0};   // 'G' 'F' 'P' or 0
};
bool bandsDaytime(const ScreenCtx &c);   // sun above the horizon at the station; no location: 06:00-17:59 local
bool buildBands(const ScreenCtx &c, BandsView &v);
void drawBands(Frame &f, const BandsView &v, int page);

// ---- severe (2 pages per alert: event, until; pulsing side rails) ----
constexpr int SEVERE_TEXT_W = 58;   // between the 2-px rails, 1 px clear of each
struct SevereView {
  int nEvent = 0, nWhen = 0;
  char event[3][32] = {}, when[3][16] = {};
  uint32_t color = 0;
  bool bright = true;
};
int activeAlerts(const ScreenCtx &c, const WxAlert *out[3]);   // not expired, most severe first
// v2.py wrap() + event_rows(): words abbreviated by the NWS table, greedy wrap at maxW px; more than 3 rows keeps
// the first two and the row with the event type (WARNING, WATCH, ...). Returns the row count.
int wrapEvent(const char *s, char lines[3][32], int maxW = SEVERE_TEXT_W);
bool buildSevere(const ScreenCtx &c, SevereView &v, int page);
void drawSevere(Frame &f, const SevereView &v, int page);

// ---- space (2 pages: Kp + G level, flare + aurora; page 1's bar pulses) ----
struct SpaceView {
  char kp[12] = "", g[4] = "", word[12] = "", flare[16] = "", aurora[20] = "";
  uint32_t color = 0, bar = 0, auroraColor = 0;
  bool bright = true;
};
bool spaceAlertActive(const Settings &s, const SpaceData &d);   // Kp >= kThreshold or X-ray >= flareClass
bool buildSpace(const ScreenCtx &c, SpaceView &v);
void drawSpace(Frame &f, const SpaceView &v, int page);

// ---- the hardware test card (v2.py testcard) ----
void drawTestCard(Frame &f, int page);   // page 1..3 of v2.py testcard (0 = the first-light pattern)

uint32_t auroraColor(Aurora a);   // unlikely / low gray, medium yellow, high green
void drawNotice(Frame &f, const char *l1, const char *l2 = nullptr);   // grey "not ready" text, 1 or 2 rows
