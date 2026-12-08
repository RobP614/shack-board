// Native tests for the Phase 2 screens: pixel-exact golden frames (assets/mockups/raw/*_raw.png and ham.py variants,
// test/gen/expected_frames.h from tools/gen_expected.py), full-path renders from relay JSON + settings + clock, the
// build (data -> text) rules, alert-tier rotation and demo mode.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "../gen/expected_frames.h"
#include "../gen/fixtures.h"
#include "core/app.h"
#include "core/colors.h"
#include "core/demo.h"
#include "core/rotation.h"
#include "core/screens/views.h"

void setUp() {}
void tearDown() {}

static const int64_t T_WX = 1796690520;    // 2026-12-07 19:42 EST (Monday): the weather_now mockup's "7:42P"
static const int64_t T_SM = 1797278400;    // 2026-12-14 15:00 EST: the sun_moon design inputs (FN20)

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

static void render(Frame &f, const ScreenDef &def, const Settings &s, const DataStore &d, int64_t at, uint32_t ms = 0,
                   bool demo = false) {
  const Clock c = clockAt(at);
  const ScreenCtx ctx{s, c, d, ms, demo};
  f.clear(0x123456);
  def.render(f, ctx);
}

// ---------------------------------------------------------------- golden: draw the mockup inputs
static void test_weather_now_mockup_and_icons() {
  Frame f;
  WeatherNowView v;
  v.icon = "rain";
  snprintf(v.temp, sizeof v.temp, "34");
  snprintf(v.time, sizeof v.time, "7:42P");
  snprintf(v.wind, sizeof v.wind, "WNW 12");
  snprintf(v.rh, sizeof v.rh, "RH 71");
  drawWeatherNow(f, v);
  assertFrameEquals(EXPECTED_weather_now, f, "weather_now mockup");
  const struct {
    const char *kind;
    const uint8_t *want;
  } icons[] = {{"clear_day", EXPECTED_wx_clear_day},     {"clear_night", EXPECTED_wx_clear_night},
               {"partly_day", EXPECTED_wx_partly_day},   {"partly_night", EXPECTED_wx_partly_night},
               {"cloudy", EXPECTED_wx_cloudy},           {"fog", EXPECTED_wx_fog},
               {"drizzle", EXPECTED_wx_drizzle},         {"rain", EXPECTED_wx_rain},
               {"snow", EXPECTED_wx_snow},               {"thunder", EXPECTED_wx_thunder}};
  TEST_ASSERT_EQUAL(WX_ICON_COUNT, sizeof icons / sizeof icons[0]);
  for (const auto &i : icons) {
    v.icon = i.kind;
    drawWeatherNow(f, v);
    assertFrameEquals(i.want, f, i.kind);
  }
}

static void test_forecast_night_bands_mockups() {
  Frame f;
  ForecastView fv;
  fv.n = 3;
  const char *d[3][4] = {{"MON", "38", "27", "clear"}, {"TUE", "33", "22", "cloudy"}, {"WED", "41", "30", "rain"}};
  for (int i = 0; i < 3; i++) {
    snprintf(fv.day[i].dow, 4, "%s", d[i][0]);
    snprintf(fv.day[i].hi, 6, "%s", d[i][1]);
    snprintf(fv.day[i].lo, 6, "%s", d[i][2]);
    fv.day[i].kind = d[i][3];
  }
  drawForecast(f, fv);
  assertFrameEquals(EXPECTED_forecast, f, "forecast mockup");

  NightSkyView nv;
  snprintf(nv.cloud, sizeof nv.cloud, "CLOUD 12%%");
  snprintf(nv.dark, sizeof nv.dark, "DARK 6:52P");
  snprintf(nv.aurora, sizeof nv.aurora, "AURORA LOW");
  snprintf(nv.go, sizeof nv.go, "IMAGING: GO");
  nv.cloudColor = COLOR_GREEN;
  nv.auroraColor = COLOR_GRAY;
  nv.bar = COLOR_GO_BAR;
  nv.moon = 3;
  drawNightSky(f, nv);
  assertFrameEquals(EXPECTED_night_sky, f, "night_sky mockup");
  static const uint8_t *const moons[8][2] = {
      {EXPECTED_moon_0, EXPECTED_moon_0_s}, {EXPECTED_moon_1, EXPECTED_moon_1_s}, {EXPECTED_moon_2, EXPECTED_moon_2_s},
      {EXPECTED_moon_3, EXPECTED_moon_3_s}, {EXPECTED_moon_4, EXPECTED_moon_4_s}, {EXPECTED_moon_5, EXPECTED_moon_5_s},
      {EXPECTED_moon_6, EXPECTED_moon_6_s}, {EXPECTED_moon_7, EXPECTED_moon_7_s}};
  for (int i = 0; i < 8; i++)
    for (int s = 0; s < 2; s++) {
      nv.moon = i;
      nv.south = s;
      char name[24];
      snprintf(name, sizeof name, "moon %d%s", i, s ? " south" : "");
      drawNightSky(f, nv);
      assertFrameEquals(moons[i][s], f, name);
    }

  BandsView bv;
  snprintf(bv.sfi, sizeof bv.sfi, "152");
  snprintf(bv.k, sizeof bv.k, "2");
  memcpy(bv.day, "GGFP", 4);
  memcpy(bv.night, "GFPP", 4);
  drawBands(f, bv);
  assertFrameEquals(EXPECTED_bands, f, "bands mockup");
  drawBands(f, BandsView());
  assertFrameEquals(EXPECTED_bands_unknown, f, "bands with no data");
}

static void test_new_designs() {
  Frame f;
  SunMoonView sm;
  snprintf(sm.rise, sizeof sm.rise, "7:15A");
  snprintf(sm.set, sizeof sm.set, "4:33P");
  snprintf(sm.gray, sizeof sm.gray, "3:50-5:04P");
  snprintf(sm.moon, sizeof sm.moon, "27%% WAXING");
  sm.moonIdx = 1;
  drawSunMoon(f, sm);
  assertFrameEquals(EXPECTED_sun_moon, f, "sun_moon design");

  SevereView sv;
  snprintf(sv.event, sizeof sv.event, "WINTER STORM WARNING");
  snprintf(sv.when, sizeof sv.when, "UNTIL 6:00P TUE");
  sv.color = COLOR_RED;
  sv.bar = COLOR_RED35;
  drawSevere(f, sv);
  assertFrameEquals(EXPECTED_severe, f, "severe design");
  sv.on = false;
  drawSevere(f, sv);
  assertFrameEquals(EXPECTED_severe_off, f, "severe flash off");

  SpaceView xv;
  snprintf(xv.kp, sizeof xv.kp, "KP 6.3");
  snprintf(xv.g, sizeof xv.g, "G2");
  snprintf(xv.storm, sizeof xv.storm, "MODERATE STORM");
  snprintf(xv.flare, sizeof xv.flare, "FLARE M1.2");
  snprintf(xv.r, sizeof xv.r, "R1");
  snprintf(xv.aurora, sizeof xv.aurora, "AURORA LOW");
  xv.gColor = xv.stormColor = xv.rColor = COLOR_AMBER;
  xv.auroraColor = COLOR_GRAY;
  xv.bar = COLOR_AMBER35;
  drawSpace(f, xv);
  assertFrameEquals(EXPECTED_space, f, "space design");
  xv.on = false;
  drawSpace(f, xv);
  assertFrameEquals(EXPECTED_space_off, f, "space flash off");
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
  render(f, SCREEN_WEATHER_NOW, s, d, T_WX);
  assertFrameEquals(EXPECTED_weather_now, f, "weather_now from wx_mockup.json at 7:42 PM EST");
  TEST_ASSERT_TRUE(SCREEN_FORECAST.available(ctx));
  render(f, SCREEN_FORECAST, s, d, T_WX);
  assertFrameEquals(EXPECTED_forecast, f, "forecast from wx_mockup.json");
  TEST_ASSERT_TRUE(SCREEN_BANDS.available(ctx));
  render(f, SCREEN_BANDS, s, d, T_WX);
  assertFrameEquals(EXPECTED_bands, f, "bands from bands_mockup.json");

  // SI + 24 h + snow + nulls; two forecast days
  const Settings si = settingsWith("{\"station\":{\"grid\":\"FN20\",\"clock24\":true},\"location\":{\"units\":\"si\"}}");
  DataStore e;
  feed(e, FEED_WX, SIM_WX_NULLS, T_WX, true);
  e.wx.cur.haveRh = true;
  e.wx.cur.rh = 85;
  render(f, SCREEN_WEATHER_NOW, si, e, T_WX);
  assertFrameEquals(EXPECTED_weather_si, f, "weather_now SI, 24 h, snow");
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
  TEST_ASSERT_EQUAL_STRING("WNW 8", v.wind);
  TEST_ASSERT_EQUAL_STRING("RH 57", v.rh);
  TEST_ASSERT_EQUAL_STRING("10:17P", v.time);
}

static void test_full_path_alerts() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  feed(d, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);
  Frame f;
  const ScreenCtx ctx{s, clockAt(T_WX), d, 0, false};
  const WxAlert *list[3];
  TEST_ASSERT_EQUAL(2, activeAlerts(ctx, list));   // the expired one is skipped; the 4th never stored
  TEST_ASSERT_TRUE(SCREEN_SEVERE.available(ctx));
  // two alerts take turns: 1st at 0-5 s ("ALERT 1 OF 2"), flash off at 0.6-1 s; 2nd from 5 s
  SevereView v;
  TEST_ASSERT_TRUE(buildSevere(ctx, v));
  TEST_ASSERT_EQUAL_STRING("ALERT 1 OF 2", v.header);
  TEST_ASSERT_EQUAL_STRING("UNTIL 6:00P TUE", v.when);
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, v.color);
  TEST_ASSERT_TRUE(v.on);
  const ScreenCtx off{s, clockAt(T_WX), d, 700, false};
  TEST_ASSERT_TRUE(buildSevere(off, v));
  TEST_ASSERT_FALSE(v.on);
  render(f, SCREEN_SEVERE, s, d, T_WX, 5700);
  assertFrameEquals(EXPECTED_severe_amber_off, f, "2nd alert: wind chill advisory, amber, flash off");
  // only the warning left: the design frame exactly
  d.alerts.n = 1;
  render(f, SCREEN_SEVERE, s, d, T_WX, 0);
  assertFrameEquals(EXPECTED_severe, f, "severe from alerts_mockup.json");
  // future onset -> "FROM ..."; expired -> unavailable; alerts off -> unavailable; old data -> unavailable
  d.alerts.a[0].onset = T_WX + 3600;
  TEST_ASSERT_TRUE(buildSevere(ctx, v));
  TEST_ASSERT_EQUAL_STRING("FROM 8:42P", v.when);
  d.alerts.a[0].ends = T_WX - 1;
  TEST_ASSERT_FALSE(SCREEN_SEVERE.available(ctx));
  d.alerts.a[0].ends = 0;
  d.alerts.a[0].onset = 0;
  TEST_ASSERT_TRUE(buildSevere(ctx, v));
  TEST_ASSERT_EQUAL_STRING("IN EFFECT NOW", v.when);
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
  TEST_ASSERT_TRUE(buildSevere(rc, v));
  TEST_ASSERT_EQUAL_STRING("FLOOD WARNING", v.event);
  TEST_ASSERT_EQUAL_STRING("IN EFFECT NOW", v.when);
  // word wrap: 3 lines max, centered
  char lines[3][32];
  TEST_ASSERT_EQUAL(2, wrapText("WINTER STORM WARNING", lines, 3));
  TEST_ASSERT_EQUAL_STRING("WINTER STORM", lines[0]);
  TEST_ASSERT_EQUAL(3, wrapText("SEVERE THUNDERSTORM WARNING", lines, 3));
  TEST_ASSERT_EQUAL_STRING("THUNDERSTORM", lines[1]);
  TEST_ASSERT_EQUAL(3, wrapText("EXTREMELY LONG AND WORDY TEST WARNING THAT GOES ON AND ON", lines, 3));
}

static void test_full_path_space() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  feed(d, FEED_SPACE, SIM_SPACE_STORM, T_WX);
  const ScreenCtx ctx{s, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(SCREEN_SPACE.available(ctx));
  Frame f;
  render(f, SCREEN_SPACE, s, d, T_WX);
  assertFrameEquals(EXPECTED_space, f, "space from space_storm.json at FN20 (aurora low)");
  // a big storm: red
  feed(d, FEED_SPACE, "{\"v\":1,\"ts\":1796689900,\"kp\":8,\"xray\":\"X1.0\",\"g\":4,\"r\":3}", T_WX);
  const Settings north = settingsWith("{\"location\":{\"lat\":\"47\",\"lon\":\"-75\"}}");
  render(f, SCREEN_SPACE, north, d, T_WX);
  assertFrameEquals(EXPECTED_space_red, f, "space G4 / X1.0 / R3");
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
  SpaceView v;
  buildSpace(rc, v);
  TEST_ASSERT_EQUAL_STRING("KP 0.0", v.kp);
  TEST_ASSERT_EQUAL_STRING("QUIET FIELD", v.storm);
  TEST_ASSERT_EQUAL_STRING("FLARE C1.0", v.flare);
  TEST_ASSERT_EQUAL_STRING("AURORA UNLIKELY", v.aurora);
}

static void test_full_path_sun_moon() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  DataStore d;
  Frame f;
  render(f, SCREEN_SUN_MOON, s, d, T_SM);
  assertFrameEquals(EXPECTED_sun_moon, f, "sun_moon at FN20, 2026-12-14 15:00 EST");
  render(f, SCREEN_SUN_MOON, settingsWith("{\"station\":{\"grid\":\"FN20\",\"clock24\":true}}"), d, T_SM);
  assertFrameEquals(EXPECTED_sun_moon_24h, f, "sun_moon 24 h");
  SunMoonView v;
  // before dawn: the morning grayline window is next; after sunset tomorrow's times and morning window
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
  TEST_ASSERT_EQUAL_STRING("IMAGING: GO", v.go);
  TEST_ASSERT_EQUAL_HEX32(COLOR_GO_BAR, v.bar);
  TEST_ASSERT_EQUAL_STRING("AURORA LOW", v.aurora);
  TEST_ASSERT_EQUAL(0, strncmp(v.dark, "DARK TIL 5:", 11));
  TEST_ASSERT_EQUAL(0, v.moon);   // new moon 2026-12-09
  // the afternoon: "DARK <dusk>"
  const ScreenCtx aft{s, clockAt(T_WX - 4 * 3600), d, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(aft, v));
  TEST_ASSERT_EQUAL(0, strncmp(v.dark, "DARK 6:", 7));
  // threshold below the cloud: NO GO
  const Settings strict = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"imagingCloudMax\":10}}");
  const ScreenCtx c2{strict, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(c2, v));
  TEST_ASSERT_EQUAL_STRING("IMAGING: NO GO", v.go);
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, v.cloudColor);
  // cloud unknown (null average, no hourly values in the dark) or stale weather: never GO
  DataStore n;
  feed(n, FEED_WX, "{\"v\":1,\"ts\":1796689800,\"night\":{\"cloud\":[],\"cloudAvg\":null},\"utcOffset\":-18000}", T_WX);
  const ScreenCtx c3{s, clockAt(T_WX), n, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(c3, v));
  TEST_ASSERT_EQUAL_STRING("CLOUD --", v.cloud);
  TEST_ASSERT_EQUAL_STRING("NO CLOUD DATA", v.go);
  TEST_ASSERT_EQUAL_STRING("AURORA --", v.aurora);
  const ScreenCtx c4{s, clockAt(T_WX + 3 * 3600), d, 0, false};   // weather 3 h old
  TEST_ASSERT_TRUE(buildNightSky(c4, v));
  TEST_ASSERT_EQUAL_STRING("NO CLOUD DATA", v.go);
  // the drawn "unknown" and "NO GO" variants
  Frame f;
  NightSkyView u;
  snprintf(u.cloud, sizeof u.cloud, "CLOUD --");
  snprintf(u.dark, sizeof u.dark, "NO FULL DARK");
  snprintf(u.aurora, sizeof u.aurora, "AURORA --");
  snprintf(u.go, sizeof u.go, "NO CLOUD DATA");
  u.cloudColor = u.auroraColor = COLOR_GRAY;
  u.bar = COLOR_DGRAY;
  drawNightSky(f, u);
  assertFrameEquals(EXPECTED_night_unknown, f, "night_sky unknown cloud");
  snprintf(u.cloud, sizeof u.cloud, "CLOUD 65%%");
  snprintf(u.dark, sizeof u.dark, "DARK TIL 5:41A");
  snprintf(u.aurora, sizeof u.aurora, "AURORA UNLIKELY");
  snprintf(u.go, sizeof u.go, "IMAGING: NO GO");
  u.cloudColor = COLOR_RED;
  u.bar = COLOR_NOGO_BAR;
  u.moon = 4;
  drawNightSky(f, u);
  assertFrameEquals(EXPECTED_night_nogo, f, "night_sky no go");
  // Fairbanks in June: no astronomical darkness
  const Settings fbx = settingsWith("{\"station\":{\"tz\":\"America/Anchorage\"},\"location\":{\"lat\":\"64.84\",\"lon\":\"-147.72\"}}");
  const ScreenCtx c5{fbx, clockAt(1782000000), d, 0, false};   // 2026-06-21
  TEST_ASSERT_TRUE(buildNightSky(c5, v));
  TEST_ASSERT_EQUAL_STRING("NO FULL DARK", v.dark);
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
  TEST_ASSERT_EQUAL_STRING("weather_now", r.update(20000, probe).def->id);
  // an alert arrives mid-screen: shown at once
  feed(d, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);
  TEST_ASSERT_EQUAL_STRING("severe", r.update(21000, probe).def->id);
  // ... and it stays first in the playlist: after it come the ambient screens, then it again before the clock
  TEST_ASSERT_EQUAL_STRING("severe", r.update(30999, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(31000, probe).def->id);
  // a second alert type joins: interrupts again
  feed(d, FEED_SPACE, SIM_SPACE_STORM, T_WX);
  TEST_ASSERT_EQUAL_STRING("space", r.update(32000, probe).def->id);
  // all ambient screens go round, the alerts come first each time round
  const char *seen[20];
  uint32_t t = 42000;
  for (int i = 0; i < 9; i++) {
    const ScreenPick p = r.update(t, probe);
    seen[i] = p.def->id;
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
  TEST_ASSERT_EQUAL(sizeof ids / sizeof ids[0], n);
  for (size_t i = 0; i < n; i++) TEST_ASSERT_EQUAL_STRING(ids[i], all[i]->id);
  TEST_ASSERT_TRUE(SCREEN_SEVERE.tier == Tier::Alert && SCREEN_SPACE.tier == Tier::Alert);
  // demo mode: every screen draws something with the fixture data and no location set
  App app;
  app.setDemo(true, 0);
  const Clock c;
  uint32_t t = 0;
  for (size_t i = 0; i < n; i++) {
    app.tick(t, c);
    TEST_ASSERT_EQUAL_STRING(all[i]->id, app.screenId().c_str());
    int lit = 0;
    for (int p = 0; p < FRAME_W * FRAME_H * 3; p++) lit += app.frame.rgb[p] != 0;
    TEST_ASSERT_TRUE_MESSAGE(lit > 50, all[i]->id);
    t += all[i] == &SCREEN_BOOT ? bootDurationMs(app.settings.get()) + 1000 : DEMO_DWELL_MS;
  }
  // the demo fixtures are the mockup inputs: the bands screen in demo is the mockup
  DataStore d;
  demoFeedData(d, DEMO_EPOCH);
  Frame f;
  render(f, SCREEN_BANDS, settingsWith(nullptr), d, DEMO_EPOCH, 0, true);
  assertFrameEquals(EXPECTED_bands, f, "demo bands");
  render(f, SCREEN_SPACE, settingsWith(nullptr), d, DEMO_EPOCH, 0, true);
  assertFrameEquals(EXPECTED_space, f, "demo space (FN20 fallback location)");
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_weather_now_mockup_and_icons);
  RUN_TEST(test_forecast_night_bands_mockups);
  RUN_TEST(test_new_designs);
  RUN_TEST(test_full_path_weather_forecast_bands);
  RUN_TEST(test_full_path_alerts);
  RUN_TEST(test_full_path_space);
  RUN_TEST(test_full_path_sun_moon);
  RUN_TEST(test_night_sky_rules);
  RUN_TEST(test_alert_screens_first_and_interrupt);
  RUN_TEST(test_screen_registry_and_demo);
  return UNITY_END();
}
