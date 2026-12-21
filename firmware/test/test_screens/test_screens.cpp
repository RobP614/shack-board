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
#include "../wsjtx_builder.h"
#include "../screen_util.h"
#include "core/app.h"
#include "core/boot_button.h"
#include "core/colors.h"
#include "core/demo.h"
#include "core/rotation.h"
#include "core/screens/system.h"
#include "core/screens/views.h"

void setUp() {}
void tearDown() {}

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
  setStr(v.wind, "WNW 12 G20");
  setStr(v.rh, "FEELS 27");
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
  setStr(nv.cloud, "CLEAR 19-05");
  setStr(nv.dark, "DARK 6:52P");
  setStr(nv.moon, "MOON 27%");
  setStr(nv.event, "SETS 9:14P");
  setStr(nv.aurora, "AURORA LOW");
  nv.cloudColor = COLOR_GREEN;
  nv.auroraColor = COLOR_GRAY;
  drawNightSky(f, nv, 0);
  assertFrameEquals(EXPECTED_night_sky, f, "night_sky page 1");
  drawNightSky(f, nv, 1);
  assertFrameEquals(EXPECTED_night_sky_p2, f, "night_sky page 2");
  nv.go = 0;
  setStr(nv.cloud, "TOO CLOUDY");
  setStr(nv.dark, "UNTIL 5:41A");
  setStr(nv.moon, "MOON 100%");
  setStr(nv.event, "RISE 12:42A");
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
  setStr(nv.event, "STAYS DOWN");
  setStr(nv.aurora, "AURORA --");
  nv.cloudColor = COLOR_GRAY;
  drawNightSky(f, nv, 0);
  assertFrameEquals(EXPECTED_night_unknown, f, "night_sky no cloud data");
  drawNightSky(f, nv, 1);
  assertFrameEquals(EXPECTED_night_unknown_p2, f, "night_sky no cloud data page 2");
  nv.go = 1;
  setStr(nv.cloud, "CLOUD 13%");
  setStr(nv.dark, "ALL NIGHT");
  nv.cloudColor = COLOR_GREEN;
  drawNightSky(f, nv, 0);
  assertFrameEquals(EXPECTED_night_avg, f, "night_sky without hourly values: the average");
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
  TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_FORECAST, ctx));   // the relay sent the chance of precipitation
  render(f, SCREEN_FORECAST, s, d, T_WX);
  assertFrameEquals(EXPECTED_forecast, f, "forecast from wx_mockup.json");
  render(f, SCREEN_FORECAST, s, d, T_WX, 1);
  assertFrameEquals(EXPECTED_forecast_p2, f, "forecast rain chance from wx_mockup.json");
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
  const ScreenCtx ectx{si, clockAt(T_WX), e, 0, false};
  TEST_ASSERT_EQUAL(1, screenPages(&SCREEN_FORECAST, ectx));   // no chance of precipitation: one page

  // the other forecast icons from WMO codes
  DataStore k;
  feed(k, FEED_WX, "{\"v\":1,\"ts\":1796689800,\"daily\":[{\"dow\":\"THU\",\"hi\":-5,\"lo\":-12,\"code\":75},"
                   "{\"dow\":\"FRI\",\"hi\":70,\"lo\":55,\"code\":95},{\"dow\":\"SAT\",\"hi\":61,\"lo\":48,\"code\":2}]}", T_WX);
  render(f, SCREEN_FORECAST, s, k, T_WX);
  assertFrameEquals(EXPECTED_forecast_kinds, f, "forecast snow / thunder / partly");
  // with the chance of precipitation: 100 % (clamped), none for one day, the snow icon on the snow day
  DataStore kp;
  feed(kp, FEED_WX, "{\"v\":1,\"ts\":1796689800,\"daily\":[{\"dow\":\"THU\",\"hi\":-5,\"lo\":-12,\"code\":75,\"pop\":104},"
                    "{\"dow\":\"FRI\",\"hi\":70,\"lo\":55,\"code\":95},{\"dow\":\"SAT\",\"hi\":61,\"lo\":48,\"code\":2,"
                    "\"pop\":5}]}", T_WX);
  render(f, SCREEN_FORECAST, s, kp, T_WX, 0);
  assertFrameEquals(EXPECTED_forecast_pops, f, "forecast with rain chances, page 1");
  render(f, SCREEN_FORECAST, s, kp, T_WX, 1);
  assertFrameEquals(EXPECTED_forecast_pops_p2, f, "forecast rain chances 100% / -- / 5%");

  // the real relay fixture renders and has the clear-night icon
  DataStore r;
  feed(r, FEED_WX, RELAY_WX, 1796699820);
  WeatherNowView v;
  const ScreenCtx rc{s, clockAt(1796699820), r, 0, false};
  TEST_ASSERT_TRUE(buildWeatherNow(rc, v));
  TEST_ASSERT_EQUAL_STRING("clear_night", v.icon);
  TEST_ASSERT_EQUAL_STRING("42", v.temp);
  TEST_ASSERT_EQUAL_STRING("WNW 8 G24", v.wind);   // gusts 24 with wind 8
  TEST_ASSERT_EQUAL_STRING("FEELS 34", v.rh);      // 42 F feels like 34
  render(f, SCREEN_WEATHER_NOW, s, r, 1796699820, 0);
  assertFrameEquals(EXPECTED_weather_gust, f, "weather_now gusts (relay fixture)");
  render(f, SCREEN_WEATHER_NOW, s, r, 1796699820, 1);
  assertFrameEquals(EXPECTED_weather_gust_p2, f, "weather_now feels-like (relay fixture)");
  // gusts less than 5 above the wind, or feels-like within 2 of the temperature: wind with its unit, humidity
  r.wx.cur.gust = 12.4f;
  r.wx.cur.feels = 40;
  TEST_ASSERT_TRUE(buildWeatherNow(rc, v));
  TEST_ASSERT_EQUAL_STRING("WNW 8 MPH", v.wind);
  TEST_ASSERT_EQUAL_STRING("HUMID 57%", v.rh);
  r.wx.cur.gust = 13;
  r.wx.cur.feels = 45;
  TEST_ASSERT_TRUE(buildWeatherNow(rc, v));
  TEST_ASSERT_EQUAL_STRING("WNW 8 G13", v.wind);
  TEST_ASSERT_EQUAL_STRING("FEELS 45", v.rh);
  r.wx.cur.wind = 112;   // "WNW 112 G124" is 64 px: the plain wind
  r.wx.cur.gust = 124;
  TEST_ASSERT_TRUE(buildWeatherNow(rc, v));
  TEST_ASSERT_EQUAL_STRING("WNW 112 MPH", v.wind);
  // a negative feels-like in SI (the golden variant)
  DataStore sn = e;
  sn.wx.cur.t = -2.2f;
  sn.wx.cur.feels = -9;
  sn.wx.cur.haveFeels = true;
  sn.wx.cur.gust = 45;
  sn.wx.cur.haveGust = true;
  render(f, SCREEN_WEATHER_NOW, si, sn, T_WX, 0);
  assertFrameEquals(EXPECTED_weather_feels_neg, f, "weather_now SI gusts");
  render(f, SCREEN_WEATHER_NOW, si, sn, T_WX, 1);
  assertFrameEquals(EXPECTED_weather_feels_neg_p2, f, "weather_now FEELS -9");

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
  w.wx.cur.haveFeels = false;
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

// Expected night-sky lines (core/astro is tested against published tables; these pin the screen wiring).
static const char *const MOON_EVENT_T_WX = "STAYS DOWN";   // a day before new moon: down all night
static const char *const RELAY_CLEAR = "CLEAR 22-06";   // 22:57 EST: the hours still to come, clear to dawn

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
  // night.cloud (no hourly block: an older relay) from 18:00: 20 15 12 10 12 12 10 12 14 12 10 15 20; the hours
  // overlapping 6:10P-5:4xA are 18..05; at the default 15 % the 19:00-06:00 run is clear
  TEST_ASSERT_EQUAL_STRING("CLEAR 19-06", v.cloud);
  TEST_ASSERT_EQUAL(1, v.go);
  TEST_ASSERT_EQUAL_HEX32(COLOR_GREEN, v.cloudColor);
  TEST_ASSERT_EQUAL_STRING("AURORA LOW", v.aurora);
  TEST_ASSERT_EQUAL(0, strncmp(v.dark, "UNTIL 5:", 8));   // "DARK TIL 5:4xA" is too wide
  TEST_ASSERT_EQUAL_STRING("MOON 1%", v.moon);            // new moon 2026-12-09
  TEST_ASSERT_EQUAL_STRING(MOON_EVENT_T_WX, v.event);
  // a week later (2026-12-14 19:42 EST, waxing crescent): it sets during the dark hours
  DataStore wk;
  feed(wk, FEED_WX, SIM_WX_MOCKUP, T_WX + 7 * 86400);
  const ScreenCtx cw{s, clockAt(T_WX + 7 * 86400), wk, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(cw, v));
  TEST_ASSERT_EQUAL_STRING("SETS 9:49P", v.event);   // a 5-day moon, about 5 h after the sun
  // full moon (2026-12-24 19:42 EST): up from before dark until after dawn
  const ScreenCtx cf{s, clockAt(T_WX + 17 * 86400), wk, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(cf, v));
  TEST_ASSERT_EQUAL_STRING("STAYS UP", v.event);
  // a waning moon (2026-12-28 19:42 EST): it rises during the dark hours
  const ScreenCtx cr{s, clockAt(T_WX + 21 * 86400), wk, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(cr, v));
  TEST_ASSERT_EQUAL_STRING("RISE 10:28P", v.event);   // "RISES 10:28P" is 63 px
  // the afternoon: "DARK <dusk>"
  const ScreenCtx aft{s, clockAt(T_WX - 4 * 3600), d, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(aft, v));
  TEST_ASSERT_EQUAL(0, strncmp(v.dark, "DARK 6:", 7));
  // a stricter threshold: one-hour runs at 21, 00 and 04; the first of the longest wins
  const Settings strict = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"imagingCloudMax\":10}}");
  const ScreenCtx c2{strict, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(c2, v));
  TEST_ASSERT_EQUAL(1, v.go);
  TEST_ASSERT_EQUAL_STRING("CLEAR 21-22", v.cloud);
  // below every hour: NO IMAGING, TOO CLOUDY
  const Settings none9 = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"imagingCloudMax\":9}}");
  const ScreenCtx c9{none9, clockAt(T_WX), d, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(c9, v));
  TEST_ASSERT_EQUAL(0, v.go);
  TEST_ASSERT_EQUAL_STRING("TOO CLOUDY", v.cloud);
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, v.cloudColor);
  // the relay's hourly block (relay fixture, built 2026-12-07 22:17 EST): used instead of night.cloud
  DataStore h;
  feed(h, FEED_WX, RELAY_WX, 1796699820);
  TEST_ASSERT_EQUAL(WX_HOURLY, h.wx.nHourly);
  const ScreenCtx ch{s, clockAt(1796699820), h, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(ch, v));
  TEST_ASSERT_EQUAL_STRING(RELAY_CLEAR, v.cloud);
  TEST_ASSERT_EQUAL(1, v.go);
  // the hourly block wins over night.cloud: all hours cloudy in hourly, clear in night.cloud
  DataStore hc = h;
  for (int i = 0; i < hc.wx.nHourly; i++) hc.wx.hourly[i] = 90;
  const ScreenCtx chc{s, clockAt(1796699820), hc, 0, false};
  TEST_ASSERT_TRUE(buildNightSky(chc, v));
  TEST_ASSERT_EQUAL_STRING("TOO CLOUDY", v.cloud);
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
      {"{\"wsjtx\":{\"compactDecodes\":true}}", DEMO_EPOCH, nullptr},   // the opt-in S5 view: exempt
      {nullptr, DEMO_EPOCH,
       [](DataStore &d) {   // long calls and other WSJT-X values
         WsjtxClient &c = d.wsjtx.clients[0];
         c.st.dialHz = 50260000;
         snprintf(c.st.mode, sizeof c.st.mode, "MSK144");
         snprintf(c.band, sizeof c.band, "6M");
         snprintf(d.wsjtx.callingCall, sizeof d.wsjtx.callingCall, "KH6/W9XYZ/P");
         snprintf(d.wsjtx.logged.call, sizeof d.wsjtx.logged.call, "3D2/K1ABCD");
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
          if (all[i] == &SCREEN_DECODES && s.compactDecodes) continue;   // opt-in v1 view (rule 3)
          assertBold(f, name);
          assertEdges(f, name, all[i] == &SCREEN_SEVERE || all[i] == &SCREEN_ONAIR, all[i] == &SCREEN_DECODES);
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
  // system screens (not in the registry)
  {
    Frame f;
    const Settings longCall = settingsWith("{\"station\":{\"call\":\"VP2E/W2MXL\"}}");
    for (int p = 0; p < 2; p++) {
      renderWifiSetup(f, p, "W2MXL-BOARD");
      assertBold(f, "wifi setup");
      assertEdges(f, "wifi setup", false);
      renderWifiSetup(f, p, "SHACK-BOARD-WITH-A-LONG-NAME");
      assertBold(f, "wifi setup long name");
      assertEdges(f, "wifi setup long name", false);
    }
    for (uint32_t down : {60000u, 14u * 60000u, 400u * 60000u}) {
      renderNoWifi(f, down);
      assertBold(f, "no wifi");
      assertEdges(f, "no wifi", false);
    }
    renderSafeMode(f, longCall);
    assertBold(f, "safe mode long call");
    assertEdges(f, "safe mode long call", false);
    for (int pct : {0, 1, 2, 3, 42, 99, 100}) {
      renderUpdating(f, pct);
      assertBold(f, "updating");
      assertEdges(f, "updating", false);
    }
    for (const char *ip : {"192.168.1.50", "10.0.0.2", "192.168.100.200", "255.255.255.255"})
      for (int p = 0; p < 2; p++) {
        renderAddress(f, p, "w2mxl", ip);
        assertBold(f, "address");
        assertEdges(f, "address", false);
      }
    for (uint32_t held = 1000; held <= 5000; held += 250) {
      renderBootHold(f, held, 5000);
      assertBold(f, "boot hold");
      assertEdges(f, "boot hold", false);
    }
    renderResetting(f);
    assertBold(f, "resetting");
    assertEdges(f, "resetting", false);
    frames += 16;
  }
  TEST_ASSERT_TRUE(frames > 300);
}

// ---------------------------------------------------------------- WSJT-X screens
static void test_wsjtx_mockups() {
  Frame f;
  OnAirView ov;
  setStr(ov.freq, "14.074");
  setStr(ov.word[0], "FT8");
  setStr(ov.word[1], "20M");
  ov.pages = 2;
  drawOnAir(f, ov, 0);
  assertFrameEquals(EXPECTED_onair, f, "onair");
  drawOnAir(f, ov, 1);
  assertFrameEquals(EXPECTED_onair_p2, f, "onair page 2");
  ov.bright = false;
  drawOnAir(f, ov, 0);
  assertFrameEquals(EXPECTED_onair_dim, f, "onair banner dim");
  drawOnAir(f, ov, 1);
  assertFrameEquals(EXPECTED_onair_p2, f, "onair page 2 does not pulse");
  // receiving between transmissions (ON AIR holding for the QSO): steady 35 % banner on both pages
  ov.tx = false;
  for (bool b : {true, false}) {
    ov.bright = b;
    drawOnAir(f, ov, 0);
    assertFrameEquals(EXPECTED_onair_rx, f, "onair receiving");
    drawOnAir(f, ov, 1);
    assertFrameEquals(EXPECTED_onair_rx_p2, f, "onair receiving page 2");
  }

  DecodesView dv;
  dv.n = 3;
  const struct {
    const char *call, *snr;
    DecodeClass k;
  } rows[] = {{"JA1XYZ", "-12", DecodeClass::Cq}, {"K9ABC", "-07", DecodeClass::Me}, {"EA8AB", "+03", DecodeClass::Watch}};
  for (int i = 0; i < 3; i++) {
    setStr(dv.line[i].call, rows[i].call);
    setStr(dv.line[i].snr, rows[i].snr);
    dv.line[i].cls = rows[i].k;
  }
  drawDecodes(f, dv);
  assertFrameEquals(EXPECTED_decodes, f, "decodes");

  CompactView cv;
  setStr(cv.head, "FT8 20M");
  cv.n = 4;
  const char *texts[] = {"CQ JA1XYZ PM95", "W2MXL K9ABC -12", "CQ DX EA8AB IL18", "K1ABC W9XYZ R-07"};
  const DecodeClass ks[] = {DecodeClass::Cq, DecodeClass::Me, DecodeClass::Watch, DecodeClass::Other};
  for (int i = 0; i < 4; i++) {
    setStr(cv.text[i], texts[i]);
    cv.cls[i] = ks[i];
  }
  drawCompact(f, cv);
  assertFrameEquals(EXPECTED_decodes_compact, f, "decodes compact");

  CallView kv;
  setStr(kv.call, "K9ABC");
  drawDecodeCall(f, kv);
  assertFrameEquals(EXPECTED_decode_call, f, "decode_call");
  kv.bright = false;
  drawDecodeCall(f, kv);
  assertFrameEquals(EXPECTED_decode_call_dim, f, "decode_call dim");
  kv.bright = true;
  setStr(kv.call, "VE3/K9ABC");
  drawDecodeCall(f, kv);
  assertFrameEquals(EXPECTED_decode_call_long, f, "decode_call long call (B8)");
  drawLogged(f, "K9ABC");
  assertFrameEquals(EXPECTED_logged, f, "logged");
  drawLogged(f, "KH6/W9XYZ/P");
  assertFrameEquals(EXPECTED_logged_long, f, "logged: home call at 2x");

  // system screens
  renderWifiSetup(f, 0, "W2MXL-BOARD");
  assertFrameEquals(EXPECTED_wifi_setup, f, "wifi setup page 1");
  renderWifiSetup(f, 1, "W2MXL-BOARD");
  assertFrameEquals(EXPECTED_wifi_setup_p2, f, "wifi setup page 2");
  renderWifiFailed(f);
  assertFrameEquals(EXPECTED_wifi_failed, f, "wifi failed");
  assertBold(f, "wifi failed");
  assertEdges(f, "wifi failed", false);
  {   // the overlay: first setup = the two setup pages; saved network never connected = WIFI FAILED first (3 pages)
    App app;
    app.begin(0, true);
    app.setOverlay(Overlay::WifiSetup, 0);
    const uint8_t *plain[] = {EXPECTED_wifi_setup, EXPECTED_wifi_setup_p2, EXPECTED_wifi_setup};
    for (int i = 0; i < 3; i++) {
      app.tick(i * SYSTEM_PAGE_MS + 10, clockAt(T_WX));
      TEST_ASSERT_EQUAL_STRING("wifi-setup", app.screenId().c_str());
      assertFrameEquals(plain[i], app.frame, "wifi setup overlay");
    }
    App b;
    b.begin(0, true);
    b.setOverlay(Overlay::WifiSetup, 1);
    const uint8_t *failed[] = {EXPECTED_wifi_failed, EXPECTED_wifi_setup, EXPECTED_wifi_setup_p2, EXPECTED_wifi_failed};
    for (int i = 0; i < 4; i++) {
      b.tick(i * SYSTEM_PAGE_MS + 10, clockAt(T_WX));
      TEST_ASSERT_EQUAL_STRING("wifi-setup", b.screenId().c_str());
      assertFrameEquals(failed[i], b.frame, "wifi setup overlay, saved network failed");
    }
  }
  renderNoWifi(f, 5 * 60000 + 30000);
  assertFrameEquals(EXPECTED_no_wifi, f, "no wifi");
  renderNoWifi(f, 14 * 60000);
  assertFrameEquals(EXPECTED_no_wifi_14, f, "no wifi 14 min");
  renderSafeMode(f, settingsWith(nullptr));
  assertFrameEquals(EXPECTED_safe_mode, f, "safe mode");
  renderSafeMode(f, settingsWith("{\"station\":{\"call\":\"VE3/W2MXL\"},\"display\":{\"theme\":\"green\"}}"));
  assertFrameEquals(EXPECTED_safe_mode_green, f, "safe mode green, compound call");
  renderUpdating(f, 42);
  assertFrameEquals(EXPECTED_updating, f, "updating 42");
  renderUpdating(f, 0);
  assertFrameEquals(EXPECTED_updating_0, f, "updating 0");
  renderUpdating(f, 1);
  assertFrameEquals(EXPECTED_updating_1, f, "updating 1 (2 px fill)");
  renderUpdating(f, 100);
  assertFrameEquals(EXPECTED_updating_100, f, "updating 100");
  renderAddress(f, 0, "w2mxl", "192.168.1.50");
  assertFrameEquals(EXPECTED_address, f, "address page 1 (name in upper case)");
  renderAddress(f, 1, "w2mxl", "192.168.1.50");
  assertFrameEquals(EXPECTED_address_p2, f, "address page 2");
  renderAddress(f, 0, "shack-2", "192.168.100.200");
  assertFrameEquals(EXPECTED_address_split, f, "address other name");
  renderAddress(f, 1, "shack-2", "192.168.100.200");
  assertFrameEquals(EXPECTED_address_split_p2, f, "address: IP split after its second dot");
  renderBootHold(f, 2000, 5000);
  assertFrameEquals(EXPECTED_boot_hold, f, "boot hold 3 s left");
  renderBootHold(f, 1000, 5000);
  assertFrameEquals(EXPECTED_boot_hold_4, f, "boot hold 4 s left");
  renderBootHold(f, 4999, 5000);
  assertFrameEquals(EXPECTED_boot_hold_1, f, "boot hold 1 s left");
  renderResetting(f);
  assertFrameEquals(EXPECTED_resetting, f, "resetting");
  renderPowerReset(f);
  assertFrameEquals(EXPECTED_power_reset, f, "3 quick power-cycles");
  assertBold(f, "power reset");
  assertEdges(f, "power reset", false);
  for (bool on : {true, false}) {
    renderPinNotice(f, on);
    assertFrameEquals(on ? EXPECTED_pinned : EXPECTED_unpinned, f, "pin notice");
    assertBold(f, "pin notice");
    assertEdges(f, "pin notice", false);
  }
  {   // the App puts WIFI RESET over everything but the BOOT-hold screens
    App app;
    app.begin(0, true);
    app.setOverlay(Overlay::PowerReset);
    app.tick(0, clockAt(T_WX));
    TEST_ASSERT_EQUAL_STRING("power-reset", app.screenId().c_str());
    assertFrameEquals(EXPECTED_power_reset, app.frame, "power reset overlay");
    app.setOverlay(Overlay::None);
    app.tick(100, clockAt(T_WX));
    TEST_ASSERT_EQUAL_STRING("boot", app.screenId().c_str());
  }
  // the name page is left out when the name does not fit a row (a cut name would be a wrong address)
  TEST_ASSERT_TRUE(addressNameFits("w2mxl"));
  TEST_ASSERT_FALSE(addressNameFits("my-shack-board"));
  TEST_ASSERT_EQUAL(0, addressPage(0, "w2mxl"));
  TEST_ASSERT_EQUAL(1, addressPage(ADDRESS_PAGE_MS, "w2mxl"));
  TEST_ASSERT_EQUAL(1, addressPage(0, "my-shack-board"));
  char a[24], b[24];
  TEST_ASSERT_EQUAL(2, splitName("W2MXL-BOARD", a, b));
  TEST_ASSERT_EQUAL_STRING("W2MXL-", a);
  TEST_ASSERT_EQUAL_STRING("BOARD", b);
  TEST_ASSERT_EQUAL(1, splitName("SHACK", a, b));
  TEST_ASSERT_FALSE(noWifiNoticeDue(59999));
  TEST_ASSERT_TRUE(noWifiNoticeDue(60000));
  TEST_ASSERT_TRUE(noWifiNoticeDue(63999));
  TEST_ASSERT_FALSE(noWifiNoticeDue(64000));
  TEST_ASSERT_TRUE(noWifiNoticeDue(120000));
}

static bool barHasRed(const Frame &f) {
  for (int y = 0; y < 7; y++)
    for (int x = 50; x < FRAME_W; x++)
      if (f.get(x, y) == COLOR_RED) return true;
  return false;
}

// Datagrams -> WsjtxState -> the screens, compared with the mockups.
static void pkt(DataStore &d, const Buf &b, uint32_t t, const Settings &s) {
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, d.wsjtx.packet(b.data(), b.size(), t, s));
}

static void renderAt(Frame &f, const ScreenDef &def, const Settings &s, const DataStore &d, uint32_t nowMs, int page = 0,
                     uint32_t ms = 0) {
  const Clock c = clockAt(DEMO_EPOCH);
  ScreenCtx ctx{s, c, d, ms, false};
  ctx.page = page;
  ctx.nowMs = nowMs;
  f.clear(0x123456);
  def.render(f, ctx);
}

static bool availableAt(const ScreenDef &def, const Settings &s, const DataStore &d, uint32_t nowMs) {
  const Clock c = clockAt(DEMO_EPOCH);
  ScreenCtx ctx{s, c, d, 0, false};
  ctx.nowMs = nowMs;
  return def.available(ctx);
}

static void test_wsjtx_full_path() {
  const Settings s = settingsWith("{\"wsjtx\":{\"watchDxcc\":[\"EA8\"]}}");
  DataStore d;
  Frame f;
  for (const ScreenDef *def : {&SCREEN_ONAIR, &SCREEN_DECODES, &SCREEN_DECODE_CALL, &SCREEN_LOGGED})
    TEST_ASSERT_FALSE_MESSAGE(availableAt(*def, s, d, 0), def->id);   // nothing heard yet
  pkt(d, hdr(WSJTX_HEARTBEAT), 1000, s);
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false), 1000, s);
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, s, d, 1000));
  TEST_ASSERT_FALSE(availableAt(SCREEN_DECODES, s, d, 1000));   // active, but nothing to show yet
  pkt(d, decodePkt("CQ JA1XYZ PM95", -12), 13000, s);
  pkt(d, decodePkt("W2MXL K9ABC -12", -7), 13010, s);
  pkt(d, decodePkt("CQ DX EA8AB IL18", 3), 13020, s);
  pkt(d, decodePkt("K1ABC W9XYZ R-07", -10), 13030, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_DECODES, s, d, 14000));
  renderAt(f, SCREEN_DECODES, s, d, 14000);
  assertFrameEquals(EXPECTED_decodes, f, "decodes from datagrams");
  const Settings compact = settingsWith("{\"wsjtx\":{\"watchDxcc\":[\"EA8\"],\"compactDecodes\":true}}");
  renderAt(f, SCREEN_DECODES, compact, d, 14000);
  assertFrameEquals(EXPECTED_decodes_compact, f, "compact decodes from datagrams");
  // CALLING YOU for 10 s (its dwell)
  TEST_ASSERT_TRUE(availableAt(SCREEN_DECODE_CALL, s, d, 13010));
  TEST_ASSERT_TRUE(availableAt(SCREEN_DECODE_CALL, s, d, 23009));
  TEST_ASSERT_FALSE(availableAt(SCREEN_DECODE_CALL, s, d, 23010));
  renderAt(f, SCREEN_DECODE_CALL, s, d, 14000);
  assertFrameEquals(EXPECTED_decode_call, f, "decode_call from datagrams");
  renderAt(f, SCREEN_DECODE_CALL, s, d, 14000, 0, 700);
  assertFrameEquals(EXPECTED_decode_call_dim, f, "decode_call pulse");
  // transmitting: ON AIR; the banner pulses for the first 10 s of the session, page 1 only
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", true, "K9ABC"), 15000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 15000));
  renderAt(f, SCREEN_ONAIR, s, d, 15000);
  assertFrameEquals(EXPECTED_onair, f, "onair from datagrams");
  renderAt(f, SCREEN_ONAIR, s, d, 15700);
  assertFrameEquals(EXPECTED_onair_dim, f, "onair pulse");
  renderAt(f, SCREEN_ONAIR, s, d, 15700, 1);
  assertFrameEquals(EXPECTED_onair_p2, f, "onair page 2");
  renderAt(f, SCREEN_ONAIR, s, d, 25700);
  assertFrameEquals(EXPECTED_onair, f, "onair steady after 10 s");
  renderAt(f, SCREEN_DECODES, compact, d, 16000);
  TEST_ASSERT_TRUE(barHasRed(f));   // TX in the compact bar
  // TX ends with Enable TX still on: ON AIR holds through the receive slot (35 % banner), and drops 35 s after the
  // last transmission ended
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false, "K9ABC"), 27600, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 27600));
  renderAt(f, SCREEN_ONAIR, s, d, 28000);
  assertFrameEquals(EXPECTED_onair_rx, f, "onair receiving");
  renderAt(f, SCREEN_ONAIR, s, d, 28000, 1);
  assertFrameEquals(EXPECTED_onair_rx_p2, f, "onair receiving page 2");
  pkt(d, hdr(WSJTX_HEARTBEAT), 50000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 27600 + 34999));
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, s, d, 27600 + 35000));
  // logged
  pkt(d, loggedPkt("K9ABC"), 60000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_LOGGED, s, d, 65999));
  TEST_ASSERT_FALSE(availableAt(SCREEN_LOGGED, s, d, 66000));
  renderAt(f, SCREEN_LOGGED, s, d, 60000);
  assertFrameEquals(EXPECTED_logged, f, "logged from datagrams");
  // decodes go stale after 90 s; WSJT-X going quiet takes the screens away
  TEST_ASSERT_FALSE(availableAt(SCREEN_DECODES, s, d, 95000));   // nothing from WSJT-X for 30 s: not active
  pkt(d, hdr(WSJTX_HEARTBEAT), 95000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_DECODES, s, d, 13000 + 90000));
  TEST_ASSERT_FALSE(availableAt(SCREEN_DECODES, s, d, 13030 + 90001));
  pkt(d, hdr(WSJTX_HEARTBEAT), 100000, s);
  pkt(d, decodePkt("CQ K2DEF FN31", -4), 101000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_DECODES, s, d, 102000));
  TEST_ASSERT_FALSE(availableAt(SCREEN_DECODES, s, d, 130001));   // no Heartbeat / Status for 30 s
  // switched off on the WSJT-X tab: nothing shows
  const Settings off = settingsWith("{\"wsjtx\":{\"enabled\":false}}");
  TEST_ASSERT_FALSE(availableAt(SCREEN_DECODES, off, d, 102000));
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", true), 103000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 103000));
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, off, d, 103000));

  // other bands and modes
  DataStore e;
  pkt(e, statusPkt("WSJT-X", 7074000, "FT4", true), 1000, s);
  renderAt(f, SCREEN_ONAIR, s, e, 12000);
  assertFrameEquals(EXPECTED_onair_40m, f, "onair 40m FT4");
  renderAt(f, SCREEN_ONAIR, s, e, 12000, 1);
  assertFrameEquals(EXPECTED_onair_40m_p2, f, "onair 40m page 2");
  pkt(e, statusPkt("WSJT-X", 50260000, "MSK144", true), 2000, s);
  renderAt(f, SCREEN_ONAIR, s, e, 13000);
  assertFrameEquals(EXPECTED_onair_msk, f, "onair MSK144 -> MSK");
  pkt(e, statusPkt("WSJT-X", 144174000, "FT8", true), 3000, s);
  const Clock c = clockAt(DEMO_EPOCH);
  ScreenCtx probe{s, c, e, 0, false};
  probe.nowMs = 14000;
  TEST_ASSERT_EQUAL(1, screenPages(&SCREEN_ONAIR, probe));   // 2 m: not in the band table, one page
  renderAt(f, SCREEN_ONAIR, s, e, 14000);
  assertFrameEquals(EXPECTED_onair_noband, f, "onair outside the band table");

  // long calls in the callsign view; one row per station, calling him first
  const Settings w = settingsWith("{\"wsjtx\":{\"watchCalls\":[\"W9XYZ\"]}}");
  DataStore g;
  pkt(g, statusPkt("WSJT-X", 14074000, "FT8", false), 1000, s);
  pkt(g, decodePkt("CQ JA1XYZ PM95", -12), 2000, w);
  pkt(g, decodePkt("CQ PJ4/K1ABC", -17), 2001, w);
  pkt(g, decodePkt("CQ PJ4/K1ABC", -15), 2001, w);   // again: still one row, the newest report
  pkt(g, decodePkt("CQ KH6/W9XYZ/P", 2), 2002, w);
  pkt(g, decodePkt("W2MXL 3D2/K1ABCD", -9), 2003, w);
  renderAt(f, SCREEN_DECODES, w, g, 3000);
  assertFrameEquals(EXPECTED_decodes_long, f, "decodes with long calls");
  DataStore h;
  pkt(h, statusPkt("WSJT-X", 14074000, "FT8", false), 1000, s);
  for (int i = 0; i < 5; i++) {
    char m[32];
    snprintf(m, sizeof m, "CQ K%dAAA FN42", i);
    pkt(h, decodePkt(m, -i), 2000 + i, s);
  }
  pkt(h, decodePkt("W2MXL N4ABC EM73", -3), 2100, s);
  pkt(h, decodePkt("CQ K9ZZZ FN42", -1), 2200, s);
  DecodesView dv;
  ScreenCtx hp{s, c, h, 0, false};
  hp.nowMs = 3000;
  TEST_ASSERT_TRUE(buildDecodes(hp, dv));
  TEST_ASSERT_EQUAL(3, dv.n);
  TEST_ASSERT_EQUAL_STRING("K4AAA", dv.line[0].call);   // CQs newest first fill the rest, shown in arrival order
  TEST_ASSERT_EQUAL_STRING("N4ABC", dv.line[1].call);
  TEST_ASSERT_EQUAL(DecodeClass::Me, dv.line[1].cls);
  TEST_ASSERT_EQUAL_STRING("K9ZZZ", dv.line[2].call);
  // after a band change, the old band's decodes are not shown
  pkt(h, statusPkt("WSJT-X", 7074000, "FT8", false), 2300, s);
  TEST_ASSERT_FALSE(buildDecodes(hp, dv));
}

// ON AIR holds for the whole QSO (2026-12-08 owner decision): transmitting, or Enable TX on and the last transmit
// ended under 35 s ago. Full red while transmitting, 35 % while receiving.
static void test_onair_holds_for_the_qso() {
  const Settings s = settingsWith(nullptr);
  DataStore d;
  Frame f;
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 1000, s);
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, s, d, 1000));
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false, "", true), 2000, s);   // Enable TX, waiting for his slot
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, s, d, 2000));
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", true), 15000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 15000));
  renderAt(f, SCREEN_ONAIR, s, d, 15000);
  assertFrameEquals(EXPECTED_onair, f, "transmitting: bright");
  renderAt(f, SCREEN_ONAIR, s, d, 15700);
  assertFrameEquals(EXPECTED_onair_dim, f, "transmitting: pulses early in the session");
  // across a receive slot: last transmit ended 10 s ago, Enable TX on -> available, dim
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false), 27600, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 37600));
  for (uint32_t t : {27700u, 37600u}) {   // steady: no pulse while receiving, even inside the session's first 10 s
    renderAt(f, SCREEN_ONAIR, s, d, t);
    assertFrameEquals(EXPECTED_onair_rx, f, "receiving: 35 % banner");
    renderAt(f, SCREEN_ONAIR, s, d, t, 1);
    assertFrameEquals(EXPECTED_onair_rx_p2, f, "receiving: 35 % banner page 2");
  }
  // his next transmission: bright again (same session: steady, no pulse)
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", true), 45000, s);
  renderAt(f, SCREEN_ONAIR, s, d, 45700);
  assertFrameEquals(EXPECTED_onair, f, "transmitting again: bright, steady");
  // no transmission for 35 s (Enable TX left on): drops
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false), 57600, s);
  pkt(d, hdr(WSJTX_HEARTBEAT), 80000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 57600 + 34999));
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, s, d, 57600 + 35000));
  // Enable TX off between transmissions: drops at once
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", true), 100000, s);
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false), 112600, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 113000));
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 115000, s);
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, s, d, 115000));
  // transmitting with Enable TX off (Tune): he is on the air -> available and bright; drops when Tune ends
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", true, "", false), 120000, s);
  TEST_ASSERT_TRUE(availableAt(SCREEN_ONAIR, s, d, 120000));
  renderAt(f, SCREEN_ONAIR, s, d, 120700);
  assertFrameEquals(EXPECTED_onair, f, "tune: bright");
  pkt(d, statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 125000, s);
  TEST_ASSERT_FALSE(availableAt(SCREEN_ONAIR, s, d, 125000));
  // two rigs: the one in a QSO stays current while it receives, though the other sent a Status more recently
  DataStore e;
  pkt(e, statusPkt("A", 14074000, "FT8", true), 1000, s);
  pkt(e, statusPkt("A", 14074000, "FT8", false), 13600, s);
  pkt(e, statusPkt("B", 7074000, "FT8", false, "", false), 14000, s);
  TEST_ASSERT_TRUE(e.wsjtx.onAir(15000));
  TEST_ASSERT_EQUAL_STRING("A", e.wsjtx.current(15000)->id);
}

// ---------------------------------------------------------------- rotation tiers (Phase 3)
struct Rig {
  SettingsStore st;
  DataStore d;
  Rotation r;
  Clock c = clockAt(T_WX);
  Rig() {
    const char *j = "{\"station\":{\"grid\":\"FN20\"}}";
    TEST_ASSERT_TRUE(st.post(j, strlen(j)).ok);
    feed(d, FEED_WX, SIM_WX_MOCKUP, T_WX);
    feed(d, FEED_BANDS, SIM_BANDS_MOCKUP, T_WX);
    r.begin(0, false);
  }
  ScreenPick at(uint32_t t) {
    ScreenCtx probe{st.get(), c, d, 0, false};
    probe.nowMs = t;
    return r.update(t, probe);
  }
  void wsjtx(const Buf &b, uint32_t t) { pkt(d, b, t, st.get()); }
};

static void test_rotation_onair_holds_and_resumes() {
  Rig g;
  TEST_ASSERT_EQUAL_STRING("clock", g.at(0).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", g.at(5000).def->id);
  // transmitting: ON AIR at once, from page 1, and it holds past its 8 s dwell for the whole transmission
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 5000);
  ScreenPick p = g.at(5000);
  TEST_ASSERT_EQUAL_STRING("onair", p.def->id);
  TEST_ASSERT_EQUAL(0, p.page);
  TEST_ASSERT_EQUAL(1, g.at(9000).page);    // FT8 / 20M alternate every 4 s
  TEST_ASSERT_EQUAL(0, g.at(13000).page);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(17500).def->id);
  TEST_ASSERT_TRUE(g.r.interrupted());
  // TX ends with Enable TX off (QSO over / Halt Tx): the clock comes back with the 5 s it had had
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 17600);
  p = g.at(17600);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(5000, p.msInScreen);
  TEST_ASSERT_FALSE(g.r.interrupted());
  TEST_ASSERT_EQUAL_STRING("clock", g.at(17600 + 14999).def->id);
  TEST_ASSERT_EQUAL_STRING("weather_now", g.at(17600 + 15000).def->id);
  // a two-page screen interrupted on page 2 resumes on page 2
  TEST_ASSERT_EQUAL(1, g.at(32600 + 5000).page);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 37600);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(37600).def->id);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 50200);
  p = g.at(50200);
  TEST_ASSERT_EQUAL_STRING("weather_now", p.def->id);
  TEST_ASSERT_EQUAL(1, p.page);
  TEST_ASSERT_EQUAL_UINT32(5000, p.msInScreen);
  // WSJT-X disappears while transmitting: ON AIR ends 30 s after the last word from it
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 60000);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(89999).def->id);
  TEST_ASSERT_TRUE(strcmp(g.at(90000).def->id, "onair") != 0);
  // switched off in the playlist: never shown
  const char *offj = "{\"screens\":[{\"id\":\"onair\",\"enabled\":false}]}";
  TEST_ASSERT_TRUE(g.st.post(offj, strlen(offj)).ok);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 100000);
  TEST_ASSERT_TRUE(strcmp(g.at(100000).def->id, "onair") != 0);
}

// LOGGED interrupts a holding ON AIR for its dwell; ON AIR comes back while the QSO goes on. A station calling him
// while he operates brings no CALLING YOU (he transmitted in the last 3 min).
static void test_rotation_alerts_preempt_onair_hold() {
  Rig g;
  g.at(0);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 1000);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 5000);   // calls CQ
  TEST_ASSERT_EQUAL_STRING("onair", g.at(5000).def->id);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false), 17600);   // receive slot, Enable TX on: holds
  TEST_ASSERT_EQUAL_STRING("onair", g.at(17600).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(29000).def->id);
  // K9ABC answers his CQ: no CALLING YOU, ON AIR stays
  g.wsjtx(decodePkt("W2MXL K9ABC EN52", -7), 29500);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(29500).def->id);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true, "K9ABC"), 30000);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(30000).def->id);
  ScreenPick p = g.at(39500);
  TEST_ASSERT_EQUAL_STRING("onair", p.def->id);
  // the QSO completes: LOGGED for its 6 s during the receive slot, then ON AIR again (Enable TX still on)
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "K9ABC"), 42600);
  g.wsjtx(loggedPkt("K9ABC"), 44000);
  TEST_ASSERT_EQUAL_STRING("logged", g.at(44000).def->id);
  TEST_ASSERT_EQUAL_STRING("logged", g.at(49999).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(50000).def->id);
  TEST_ASSERT_TRUE(g.r.interrupted());
  // no more transmissions: the hold ends 35 s after the last one, and the clock resumes with the 5 s it had had
  g.wsjtx(hdr(WSJTX_HEARTBEAT), 60000);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(42600 + 34999).def->id);
  p = g.at(42600 + 35000);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(5000, p.msInScreen);
  TEST_ASSERT_FALSE(g.r.interrupted());
}

static void test_rotation_events_and_live_tier() {
  Rig g;
  g.at(0);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false), 1000);
  // a station calls him: CALLING YOU for 10 s, then the clock resumes
  g.wsjtx(decodePkt("W2MXL K9ABC EN52", -7), 4000);
  ScreenPick p = g.at(4000);
  TEST_ASSERT_EQUAL_STRING("decode_call", p.def->id);
  TEST_ASSERT_EQUAL_STRING("decode_call", g.at(13999).def->id);
  p = g.at(14000);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(4000, p.msInScreen);
  // logged: LOGGED for its 6 s
  g.wsjtx(loggedPkt("K9ABC"), 16000);
  TEST_ASSERT_EQUAL_STRING("logged", g.at(16000).def->id);
  TEST_ASSERT_EQUAL_STRING("logged", g.at(21999).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", g.at(22000).def->id);
  // both at once: they queue (registry order), then the clock
  g.wsjtx(decodePkt("W2MXL N4ABC EM73", -9), 23000);
  g.wsjtx(loggedPkt("W9XYZ"), 23000);
  TEST_ASSERT_EQUAL_STRING("decode_call", g.at(23000).def->id);
  // LOGGED's own 6 s window (23..29 s) ran out while CALLING YOU was up, so it is dropped: back to the clock
  TEST_ASSERT_EQUAL_STRING("clock", g.at(33000).def->id);
}

static void test_rotation_queue_and_hold_priority() {
  Rig g;
  g.at(0);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false), 1000);
  // CALLING YOU, then he starts transmitting 2 s later: CALLING YOU keeps its 10 s (it preempts the hold), then ON AIR
  g.wsjtx(decodePkt("W2MXL K9ABC EN52", -7), 13000);
  TEST_ASSERT_EQUAL_STRING("decode_call", g.at(13000).def->id);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true, "K9ABC"), 15000);
  TEST_ASSERT_EQUAL_STRING("decode_call", g.at(15000).def->id);
  TEST_ASSERT_EQUAL_STRING("decode_call", g.at(22999).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(23000).def->id);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "K9ABC", false), 27600);
  ScreenPick p = g.at(27600);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);   // the paused clock, not the expired alert
  TEST_ASSERT_EQUAL_UINT32(13000, p.msInScreen);
  // LOGGED arriving while ON AIR holds interrupts it for its 6 s; then ON AIR again
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true, "K9ABC"), 30000);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(30000).def->id);
  g.wsjtx(loggedPkt("K9ABC"), 31000);
  TEST_ASSERT_EQUAL_STRING("logged", g.at(31000).def->id);
  TEST_ASSERT_EQUAL_STRING("logged", g.at(36999).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(37000).def->id);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 38000);
  TEST_ASSERT_EQUAL_STRING("clock", g.at(38000).def->id);
  // "show now" is not interrupted; ON AIR comes up after it
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false), 40000);
  TEST_ASSERT_TRUE(g.r.showNow("bands", 40000, g.st.get()));
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 41000);
  TEST_ASSERT_EQUAL_STRING("bands", g.at(41000).def->id);
  TEST_ASSERT_EQUAL_STRING("bands", g.at(47999).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(48000).def->id);
  // the greeting is not interrupted either
  Rig b;
  b.r.begin(0, true);
  b.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 100);
  TEST_ASSERT_EQUAL_STRING("boot", b.at(100).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", b.at(10000).def->id);
}

static void test_rotation_live_tier() {
  Rig g;
  // WSJT-X quiet: the decodes screen never comes round
  uint32_t t = 0;
  bool saw = false;
  for (int i = 0; i < 30; i++, t += 4000) saw |= !strcmp(g.at(t).def->id, "decodes");
  TEST_ASSERT_FALSE(saw);
  // active with fresh decodes: it joins the playlist (by its order, after the ambient screens before it)
  saw = false;
  for (int i = 0; i < 40; i++, t += 4000) {
    g.wsjtx(hdr(WSJTX_HEARTBEAT), t);
    if (i % 4 == 0) g.wsjtx(decodePkt("CQ JA1XYZ PM95", -12), t);
    saw |= !strcmp(g.at(t).def->id, "decodes");
  }
  TEST_ASSERT_TRUE(saw);
  // WSJT-X closes: gone from the playlist at once
  g.wsjtx(hdr(WSJTX_CLOSE), t);
  for (int i = 0; i < 40; i++, t += 4000) TEST_ASSERT_TRUE(strcmp(g.at(t).def->id, "decodes") != 0);
}

// Silent hours (alerts.silentStart..silentEnd, crossing midnight or not): chimes only; start == end = never.
static void test_quiet_hours_window() {
  const Settings s = settingsWith(nullptr);   // 22:00-07:00 America/New_York
  const int64_t at2159 = 1797217140;         // 2026-12-14 02:59 UTC = 21:59 EST (Sunday 13th)
  TEST_ASSERT_FALSE(silentHoursAt(s, true, at2159));
  TEST_ASSERT_TRUE(silentHoursAt(s, true, at2159 + 60));              // 22:00
  TEST_ASSERT_TRUE(silentHoursAt(s, true, at2159 + 60 + 150 * 60));   // 00:30, past midnight
  TEST_ASSERT_TRUE(silentHoursAt(s, true, at2159 + 9 * 3600));        // 06:59
  TEST_ASSERT_FALSE(silentHoursAt(s, true, at2159 + 9 * 3600 + 60));  // 07:00
  TEST_ASSERT_FALSE(silentHoursAt(s, false, at2159 + 3600));          // time not known: never silent
  const Settings day = settingsWith("{\"alerts\":{\"silentStart\":\"13:00\",\"silentEnd\":\"14:30\"}}");
  TEST_ASSERT_FALSE(silentHoursAt(day, true, at2159 + 60));
  TEST_ASSERT_TRUE(silentHoursAt(day, true, at2159 + 60 + 15 * 3600));        // 13:00 Monday
  TEST_ASSERT_FALSE(silentHoursAt(day, true, at2159 + 60 + 16 * 3600 + 1800));   // 14:30
  const Settings off = settingsWith("{\"alerts\":{\"silentStart\":\"22:00\",\"silentEnd\":\"22:00\"}}");
  for (int h = 0; h < 24; h++) TEST_ASSERT_FALSE(silentHoursAt(off, true, at2159 + 60 + h * 3600));
}

// The rotation runs day and night: inside the silent hours (19:00-07:00 here; T_WX is 19:42 EST) every screen that is
// switched on and has data still comes round, live screens included, alerts interrupt and ON AIR holds.
static void test_rotation_quiet_hours() {
  Rig g;
  const char *j = "{\"alerts\":{\"silentStart\":\"19:00\",\"silentEnd\":\"07:00\"},"
                  "\"screens\":[{\"id\":\"clock\",\"enabled\":false}]}";
  TEST_ASSERT_TRUE(g.st.post(j, strlen(j)).ok);
  bool sawDecodes = false, sawWeather = false, sawClock = false;
  uint32_t t = 0;
  for (int i = 0; i < 60; i++, t += 2000) {
    g.wsjtx(hdr(WSJTX_HEARTBEAT), t);
    if (i % 4 == 0) g.wsjtx(decodePkt("CQ JA1XYZ PM95", -12), t);
    const char *id = g.at(t).def->id;
    sawDecodes |= !strcmp(id, "decodes");
    sawWeather |= !strcmp(id, "weather_now");
    sawClock |= !strcmp(id, "clock");
  }
  TEST_ASSERT_TRUE(sawDecodes && sawWeather);
  TEST_ASSERT_FALSE(sawClock);   // switched off: it stays off at night too
  feed(g.d, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);
  TEST_ASSERT_EQUAL_STRING("severe", g.at(t).def->id);
  t += 30000;
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), t);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(t).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(t + 20000).def->id);
}

// Screen groups (2026-12-20): the rotation goes through the setup page's groups in order, each group by `order`.
static void test_rotation_follows_groups() {
  Rig g;
  // orders put the weather first and the clock last; the clock is in the first group (Station), so it still leads
  const char *j = "{\"screens\":[{\"id\":\"weather_now\",\"order\":0,\"dwell\":3},{\"id\":\"bands\",\"order\":1,\"dwell\":3},"
                  "{\"id\":\"forecast\",\"order\":2,\"dwell\":3},{\"id\":\"clock\",\"order\":3,\"dwell\":3}]}";
  TEST_ASSERT_TRUE(g.st.post(j, strlen(j)).ok);
  std::vector<std::string> seen;
  for (uint32_t t = 0; t < 120000 && seen.size() < 12; t += 500) {
    const char *id = g.at(t).def->id;
    if (seen.empty() || seen.back() != id) seen.push_back(id);
  }
  std::vector<std::string> mine;
  for (const std::string &id : seen)
    if (id == "clock" || id == "weather_now" || id == "forecast" || id == "bands") mine.push_back(id);
  const char *want[] = {"clock", "weather_now", "forecast", "bands"};
  TEST_ASSERT_TRUE(mine.size() >= 4);
  for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL_STRING(want[i], mine[i].c_str());
  // every registered screen has a group
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  for (size_t i = 0; i < n; i++) TEST_ASSERT_LESS_THAN_MESSAGE(SCREEN_GROUPS, screenGroup(all[i]->id), all[i]->id);
  TEST_ASSERT_EQUAL(SCREEN_GROUPS, screenGroup("nonsense"));
  TEST_ASSERT_EQUAL_STRING("On the air (WSJT-X)", screenGroupTitle(screenGroup("today")));
  TEST_ASSERT_EQUAL_STRING("", screenGroupTitle(SCREEN_GROUPS));
}

// BOOT pressed twice: the screen on the panel stays for an hour; alerts still interrupt and it comes back.
static void test_rotation_pin() {
  Rig g;
  uint32_t t = 0;
  while (!strcmp(g.at(t).def->id, "clock")) t += 500;
  const std::string id = g.at(t).def->id;
  const uint32_t turn0 = g.at(t).turn;
  const ScreenDef *p = g.r.pin(t);
  TEST_ASSERT_NOT_NULL(p);
  TEST_ASSERT_EQUAL_STRING(id.c_str(), p->id);
  TEST_ASSERT_EQUAL_PTR(p, g.r.pinned());
  // it stays past its dwell, with a new turn each dwell (pages and spots keep moving)
  bool turned = false;
  for (uint32_t u = t; u < t + 20 * 60000; u += 1000) {
    const ScreenPick q = g.at(u);
    TEST_ASSERT_EQUAL_STRING(id.c_str(), q.def->id);
    turned |= q.turn != turn0;
  }
  TEST_ASSERT_TRUE(turned);
  // an alert interrupts, then the pinned screen comes back
  uint32_t u = t + 20 * 60000;
  feed(g.d, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);
  TEST_ASSERT_EQUAL_STRING("severe", g.at(u).def->id);
  while (!strcmp(g.at(u).def->id, "severe")) u += 500;
  TEST_ASSERT_EQUAL_STRING(id.c_str(), g.at(u).def->id);
  // ON AIR holds over it; then it comes back
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), u);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(u).def->id);
  TEST_ASSERT_EQUAL_STRING("onair", g.at(u + 14000).def->id);
  g.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "", false), u + 15000);
  TEST_ASSERT_EQUAL_STRING(id.c_str(), g.at(u + 15000).def->id);
  // pinning with an alert up pins the screen behind it (it stays pinned)
  TEST_ASSERT_EQUAL_PTR(p, g.r.pinned());
  // an hour after the pin: over, the rotation carries on
  TEST_ASSERT_EQUAL_STRING(id.c_str(), g.at(t + PIN_MS - 1000).def->id);
  g.at(t + PIN_MS);
  TEST_ASSERT_NULL(g.r.pinned());
  bool other = false;
  for (uint32_t v = t + PIN_MS; v < t + PIN_MS + 120000; v += 1000) other |= id != g.at(v).def->id;
  TEST_ASSERT_TRUE(other);
  // unpin: the rotation carries on at the end of the dwell
  Rig h;
  uint32_t w = 0;
  while (!strcmp(h.at(w).def->id, "clock")) w += 500;
  const std::string id2 = h.at(w).def->id;
  h.r.pin(w);
  TEST_ASSERT_EQUAL_STRING(id2.c_str(), h.at(w + 60000).def->id);
  h.r.unpin();
  other = false;
  for (uint32_t v = w + 60000; v < w + 120000; v += 1000) other |= id2 != h.at(v).def->id;
  TEST_ASSERT_TRUE(other);
  // an alert on the panel: the playlist screen behind it is pinned
  Rig k;
  uint32_t x = 0;
  while (!strcmp(k.at(x).def->id, "clock")) x += 500;
  const std::string id3 = k.at(x).def->id;
  feed(k.d, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);
  TEST_ASSERT_EQUAL_STRING("severe", k.at(x + 1000).def->id);
  TEST_ASSERT_EQUAL_STRING(id3.c_str(), k.r.pin(x + 1000)->id);
  x += 1000;
  while (!strcmp(k.at(x).def->id, "severe")) x += 500;
  for (uint32_t v = x; v < x + 60000; v += 1000) TEST_ASSERT_EQUAL_STRING(id3.c_str(), k.at(v).def->id);
  // nothing to show any more (WSJT-X decodes pinned, then WSJT-X goes quiet): the pin ends
  Rig m;
  for (uint32_t v = 0; v <= 15000; v += 15000) {
    m.wsjtx(hdr(WSJTX_HEARTBEAT), v);
    m.wsjtx(decodePkt("CQ JA1XYZ PM95", -12), v);
  }
  uint32_t y = 0;
  while (strcmp(m.at(y).def->id, "decodes") && y < 120000) {
    y += 500;
    m.wsjtx(hdr(WSJTX_HEARTBEAT), y);
  }
  TEST_ASSERT_EQUAL_STRING("decodes", m.at(y).def->id);
  m.r.pin(y);
  bool dropped = false;
  for (uint32_t v = y; v < y + 30 * 60000 && !dropped; v += 5000) dropped = !m.r.pinned() || (m.at(v), !m.r.pinned());
  TEST_ASSERT_TRUE(dropped);
  // the greeting cannot be pinned
  Rotation boot;
  boot.begin(0, true);
  TEST_ASSERT_NULL(boot.pin(0));
}

// The App: PINNED / UNPINNED for 2 s; nothing during the greeting or demo mode.
static void test_app_pin_notice() {
  const Clock c = clockAt(T_WX);
  App app;
  const char *j = "{\"station\":{\"grid\":\"FN20\"}}";
  TEST_ASSERT_TRUE(app.settings.post(j, strlen(j)).ok);
  app.begin(0, false);
  app.tick(0, c);
  TEST_ASSERT_EQUAL_STRING("clock", app.screenId().c_str());
  TEST_ASSERT_TRUE(app.togglePin(1000) == PinChange::Pinned);
  TEST_ASSERT_EQUAL_STRING("clock", app.pinnedScreen()->id);
  app.tick(1000, c);
  TEST_ASSERT_EQUAL_STRING("pinned", app.screenId().c_str());
  assertFrameEquals(EXPECTED_pinned, app.frame, "pinned");
  app.tick(2999, c);
  TEST_ASSERT_EQUAL_STRING("pinned", app.screenId().c_str());
  for (uint32_t t = 3000; t < 600000; t += 1000) {
    app.tick(t, c);
    TEST_ASSERT_EQUAL_STRING("clock", app.screenId().c_str());   // the sun and moon screen never comes
  }
  TEST_ASSERT_TRUE(app.togglePin(600000) == PinChange::Unpinned);
  TEST_ASSERT_NULL(app.pinnedScreen());
  app.tick(600000, c);
  TEST_ASSERT_EQUAL_STRING("unpinned", app.screenId().c_str());
  assertFrameEquals(EXPECTED_unpinned, app.frame, "unpinned");
  bool other = false;
  for (uint32_t t = 602000; t < 660000; t += 1000) {
    app.tick(t, c);
    other |= app.screenId() != "clock";
  }
  TEST_ASSERT_TRUE(other);
  // demo mode, the test card, the greeting: nothing changes
  app.setDemo(true, 700000);
  TEST_ASSERT_TRUE(app.togglePin(700000) == PinChange::None);
  app.setDemo(false, 700000);
  app.setTestPattern(true);
  TEST_ASSERT_TRUE(app.togglePin(700000) == PinChange::None);
  app.setTestPattern(false);
  app.setOverlay(Overlay::WifiSetup);
  TEST_ASSERT_TRUE(app.togglePin(700000) == PinChange::None);
  App greeting;
  greeting.begin(0, true);
  TEST_ASSERT_TRUE(greeting.togglePin(0) == PinChange::None);
}
// ---------------------------------------------------------------- rotation and demo
// BOOT button: short press, hold with countdown, release early, reset once.
static void test_boot_button() {
  BootButton b(5000, 1000);
  TEST_ASSERT_TRUE(b.update(0, false) == BootAction::None);
  // a bounce shorter than the debounce does nothing
  b.update(100, true);
  TEST_ASSERT_TRUE(b.update(110, false) == BootAction::None);
  // short press: reported once the double-press gap (400 ms after the release) has passed
  b.update(200, true);
  TEST_ASSERT_FALSE(b.counting());
  TEST_ASSERT_TRUE(b.update(500, false) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(899, false) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(900, false) == BootAction::ShortPress);
  TEST_ASSERT_TRUE(b.update(950, false) == BootAction::None);   // once
  // held past 1 s: the countdown; let go at 3 s: nothing happens
  b.update(1000, true);
  b.update(1999, true);
  TEST_ASSERT_FALSE(b.counting());
  b.update(2000, true);
  TEST_ASSERT_TRUE(b.counting());
  TEST_ASSERT_EQUAL_UINT32(1000, b.heldMs());
  TEST_ASSERT_TRUE(b.update(4000, false) == BootAction::None);
  TEST_ASSERT_FALSE(b.counting());
  // held 5 s: Reset, once
  b.update(10000, true);
  TEST_ASSERT_TRUE(b.update(14999, true) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(15000, true) == BootAction::Reset);
  TEST_ASSERT_FALSE(b.counting());
  TEST_ASSERT_TRUE(b.update(16000, true) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(17000, false) == BootAction::None);
}

// BOOT pressed twice: two short presses, the second starting less than 400 ms after the first is let go.
static void test_boot_button_double_press() {
  BootButton b(5000, 1000);
  auto press = [&](uint32_t down, uint32_t up) {
    TEST_ASSERT_TRUE(b.update(down, true) == BootAction::None);
    return b.update(up, false);
  };
  // a double press: no ShortPress, ever
  TEST_ASSERT_TRUE(press(0, 150) == BootAction::None);
  TEST_ASSERT_TRUE(press(400, 550) == BootAction::DoublePress);   // 250 ms gap
  for (uint32_t t = 560; t < 3000; t += 10) TEST_ASSERT_TRUE(b.update(t, false) == BootAction::None);
  // the gap is measured from the first release: 399 ms is a double press, 400 ms is two single presses
  TEST_ASSERT_TRUE(press(5000, 5100) == BootAction::None);
  TEST_ASSERT_TRUE(press(5499, 5600) == BootAction::DoublePress);
  TEST_ASSERT_TRUE(press(10000, 10100) == BootAction::None);
  // ... a press starting exactly at the end of the gap, with no idle frame seen in between: the first was a single
  // press (reported as the second goes down), and the second is a new first press
  TEST_ASSERT_TRUE(b.update(10500, true) == BootAction::ShortPress);
  TEST_ASSERT_TRUE(b.update(10600, false) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(10999, false) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(11000, false) == BootAction::ShortPress);
  // a third quick press after a double press starts over (it is a first press again)
  TEST_ASSERT_TRUE(press(20000, 20100) == BootAction::None);
  TEST_ASSERT_TRUE(press(20300, 20400) == BootAction::DoublePress);
  TEST_ASSERT_TRUE(press(20600, 20700) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(21100, false) == BootAction::ShortPress);
  // contact bounce inside the gap does not cancel the waiting single press
  TEST_ASSERT_TRUE(press(30000, 30100) == BootAction::None);
  TEST_ASSERT_TRUE(press(30200, 30210) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(30499, false) == BootAction::None);
  TEST_ASSERT_TRUE(b.update(30500, false) == BootAction::ShortPress);
  // a slow second press (held past the short limit) is a hold: neither a double nor a single press
  TEST_ASSERT_TRUE(press(40000, 40100) == BootAction::None);
  TEST_ASSERT_TRUE(press(40300, 41500) == BootAction::None);
  for (uint32_t t = 41510; t < 43000; t += 10) TEST_ASSERT_TRUE(b.update(t, false) == BootAction::None);
  // ... and a second press held 5 s is the reset, as always
  TEST_ASSERT_TRUE(press(50000, 50100) == BootAction::None);
  b.update(50300, true);
  TEST_ASSERT_TRUE(b.update(55300, true) == BootAction::Reset);
  TEST_ASSERT_TRUE(b.update(56000, false) == BootAction::None);
  for (uint32_t t = 56010; t < 57000; t += 10) TEST_ASSERT_TRUE(b.update(t, false) == BootAction::None);
}

// The App's address screen: waits for the power-on greeting, 10 s, two pages, gives way to alerts. BOOT overlays.
static void test_app_address_and_boot_hold() {
  const Clock c = clockAt(T_WX);
  {
    App app;
    app.begin(0, true);   // greeting first
    app.showAddress(0, "w2mxl", "192.168.1.50");
    app.tick(0, c);
    TEST_ASSERT_EQUAL_STRING("boot", app.screenId().c_str());
    const uint32_t end = bootDurationMs(app.settings.get());
    app.tick(end, c);   // greeting over: the address starts now
    TEST_ASSERT_EQUAL_STRING("address", app.screenId().c_str());
    assertFrameEquals(EXPECTED_address, app.frame, "app address page 1");
    app.tick(end + ADDRESS_PAGE_MS, c);
    assertFrameEquals(EXPECTED_address_p2, app.frame, "app address page 2");
    app.tick(end + ADDRESS_SHOW_MS - 1, c);
    TEST_ASSERT_EQUAL_STRING("address", app.screenId().c_str());
    app.tick(end + ADDRESS_SHOW_MS, c);
    TEST_ASSERT_EQUAL_STRING("clock", app.screenId().c_str());
    TEST_ASSERT_FALSE(app.addressShowing());
  }
  {
    App app;
    const char *j = "{\"station\":{\"grid\":\"FN20\"}}";
    TEST_ASSERT_TRUE(app.settings.post(j, strlen(j)).ok);
    app.begin(0, false);
    app.showAddress(0, "w2mxl", "192.168.1.50");
    app.tick(0, c);
    TEST_ASSERT_EQUAL_STRING("address", app.screenId().c_str());
    feed(app.data, FEED_ALERTS, SIM_ALERTS_MOCKUP, T_WX);   // a severe weather alert comes first
    app.tick(1000, c);
    TEST_ASSERT_EQUAL_STRING("severe", app.screenId().c_str());
    // BOOT held: the countdown over everything, then RESETTING; let go before 5 s: back to the screen
    app.setOverlay(Overlay::BootHold, 2000);
    app.tick(1100, c);
    TEST_ASSERT_EQUAL_STRING("boot-hold", app.screenId().c_str());
    assertFrameEquals(EXPECTED_boot_hold, app.frame, "app boot hold");
    app.setOverlay(Overlay::None);
    app.tick(1200, c);
    TEST_ASSERT_EQUAL_STRING("severe", app.screenId().c_str());
    app.setOverlay(Overlay::Resetting);
    app.tick(1300, c);
    TEST_ASSERT_EQUAL_STRING("resetting", app.screenId().c_str());
    assertFrameEquals(EXPECTED_resetting, app.frame, "app resetting");
  }
}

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
  // the playlist resumes where it left off: weather_now, with the 1 s it had already had
  p = r.update(37000, probe);
  TEST_ASSERT_EQUAL_STRING("weather_now", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(1000, p.msInScreen);
  TEST_ASSERT_EQUAL_STRING("forecast", r.update(37000 + 7000, probe).def->id);
  // a second alert type joins: interrupts again
  feed(d, FEED_SPACE, SIM_SPACE_STORM, T_WX);
  TEST_ASSERT_EQUAL_STRING("space", r.update(45000, probe).def->id);
  // all ambient screens go round, the alerts come first each time round
  const char *seen[20];
  uint32_t t = 55000;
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

// My station today (2026-12-20): Logbook today count + WsjtxState heard table -> today screen, against v2.py today().
static void test_today_screen() {
  Frame f;
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");   // miles (units us)
  const uint32_t t0 = 1000000;
  DataStore d{};
  TEST_ASSERT_FALSE(availableAt(SCREEN_TODAY, s, d, t0));   // nothing yet: out of the rotation
  d.ev.logbook.today = 12;
  setStr(d.ev.logbook.lastCall, "K9ABC");
  // 23 stations on 20M, one CQ with a grid (PM95, 10,877 km from FN20); one station twice; one on 40M
  d.wsjtx.noteHeard("JA1XYZ", "PM95", "20M", t0, s);
  for (int i = 0; i < 22; i++) {
    char c[12];
    snprintf(c, sizeof c, "W%dAB", i);
    d.wsjtx.noteHeard(c, "", "20M", t0 + 1000, s);
  }
  d.wsjtx.noteHeard("JA1XYZ/P", "", "20M", t0 + 2000, s);   // same home call: still one station, grid kept
  d.wsjtx.noteHeard("VK3ABC", "QF22", "40M", t0, s);        // another band (the newest heard is on 20M)
  WsjtxHeardSummary h = d.wsjtx.heard(t0 + 3000);
  TEST_ASSERT_EQUAL(23, h.count);
  TEST_ASSERT_EQUAL(10877, h.km);
  TEST_ASSERT_EQUAL_STRING("20M", h.band);
  TEST_ASSERT_TRUE(availableAt(SCREEN_TODAY, s, d, t0 + 3000));
  renderAt(f, SCREEN_TODAY, s, d, t0 + 3000, 0);
  assertFrameEquals(EXPECTED_today, f, "today page 1");
  renderAt(f, SCREEN_TODAY, s, d, t0 + 3000, 1);
  assertFrameEquals(EXPECTED_today_p2, f, "today page 2");
  {
    const Clock c = clockAt(DEMO_EPOCH);
    ScreenCtx ctx{s, c, d, 0, false};
    ctx.nowMs = t0 + 3000;
    TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_TODAY, ctx));
    // km (units si): "FAR 10,877KM" and "FAR 10877KM" are too wide (63 px): the number and unit alone
    const Settings si = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"units\":\"si\"}}");
    ScreenCtx cs{si, c, d, 0, false};
    cs.nowMs = t0 + 3000;
    TodayView v;
    TEST_ASSERT_TRUE(buildToday(cs, v));
    TEST_ASSERT_EQUAL_STRING("10877KM", v.far);
    // WSJT-X turned off on the setup page: the screen goes
    const Settings off = settingsWith("{\"wsjtx\":{\"enabled\":false}}");
    ScreenCtx co{off, c, d, 0, false};
    co.nowMs = t0 + 3000;
    TEST_ASSERT_FALSE(SCREEN_TODAY.available(co));
  }
  // 15 minutes after the last decode: nobody counts
  TEST_ASSERT_EQUAL(0, d.wsjtx.heard(t0 + 2000 + WSJTX_HEARD_MS).count);
  // no QSOs today, stations heard without grids: the one page, "ON 20M"
  DataStore e{};
  for (int i = 0; i < 5; i++) {
    char c[12];
    snprintf(c, sizeof c, "K%dXY", i);
    e.wsjtx.noteHeard(c, "FN31", "20M", t0, settingsWith(nullptr));   // no station location: no distance
  }
  TEST_ASSERT_EQUAL(-1, e.wsjtx.heard(t0).km);
  {
    const Clock c = clockAt(DEMO_EPOCH);
    ScreenCtx ctx{s, c, e, 0, false};
    ctx.nowMs = t0;
    TEST_ASSERT_EQUAL(1, screenPages(&SCREEN_TODAY, ctx));
  }
  renderAt(f, SCREEN_TODAY, s, e, t0, 0);
  assertFrameEquals(EXPECTED_today_heard_only, f, "today heard only");
  // the widest figures: 4-digit count, a call too wide for LAST, 256 heard, 5-digit km
  TodayView w;
  w.haveQsos = w.haveHeard = true;
  setStr(w.qsos, "1,234");
  setStr(w.last, "VP2V/K9ABC");
  setStr(w.heard, "256");
  setStr(w.far, "12430KM");   // v2.today_far(12430, "KM"): "FAR 12430KM" is 63 px
  drawToday(f, w, 0);
  assertFrameEquals(EXPECTED_today_km, f, "today wide page 1");
  drawToday(f, w, 1);
  assertFrameEquals(EXPECTED_today_km_p2, f, "today wide page 2");
  // a full table: the oldest entry makes room
  DataStore g{};
  for (int i = 0; i < WSJTX_HEARD + 10; i++) {
    char c[12];
    snprintf(c, sizeof c, "K%dZZ", i);
    g.wsjtx.noteHeard(c, "", "20M", t0 + (uint32_t)i, s);
  }
  TEST_ASSERT_EQUAL(WSJTX_HEARD, g.wsjtx.heard(t0 + 400).count);
}

static void test_screen_registry_and_demo() {
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  const char *ids[] = {"clock",  "boot",  "test",  "weather_now", "forecast",    "sun_moon", "night_sky",
                       "bands",  "severe", "space", "onair",       "decodes",     "decode_call", "logged",
                       "today", "net_soon", "dx_watch", "pota_watch", "milestone", "pota", "dx_spot", "net", "contest", "logbook",
                       "custom_text", "anniversary"};
  const int pages[] = {2, 1, TEST_PAGES, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2, 2, 2, 2, 1, 2, 2, 2, 1, 2, 1, 1};
  TEST_ASSERT_EQUAL(sizeof ids / sizeof ids[0], n);
  DataStore demo;
  demoFeedData(demo, DEMO_EPOCH);
  const Settings defaults = settingsWith(nullptr);
  const ScreenCtx probe{defaults, clockAt(DEMO_EPOCH), demo, 0, true};
  for (size_t i = 0; i < n; i++) {
    TEST_ASSERT_EQUAL_STRING(ids[i], all[i]->id);
    TEST_ASSERT_EQUAL_MESSAGE(pages[i], screenPages(all[i], probe), ids[i]);
  }
  // severe and space weather: ambient screens that interrupt once per new or raised notice (2026-12-20)
  TEST_ASSERT_TRUE(SCREEN_SEVERE.tier == Tier::Ambient && SCREEN_SPACE.tier == Tier::Ambient);
  TEST_ASSERT_TRUE(SCREEN_SEVERE.alertNow == severeInterrupts && SCREEN_SPACE.alertNow == spaceInterrupts);
  TEST_ASSERT_TRUE(SCREEN_ONAIR.tier == Tier::Alert && SCREEN_ONAIR.holds);
  TEST_ASSERT_TRUE(SCREEN_DECODE_CALL.tier == Tier::Alert && !SCREEN_DECODE_CALL.holds);
  TEST_ASSERT_TRUE(SCREEN_DECODE_CALL.preemptsHold && SCREEN_LOGGED.preemptsHold && SCREEN_SEVERE.preemptsHold);
  TEST_ASSERT_FALSE(SCREEN_SPACE.preemptsHold || SCREEN_ONAIR.preemptsHold);
  TEST_ASSERT_TRUE(SCREEN_LOGGED.tier == Tier::Alert && SCREEN_DECODES.tier == Tier::Live);
  TEST_ASSERT_EQUAL(10, SCREEN_DECODE_CALL.defaultDwellS);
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
  // the WSJT-X demo fixture is the v2.py mockup inputs
  const struct {
    const ScreenDef *def;
    int page;
    uint32_t ms;
    const uint8_t *want;
    const char *name;
  } wj[] = {{&SCREEN_ONAIR, 0, 0, EXPECTED_onair, "demo onair"},
            {&SCREEN_ONAIR, 0, 700, EXPECTED_onair_dim, "demo onair dim"},
            {&SCREEN_ONAIR, 1, 0, EXPECTED_onair_p2, "demo onair page 2"},
            {&SCREEN_DECODES, 0, 0, EXPECTED_decodes, "demo decodes"},
            {&SCREEN_DECODE_CALL, 0, 0, EXPECTED_decode_call, "demo decode_call"},
            {&SCREEN_DECODE_CALL, 0, 700, EXPECTED_decode_call_dim, "demo decode_call dim"},
            {&SCREEN_LOGGED, 0, 0, EXPECTED_logged, "demo logged"}};
  for (const auto &k : wj) {
    render(f, *k.def, defaults, demo, DEMO_EPOCH, k.page, k.ms, true);
    assertFrameEquals(k.want, f, k.name);
  }
  const Settings compact = settingsWith("{\"wsjtx\":{\"compactDecodes\":true}}");
  render(f, SCREEN_DECODES, compact, demo, DEMO_EPOCH, 0, 0, true);
  // the demo is transmitting (for ON AIR), so the bar says TX; the lines are the mockup's
  TEST_ASSERT_TRUE(barHasRed(f));
  for (int y = 7; y < FRAME_H; y++)
    for (int x = 0; x < FRAME_W; x++) {
      const uint8_t *e = &EXPECTED_decodes_compact[(y * FRAME_W + x) * 3];
      TEST_ASSERT_EQUAL_MEMORY(e, &f.rgb[(y * FRAME_W + x) * 3], 3);
    }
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
  RUN_TEST(test_boot_button);
  RUN_TEST(test_boot_button_double_press);
  RUN_TEST(test_rotation_pin);
  RUN_TEST(test_rotation_follows_groups);
  RUN_TEST(test_app_pin_notice);
  RUN_TEST(test_app_address_and_boot_hold);
  RUN_TEST(test_screen_registry_and_demo);
  RUN_TEST(test_today_screen);
  RUN_TEST(test_wsjtx_mockups);
  RUN_TEST(test_wsjtx_full_path);
  RUN_TEST(test_onair_holds_for_the_qso);
  RUN_TEST(test_rotation_onair_holds_and_resumes);
  RUN_TEST(test_rotation_events_and_live_tier);
  RUN_TEST(test_rotation_queue_and_hold_priority);
  RUN_TEST(test_rotation_alerts_preempt_onair_hold);
  RUN_TEST(test_rotation_live_tier);
  RUN_TEST(test_quiet_hours_window);
  RUN_TEST(test_rotation_quiet_hours);
  return UNITY_END();
}
