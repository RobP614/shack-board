// Native tests for the v2 screens: pixel-exact golden frames (tools/mockups/v2.py, test/gen/expected_frames.h from
// tools/gen_expected.py), full-path renders from relay JSON + settings + clock, the build (data -> text) rules and
// their fallbacks for text that does not fit, paging, alert-tier rotation, demo mode, and the bold-style checker
// (tools/mockups/check_bold.py) over every rendered frame.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../gen/expected_frames.h"
#include "../gen/fixtures.h"
#include "core/app.h"
#include "core/colors.h"
#include "core/demo.h"
#include "core/rotation.h"
#include "core/screens/views.h"

void setUp() {}
void tearDown() {}

static const int64_t T_WX = 1796690520;    // 2026-12-07 19:42 EST (Monday)
static const int64_t T_SM = 1797278400;    // 2026-12-14 15:00 EST: the sun_moon mockup inputs (FN20)

static void assertFrameEquals(const uint8_t *expected, const Frame &f, const char *name) {
  int diffs = 0;
  char first[200] = "";
  size_t used = 0;
  for (int y = 0; y < FRAME_H; y++)
    for (int x = 0; x < FRAME_W; x++) {
      const uint8_t *e = &expected[(y * FRAME_W + x) * 3];
      const uint8_t *g = &f.rgb[(y * FRAME_W + x) * 3];
      if (memcmp(e, g, 3) != 0) {
        if (diffs < 4 && used < sizeof first - 60)
          used += snprintf(first + used, sizeof first - used, " (%d,%d) want %u,%u,%u got %u,%u,%u;", x, y, e[0], e[1],
                           e[2], g[0], g[1], g[2]);
        diffs++;
      }
    }
  if (diffs) {
    char msg[300];
    snprintf(msg, sizeof msg, "%s: %d px differ:%s", name, diffs, first);
    TEST_FAIL_MESSAGE(msg);
  }
}

static Clock clockAt(int64_t e) {
  Clock c;
  c.epoch = e;
  c.source = TimeSource::Ntp;
  return c;
}

static Settings settingsWith(const char *json) {
  SettingsStore st;
  if (json) {
    const SettingsStore::ApplyResult r = st.post(json, strlen(json));
    TEST_ASSERT_TRUE_MESSAGE(r.ok, json);
  }
  return st.get();
}

static void feed(DataStore &d, FeedId id, const char *json, int64_t at, bool si = false) {
  FeedRunner r;
  FeedRequest q;
  q.id = id;
  q.siUnits = si;
  TEST_ASSERT_TRUE_MESSAGE(r.complete(d, q, 200, json, strlen(json), 0, at), json);
}

static void render(Frame &f, const ScreenDef &def, const Settings &s, const DataStore &d, int64_t at, int page = 0,
                   uint32_t ms = 0, bool demo = false) {
  const Clock c = clockAt(at);
  ScreenCtx ctx{s, c, d, ms, demo};
  ctx.page = page;
  f.clear(0x123456);
  def.render(f, ctx);
}

template <size_t N>
static void setStr(char (&dst)[N], const char *s) {
  snprintf(dst, N, "%s", s);
}

// ---------------------------------------------------------------- the bold checker (tools/mockups/check_bold.py)
// No single-pixel lit shapes: an isolated lit pixel, or a horizontal / vertical run of >= 3 lit pixels with no
// similar-colored neighbour across it. Dim pixels (max channel < 120: 35 % bars, dark grey) are background; same-color
// areas of 60 px or more are flat fields (bars), so glyph gaps inside them are not shapes.
struct BoldFail {
  int x, y;
  const char *why;
};
static std::vector<BoldFail> checkBold(const Frame &f) {
  const int W = FRAME_W, H = FRAME_H;
  auto px = [&](int x, int y) { return f.get(x, y); };
  auto lit = [](uint32_t c) { return rgbR(c) >= 120 || rgbG(c) >= 120 || rgbB(c) >= 120; };
  auto sim = [&](uint32_t a, uint32_t b) {
    if (!lit(b)) return false;
    const int d0 = abs((int)rgbR(a) - (int)rgbR(b)), d1 = abs((int)rgbG(a) - (int)rgbG(b)),
              d2 = abs((int)rgbB(a) - (int)rgbB(b));
    return d0 <= 60 && d1 <= 60 && d2 <= 60;
  };
  std::vector<bool> seen(W * H, false), member(W * H, false);
  std::set<uint32_t> fields;
  for (int y0 = 0; y0 < H; y0++)
    for (int x0 = 0; x0 < W; x0++) {
      if (seen[y0 * W + x0] || !lit(px(x0, y0))) continue;
      const uint32_t col = px(x0, y0);
      std::vector<std::pair<int, int>> stack{{x0, y0}}, comp{{x0, y0}};
      seen[y0 * W + x0] = true;
      while (!stack.empty()) {
        const auto p = stack.back();
        stack.pop_back();
        static const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto &d : D) {
          const int nx = p.first + d[0], ny = p.second + d[1];
          if (nx >= 0 && nx < W && ny >= 0 && ny < H && !seen[ny * W + nx] && px(nx, ny) == col) {
            seen[ny * W + nx] = true;
            stack.push_back({nx, ny});
            comp.push_back({nx, ny});
          }
        }
      }
      if (comp.size() >= 60) {
        fields.insert(col);
        for (const auto &p : comp) member[p.second * W + p.first] = true;
      }
    }
  auto background = [&](int x, int y) {
    if (member[y * W + x]) return true;
    if (!fields.count(px(x, y))) return false;
    for (int yy = y - 1; yy <= y + 1; yy++)
      for (int xx = x - 1; xx <= x + 1; xx++)
        if (xx >= 0 && xx < W && yy >= 0 && yy < H && px(xx, yy) == 0) return false;
    return true;
  };
  auto s = [&](int x, int y, int dx, int dy) {
    const int nx = x + dx, ny = y + dy;
    return nx >= 0 && nx < W && ny >= 0 && ny < H && sim(px(x, y), px(nx, ny));
  };
  auto keep = [&](int x, int y) { return lit(px(x, y)) && !background(x, y); };
  std::vector<BoldFail> bad;
  std::vector<bool> vert(W * H, false), horz(W * H, false);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      if (!keep(x, y)) continue;
      vert[y * W + x] = s(x, y, 0, -1) || s(x, y, 0, 1);
      horz[y * W + x] = s(x, y, -1, 0) || s(x, y, 1, 0);
      if (!vert[y * W + x] && !horz[y * W + x]) bad.push_back({x, y, "isolated pixel"});
    }
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W;) {
      if (keep(x, y) && !vert[y * W + x] && horz[y * W + x]) {
        const int x0 = x;
        while (x < W && keep(x, y) && !vert[y * W + x] && horz[y * W + x]) x++;
        if (x - x0 >= 3) bad.push_back({x0, y, "1-px horizontal line"});
      } else {
        x++;
      }
    }
  for (int x = 0; x < W; x++)
    for (int y = 0; y < H;) {
      if (keep(x, y) && !horz[y * W + x] && vert[y * W + x]) {
        const int y0 = y;
        while (y < H && keep(x, y) && !horz[y * W + x] && vert[y * W + x]) y++;
        if (y - y0 >= 3) bad.push_back({x, y0, "1-px vertical line"});
      } else {
        y++;
      }
    }
  return bad;
}

static void assertBold(const Frame &f, const char *name) {
  const std::vector<BoldFail> bad = checkBold(f);
  if (!bad.empty()) {
    char msg[200];
    snprintf(msg, sizeof msg, "%s: %u bold violations, first at x=%d y=%d: %s", name, (unsigned)bad.size(), bad[0].x,
             bad[0].y, bad[0].why);
    TEST_FAIL_MESSAGE(msg);
  }
}

// docs/LEGIBILITY.md section 3: 1 px clear of the left and right edges, except bars and rails. A lit (>= 120) pixel
// in column 0 or 63 that is not part of a full-height rail is text or an icon touching the edge.
static void assertEdges(const Frame &f, const char *name, bool rails) {
  if (rails) return;
  for (int y = 0; y < FRAME_H; y++)
    for (int x : {0, FRAME_W - 1}) {
      const uint32_t c = f.get(x, y);
      if (rgbR(c) >= 120 || rgbG(c) >= 120 || rgbB(c) >= 120) {
        char msg[120];
        snprintf(msg, sizeof msg, "%s: lit pixel on the panel edge at x=%d y=%d", name, x, y);
        TEST_FAIL_MESSAGE(msg);
      }
    }
}

static void test_bold_checker_itself() {
  Frame f;
  f.clear();
  TEST_ASSERT_EQUAL(0, (int)checkBold(f).size());
  f.set(10, 10, COLOR_WHITE);
  TEST_ASSERT_EQUAL(1, (int)checkBold(f).size());   // isolated pixel
  f.clear();
  f.rect(5, 5, 9, 5, COLOR_WHITE);
  TEST_ASSERT_EQUAL(1, (int)checkBold(f).size());   // 1-px line
  f.rect(5, 6, 9, 6, COLOR_WHITE);
  TEST_ASSERT_EQUAL(0, (int)checkBold(f).size());   // 2-px bar
  f.clear();
  drawText(f, "RISE 12%", 1, 1, COLOR_WHITE, FONT_S5);
  TEST_ASSERT_TRUE(checkBold(f).size() > 5);        // the compact font fails, as designed
  f.clear();
  drawText(f, "RISE 12%", 1, 1, COLOR_WHITE);
  TEST_ASSERT_EQUAL(0, (int)checkBold(f).size());   // B8 passes
}

// ---------------------------------------------------------------- golden: draw v2.py's inputs
static void test_weather_now_mockup_and_icons() {
  Frame f;
  WeatherNowView v;
  v.icon = "rain";
  setStr(v.temp, "34");
  setStr(v.wind, "WNW 12 MPH");
  setStr(v.rh, "HUMID 71%");
  drawWeatherNow(f, v, 0);
  assertFrameEquals(EXPECTED_weather_now, f, "weather_now page 1");
  drawWeatherNow(f, v, 1);
  assertFrameEquals(EXPECTED_weather_now_p2, f, "weather_now page 2");
  const struct {
    const char *kind;
    const uint8_t *want;
  } icons[] = {{"clear", EXPECTED_wx_clear},     {"partly", EXPECTED_wx_partly},
               {"cloudy", EXPECTED_wx_cloudy},   {"fog", EXPECTED_wx_fog},
               {"drizzle", EXPECTED_wx_drizzle}, {"rain", EXPECTED_wx_rain},
               {"snow", EXPECTED_wx_snow},       {"thunder", EXPECTED_wx_thunder},
               {"clear_night", EXPECTED_wx_clear_night}, {"partly_night", EXPECTED_wx_partly_night}};
  TEST_ASSERT_EQUAL(WX_ICON_COUNT, sizeof icons / sizeof icons[0]);
  for (const auto &i : icons) {
    v.icon = i.kind;
    drawWeatherNow(f, v, 0);
    assertFrameEquals(i.want, f, i.kind);
  }
  // 3-digit temperature in B12 with the unit; 100 %; a 3-digit wind speed that just fits
  v.icon = "clear";
  setStr(v.temp, "104");
  setStr(v.wind, "WNW 112 MPH");
  setStr(v.rh, "HUMID 100%");
  drawWeatherNow(f, v, 0);
  assertFrameEquals(EXPECTED_weather_hot, f, "weather_now 104 F");
  drawWeatherNow(f, v, 1);
  assertFrameEquals(EXPECTED_weather_hot_p2, f, "weather_now HUMID 100%");
  // -128: too wide for the unit, which drops
  v.icon = "clear_night";
  setStr(v.temp, "-128");
  setStr(v.wind, "WIND --");
  setStr(v.rh, "HUMID --");
  drawWeatherNow(f, v, 0);
  assertFrameEquals(EXPECTED_weather_cold, f, "weather_now -128 drops the unit");
  drawWeatherNow(f, v, 1);
  assertFrameEquals(EXPECTED_weather_cold_p2, f, "weather_now no humidity");
}

static ForecastView forecastOf(std::initializer_list<std::initializer_list<const char *>> rows) {
  ForecastView fv;
  for (const auto &r : rows) {
    const char *const *x = r.begin();
    ForecastDay &d = fv.day[fv.n++];
    setStr(d.dow, x[0]);
    setStr(d.hi, x[1]);
    setStr(d.lo, x[2]);
    d.kind = x[3];
  }
  return fv;
}

static void test_forecast_sun_night_mockups() {
  Frame f;
  drawForecast(f, forecastOf({{"MON", "38", "27", "clear"}, {"TUE", "33", "22", "cloudy"}, {"WED", "41", "30", "rain"}}));
  assertFrameEquals(EXPECTED_forecast, f, "forecast mockup");
  // a high wider than 12 px drops that row's icon; negative lows right-aligned
  drawForecast(f, forecastOf({{"MON", "104", "78", "clear"}, {"TUE", "-12", "-20", "snow"}, {"WED", "9", "-3", "cloudy"}}));
  assertFrameEquals(EXPECTED_forecast_wide, f, "forecast with 104 and -12 highs");

  SunMoonView sm;
  setStr(sm.rise, "7:15A");
  setStr(sm.set, "4:33P");
  setStr(sm.gray, "3:50P");
  setStr(sm.pct, "27%");
  setStr(sm.word, "WAXING");
  sm.frac = 0.27;
  drawSunMoon(f, sm, 0);
  assertFrameEquals(EXPECTED_sun_moon, f, "sun_moon page 1");
  drawSunMoon(f, sm, 1);
  assertFrameEquals(EXPECTED_sun_moon_p2, f, "sun_moon page 2 (moon disc)");
  setStr(sm.gray, "NOW");
  drawSunMoon(f, sm, 0);
  assertFrameEquals(EXPECTED_sun_moon_now, f, "sun_moon grayline now");
  const struct {
    double frac;
    bool waxing, south;
    const char *pct, *word;
    const uint8_t *want;
  } moons[] = {{0.0, true, false, "0%", "NEW", EXPECTED_moon_new_p2},
               {1.0, true, false, "100%", "FULL", EXPECTED_moon_full_p2},
               {0.5, false, false, "50%", "WANING", EXPECTED_moon_waning_p2},
               {0.27, true, true, "27%", "WAXING", EXPECTED_moon_south_p2}};
  for (const auto &m : moons) {
    sm.frac = m.frac;
    sm.waxing = m.waxing;
    sm.south = m.south;
    setStr(sm.pct, m.pct);
    setStr(sm.word, m.word);
    drawSunMoon(f, sm, 1);
    assertFrameEquals(m.want, f, m.word);
  }

  NightSkyView nv;
  nv.go = 1;
  setStr(nv.cloud, "CLOUD 12%");
  setStr(nv.dark, "DARK 6:52P");
  setStr(nv.moon, "MOON 27%");
  setStr(nv.aurora, "AURORA LOW");
  nv.cloudColor = COLOR_GREEN;
  nv.auroraColor = COLOR_GRAY;
  drawNightSky(f, nv, 0);
  assertFrameEquals(EXPECTED_night_sky, f, "night_sky page 1");
  drawNightSky(f, nv, 1);
  assertFrameEquals(EXPECTED_night_sky_p2, f, "night_sky page 2");
  nv.go = 0;
  setStr(nv.cloud, "CLOUD 65%");
  setStr(nv.dark, "UNTIL 5:41A");
  setStr(nv.moon, "MOON 100%");
  setStr(nv.aurora, "NO AURORA");
  nv.cloudColor = COLOR_RED;
  drawNightSky(f, nv, 0);
  assertFrameEquals(EXPECTED_night_nogo, f, "night_sky no go");
  drawNightSky(f, nv, 1);
  assertFrameEquals(EXPECTED_night_nogo_p2, f, "night_sky no go page 2");
  nv.go = -1;
  setStr(nv.cloud, "CLOUD --");
  setStr(nv.dark, "NO DARK");
  setStr(nv.moon, "MOON 0%");
  setStr(nv.aurora, "AURORA --");
  nv.cloudColor = COLOR_GRAY;
  drawNightSky(f, nv, 0);
  assertFrameEquals(EXPECTED_night_unknown, f, "night_sky no cloud data");
  drawNightSky(f, nv, 1);
  assertFrameEquals(EXPECTED_night_unknown_p2, f, "night_sky no cloud data page 2");
}

static void test_bands_severe_space_mockups() {
  Frame f;
  BandsView bv;
  setStr(bv.sfi, "152");
  setStr(bv.k, "2");
  memcpy(bv.rating, "GGFP", 4);
  drawBands(f, bv, 0);
  assertFrameEquals(EXPECTED_bands, f, "bands page 1 (day)");
  drawBands(f, bv, 1);
  assertFrameEquals(EXPECTED_bands_p2, f, "bands page 2 (day)");
  bv.day = false;
  memcpy(bv.rating, "GFPP", 4);
  drawBands(f, bv, 0);
  assertFrameEquals(EXPECTED_bands_night, f, "bands page 1 (night)");
  drawBands(f, bv, 1);
  assertFrameEquals(EXPECTED_bands_night_p2, f, "bands page 2 (night)");
  drawBands(f, BandsView(), 0);
  assertFrameEquals(EXPECTED_bands_unknown, f, "bands with no data");
  drawBands(f, BandsView(), 1);
  assertFrameEquals(EXPECTED_bands_unknown_p2, f, "bands with no data page 2");

  SevereView sv;
  sv.nEvent = wrapEvent("WINTER STORM WARNING", sv.event);
  TEST_ASSERT_EQUAL(3, sv.nEvent);   // WINTER / STORM / WARNING ("WINTER STORM" is 76 px)
  sv.nWhen = 3;
  setStr(sv.when[0], "UNTIL");
  setStr(sv.when[1], "6:00 PM");
  setStr(sv.when[2], "TUE");
  sv.color = COLOR_RED;
  const struct {
    int page;
    bool bright;
    const uint8_t *want;
    const char *name;
  } sev[] = {{0, true, EXPECTED_severe, "severe"},
             {0, false, EXPECTED_severe_dim, "severe rails dim"},
             {1, true, EXPECTED_severe_p2, "severe page 2"},
             {1, false, EXPECTED_severe_p2dim, "severe page 2 rails dim"}};
  for (const auto &k : sev) {
    sv.bright = k.bright;
    drawSevere(f, sv, k.page);
    assertFrameEquals(k.want, f, k.name);
  }

  SpaceView xv;
  setStr(xv.kp, "KP 6.3");
  setStr(xv.g, "G2");
  setStr(xv.word, "MODERATE");
  setStr(xv.flare, "FLARE M1.2");
  setStr(xv.aurora, "AURORA LOW");
  xv.color = COLOR_AMBER;
  xv.bar = COLOR_AMBER35;
  xv.auroraColor = COLOR_GRAY;
  drawSpace(f, xv, 0);
  assertFrameEquals(EXPECTED_space, f, "space page 1");
  drawSpace(f, xv, 1);
  assertFrameEquals(EXPECTED_space_p2, f, "space page 2");
  xv.bright = false;
  drawSpace(f, xv, 0);
  assertFrameEquals(EXPECTED_space_dim, f, "space bar dim");
  drawSpace(f, xv, 1);
  assertFrameEquals(EXPECTED_space_p2, f, "space page 2 does not pulse");
}

// ---------------------------------------------------------------- full path: relay JSON + settings + clock
static void test_full_path_weather_forecast_bands() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  feed(d, FEED_WX, SIM_WX_MOCKUP, T_WX);
  feed(d, FEED_BANDS, SIM_BANDS_MOCKUP, T_WX);
  Frame f;
  const ScreenCtx ctx{s, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(SCREEN_WEATHER_NOW.available(ctx));
  TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_WEATHER_NOW, ctx));
  render(f, SCREEN_WEATHER_NOW, s, d, T_WX, 0);
  assertFrameEquals(EXPECTED_weather_now, f, "weather_now from wx_mockup.json, page 1");
  render(f, SCREEN_WEATHER_NOW, s, d, T_WX, 1);
  assertFrameEquals(EXPECTED_weather_now_p2, f, "weather_now from wx_mockup.json, page 2");
  TEST_ASSERT_TRUE(SCREEN_FORECAST.available(ctx));
  render(f, SCREEN_FORECAST, s, d, T_WX);
  assertFrameEquals(EXPECTED_forecast, f, "forecast from wx_mockup.json");
  // bands: 19:42 EST is after sunset at FN20 -> the night ratings and the moon; 13:42 -> day and the sun
  TEST_ASSERT_TRUE(SCREEN_BANDS.available(ctx));
  TEST_ASSERT_FALSE(bandsDaytime(ctx));
  render(f, SCREEN_BANDS, s, d, T_WX, 0);
  assertFrameEquals(EXPECTED_bands_night, f, "bands at 7:42 PM: night");
  render(f, SCREEN_BANDS, s, d, T_WX, 1);
  assertFrameEquals(EXPECTED_bands_night_p2, f, "bands at 7:42 PM: night, page 2");
  const ScreenCtx noon{s, clockAt(T_WX - 6 * 3600), d, 0, false};
  TEST_ASSERT_TRUE(bandsDaytime(noon));
  render(f, SCREEN_BANDS, s, d, T_WX - 6 * 3600, 0);
  assertFrameEquals(EXPECTED_bands, f, "bands at 1:42 PM: day");
  render(f, SCREEN_BANDS, s, d, T_WX - 6 * 3600, 1);
  assertFrameEquals(EXPECTED_bands_p2, f, "bands at 1:42 PM: day, page 2");
  // no location: the local clock decides (06:00-17:59 day)
  const Settings none = settingsWith(nullptr);
  const ScreenCtx n1{none, clockAt(T_WX), d, 0, false}, n2{none, clockAt(T_WX - 6 * 3600), d, 0, false};
  TEST_ASSERT_FALSE(bandsDaytime(n1));
  TEST_ASSERT_TRUE(bandsDaytime(n2));

  // SI + 24 h + snow + nulls; two forecast days
  const Settings si = settingsWith("{\"station\":{\"grid\":\"FN20\",\"clock24\":true},\"location\":{\"units\":\"si\"}}");
  DataStore e;
  feed(e, FEED_WX, SIM_WX_NULLS, T_WX, true);
  e.wx.cur.haveRh = true;
  e.wx.cur.rh = 85;
  render(f, SCREEN_WEATHER_NOW, si, e, T_WX, 0);
  assertFrameEquals(EXPECTED_weather_si, f, "weather_now SI, snow, -12 C in B12");
  render(f, SCREEN_WEATHER_NOW, si, e, T_WX, 1);
  assertFrameEquals(EXPECTED_weather_si_p2, f, "weather_now SI page 2");
  render(f, SCREEN_FORECAST, si, e, T_WX);
  assertFrameEquals(EXPECTED_forecast_two, f, "forecast with two days and a missing low");

  // the other forecast icons from WMO codes
  DataStore k;
  feed(k, FEED_WX, "{\"v\":1,\"ts\":1796689800,\"daily\":[{\"dow\":\"THU\",\"hi\":-5,\"lo\":-12,\"code\":75},"
                   "{\"dow\":\"FRI\",\"hi\":70,\"lo\":55,\"code\":95},{\"dow\":\"SAT\",\"hi\":61,\"lo\":48,\"code\":2}]}", T_WX);
  render(f, SCREEN_FORECAST, s, k, T_WX);
  assertFrameEquals(EXPECTED_forecast_kinds, f, "forecast snow / thunder / partly");

  // the real relay fixture renders and has the clear-night icon
  DataStore r;
  feed(r, FEED_WX, RELAY_WX, 1796699820);
  WeatherNowView v;
  const ScreenCtx rc{s, clockAt(1796699820), r, 0, false};
  TEST_ASSERT_TRUE(buildWeatherNow(rc, v));
  TEST_ASSERT_EQUAL_STRING("clear_night", v.icon);
  TEST_ASSERT_EQUAL_STRING("42", v.temp);
  TEST_ASSERT_EQUAL_STRING("WNW 8 MPH", v.wind);
  TEST_ASSERT_EQUAL_STRING("HUMID 57%", v.rh);

  // fallbacks: a 3-digit wind speed with a 3-letter direction in km/h does not fit -> the unit drops
  DataStore w = d;
  w.wx.cur.wind = 112;
  w.wx.siUnits = true;
  const ScreenCtx wc{s, clockAt(T_WX), w, 0, false};
  TEST_ASSERT_TRUE(buildWeatherNow(wc, v));
  TEST_ASSERT_EQUAL_STRING("WNW 112 KPH", v.wind);   // 62 px: just fits
  w.wx.cur.wind = 200;
  TEST_ASSERT_TRUE(buildWeatherNow(wc, v));
  TEST_ASSERT_EQUAL_STRING("WNW 200", v.wind);       // "WNW 200 KPH" is 64 px
  w.wx.cur.dir[0] = 0;
  w.wx.cur.rh = 100;
  w.wx.cur.t = -40.4f;
  TEST_ASSERT_TRUE(buildWeatherNow(wc, v));
  TEST_ASSERT_EQUAL_STRING("WIND 200", v.wind);         // "WIND 200 KPH" is 67 px
  TEST_ASSERT_EQUAL_STRING("HUMID 100%", v.rh);
  TEST_ASSERT_EQUAL_STRING("-40", v.temp);
  w.wx.cur.haveWind = false;
  TEST_ASSERT_TRUE(buildWeatherNow(wc, v));
  TEST_ASSERT_EQUAL_STRING("WIND --", v.wind);
}

static const char *const NWS_EVENTS[] = {
    "Winter Storm Warning", "Severe Thunderstorm Warning", "Small Craft Advisory For Hazardous Seas",
    "Tropical Depression Local Statement", "Urban And Small Stream Flood Advisory", "Special Weather Statement",
    "Law Enforcement Warning", "Administrative Message", "Radiological Hazard Warning", "Air Stagnation Advisory",
    "Hydrologic Outlook", "Earthquake Warning", "Evacuation - Immediate", "911 Telephone Outage Emergency",
    "Extreme Cold Warning", "Heavy Freezing Spray Warning", "Supercalifragilisticexpialidocious Warning", "Tornado"};

static void test_full_path_alerts() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  feed(d, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);
  Frame f;
  const ScreenCtx ctx{s, clockAt(T_WX), d, 0, false};
  const WxAlert *list[3];
  TEST_ASSERT_EQUAL(2, activeAlerts(ctx, list));   // the expired one is skipped; the 4th never stored
  TEST_ASSERT_TRUE(SCREEN_SEVERE.available(ctx));
  // two alerts take turns: 2 pages each
  TEST_ASSERT_EQUAL(4, screenPages(&SCREEN_SEVERE, ctx));
  render(f, SCREEN_SEVERE, s, d, T_WX, 0, 10000);
  assertFrameEquals(EXPECTED_severe, f, "1st alert: winter storm warning (rails steady after 10 s)");
  render(f, SCREEN_SEVERE, s, d, T_WX, 1, 10000);
  assertFrameEquals(EXPECTED_severe_p2, f, "1st alert: UNTIL 6:00 PM TUE");
  render(f, SCREEN_SEVERE, s, d, T_WX, 2, 10000);
  assertFrameEquals(EXPECTED_severe_amber, f, "2nd alert: wind chill advisory, amber");
  render(f, SCREEN_SEVERE, s, d, T_WX, 3, 10000);
  assertFrameEquals(EXPECTED_severe_amber_p2, f, "2nd alert: no end time, UNTIL FURTHER NOTICE");
  // the rails pulse 600 / 400 ms for the first 10 s only, never to black
  SevereView v;
  TEST_ASSERT_TRUE(buildSevere(ctx, v, 0));
  TEST_ASSERT_TRUE(v.bright);
  for (uint32_t ms : {700u, 1999u, 9999u}) {
    const ScreenCtx c{s, clockAt(T_WX), d, ms, false};
    TEST_ASSERT_TRUE(buildSevere(c, v, 0));
    TEST_ASSERT_FALSE(v.bright);
  }
  for (uint32_t ms : {599u, 1000u, 10700u, 60700u}) {
    const ScreenCtx c{s, clockAt(T_WX), d, ms, false};
    TEST_ASSERT_TRUE(buildSevere(c, v, 0));
    TEST_ASSERT_TRUE(v.bright);
  }
  d.alerts.n = 1;
  render(f, SCREEN_SEVERE, s, d, T_WX, 0, 700);
  assertFrameEquals(EXPECTED_severe_dim, f, "severe rails dim at 700 ms");
  render(f, SCREEN_SEVERE, s, d, T_WX, 1, 700);
  assertFrameEquals(EXPECTED_severe_p2dim, f, "severe page 2 rails dim at 700 ms");
  TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_SEVERE, ctx));
  // future onset -> FROM / 8:42 PM / TODAY
  d.alerts.a[0].onset = T_WX + 3600;
  render(f, SCREEN_SEVERE, s, d, T_WX, 1, 10000);
  assertFrameEquals(EXPECTED_severe_tstorm_p2, f, "FROM 8:42 PM TODAY");
  // expired -> unavailable; alerts off -> unavailable; old data -> unavailable
  d.alerts.a[0].ends = T_WX - 1;
  TEST_ASSERT_FALSE(SCREEN_SEVERE.available(ctx));
  d.alerts.a[0].ends = 0;
  d.alerts.a[0].onset = 0;
  const Settings offS = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"nwsAlerts\":false}}");
  const ScreenCtx c2{offS, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_FALSE(SCREEN_SEVERE.available(c2));
  const ScreenCtx late{s, clockAt(T_WX + 16 * 60), d, 0, false};   // alerts data older than 15 min
  TEST_ASSERT_FALSE(SCREEN_SEVERE.available(late));
  // real relay fixtures: none -> unavailable; active -> flood warning, until further notice
  DataStore r;
  feed(r, FEED_ALERTS, RELAY_ALERTS_NONE, 1796699820);
  const ScreenCtx rc{s, clockAt(1796699820), r, 0, false};
  TEST_ASSERT_FALSE(SCREEN_SEVERE.available(rc));
  feed(r, FEED_ALERTS, RELAY_ALERTS_ACTIVE, 1796699820);
  TEST_ASSERT_TRUE(SCREEN_SEVERE.available(rc));
  TEST_ASSERT_TRUE(buildSevere(rc, v, 0));
  TEST_ASSERT_EQUAL(2, v.nEvent);
  TEST_ASSERT_EQUAL_STRING("FLOOD", v.event[0]);
  TEST_ASSERT_EQUAL_STRING("WARNING", v.event[1]);
  TEST_ASSERT_EQUAL_STRING("FURTHER", v.when[1]);

  // event names: abbreviation table, three rows at most, the event type kept, nothing wider than the rails allow
  char lines[3][32];
  TEST_ASSERT_EQUAL(3, wrapEvent("SEVERE THUNDERSTORM WARNING", lines));
  TEST_ASSERT_EQUAL_STRING("T-STORM", lines[1]);
  SevereView t;
  t.nEvent = wrapEvent("Severe Thunderstorm Warning", t.event);
  t.color = COLOR_RED;
  drawSevere(f, t, 0);
  assertFrameEquals(EXPECTED_severe_tstorm, f, "SEVERE / T-STORM / WARNING");
  t.nEvent = wrapEvent("Small Craft Advisory For Hazardous Seas", t.event);
  TEST_ASSERT_EQUAL_STRING("ADVISORY", t.event[2]);   // 6 rows -> first two + the event type
  t.color = COLOR_AMBER;
  drawSevere(f, t, 0);
  assertFrameEquals(EXPECTED_severe_long, f, "SMALL / CRAFT / ADVISORY");
  TEST_ASSERT_EQUAL(3, wrapEvent("Tropical Depression Local Statement", lines));
  TEST_ASSERT_EQUAL_STRING("STATEMNT", lines[2]);
  TEST_ASSERT_EQUAL(1, wrapEvent("Tornado", lines));
  for (const char *e : NWS_EVENTS) {
    const int n = wrapEvent(e, lines);
    TEST_ASSERT_TRUE_MESSAGE(n >= 1 && n <= 3, e);
    for (int i = 0; i < n; i++) TEST_ASSERT_TRUE_MESSAGE(textWidth(lines[i]) <= SEVERE_TEXT_W, e);
  }
}

static void test_full_path_space() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  feed(d, FEED_SPACE, SIM_SPACE_STORM, T_WX);
  const ScreenCtx ctx{s, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(SCREEN_SPACE.available(ctx));
  Frame f;
  render(f, SCREEN_SPACE, s, d, T_WX, 0);
  assertFrameEquals(EXPECTED_space, f, "space from space_storm.json at FN20 (aurora low)");
  render(f, SCREEN_SPACE, s, d, T_WX, 1);
  assertFrameEquals(EXPECTED_space_p2, f, "space page 2");
  render(f, SCREEN_SPACE, s, d, T_WX, 0, 700);
  assertFrameEquals(EXPECTED_space_dim, f, "space bar dim at 700 ms");
  render(f, SCREEN_SPACE, s, d, T_WX, 0, 10700);
  assertFrameEquals(EXPECTED_space, f, "space bar steady after 10 s");
  // a big storm far north: red, "AURORA HIGH" (63 px) -> "AURORA HI"
  feed(d, FEED_SPACE, "{\"v\":1,\"ts\":1796689900,\"kp\":8,\"xray\":\"X1.0\",\"g\":4,\"r\":3}", T_WX);
  const Settings north = settingsWith("{\"location\":{\"lat\":\"47\",\"lon\":\"-75\"}}");
  for (int p = 0; p < 2; p++) {
    render(f, SCREEN_SPACE, north, d, T_WX, p);
    assertFrameEquals(p ? EXPECTED_space_red_p2 : EXPECTED_space_red, f, "space G4 / X1.0");
  }
  render(f, SCREEN_SPACE, north, d, T_WX, 0, 700);
  assertFrameEquals(EXPECTED_space_red_dim, f, "space G4 bar dim");
  // the aurora words and their short forms all fit
  char a[24];
  uint32_t col;
  for (Aurora x : {Aurora::Unlikely, Aurora::Low, Aurora::Medium, Aurora::High}) {
    auroraText(x, a, sizeof a, col);
    TEST_ASSERT_TRUE_MESSAGE(textWidth(a) <= TEXT_W, a);
  }
  auroraText(Aurora::Unlikely, a, sizeof a, col);
  TEST_ASSERT_EQUAL_STRING("NO AURORA", a);
  auroraText(Aurora::Medium, a, sizeof a, col);
  TEST_ASSERT_EQUAL_STRING("AURORA MED", a);
  auroraText(Aurora::Low, a, sizeof a, col);
  TEST_ASSERT_EQUAL_STRING("AURORA LOW", a);
  // flares: X10.5 fits at 58 px
  SpaceView v;
  snprintf(d.space.xray, sizeof d.space.xray, "X10.5");
  buildSpace(ctx, v);
  TEST_ASSERT_EQUAL_STRING("FLARE X10.5", v.flare);
  TEST_ASSERT_EQUAL_STRING("SEVERE", v.word);
  // thresholds: Kp >= kThreshold or flare >= flareClass
  SpaceData q;
  q.kp = 4.7f;
  snprintf(q.xray, sizeof q.xray, "C9.9");
  TEST_ASSERT_FALSE(spaceAlertActive(settingsWith(nullptr), q));
  TEST_ASSERT_TRUE(spaceAlertActive(settingsWith("{\"alerts\":{\"kThreshold\":4}}"), q));
  TEST_ASSERT_TRUE(spaceAlertActive(settingsWith("{\"alerts\":{\"flareClass\":\"C\"}}"), q));
  q.kp = 5.0f;
  TEST_ASSERT_TRUE(spaceAlertActive(settingsWith(nullptr), q));
  q.kp = 1;
  snprintf(q.xray, sizeof q.xray, "M1.0");
  TEST_ASSERT_TRUE(spaceAlertActive(settingsWith(nullptr), q));
  TEST_ASSERT_FALSE(spaceAlertActive(settingsWith("{\"alerts\":{\"flareClass\":\"X\"}}"), q));
  // the quiet relay fixture: not shown
  DataStore r;
  feed(r, FEED_SPACE, RELAY_SPACE, 1796699820);
  const ScreenCtx rc{s, clockAt(1796699820), r, 0, false};
  TEST_ASSERT_FALSE(SCREEN_SPACE.available(rc));
  buildSpace(rc, v);
  TEST_ASSERT_EQUAL_STRING("KP 0.0", v.kp);
  TEST_ASSERT_EQUAL_STRING("QUIET", v.word);
  TEST_ASSERT_EQUAL_STRING("FLARE C1.0", v.flare);
  TEST_ASSERT_EQUAL_STRING("NO AURORA", v.aurora);
}

static void test_full_path_sun_moon() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  Frame f;
  render(f, SCREEN_SUN_MOON, s, d, T_SM, 0);
  assertFrameEquals(EXPECTED_sun_moon, f, "sun_moon at FN20, 2026-12-14 15:00 EST");
  render(f, SCREEN_SUN_MOON, settingsWith("{\"station\":{\"grid\":\"FN20\",\"clock24\":true}}"), d, T_SM, 0);
  assertFrameEquals(EXPECTED_sun_moon_24h, f, "sun_moon 24 h");
  SunMoonView v;
  const ScreenCtx at{s, clockAt(T_SM), d, 0, false};
  TEST_ASSERT_TRUE(buildSunMoon(at, v));
  TEST_ASSERT_EQUAL_STRING("27%", v.pct);
  TEST_ASSERT_EQUAL_STRING("WAXING", v.word);
  TEST_ASSERT_TRUE(v.frac > 0.25 && v.frac < 0.29);
  // in the evening grayline window (3:50 PM to civil dusk): NOW
  const ScreenCtx gray{s, clockAt(T_SM + 3600), d, 0, false};
  TEST_ASSERT_TRUE(buildSunMoon(gray, v));
  TEST_ASSERT_EQUAL_STRING("NOW", v.gray);
  // before dawn: the morning window is next; after sunset tomorrow's times and morning window
  const ScreenCtx early{s, clockAt(T_SM - 9 * 3600), d, 0, false};   // 06:00 EST
  TEST_ASSERT_TRUE(buildSunMoon(early, v));
  TEST_ASSERT_EQUAL_STRING("7:15A", v.rise);
  TEST_ASSERT_TRUE(v.gray[strlen(v.gray) - 1] == 'A');
  const ScreenCtx evening{s, clockAt(T_SM + 3 * 3600), d, 0, false};   // 18:00 EST
  TEST_ASSERT_TRUE(buildSunMoon(evening, v));
  TEST_ASSERT_TRUE(v.gray[strlen(v.gray) - 1] == 'A');   // tomorrow morning
  TEST_ASSERT_EQUAL('P', v.set[strlen(v.set) - 1]);
  // no location, no clock: unavailable
  const Settings none = settingsWith(nullptr);
  const ScreenCtx c1{none, clockAt(T_SM), d, 0, false};
  TEST_ASSERT_FALSE(SCREEN_SUN_MOON.available(c1));
  Clock bad;
  const ScreenCtx c2{s, bad, d, 0, false};
  TEST_ASSERT_FALSE(SCREEN_SUN_MOON.available(c2));
  // southern hemisphere: mirrored moon
  const Settings syd = settingsWith("{\"station\":{\"tz\":\"Australia/Sydney\"},\"location\":{\"lat\":\"-33.87\",\"lon\":\"151.21\"}}");
  const ScreenCtx c3{syd, clockAt(T_SM), d, 0, false};
  TEST_ASSERT_TRUE(buildSunMoon(c3, v));
  TEST_ASSERT_TRUE(v.south);
}

static void test_night_sky_rules() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  feed(d, FEED_WX, SIM_WX_MOCKUP, T_WX);
  feed(d, FEED_SPACE, SIM_SPACE_STORM, T_WX);
  NightSkyView v;
  // 19:42 EST on 2026-12-07 at FN20: astronomical dark began about 6:10 PM, ends about 5:4xA
  const ScreenCtx ctx{s, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(SCREEN_NIGHT_SKY.available(ctx));
  TEST_ASSERT_TRUE(buildNightSky(ctx, v));
  TEST_ASSERT_EQUAL_STRING("CLOUD 13%", v.cloud);   // 18:00-06:00 hours overlapping 6:10P-5:4xA: 154 / 12
  TEST_ASSERT_EQUAL(1, v.go);
  TEST_ASSERT_EQUAL_STRING("AURORA LOW", v.aurora);
  TEST_ASSERT_EQUAL(0, strncmp(v.dark, "UNTIL 5:", 8));   // "DARK TIL 5:4xA" is too wide
  TEST_ASSERT_EQUAL_STRING("MOON 1%", v.moon);            // new moon 2026-12-09
  // the afternoon: "DARK <dusk>"
  const ScreenCtx aft{s, clockAt(T_WX - 4 * 3600), d, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(aft, v));
  TEST_ASSERT_EQUAL(0, strncmp(v.dark, "DARK 6:", 7));
  // threshold below the cloud: NO IMAGING
  const Settings strict = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"imagingCloudMax\":10}}");
  const ScreenCtx c2{strict, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(c2, v));
  TEST_ASSERT_EQUAL(0, v.go);
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, v.cloudColor);
  // cloud unknown (null average, no hourly values in the dark) or stale weather: never GO
  DataStore n;
  feed(n, FEED_WX, "{\"v\":1,\"ts\":1796689800,\"night\":{\"cloud\":[],\"cloudAvg\":null},\"utcOffset\":-18000}", T_WX);
  const ScreenCtx c3{s, clockAt(T_WX), n, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(c3, v));
  TEST_ASSERT_EQUAL_STRING("CLOUD --", v.cloud);
  TEST_ASSERT_EQUAL(-1, v.go);
  TEST_ASSERT_EQUAL_STRING("AURORA --", v.aurora);
  const ScreenCtx c4{s, clockAt(T_WX + 3 * 3600), d, 0, false};   // weather 3 h old
  TEST_ASSERT_TRUE(buildNightSky(c4, v));
  TEST_ASSERT_EQUAL(-1, v.go);
  // full path, both pages, against the drawn variants
  Frame f;
  render(f, SCREEN_NIGHT_SKY, s, n, T_WX, 0);
  TEST_ASSERT_EQUAL_HEX32(COLOR_DGRAY, f.get(0, 0));   // the no-data bar
  // Fairbanks in June: no astronomical darkness ("NO FULL DARK" is 67 px)
  const Settings fbx = settingsWith("{\"station\":{\"tz\":\"America/Anchorage\"},\"location\":{\"lat\":\"64.84\",\"lon\":\"-147.72\"}}");
  const ScreenCtx c5{fbx, clockAt(1782000000), d, 0, false};   // 2026-06-21
  TEST_ASSERT_TRUE(buildNightSky(c5, v));
  TEST_ASSERT_EQUAL_STRING("NO DARK", v.dark);
}

// ---------------------------------------------------------------- every frame is bold and inside the panel
static void test_every_frame_passes_the_bold_check() {
  struct Case {
    const char *settings;
    int64_t epoch;
    void (*tweak)(DataStore &);
  };
  static const Case cases[] = {
      {nullptr, DEMO_EPOCH, nullptr},
      {nullptr, DEMO_EPOCH - 6 * 3600, nullptr},   // daytime: bands with the sun
      {"{\"station\":{\"clock24\":true,\"bigTime\":\"local\",\"call\":\"VE3/W2MXL\"}}", DEMO_EPOCH, nullptr},
      {"{\"display\":{\"clockStyle\":\"big\",\"theme\":\"green\"},\"station\":{\"bigTime\":\"local\"}}", DEMO_EPOCH, nullptr},
      {"{\"location\":{\"units\":\"si\"}}", DEMO_EPOCH,
       [](DataStore &d) {
         d.wx.siUnits = true;
         d.wx.cur.t = -40;
         d.wx.cur.wind = 188;
         d.wx.cur.rh = 100;
         d.wx.daily[0].hi = 104;
         d.wx.daily[1].hi = -12;
         d.wx.daily[1].lo = -20;
         d.wx.cur.code = 2;
         d.wx.cur.day = false;
       }},
      {nullptr, DEMO_EPOCH,
       [](DataStore &d) {   // unknown everything
         d.bands.sfi = d.bands.k = -1;
         memset(d.bands.day, 0, sizeof d.bands.day);
         memset(d.bands.night, 0, sizeof d.bands.night);
         for (int i = 0; i < NIGHT_HOURS; i++) d.wx.cloud[i] = -1;
         d.wx.cloudAvg = -1;
         d.space.xray[0] = 0;
         d.space.kp = 9;
         d.space.g = 5;
         d.wx.cur.haveWind = d.wx.cur.haveRh = false;
       }},
  };
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  int frames = 0;
  for (const Case &k : cases) {
    const Settings s = settingsWith(k.settings);
    DataStore d;
    demoFeedData(d, k.epoch);
    if (k.tweak) k.tweak(d);
    for (size_t i = 0; i < n; i++) {
      if (all[i] == &SCREEN_TEST) continue;   // the test card is 1-px on purpose (font comparison)
      const Clock c = clockAt(k.epoch);
      const ScreenCtx probe{s, c, d, 0, true};
      const int pages = all[i] == &SCREEN_BOOT ? 1 : screenPages(all[i], probe);
      const uint32_t times[] = {0, 700, 900, 1800, 2700, 5000};   // boot stages, the dim half of a pulse
      for (int p = 0; p < pages; p++)
        for (uint32_t ms : times) {
          Frame f;
          ScreenCtx ctx{s, c, d, ms, true};
          ctx.page = p;
          f.clear();
          all[i]->render(f, ctx);
          char name[96];
          snprintf(name, sizeof name, "%s page %d at %u ms (%s)", all[i]->id, p + 1, (unsigned)ms,
                   k.settings ? k.settings : "defaults");
          assertBold(f, name);
          assertEdges(f, name, all[i] == &SCREEN_SEVERE);
          frames++;
        }
    }
  }
  // every severe event in the list, both colors
  for (const char *e : NWS_EVENTS) {
    SevereView v;
    v.nEvent = wrapEvent(e, v.event);
    v.color = COLOR_AMBER;
    Frame f;
    drawSevere(f, v, 0);
    assertBold(f, e);
    for (int y = 0; y < FRAME_H; y++)   // between the rails, 1 px clear of each
      for (int x : {2, 61}) TEST_ASSERT_EQUAL_HEX32_MESSAGE(0, f.get(x, y), e);
    frames++;
  }
  TEST_ASSERT_TRUE(frames > 300);
}

// ---------------------------------------------------------------- rotation and demo
static void test_alert_screens_first_and_interrupt() {
  SettingsStore st;
  const char *j = "{\"station\":{\"grid\":\"FN20\"}}";
  TEST_ASSERT_TRUE(st.post(j, strlen(j)).ok);
  DataStore d;
  feed(d, FEED_WX, SIM_WX_MOCKUP, T_WX);
  feed(d, FEED_BANDS, SIM_BANDS_MOCKUP, T_WX);
  const Clock c = clockAt(T_WX);
  Rotation r;
  r.begin(0, false);
  const ScreenCtx probe{st.get(), c, d, 0, false};
  TEST_ASSERT_EQUAL_STRING("clock", r.update(0, probe).def->id);
  ScreenPick p = r.update(20000, probe);
  TEST_ASSERT_EQUAL_STRING("weather_now", p.def->id);
  TEST_ASSERT_EQUAL(0, p.page);
  // an alert arrives mid-screen: shown at once, from page 1
  feed(d, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);
  p = r.update(21000, probe);
  TEST_ASSERT_EQUAL_STRING("severe", p.def->id);
  TEST_ASSERT_EQUAL(0, p.page);
  // two alerts x 2 pages; the 10 s dwell gives under 4 s a page, so 4 x 4 s = 16 s
  TEST_ASSERT_EQUAL(1, r.update(25000, probe).page);
  TEST_ASSERT_EQUAL(3, r.update(36999, probe).page);
  TEST_ASSERT_EQUAL_STRING("severe", r.update(36999, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(37000, probe).def->id);
  // a second alert type joins: interrupts again
  feed(d, FEED_SPACE, SIM_SPACE_STORM, T_WX);
  TEST_ASSERT_EQUAL_STRING("space", r.update(38000, probe).def->id);
  // all ambient screens go round, the alerts come first each time round
  const char *seen[20];
  uint32_t t = 48000;
  for (int i = 0; i < 9; i++) {
    const ScreenPick q = r.update(t, probe);
    seen[i] = q.def->id;
    t += 20000;
  }
  bool sawSevere = false, sawBands = false, sawNight = false;
  for (int i = 0; i < 9; i++) {
    sawSevere |= !strcmp(seen[i], "severe");
    sawBands |= !strcmp(seen[i], "bands");
    sawNight |= !strcmp(seen[i], "night_sky");
  }
  TEST_ASSERT_TRUE(sawSevere && sawBands && sawNight);
  // switched off in settings: never shown
  const char *off = "{\"screens\":[{\"id\":\"severe\",\"enabled\":false},{\"id\":\"space\",\"enabled\":false}]}";
  TEST_ASSERT_TRUE(st.post(off, strlen(off)).ok);
  const ScreenCtx p2{st.get(), c, d, 0, false};
  for (int i = 0; i < 12; i++, t += 20000) {
    const char *id = r.update(t, p2).def->id;
    TEST_ASSERT_TRUE(strcmp(id, "severe") && strcmp(id, "space"));
  }
  // the greeting is never interrupted
  Rotation b;
  b.begin(0, true);
  TEST_ASSERT_EQUAL_STRING("boot", b.update(100, probe).def->id);
}

static void test_screen_registry_and_demo() {
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  const char *ids[] = {"clock", "boot", "test", "weather_now", "forecast", "sun_moon", "night_sky", "bands", "severe", "space"};
  const int pages[] = {1, 1, TEST_PAGES, 2, 1, 2, 2, 2, 2, 2};
  TEST_ASSERT_EQUAL(sizeof ids / sizeof ids[0], n);
  DataStore demo;
  demoFeedData(demo, DEMO_EPOCH);
  const Settings defaults = settingsWith(nullptr);
  const ScreenCtx probe{defaults, clockAt(DEMO_EPOCH), demo, 0, true};
  for (size_t i = 0; i < n; i++) {
    TEST_ASSERT_EQUAL_STRING(ids[i], all[i]->id);
    TEST_ASSERT_EQUAL_MESSAGE(pages[i], screenPages(all[i], probe), ids[i]);
  }
  TEST_ASSERT_TRUE(SCREEN_SEVERE.tier == Tier::Alert && SCREEN_SPACE.tier == Tier::Alert);
  // demo mode: every screen and every page draws something with the fixture data and no location set
  App app;
  app.setDemo(true, 0);
  const Clock c;
  uint32_t t = 0;
  for (size_t i = 0; i < n; i++) {
    const uint32_t step = DemoMode::stepMs(all[i], probe);
    const int np = all[i] == &SCREEN_BOOT ? 1 : screenPages(all[i], probe);
    for (int p = 0; p < np; p++) {
      app.tick(t + (uint32_t)p * (step / np), c);
      TEST_ASSERT_EQUAL_STRING(all[i]->id, app.screenId().c_str());
      int lit = 0;
      for (int k = 0; k < FRAME_W * FRAME_H * 3; k++) lit += app.frame.rgb[k] != 0;
      TEST_ASSERT_TRUE_MESSAGE(lit > 50, all[i]->id);
    }
    t += step;
  }
  // the demo fixtures are the mockup inputs: bands (day or night by the sun at FN20) and space
  Frame f;
  render(f, SCREEN_BANDS, defaults, demo, DEMO_EPOCH, 0, 0, true);
  assertFrameEquals(bandsDaytime(probe) ? EXPECTED_bands : EXPECTED_bands_night, f, "demo bands");
  render(f, SCREEN_SPACE, defaults, demo, DEMO_EPOCH, 0, 0, true);
  assertFrameEquals(EXPECTED_space, f, "demo space (FN20 fallback location)");
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_bold_checker_itself);
  RUN_TEST(test_weather_now_mockup_and_icons);
  RUN_TEST(test_forecast_sun_night_mockups);
  RUN_TEST(test_bands_severe_space_mockups);
  RUN_TEST(test_full_path_weather_forecast_bands);
  RUN_TEST(test_full_path_alerts);
  RUN_TEST(test_full_path_space);
  RUN_TEST(test_full_path_sun_moon);
  RUN_TEST(test_night_sky_rules);
  RUN_TEST(test_every_frame_passes_the_bold_check);
  RUN_TEST(test_alert_screens_first_and_interrupt);
  RUN_TEST(test_screen_registry_and_demo);
  return UNITY_END();
}
