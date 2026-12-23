// Host tests over src/core: pixel-exact screens vs the mockups, settings rules, time zones, rotation, the HTTP API,
// and the OTA / crash-guard / WiFi-recovery logic ported from the Bills Board (with its tests).
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>
#include <string>

#include "../gen/expected_frames.h"
#include "../gen/tz_cases.h"
#include "config.h"
#include "core/api.h"
#include "core/astro.h"
#include "core/app.h"
#include "core/base64.h"
#include "core/block_guard.h"
#include "core/brightness.h"
#include "core/colors.h"
#include "core/crash_guard.h"
#include "core/demo.h"
#include "core/feeds.h"
#include "core/frame.h"
#include "core/minire.h"
#include "core/new_wifi.h"
#include "core/screens/views.h"
#include "core/ota_policy.h"
#include "core/pcf85063.h"
#include "core/quick_power.h"
#include "core/rotation.h"
#include "core/schema_gen.h"
#include "core/screens/registry.h"
#include "core/screens/system.h"
#include "core/self_heal.h"
#include "core/semver.h"
#include "core/settings.h"
#include "core/timeutil.h"
#include "core/wifi_recovery.h"

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------------ helpers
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

static const int64_t T_MOCK = DEMO_EPOCH;   // 2026-12-07 21:34:00 UTC = 16:34 EST (the clock mockup)

static Clock clockAt(int64_t epoch, TimeSource src = TimeSource::Ntp) {
  Clock c;
  c.epoch = epoch;
  c.source = src;
  return c;
}

static SettingsStore::ApplyResult postS(SettingsStore &st, const char *j) { return st.post(j, strlen(j)); }
static SettingsStore::ApplyResult restoreS(SettingsStore &st, const char *j) { return st.restore(j, strlen(j)); }
static SettingsStore::LoadResult loadS(SettingsStore &st, const char *j) { return st.load(j, strlen(j)); }

static Settings settingsWith(const char *json) {
  SettingsStore st;
  if (json) {
    const SettingsStore::ApplyResult r = st.post(json, strlen(json));
    TEST_ASSERT_TRUE_MESSAGE(r.ok, json);
  }
  return st.get();
}

static void renderScreen(Frame &f, const ScreenDef &d, const Settings &s, const Clock &c, uint32_t ms = 0) {
  DataStore data;
  const ScreenCtx ctx{s, c, data, ms, false};
  d.render(f, ctx);
}

static bool hasError(const SettingsErrors &e, const char *key) {
  for (const SettingsError &x : e)
    if (x.key == key) return true;
  return false;
}

static JsonDocument parse(const std::string &s) {
  JsonDocument d;
  TEST_ASSERT_FALSE_MESSAGE(deserializeJson(d, s), s.c_str());
  return d;
}

// ------------------------------------------------------------------ pixel-exact screens (tools/mockups/v2.py)
static void renderPage(Frame &f, const ScreenDef &d, const Settings &s, const Clock &c, int page, uint32_t ms = 0) {
  DataStore data;
  ScreenCtx ctx{s, c, data, ms, false};
  ctx.page = page;
  d.render(f, ctx);
}

static void test_clock_matches_mockup() {
  Frame f;
  renderScreen(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(T_MOCK));
  assertFrameEquals(EXPECTED_clock, f, "clock (default settings)");
  renderScreen(f, SCREEN_CLOCK, settingsWith("{\"display\":{\"clockStyle\":\"big\"}}"), clockAt(T_MOCK));
  assertFrameEquals(EXPECTED_clock_big, f, "clock_big (display.clockStyle big)");
}

// Page 2 (2026-12-20): the local date on the bar, the UTC date below when it differs; the same for clock_big.
static void test_clock_date_page() {
  Frame f;
  const Settings def = settingsWith(nullptr);
  const Clock now = clockAt(T_MOCK), noTime = clockAt(T_MOCK, TimeSource::None);
  const DataStore data{};
  const ScreenCtx probe{def, now, data, 0, false};
  TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_CLOCK, probe));
  renderPage(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(T_MOCK), 1);
  assertFrameEquals(EXPECTED_clock_p2, f, "clock page 2: MON DEC 7");
  renderPage(f, SCREEN_CLOCK, settingsWith("{\"display\":{\"clockStyle\":\"big\"}}"), clockAt(T_MOCK), 1);
  assertFrameEquals(EXPECTED_clock_big_p2, f, "clock_big page 2: the same date page");
  const int64_t evening = T_MOCK + 4 * 3600;   // 2026-12-08 01:34 UTC = 8:34 PM EST on the 7th
  renderPage(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(evening), 1);
  assertFrameEquals(EXPECTED_clock_date_utc, f, "clock page 2: DEC 8 UTC");
  renderPage(f, SCREEN_CLOCK, settingsWith("{\"station\":{\"bigTime\":\"local\"}}"), clockAt(evening), 1);
  assertFrameEquals(EXPECTED_clock_date_local, f, "clock page 2, local big time: DEC 8 UTC");
  renderPage(f, SCREEN_CLOCK,
             settingsWith("{\"display\":{\"clockStyle\":\"big\"},\"station\":{\"bigTime\":\"local\",\"clock24\":true}}"),
             clockAt(T_MOCK), 1);
  assertFrameEquals(EXPECTED_clock_date_big_24h, f, "clock_big page 2: the callsign style's label and line");
  renderPage(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(1790812740), 1);   // 2026-09-30 23:59 UTC
  assertFrameEquals(EXPECTED_clock_date_sep, f, "clock page 2: WED SEP 30, the widest");
  const ScreenCtx none{def, noTime, data, 0, false};
  TEST_ASSERT_EQUAL(1, screenPages(&SCREEN_CLOCK, none));   // no time: no date page
}

static void test_clock_variants() {
  Frame f;
  const Clock c = clockAt(T_MOCK);
  const struct {
    const char *json;
    const uint8_t *want;
    const char *name;
  } cases[] = {
      {"{\"station\":{\"clock24\":true}}", EXPECTED_clock_24h, "clock 24h"},
      {"{\"station\":{\"bigTime\":\"local\"}}", EXPECTED_clock_local, "clock big local 12h"},
      {"{\"station\":{\"bigTime\":\"local\",\"clock24\":true}}", EXPECTED_clock_local_24h, "clock big local 24h"},
      {"{\"display\":{\"theme\":\"green\"}}", EXPECTED_clock_green, "clock theme green"},
      {"{\"display\":{\"theme\":\"white\"}}", EXPECTED_clock_white, "clock theme white"},
      {"{\"display\":{\"clockStyle\":\"big\"},\"station\":{\"clock24\":true}}", EXPECTED_clock_big_24h, "clock_big 24h"},
      {"{\"display\":{\"clockStyle\":\"big\"},\"station\":{\"bigTime\":\"local\"}}", EXPECTED_clock_big_local,
       "clock_big local 12h: 21:34 UTC does not fit beside PM, 21:34Z"},
      {"{\"display\":{\"clockStyle\":\"big\"},\"station\":{\"bigTime\":\"local\",\"clock24\":true}}",
       EXPECTED_clock_big_local_24h, "clock_big local 24h"},
      // the call too wide for the bar: the /suffix goes ("W2MXL/QRP" fits at 59 px; "W2MXL/QRPP" does not)
      {"{\"station\":{\"call\":\"W2MXL/QRPP\"}}", EXPECTED_clock, "clock with W2MXL/QRPP drops the suffix"},
  };
  for (const auto &k : cases) {
    renderScreen(f, SCREEN_CLOCK, settingsWith(k.json), c);
    assertFrameEquals(k.want, f, k.name);
  }
  renderScreen(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(T_MOCK, TimeSource::None));
  assertFrameEquals(EXPECTED_clock_notime, f, "clock without time");
  renderScreen(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(0, TimeSource::Rtc));   // RTC at 1970 = not valid
  assertFrameEquals(EXPECTED_clock_notime, f, "clock with implausible time");
  renderScreen(f, SCREEN_CLOCK, settingsWith("{\"display\":{\"clockStyle\":\"big\"}}"), clockAt(0, TimeSource::None));
  assertFrameEquals(EXPECTED_clock_big_notime, f, "clock_big without time");
  renderScreen(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(1782938040));   // 2026-07-01 20:34 UTC = 4:34 PM EDT
  assertFrameEquals(EXPECTED_clock_summer, f, "clock summer (EDT)");
  // 12:34 PM EDT: "12:34 PM EDT" is 63 px, one too wide, so the documented fallback "12:34P EDT"
  renderScreen(f, SCREEN_CLOCK, settingsWith(nullptr), clockAt(1782938040 - 4 * 3600));
  assertFrameEquals(EXPECTED_clock_noon, f, "clock 12:34 PM EDT falls back to 12:34P EDT");
  // every zone the setup page offers, both styles, both big-time choices, 12 and 24 h: the text stays inside the panel
  static const char *const zones[] = {"America/New_York", "America/Anchorage", "Europe/Berlin", "Australia/Sydney",
                                      "Pacific/Honolulu", "UTC"};
  for (const char *z : zones)
    for (int style = 0; style < 2; style++)
      for (int local = 0; local < 2; local++)
        for (int h24 = 0; h24 < 2; h24++)
          for (int64_t t : {(int64_t)1782938040, (int64_t)1782938040 - 4 * 3600, (int64_t)T_MOCK}) {
            char j[200];
            snprintf(j, sizeof j,
                     "{\"station\":{\"tz\":\"%s\",\"bigTime\":\"%s\",\"clock24\":%s,\"call\":\"WW2MXL/MM\"},"
                     "\"display\":{\"clockStyle\":\"%s\"}}",
                     z, local ? "local" : "utc", h24 ? "true" : "false", style ? "big" : "callsign");
            const Settings s = settingsWith(j);
            DataStore d;
            const Clock ck = clockAt(t);
            const ScreenCtx ctx{s, ck, d, 0, false};
            ClockView v;
            buildClock(ctx, v);
            TEST_ASSERT_TRUE_MESSAGE(textWidth(v.call) <= 62, j);
            if (style) {
              TEST_ASSERT_TRUE_MESSAGE(2 + textWidth(v.label) + 4 <= 62 - textWidth(v.sub) + 1, j);
            } else {
              TEST_ASSERT_TRUE_MESSAGE(textWidth(v.sub) <= 62, j);
              TEST_ASSERT_TRUE_MESSAGE(textWidth(v.time, FONT_B12) + 3 + textWidth(v.label) <= 62, j);
            }
          }
}

static void test_boot_stages_match_mockups() {
  Frame f;
  const Settings s = settingsWith(nullptr);
  const Clock c = clockAt(T_MOCK);
  renderScreen(f, SCREEN_BOOT, s, c, 0);
  assertFrameEquals(EXPECTED_boot_f0, f, "boot stage 0");
  renderScreen(f, SCREEN_BOOT, s, c, 900);
  assertFrameEquals(EXPECTED_boot_f1, f, "boot stage 1");
  renderScreen(f, SCREEN_BOOT, s, c, 1800);
  assertFrameEquals(EXPECTED_boot, f, "boot stage 2 (boot_raw.png)");
  renderScreen(f, SCREEN_BOOT, s, c, 2700);
  assertFrameEquals(EXPECTED_boot_end, f, "boot_end: W2MXL at 2x, SINCE 1969");
  renderScreen(f, SCREEN_BOOT, s, c, 60000);   // holds the end page
  assertFrameEquals(EXPECTED_boot_end, f, "boot after the sequence");
}

static void test_boot_timing_from_v2_py() {
  const Settings s = settingsWith(nullptr);
  TEST_ASSERT_EQUAL(3, bootStageCount(s));
  TEST_ASSERT_EQUAL(0, bootStageAt(s, 0));
  TEST_ASSERT_EQUAL(0, bootStageAt(s, 899));
  TEST_ASSERT_EQUAL(1, bootStageAt(s, 900));
  TEST_ASSERT_EQUAL(2, bootStageAt(s, 1800));
  TEST_ASSERT_EQUAL(3, bootStageAt(s, 2700));   // boot_end
  TEST_ASSERT_EQUAL(3, bootStageAt(s, 100000));
  TEST_ASSERT_EQUAL_UINT32(3 * 900 + 2500, bootDurationMs(s));
  const Settings one = settingsWith("{\"station\":{\"prevCalls\":[]}}");
  TEST_ASSERT_EQUAL(1, bootStageCount(one));
  TEST_ASSERT_EQUAL_UINT32(900 + 2500, bootDurationMs(one));
}

static void test_boot_uses_settings() {
  Frame f;
  const Settings s = settingsWith(
      "{\"station\":{\"call\":\"K1ABC\",\"prevCalls\":[\"KN1AAA\",\"KA1BBB\",\"KB1CCC\",\"N1DDD\"],"
      "\"licensedDate\":\"1975-06-01\"},\"display\":{\"theme\":\"green\"}}");
  TEST_ASSERT_EQUAL(5, bootStageCount(s));
  renderScreen(f, SCREEN_BOOT, s, clockAt(T_MOCK), 4 * 900);
  assertFrameEquals(EXPECTED_boot5_4, f, "boot window at the last of 5 calls");
  renderScreen(f, SCREEN_BOOT, s, clockAt(T_MOCK), 0);
  assertFrameEquals(EXPECTED_boot5_0, f, "boot window at the first of 5 calls");
  renderScreen(f, SCREEN_BOOT, s, clockAt(T_MOCK), 5 * 900);
  assertFrameEquals(EXPECTED_boot5_end, f, "boot_end K1ABC SINCE 1975 in green");
  // a call too wide for 2x: B8 at 1x
  renderScreen(f, SCREEN_BOOT, settingsWith("{\"station\":{\"call\":\"VE3/W2MXL\"}}"), clockAt(T_MOCK), 2700);
  assertFrameEquals(EXPECTED_boot_end_long, f, "boot_end VE3/W2MXL at 1x");
}

static void test_test_card_pages() {
  Frame f;
  renderScreen(f, SCREEN_TEST, settingsWith(nullptr), clockAt(T_MOCK));
  TEST_ASSERT_EQUAL_HEX32(rgb(0, 255, 0), f.get(0, 0));     // orientation markers
  TEST_ASSERT_EQUAL_HEX32(rgb(0, 0, 255), f.get(63, 0));
  TEST_ASSERT_EQUAL_HEX32(COLOR_WHITE, f.get(1, 8));        // 1-px box: one lit row, the next is dark inside
  TEST_ASSERT_EQUAL_HEX32(0, f.get(2, 9));
  TEST_ASSERT_EQUAL_HEX32(COLOR_WHITE, f.get(34, 9));       // 2-px box: two rows
  TEST_ASSERT_EQUAL_HEX32(0, f.get(35, 10));
  TEST_ASSERT_EQUAL_HEX32(rgb(255, 0, 0), f.get(0, 30));    // color bars: R, G, B first
  TEST_ASSERT_EQUAL_HEX32(rgb(0, 255, 0), f.get(8, 30));
  TEST_ASSERT_EQUAL_HEX32(rgb(0, 0, 255), f.get(16, 30));
  // both "2ND AND 7" and "2ND & 7" are drawn in F3 amber
  Frame want;
  want.clear();
  drawText(want, "2ND AND 7", 1, 17, COLOR_AMBER, FONT_F3);
  drawText(want, "2ND & 7", 1, 23, COLOR_AMBER, FONT_F3);
  for (int y = 17; y < 28; y++)
    for (int x = 1; x < 35; x++) TEST_ASSERT_EQUAL_HEX32(want.get(x, y), f.get(x, y));
  // pages 2-4: assets/mockups/v2/raw/testcard*_raw.png
  const uint8_t *const cards[3] = {EXPECTED_testcard, EXPECTED_testcard_p2, EXPECTED_testcard_p3};
  for (int p = 1; p < TEST_PAGES; p++) {
    renderPage(f, SCREEN_TEST, settingsWith(nullptr), clockAt(T_MOCK), p);
    assertFrameEquals(cards[p - 1], f, "test card page");
  }
  // the App's test card: `t` steps 1 -> 2 -> 3 -> 4 -> off
  App app;
  app.begin(0, false);
  app.nextTestPage();
  TEST_ASSERT_TRUE(app.testPattern());
  for (int p = 0; p < TEST_PAGES; p++) {
    TEST_ASSERT_EQUAL(p, app.testPage());
    app.tick(0, clockAt(T_MOCK));
    TEST_ASSERT_EQUAL_STRING("test", app.screenId().c_str());
    if (p > 0) assertFrameEquals(cards[p - 1], app.frame, "app test card page");
    app.nextTestPage();
  }
  TEST_ASSERT_FALSE(app.testPattern());
}

static void test_system_screens_render() {
  Frame f;
  renderWifiSetup(f, 0, "W2MXL-BOARD");
  TEST_ASSERT_EQUAL_HEX32(COLOR_NAVY, f.get(0, 0));
  renderSafeMode(f, settingsWith(nullptr));
  TEST_ASSERT_EQUAL_HEX32(COLOR_NAVY, f.get(0, 0));
  renderUpdating(f, 50);   // track x 2..36, y 25..28 (v2.py updating)
  TEST_ASSERT_EQUAL_HEX32(COLOR_GREEN, f.get(2, 25));
  TEST_ASSERT_EQUAL_HEX32(COLOR_GREEN, f.get(19, 28));
  TEST_ASSERT_EQUAL_HEX32(COLOR_DGRAY, f.get(20, 25));
  renderUpdating(f, 0);
  TEST_ASSERT_EQUAL_HEX32(COLOR_DGRAY, f.get(2, 25));
  renderUpdating(f, 1);    // a non-zero fill is at least 2 px wide
  TEST_ASSERT_EQUAL_HEX32(COLOR_GREEN, f.get(3, 25));
  TEST_ASSERT_EQUAL_HEX32(COLOR_DGRAY, f.get(4, 25));
}

static void test_fonts_and_text() {
  // v2 B8 widths (docs/LEGIBILITY.md section 2): I 4, 1 3, R N Q T Y 6, M W % 7, the rest 5; space 2
  TEST_ASSERT_EQUAL(4, textWidth("I"));
  TEST_ASSERT_EQUAL(3, textWidth("1"));
  TEST_ASSERT_EQUAL(6, textWidth("R"));
  TEST_ASSERT_EQUAL(7, textWidth("M"));
  TEST_ASSERT_EQUAL(7, textWidth("%"));
  TEST_ASSERT_EQUAL(5, textWidth("A"));
  TEST_ASSERT_EQUAL(2, textWidth(" "));
  TEST_ASSERT_EQUAL(8, FONT_B8.height);
  TEST_ASSERT_EQUAL(12, FONT_B12.height);
  TEST_ASSERT_EQUAL(16, FONT_B16.height);
  TEST_ASSERT_EQUAL(10, textWidth("0", FONT_B16));   // wider than 8: 16-bit glyph rows
  TEST_ASSERT_EQUAL(8, textWidth("%", FONT_B12));
  TEST_ASSERT_EQUAL(4, textWidth("N", FONT_S5));     // S5: repaired N, M
  TEST_ASSERT_EQUAL(5, textWidth("M", FONT_S5));
  TEST_ASSERT_EQUAL(3, textWidth("M", FONT_F3));
  // v2.py tw(): "W2MXL" B8 = 7+5+7+5+5 + 4; at 2x the glyphs double but the spacing does not (62, fits the panel)
  TEST_ASSERT_EQUAL(33, textWidth("W2MXL"));
  TEST_ASSERT_EQUAL(62, textWidth("W2MXL", FONT_B8, 2));
  TEST_ASSERT_EQUAL(61, textWidth("ON AIR", FONT_B8, 2));
  TEST_ASSERT_EQUAL(51, textWidth("21:34", FONT_B16, 1, 2));
  TEST_ASSERT_EQUAL(0, textWidth(""));
  TEST_ASSERT_EQUAL(textWidth("ABC"), textWidth("abc"));   // upper-cased
  TEST_ASSERT_EQUAL(textWidth(" "), textWidth("~"));       // unknown char = space
  TEST_ASSERT_EQUAL(textWidth(" "), textWidth("&"));       // no '&' in B8 on purpose: write AND
  // scale 2 drawing: glyph pixels doubled, 1 px between letters
  Frame g;
  g.clear();
  TEST_ASSERT_EQUAL(1 + 8 + 1 + 6 + 1, drawText(g, "I1", 1, 0, COLOR_WHITE, FONT_B8, 2));
  // fitText: whole glyphs only
  char out[16];
  TEST_ASSERT_TRUE(fitText("W2MXL", out, sizeof out, 62));
  TEST_ASSERT_EQUAL_STRING("W2MXL", out);
  TEST_ASSERT_FALSE(fitText("WWWWWWWWWW", out, sizeof out, 62));
  TEST_ASSERT_TRUE(textWidth(out) <= 62);
  TEST_ASSERT_EQUAL_STRING("WWWWWWW", out);
  TEST_ASSERT_FALSE(fitText("AB CD", out, sizeof out, textWidth("AB C") - 1));
  TEST_ASSERT_EQUAL_STRING("AB", out);   // no trailing space
  // RGB565 little-endian
  Frame f;
  f.clear();
  f.set(0, 0, rgb(255, 0, 0));
  f.set(1, 0, rgb(0, 255, 0));
  f.set(63, 31, rgb(0, 0, 255));
  uint8_t out565[FRAME_RGB565_BYTES];
  frameToRgb565(f, out565);
  TEST_ASSERT_EQUAL_HEX8(0x00, out565[0]);
  TEST_ASSERT_EQUAL_HEX8(0xF8, out565[1]);
  TEST_ASSERT_EQUAL_HEX8(0xE0, out565[2]);
  TEST_ASSERT_EQUAL_HEX8(0x07, out565[3]);
  TEST_ASSERT_EQUAL_HEX8(0x1F, out565[4094]);
  TEST_ASSERT_EQUAL_HEX8(0x00, out565[4095]);
}

// ------------------------------------------------------------------ time zones
static void test_tz_against_system_tzdata() {
  int fails = 0;
  char first[200] = "";
  for (int i = 0; i < TZ_CASE_COUNT; i++) {
    const TzCase &c = TZ_CASES[i];
    const TzZone *z = tzFind(c.zone);
    TEST_ASSERT_NOT_NULL_MESSAGE(z, c.zone);
    TzRule r;
    TEST_ASSERT_TRUE_MESSAGE(tzParse(z->posix, r), z->posix);
    const LocalTime t = tzLocal(r, c.epoch);
    if (t.offsetS != c.offsetS || strcmp(t.abbr, c.abbr) != 0) {
      if (!fails)
        snprintf(first, sizeof first, "%s @%lld: want %d %s got %d %s", c.zone, (long long)c.epoch, (int)c.offsetS,
                 c.abbr, (int)t.offsetS, t.abbr);
      fails++;
    }
  }
  TEST_ASSERT_MESSAGE(fails == 0, first);
  TEST_ASSERT_TRUE(TZ_CASE_COUNT > 1000);
}

static void test_tz_covers_every_schema_zone() {
  const SchemaKey *tz = nullptr;
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++)
    if (!strcmp(SCHEMA_KEYS[i].section, "station") && !strcmp(SCHEMA_KEYS[i].key, "tz")) tz = &SCHEMA_KEYS[i];
  TEST_ASSERT_NOT_NULL(tz);
  TEST_ASSERT_TRUE(tz->enumCount > 0);
  for (uint8_t i = 0; i < tz->enumCount; i++) {
    const TzZone *z = tzFind(tz->enumValues[i]);
    TEST_ASSERT_NOT_NULL_MESSAGE(z, tz->enumValues[i]);
    TzRule r;
    TEST_ASSERT_TRUE_MESSAGE(tzParse(z->posix, r), z->posix);
    TEST_ASSERT_TRUE(strlen(r.stdName) >= 3);
    const LocalTime t = tzLocal(r, T_MOCK);
    TEST_ASSERT_TRUE(strlen(t.abbr) >= 3 && strlen(t.abbr) <= 5);   // fits the clock's bottom line
  }
  // every table entry parses
  size_t n;
  const TzZone *all = tzZones(n);
  for (size_t i = 0; i < n; i++) {
    TzRule r;
    TEST_ASSERT_TRUE_MESSAGE(tzParse(all[i].posix, r), all[i].iana);
  }
}

static void test_tz_parse_and_convert() {
  TzRule r;
  TEST_ASSERT_TRUE(tzParse("EST5EDT,M3.2.0,M11.1.0", r));
  TEST_ASSERT_EQUAL_STRING("EST", r.stdName);
  TEST_ASSERT_EQUAL_STRING("EDT", r.dstName);
  TEST_ASSERT_EQUAL(-5 * 3600, r.stdOffsetS);
  TEST_ASSERT_EQUAL(-4 * 3600, r.dstOffsetS);
  LocalTime t = tzLocal(r, T_MOCK);
  TEST_ASSERT_EQUAL(16, t.hour);
  TEST_ASSERT_EQUAL(34, t.minute);
  TEST_ASSERT_EQUAL_STRING("EST", t.abbr);
  TEST_ASSERT_EQUAL(1, t.wday);   // Monday
  // DST starts 2026-03-08 07:00 UTC
  t = tzLocal(r, 1772953199);
  TEST_ASSERT_FALSE(t.dst);
  t = tzLocal(r, 1772953200);
  TEST_ASSERT_TRUE(t.dst);
  TEST_ASSERT_EQUAL(3, t.hour);
  // local -> epoch, including the fall-back hour (first occurrence) and a skipped spring-forward time
  TEST_ASSERT_EQUAL_INT64(T_MOCK, tzToEpoch(r, 2026, 12, 7, 16, 34, 0));
  TEST_ASSERT_EQUAL_INT64(1793511000, tzToEpoch(r, 2026, 11, 1, 1, 30, 0));   // 01:30 EDT
  TEST_ASSERT_EQUAL_INT64(1772955000, tzToEpoch(r, 2026, 3, 8, 2, 30, 0));    // read as EST
  // other forms: half-hour offsets, <...> names, explicit DST offset, southern hemisphere
  TEST_ASSERT_TRUE(tzParse("NST3:30NDT,M3.2.0,M11.1.0", r));
  TEST_ASSERT_EQUAL(-(3 * 3600 + 1800), r.stdOffsetS);
  TEST_ASSERT_TRUE(tzParse("<-03>3", r));
  TEST_ASSERT_EQUAL_STRING("-03", r.stdName);
  TEST_ASSERT_FALSE(r.hasDst);
  TEST_ASSERT_TRUE(tzParse("IST-2IDT,M3.4.4/26,M10.5.0", r));
  TEST_ASSERT_EQUAL(26 * 3600, r.start.timeS);
  TEST_ASSERT_TRUE(tzParse("AEST-10AEDT,M10.1.0,M4.1.0/3", r));
  TEST_ASSERT_TRUE(tzLocal(r, 1798675200).dst);    // 2027-01-01: summer in Sydney
  TEST_ASSERT_FALSE(tzLocal(r, 1782864000).dst);   // 2026-07-01: winter
  // rejected
  for (const char *bad : {"", "EST", "E5", "EST5EDT", "EST5EDT,J60,J300", "EST5EDT,M13.1.0,M11.1.0",
                          "EST5EDT,M3.6.0,M11.1.0", "EST99", "<-03", "EST5EDT,M3.2.0"})
    TEST_ASSERT_FALSE_MESSAGE(tzParse(bad, r), bad);
  TEST_ASSERT_FALSE(tzParse(nullptr, r));
  // unknown IANA name -> New York
  r = tzRuleFor("Mars/Olympus_Mons");
  TEST_ASSERT_EQUAL_STRING("EST", r.stdName);
  TEST_ASSERT_NULL(tzFind("Mars/Olympus_Mons"));
}

static void test_time_formatting() {
  char b[12];
  LocalTime t;
  t.hour = 16;
  t.minute = 34;
  formatLocalShort(t, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("4:34P", b);
  formatLocalShort(t, true, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("16:34", b);
  t.hour = 0;
  t.minute = 5;
  formatLocalShort(t, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("12:05A", b);
  formatHHMM24(t, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("00:05", b);
  t.hour = 12;
  formatLocalShort(t, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("12:05P", b);
  TEST_ASSERT_EQUAL(22 * 60, parseHHMM("22:00"));
  TEST_ASSERT_EQUAL(0, parseHHMM("00:00"));
  for (const char *bad : {"24:00", "7:00", "07:60", "0700", "", "aa:bb", "07:00x"}) TEST_ASSERT_EQUAL(-1, parseHHMM(bad));
  int y, m, d;
  TEST_ASSERT_TRUE(parseDate("1969-01-01", y, m, d));
  TEST_ASSERT_EQUAL(1969, y);
  TEST_ASSERT_TRUE(parseDate("2028-02-29", y, m, d));
  for (const char *bad : {"2027-02-29", "1969-13-01", "1969-00-10", "1969-1-1", "69-01-01", "1969/01/01", ""})
    TEST_ASSERT_FALSE_MESSAGE(parseDate(bad, y, m, d), bad);
  TEST_ASSERT_FALSE(epochPlausible(0));
  TEST_ASSERT_TRUE(epochPlausible(T_MOCK));
  TEST_ASSERT_TRUE(rtcEpochPlausible(T_MOCK));
  TEST_ASSERT_FALSE(rtcEpochPlausible(2721932234LL));   // the unset RTC on first light read April 2056
  TEST_ASSERT_FALSE(rtcEpochPlausible(0));
}

// ------------------------------------------------------------------ settings
static void test_settings_defaults() {
  SettingsStore st;
  const Settings &s = st.get();
  TEST_ASSERT_EQUAL_STRING("W2MXL", s.call.c_str());
  TEST_ASSERT_EQUAL(2, (int)s.prevCalls.size());
  TEST_ASSERT_EQUAL_STRING("WN2MXL", s.prevCalls[0].c_str());
  TEST_ASSERT_EQUAL(1969, s.licensedYear);
  TEST_ASSERT_EQUAL_STRING("America/New_York", s.tz.c_str());
  TEST_ASSERT_EQUAL_STRING("w2mxl", s.hostname.c_str());
  TEST_ASSERT_EQUAL(90, s.brightDay);
  TEST_ASSERT_EQUAL(38, s.brightNight);
  TEST_ASSERT_EQUAL(22 * 60, s.silentStartMin);
  TEST_ASSERT_EQUAL(7 * 60, s.silentEndMin);
  TEST_ASSERT_TRUE(s.theme == Theme::Amber);
  TEST_ASSERT_TRUE(s.bigTime == BigTime::Utc);
  TEST_ASSERT_EQUAL_STRING(SB_CHANNEL, s.updateChannel.c_str());   // build default
  // every registered screen once; boot and test off by default; clock dwell 20
  size_t nReg;
  allScreens(nReg);
  TEST_ASSERT_EQUAL((int)nReg, (int)s.screens.size());
  TEST_ASSERT_TRUE(s.screen("clock")->enabled);
  TEST_ASSERT_EQUAL(20, s.screen("clock")->dwell);
  TEST_ASSERT_FALSE(s.screen("boot")->enabled);
  TEST_ASSERT_FALSE(s.screen("test")->enabled);
  // every schema key and every section is in the document
  JsonDocument d = parse(st.toJson(SettingsJson::File));
  TEST_ASSERT_EQUAL(SETTINGS_VERSION, d["v"].as<int>());
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++) {
    char msg[80];
    snprintf(msg, sizeof msg, "%s.%s", SCHEMA_KEYS[i].section, SCHEMA_KEYS[i].key);
    TEST_ASSERT_FALSE_MESSAGE(d[SCHEMA_KEYS[i].section][SCHEMA_KEYS[i].key].isNull(), msg);
  }
  for (const char *sec : {"station", "location", "wsjtx", "logbook", "spots", "nets", "contests", "events", "display", "alerts", "messages", "system"})
    TEST_ASSERT_TRUE_MESSAGE(d[sec].is<JsonObject>(), sec);
  TEST_ASSERT_TRUE(d["screens"].is<JsonArray>());
  // display.clockStyle: "callsign" (default) or "big"
  TEST_ASSERT_TRUE(s.clockStyle == ClockStyle::Callsign);
  TEST_ASSERT_TRUE(settingsWith("{\"display\":{\"clockStyle\":\"big\"}}").clockStyle == ClockStyle::Big);
  SettingsStore cs;
  const SettingsStore::ApplyResult bad = postS(cs, "{\"display\":{\"clockStyle\":\"huge\"}}");
  TEST_ASSERT_FALSE(bad.ok);
  TEST_ASSERT_TRUE(hasError(bad.errors, "display.clockStyle"));
}

static void test_settings_load_bad_json_keeps_defaults() {
  SettingsStore st;
  postS(st, "{\"station\":{\"call\":\"K1ABC\"}}");
  for (const char *bad : {"", "{", "not json", "[1,2,3]", "\"x\"", "42", "{\"station\":"}) {
    const SettingsStore::LoadResult r = st.load(bad, strlen(bad));
    TEST_ASSERT_TRUE_MESSAGE(r.parseError, bad);
    TEST_ASSERT_TRUE(r.needsSave);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("W2MXL", st.get().call.c_str(), bad);
  }
  const SettingsStore::LoadResult r = st.load(nullptr, 0);
  TEST_ASSERT_TRUE(r.parseError);
}

static void test_settings_load_per_key_fallback() {
  const char *json =
      "{\"v\":1,\"station\":{\"call\":\"K1ABC\",\"prevCalls\":\"WN2MXL\",\"licensedDate\":\"1969-02-30\","
      "\"clock24\":\"yes\",\"tz\":\"Mars/Base\",\"hostname\":\"Shack Board!\",\"grid\":\"FN31pr\"},"
      "\"display\":{\"brightDay\":0,\"brightNight\":\"38\",\"scrollSpeed\":11,\"theme\":\"blue\",\"quietStart\":\"25:00\","
      "\"customText\":[\"ok\",3]},\"system\":{\"updateChannel\":\"nightly\"}}";
  SettingsStore st;
  const SettingsStore::LoadResult r = st.load(json, strlen(json));
  TEST_ASSERT_FALSE(r.parseError);
  TEST_ASSERT_TRUE(r.needsSave);
  const Settings &s = st.get();
  TEST_ASSERT_EQUAL_STRING("K1ABC", s.call.c_str());   // good keys keep their values
  TEST_ASSERT_EQUAL_STRING("FN31PR", s.grid.c_str());  // upper-cased (schema "upper")
  for (const char *k : {"station.prevCalls", "station.licensedDate", "station.clock24", "station.tz", "station.hostname",
                        "display.brightDay", "display.brightNight", "display.scrollSpeed", "display.theme",
                        "alerts.silentStart", "display.customText", "system.updateChannel"})
    TEST_ASSERT_TRUE_MESSAGE(hasError(r.errors, k), k);
  TEST_ASSERT_EQUAL(12, (int)r.errors.size());
  // ... and fall back to their defaults
  TEST_ASSERT_EQUAL(2, (int)s.prevCalls.size());
  TEST_ASSERT_EQUAL(1969, s.licensedYear);
  TEST_ASSERT_FALSE(s.clock24);
  TEST_ASSERT_EQUAL_STRING("America/New_York", s.tz.c_str());
  TEST_ASSERT_EQUAL_STRING("w2mxl", s.hostname.c_str());
  TEST_ASSERT_EQUAL(90, s.brightDay);
  TEST_ASSERT_EQUAL(38, s.brightNight);
  TEST_ASSERT_EQUAL(3, s.scrollSpeed);
  TEST_ASSERT_TRUE(s.theme == Theme::Amber);
  TEST_ASSERT_EQUAL(22 * 60, s.silentStartMin);   // the v1 file's quiet hours became the silent hours (v4)
  TEST_ASSERT_EQUAL(0, (int)s.customText.size());
  TEST_ASSERT_EQUAL_STRING(SB_CHANNEL, s.updateChannel.c_str());
  // messages are plain English and name the setting
  for (const SettingsError &e : r.errors) TEST_ASSERT_TRUE(e.msg.size() > 10);
  // missing keys get defaults silently; a clean file needs no save
  SettingsStore st2;
  const std::string clean = st2.toJson(SettingsJson::File);
  const SettingsStore::LoadResult r2 = st2.load(clean.data(), clean.size());
  TEST_ASSERT_FALSE(r2.needsSave);
  TEST_ASSERT_EQUAL(0, (int)r2.errors.size());
  const SettingsStore::LoadResult r3 = loadS(st2, "{\"v\":1}");
  TEST_ASSERT_EQUAL(0, (int)r3.errors.size());
  TEST_ASSERT_TRUE(r3.needsSave);
  TEST_ASSERT_EQUAL_STRING("W2MXL", st2.get().call.c_str());
}

static void test_settings_unknown_keys_are_kept() {
  const char *json =
      "{\"v\":1,\"future\":{\"x\":[1,2]},\"station\":{\"call\":\"W2MXL\",\"nickname\":\"Bob\"},"
      "\"wsjtx\":{\"port\":2237,\"addr\":\"224.0.0.1\"},"
      "\"screens\":[{\"id\":\"clock\",\"enabled\":true,\"order\":0,\"dwell\":20,\"options\":{},\"extra\":7},"
      "{\"id\":\"weather\",\"enabled\":true,\"order\":5,\"dwell\":8,\"options\":{\"units\":\"F\"}}]}";
  SettingsStore st;
  const SettingsStore::LoadResult r = st.load(json, strlen(json));
  TEST_ASSERT_EQUAL(0, (int)r.errors.size());
  JsonDocument d = parse(st.toJson(SettingsJson::File));
  TEST_ASSERT_EQUAL(2, d["future"]["x"][1].as<int>());
  TEST_ASSERT_EQUAL_STRING("Bob", d["station"]["nickname"]);
  TEST_ASSERT_EQUAL(2237, d["wsjtx"]["port"].as<int>());
  // unknown screen id kept (ignored by rotation); missing registered ones appended
  bool weather = false, boot = false;
  for (JsonVariant e : d["screens"].as<JsonArray>()) {
    if (!strcmp(e["id"], "weather")) weather = e["options"]["units"] == "F";
    if (!strcmp(e["id"], "boot")) boot = true;
    if (!strcmp(e["id"], "clock")) TEST_ASSERT_EQUAL(7, e["extra"].as<int>());
  }
  TEST_ASSERT_TRUE(weather);
  TEST_ASSERT_TRUE(boot);
  // ... and survive a POST of something else
  TEST_ASSERT_TRUE(postS(st, "{\"station\":{\"clock24\":true}}").ok);
  d = parse(st.toJson(SettingsJson::File));
  TEST_ASSERT_EQUAL_STRING("Bob", d["station"]["nickname"]);
  TEST_ASSERT_EQUAL(2, d["future"]["x"][1].as<int>());
}

static void test_settings_secrets() {
  SettingsStore st;
  TEST_ASSERT_TRUE(postS(st, "{\"system\":{\"pagePassword\":\"hunter2\"},\"logbook\":{\"qrzKey\":\"ABCD-1234\"}}").ok);
  TEST_ASSERT_EQUAL_STRING("hunter2", st.get().pagePassword.c_str());
  JsonDocument m = parse(st.toJson(SettingsJson::Masked));
  TEST_ASSERT_EQUAL_STRING("set", m["system"]["pagePassword"]);
  TEST_ASSERT_EQUAL_STRING("set", m["logbook"]["qrzKey"]);
  TEST_ASSERT_TRUE(st.toJson(SettingsJson::Masked).find("hunter2") == std::string::npos);
  TEST_ASSERT_TRUE(st.toJson(SettingsJson::Masked).find("ABCD") == std::string::npos);
  JsonDocument b = parse(st.toJson(SettingsJson::Backup));
  TEST_ASSERT_TRUE(b["system"]["pagePassword"].isNull());
  TEST_ASSERT_TRUE(b["logbook"]["qrzKey"].isNull());
  TEST_ASSERT_FALSE(b["system"]["updateChannel"].isNull());
  TEST_ASSERT_TRUE(st.toJson(SettingsJson::File).find("hunter2") != std::string::npos);   // the file keeps it
  // posting back the masked GET keeps the secrets ("set")
  const std::string masked = st.toJson(SettingsJson::Masked);
  TEST_ASSERT_TRUE(st.post(masked.data(), masked.size()).ok);
  TEST_ASSERT_EQUAL_STRING("hunter2", st.get().pagePassword.c_str());
  TEST_ASSERT_TRUE(st.toJson(SettingsJson::File).find("ABCD-1234") != std::string::npos);
  // restoring a backup (secrets omitted) keeps them too
  const std::string backup = st.toJson(SettingsJson::Backup);
  TEST_ASSERT_TRUE(st.restore(backup.data(), backup.size()).ok);
  TEST_ASSERT_EQUAL_STRING("hunter2", st.get().pagePassword.c_str());
  // replace, then clear
  TEST_ASSERT_TRUE(postS(st, "{\"system\":{\"pagePassword\":\"new\"}}").ok);
  TEST_ASSERT_EQUAL_STRING("new", st.get().pagePassword.c_str());
  // BOOT held 5 s posts exactly this (main.cpp bootHoldClearPassword): only the password goes, the rest stays
  const std::string callBefore = st.get().call;
  const double latBefore = st.get().lat;
  const char kClear[] = "{\"system\":{\"pagePassword\":\"\"}}";
  const SettingsStore::ApplyResult cr = st.post(kClear, sizeof kClear - 1);
  TEST_ASSERT_TRUE(cr.ok && cr.changed);
  TEST_ASSERT_EQUAL_STRING("", st.get().pagePassword.c_str());
  TEST_ASSERT_EQUAL_STRING(callBefore.c_str(), st.get().call.c_str());
  TEST_ASSERT_TRUE(latBefore == st.get().lat);
  TEST_ASSERT_TRUE(st.toJson(SettingsJson::File).find("ABCD-1234") != std::string::npos);   // QRZ key kept
  TEST_ASSERT_TRUE(postS(st, "{\"system\":{\"pagePassword\":\"new\"}}").ok);
  TEST_ASSERT_TRUE(postS(st, "{\"system\":{\"pagePassword\":\"\"}}").ok);
  TEST_ASSERT_EQUAL_STRING("", st.get().pagePassword.c_str());
  m = parse(st.toJson(SettingsJson::Masked));
  TEST_ASSERT_EQUAL_STRING("", m["system"]["pagePassword"]);
  // too long (max 32) is rejected
  const char *longPw = "{\"system\":{\"pagePassword\":\"123456789012345678901234567890123\"}}";
  TEST_ASSERT_FALSE(st.post(longPw, strlen(longPw)).ok);
}

static void test_settings_post_is_all_or_nothing() {
  SettingsStore st;
  const std::string before = st.toJson(SettingsJson::File);
  const char *json = "{\"station\":{\"call\":\"K1ABC\",\"clock24\":\"yes\"},\"display\":{\"theme\":\"green\"}}";
  const SettingsStore::ApplyResult r = st.post(json, strlen(json));
  TEST_ASSERT_FALSE(r.ok);
  TEST_ASSERT_FALSE(r.changed);
  TEST_ASSERT_EQUAL(1, (int)r.errors.size());
  TEST_ASSERT_EQUAL_STRING("station.clock24", r.errors[0].key.c_str());
  TEST_ASSERT_EQUAL_STRING(before.c_str(), st.toJson(SettingsJson::File).c_str());   // nothing applied
  // body errors
  TEST_ASSERT_FALSE(postS(st, "[]").ok);
  TEST_ASSERT_EQUAL_STRING("", postS(st, "[]").errors[0].key.c_str());
  TEST_ASSERT_FALSE(postS(st, "{oops").ok);
  TEST_ASSERT_FALSE(postS(st, "{\"station\":5}").ok);
  TEST_ASSERT_EQUAL_STRING(before.c_str(), st.toJson(SettingsJson::File).c_str());
  // a good post applies and reports a change; the same post again changes nothing
  const SettingsStore::ApplyResult ok = postS(st, "{\"display\":{\"theme\":\"green\"}}");
  TEST_ASSERT_TRUE(ok.ok);
  TEST_ASSERT_TRUE(ok.changed);
  TEST_ASSERT_FALSE(postS(st, "{\"display\":{\"theme\":\"green\"}}").changed);
  TEST_ASSERT_TRUE(st.get().theme == Theme::Green);
  // "v" is ignored
  postS(st, "{\"v\":99}");
  TEST_ASSERT_EQUAL(SETTINGS_VERSION, parse(st.toJson(SettingsJson::File))["v"].as<int>());
}

static void test_settings_restore_applies_valid_keys() {
  SettingsStore st;
  const char *json = "{\"station\":{\"call\":\"K1ABC\",\"clock24\":\"yes\"},\"display\":{\"theme\":\"green\"}}";
  const SettingsStore::ApplyResult r = st.restore(json, strlen(json));
  TEST_ASSERT_FALSE(r.ok);
  TEST_ASSERT_TRUE(r.changed);
  TEST_ASSERT_TRUE(hasError(r.errors, "station.clock24"));
  TEST_ASSERT_EQUAL_STRING("K1ABC", st.get().call.c_str());
  TEST_ASSERT_TRUE(st.get().theme == Theme::Green);
  TEST_ASSERT_FALSE(st.get().clock24);   // the bad key keeps its current value
  postS(st, "{\"station\":{\"clock24\":true}}");
  restoreS(st, "{\"station\":{\"clock24\":7}}");
  TEST_ASSERT_TRUE(st.get().clock24);    // current, not the default
}

static void test_settings_ranges_cap_and_case() {
  SettingsStore st;
  // brightness above the cap is clamped silently (no error); range is still 1..255
  SettingsStore::ApplyResult r = postS(st, "{\"display\":{\"brightDay\":200}}");
  TEST_ASSERT_TRUE(r.ok);
  TEST_ASSERT_EQUAL(0, (int)r.errors.size());
  TEST_ASSERT_EQUAL(BRIGHTNESS_CAP, st.get().brightDay);
  TEST_ASSERT_EQUAL(BRIGHTNESS_CAP, parse(st.toJson(SettingsJson::File))["display"]["brightDay"].as<int>());
  TEST_ASSERT_FALSE(postS(st, "{\"display\":{\"brightDay\":256}}").ok);
  TEST_ASSERT_FALSE(postS(st, "{\"display\":{\"brightDay\":0}}").ok);
  TEST_ASSERT_FALSE(postS(st, "{\"display\":{\"brightDay\":50.5}}").ok);
  TEST_ASSERT_FALSE(postS(st, "{\"display\":{\"brightDay\":true}}").ok);
  // night may not exceed day (maxKey)
  r = postS(st, "{\"display\":{\"brightDay\":30,\"brightNight\":40}}");
  TEST_ASSERT_FALSE(r.ok);
  TEST_ASSERT_TRUE(hasError(r.errors, "display.brightNight"));
  TEST_ASSERT_TRUE(postS(st, "{\"display\":{\"brightDay\":30,\"brightNight\":30}}").ok);
  TEST_ASSERT_FALSE(postS(st, "{\"display\":{\"brightDay\":20}}").ok);   // would put night (30) above day
  // case normalisation from the schema: call upper, hostname lower, prevCalls upper
  TEST_ASSERT_TRUE(postS(st, "{\"station\":{\"call\":\"k2abc\",\"hostname\":\"Shack-1\",\"prevCalls\":[\"wn2mxl\"]}}").ok);
  TEST_ASSERT_EQUAL_STRING("K2ABC", st.get().call.c_str());
  TEST_ASSERT_EQUAL_STRING("shack-1", st.get().hostname.c_str());
  TEST_ASSERT_EQUAL_STRING("WN2MXL", st.get().prevCalls[0].c_str());
  // call: 3..10 chars, A-Z 0-9 /
  for (const char *bad : {"{\"station\":{\"call\":\"W2\"}}", "{\"station\":{\"call\":\"W2MXL-1\"}}",
                          "{\"station\":{\"call\":\"ABCDEFGHIJK\"}}", "{\"station\":{\"call\":5}}",
                          "{\"station\":{\"grid\":\"FN3\"}}", "{\"station\":{\"grid\":\"FN31p\"}}",
                          "{\"station\":{\"hostname\":\"\"}}", "{\"station\":{\"hostname\":\"a_b\"}}",
                          "{\"station\":{\"prevCalls\":[\"A\"]}}",
                          "{\"station\":{\"prevCalls\":[\"AA1A\",\"AA1B\",\"AA1C\",\"AA1D\",\"AA1E\",\"AA1F\",\"AA1G\"]}}",
                          "{\"station\":{\"name\":\"1234567890123456789012345\"}}", "{\"station\":{\"bigTime\":\"gmt\"}}",
                          "{\"display\":{\"customText\":[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\"]}}"})
    TEST_ASSERT_FALSE_MESSAGE(st.post(bad, strlen(bad)).ok, bad);
  TEST_ASSERT_TRUE(postS(st, "{\"station\":{\"call\":\"VP2E/W2MXL\",\"grid\":\"\"}}").ok);
  TEST_ASSERT_TRUE(postS(st, "{\"station\":{\"name\":\"Bob \xC3\xA9\"}}").ok);   // non-ASCII counts as one char
}

static void test_settings_screens() {
  SettingsStore st;
  // errors carry the index in the posted list
  const char *bad = "{\"screens\":[{\"id\":\"clock\",\"dwell\":20},{\"id\":\"boot\",\"dwell\":2,\"enabled\":\"on\"}]}";
  SettingsStore::ApplyResult r = st.post(bad, strlen(bad));
  TEST_ASSERT_FALSE(r.ok);
  TEST_ASSERT_TRUE(hasError(r.errors, "screens[1].dwell"));
  TEST_ASSERT_TRUE(hasError(r.errors, "screens[1].enabled"));
  TEST_ASSERT_FALSE(postS(st, "{\"screens\":{}}").ok);
  TEST_ASSERT_TRUE(hasError(postS(st, "{\"screens\":[{\"dwell\":5}]}").errors, "screens[0].id"));
  TEST_ASSERT_TRUE(hasError(postS(st, "{\"screens\":[{\"id\":\"clock\"},{\"id\":\"clock\"}]}").errors, "screens[1].id"));
  TEST_ASSERT_TRUE(hasError(postS(st, "{\"screens\":[{\"id\":\"clock\",\"order\":1.5}]}").errors, "screens[0].order"));
  // a partial list merges by id; other screens keep their settings
  TEST_ASSERT_TRUE(postS(st, "{\"screens\":[{\"id\":\"boot\",\"enabled\":true,\"dwell\":10}]}").ok);
  TEST_ASSERT_TRUE(st.get().screen("boot")->enabled);
  TEST_ASSERT_EQUAL(10, st.get().screen("boot")->dwell);
  TEST_ASSERT_EQUAL(20, st.get().screen("clock")->dwell);
  TEST_ASSERT_TRUE(postS(st, "{\"screens\":[{\"id\":\"clock\",\"dwell\":30}]}").ok);
  TEST_ASSERT_TRUE(st.get().screen("boot")->enabled);
  TEST_ASSERT_EQUAL(10, st.get().screen("boot")->dwell);
  TEST_ASSERT_EQUAL(30, st.get().screen("clock")->dwell);
  // the list is kept sorted by order
  TEST_ASSERT_TRUE(postS(st, "{\"screens\":[{\"id\":\"clock\",\"order\":99},{\"id\":\"boot\",\"order\":-1}]}").ok);
  TEST_ASSERT_EQUAL_STRING("boot", st.get().screens[0].id.c_str());
  TEST_ASSERT_EQUAL_STRING("clock", st.get().screens.back().id.c_str());
  // the whole list the setup page sends (all rows) works
  const char *full = "{\"screens\":[{\"id\":\"clock\",\"enabled\":true,\"order\":0,\"dwell\":20,\"options\":{}},"
                     "{\"id\":\"boot\",\"enabled\":false,\"order\":1,\"dwell\":8,\"options\":{}},"
                     "{\"id\":\"test\",\"enabled\":false,\"order\":2,\"dwell\":8,\"options\":{}}]}";
  TEST_ASSERT_TRUE(st.post(full, strlen(full)).ok);
  size_t nReg;
  allScreens(nReg);
  TEST_ASSERT_EQUAL((int)nReg, (int)st.get().screens.size());
  // load: missing screens array / broken entries fall back
  SettingsStore st2;
  const char *file = "{\"v\":1,\"screens\":[{\"id\":\"clock\",\"dwell\":500,\"enabled\":true,\"order\":0,\"options\":{}}]}";
  const SettingsStore::LoadResult lr = st2.load(file, strlen(file));
  TEST_ASSERT_TRUE(hasError(lr.errors, "screens[0].dwell"));
  TEST_ASSERT_EQUAL(20, st2.get().screen("clock")->dwell);
  TEST_ASSERT_NOT_NULL(st2.get().screen("boot"));
  TEST_ASSERT_FALSE(st2.get().screen("boot")->enabled);
}

static int g_migrationLog[8];
static int g_migrationCount = 0;
static void mig0(JsonObject r) { g_migrationLog[g_migrationCount++] = 0; r["m0"] = true; }
static void mig1(JsonObject r) { g_migrationLog[g_migrationCount++] = 1; r["m1"] = r["m0"].as<bool>(); }
static void mig2(JsonObject) { g_migrationLog[g_migrationCount++] = 2; }

static void test_settings_migrate() {
  const SettingsMigration steps[] = {{2, mig2}, {0, mig0}, {1, mig1}};
  JsonDocument d;
  deserializeJson(d, "{\"station\":{}}");   // no "v": version 0
  g_migrationCount = 0;
  TEST_ASSERT_TRUE(migrateSettings(d, steps, 3, 3));
  TEST_ASSERT_EQUAL(3, g_migrationCount);
  TEST_ASSERT_EQUAL(0, g_migrationLog[0]);   // in version order, whatever the table order
  TEST_ASSERT_EQUAL(1, g_migrationLog[1]);
  TEST_ASSERT_EQUAL(2, g_migrationLog[2]);
  TEST_ASSERT_TRUE(d["m1"].as<bool>());
  TEST_ASSERT_EQUAL(3, d["v"].as<int>());
  // from the middle
  deserializeJson(d, "{\"v\":2}");
  g_migrationCount = 0;
  migrateSettings(d, steps, 3, 3);
  TEST_ASSERT_EQUAL(1, g_migrationCount);
  // current or newer: nothing runs, a newer v is kept
  deserializeJson(d, "{\"v\":5,\"newThing\":1}");
  g_migrationCount = 0;
  TEST_ASSERT_FALSE(migrateSettings(d, steps, 3, 3));
  TEST_ASSERT_EQUAL(0, g_migrationCount);
  TEST_ASSERT_EQUAL(5, d["v"].as<int>());
  // the real store: an unversioned file is migrated and stamped; a newer one keeps its v and unknown keys
  SettingsStore st;
  SettingsStore::LoadResult r = loadS(st, "{\"station\":{\"call\":\"K1ABC\"}}");
  TEST_ASSERT_TRUE(r.migrated);
  TEST_ASSERT_TRUE(r.needsSave);
  TEST_ASSERT_EQUAL_STRING("K1ABC", st.get().call.c_str());
  TEST_ASSERT_EQUAL(SETTINGS_VERSION, parse(st.toJson(SettingsJson::File))["v"].as<int>());
  r = loadS(st, "{\"v\":7,\"station\":{\"call\":\"K1ABC\",\"newKey\":1}}");
  TEST_ASSERT_FALSE(r.migrated);
  JsonDocument f = parse(st.toJson(SettingsJson::File));
  TEST_ASSERT_EQUAL(7, f["v"].as<int>());
  TEST_ASSERT_EQUAL(1, f["station"]["newKey"].as<int>());
}

// v1 -> v2: alerts.chimeNightMute (on = silent at night) became display.quietAlerts ("show" / "chime"); v3 -> v4: the
// quiet hours became the silent hours for chimes (alerts.silentStart / silentEnd), and quietAlerts "chime" (chimes at
// night) means silent hours off (end = start). A backup restored later means the same; keys in alerts win.
static void test_settings_migrate_chime_night_mute() {
  struct {
    const char *file;
    int start, end;   // minutes; start == end = off
  } cases[] = {{"{\"v\":1,\"alerts\":{\"chimeNightMute\":false,\"volume\":30}}", 22 * 60, 22 * 60},
               {"{\"v\":1,\"alerts\":{\"chimeNightMute\":true}}", 22 * 60, 7 * 60},
               {"{\"v\":1,\"alerts\":{\"volume\":30}}", 22 * 60, 7 * 60},
               {"{\"v\":1,\"alerts\":{\"chimeNightMute\":false},\"display\":{\"quietAlerts\":\"mute\"}}", 22 * 60, 7 * 60},
               {"{\"v\":3,\"display\":{\"quietStart\":\"23:15\",\"quietEnd\":\"06:30\",\"quietAlerts\":\"show\"}}", 23 * 60 + 15, 6 * 60 + 30},
               {"{\"v\":3,\"display\":{\"quietStart\":\"23:15\",\"quietEnd\":\"06:30\",\"quietAlerts\":\"mute\"}}", 23 * 60 + 15, 6 * 60 + 30},
               {"{\"v\":3,\"display\":{\"quietStart\":\"23:15\",\"quietEnd\":\"06:30\",\"quietAlerts\":\"chime\"}}", 23 * 60 + 15, 23 * 60 + 15},
               {"{\"v\":3,\"display\":{\"quietStart\":\"21:00\"},\"alerts\":{\"silentStart\":\"20:00\"}}", 20 * 60, 7 * 60}};
  for (const auto &c : cases) {
    SettingsStore st;
    const SettingsStore::LoadResult r = loadS(st, c.file);
    TEST_ASSERT_TRUE_MESSAGE(r.migrated && r.needsSave && r.errors.empty(), c.file);
    TEST_ASSERT_EQUAL_MESSAGE(c.start, st.get().silentStartMin, c.file);
    TEST_ASSERT_EQUAL_MESSAGE(c.end, st.get().silentEndMin, c.file);
    JsonDocument f = parse(st.toJson(SettingsJson::File));
    TEST_ASSERT_EQUAL(SETTINGS_VERSION, f["v"].as<int>());
    TEST_ASSERT_FALSE_MESSAGE(f["alerts"]["chimeNightMute"].is<bool>(), c.file);   // the old keys are gone
    for (const char *k : {"quietStart", "quietEnd", "quietAlerts"}) TEST_ASSERT_TRUE_MESSAGE(f["display"][k].isNull(), k);
  }
  SettingsStore st;
  TEST_ASSERT_TRUE(st.restore("{\"alerts\":{\"chimeNightMute\":false}}", 35).ok);
  TEST_ASSERT_EQUAL(st.get().silentStartMin, st.get().silentEndMin);
  TEST_ASSERT_FALSE(parse(st.toJson(SettingsJson::File))["alerts"]["chimeNightMute"].is<bool>());
  // an old page or v3 backup posting the quiet-hours keys
  TEST_ASSERT_TRUE(postS(st, "{\"display\":{\"quietStart\":\"21:30\",\"quietEnd\":\"06:00\",\"quietAlerts\":\"show\"}}").ok);
  TEST_ASSERT_EQUAL(21 * 60 + 30, st.get().silentStartMin);
  TEST_ASSERT_EQUAL(6 * 60, st.get().silentEndMin);
  TEST_ASSERT_TRUE(postS(st, "{\"display\":{\"quietAlerts\":\"chime\"}}").ok);   // keeps the start, turns them off
  TEST_ASSERT_EQUAL(21 * 60 + 30, st.get().silentStartMin);
  TEST_ASSERT_EQUAL(21 * 60 + 30, st.get().silentEndMin);
  TEST_ASSERT_TRUE(parse(st.toJson(SettingsJson::File))["display"]["quietAlerts"].isNull());
  TEST_ASSERT_FALSE(postS(st, "{\"alerts\":{\"silentStart\":\"25:00\"}}").ok);
}

// ---- Phase 4 settings: logbook, spots, nets, contests, chimes
static void test_p4_defaults() {
  const Settings s = SettingsStore().get();
  TEST_ASSERT_EQUAL_STRING("manual", s.logbookSource.c_str());
  TEST_ASSERT_EQUAL(0, s.startTotal);
  TEST_ASSERT_EQUAL(0, s.startConfirmed);
  TEST_ASSERT_EQUAL(10000, s.milestone);
  TEST_ASSERT_TRUE(s.showConfirmed);
  TEST_ASSERT_TRUE(s.countWsjtx);
  TEST_ASSERT_FALSE(s.potaEnabled || s.dxEnabled);   // off when new (2026-12-20)
  TEST_ASSERT_FALSE(s.hideRbn);
  TEST_ASSERT_EQUAL(7, (int)s.spotBands.size());
  TEST_ASSERT_EQUAL(40, s.spotBands[0]);
  TEST_ASSERT_EQUAL(10, s.spotBands[6]);
  TEST_ASSERT_TRUE(s.spotModeCw && s.spotModeSsb && s.spotModeData);
  TEST_ASSERT_TRUE(s.potaWatch.empty() && s.watchCalls.empty() && s.dxWatchDxcc.empty());
  TEST_ASSERT_EQUAL(15, s.maxSpotAgeMin);
  TEST_ASSERT_TRUE(s.nets.empty());
  TEST_ASSERT_EQUAL(5, s.netAlertMin);
  TEST_ASSERT_TRUE(s.contestsBuiltin);
  TEST_ASSERT_TRUE(s.ownContests.empty());
  TEST_ASSERT_TRUE(s.chime);
  TEST_ASSERT_EQUAL(50, s.volume);
  TEST_ASSERT_FALSE(s.chimeCalling);   // off when new (2026-12-20)
  TEST_ASSERT_TRUE(s.chimeWatch && s.chimeNet && s.chimeSevere && s.chimeMilestone);
  JsonDocument d = parse(SettingsStore().toJson(SettingsJson::File));
  for (const char *p : {"logbook", "spots", "nets", "contests"}) TEST_ASSERT_TRUE_MESSAGE(d[p].is<JsonObject>(), p);
  TEST_ASSERT_TRUE(d["nets"]["list"].is<JsonArray>());
  TEST_ASSERT_TRUE(d["contests"]["own"].is<JsonArray>());
}

static void test_p4_old_file_loads_with_defaults() {
  // a file from before these sections existed: loads, new keys come in as defaults, the old values stay
  SettingsStore st;
  const SettingsStore::LoadResult r =
      loadS(st, "{\"v\":1,\"station\":{\"call\":\"K1ABC\"},\"alerts\":{\"kThreshold\":6},\"wsjtx\":{\"port\":2240}}");
  TEST_ASSERT_FALSE(r.parseError);
  TEST_ASSERT_TRUE(r.errors.empty());
  TEST_ASSERT_TRUE(r.needsSave);   // the new defaults are written back
  TEST_ASSERT_EQUAL_STRING("K1ABC", st.get().call.c_str());
  TEST_ASSERT_EQUAL(6, st.get().kThreshold);
  TEST_ASSERT_EQUAL(2240, st.get().wsjtxPort);
  TEST_ASSERT_EQUAL(10000, st.get().milestone);
  TEST_ASSERT_EQUAL(7, (int)st.get().spotBands.size());
  TEST_ASSERT_EQUAL(50, st.get().volume);
  TEST_ASSERT_TRUE(st.get().chimeNet);
}

static void test_p4_logbook() {
  const Settings s = settingsWith("{\"logbook\":{\"startTotal\":8123,\"startConfirmed\":4000,\"milestone\":9000,\"showConfirmed\":false,\"countWsjtx\":false}}");
  TEST_ASSERT_EQUAL(8123, s.startTotal);
  TEST_ASSERT_EQUAL(4000, s.startConfirmed);
  TEST_ASSERT_EQUAL(9000, s.milestone);
  TEST_ASSERT_FALSE(s.showConfirmed);
  TEST_ASSERT_FALSE(s.countWsjtx);
  for (const char *bad : {"{\"logbook\":{\"startTotal\":-1}}", "{\"logbook\":{\"startTotal\":1000000}}", "{\"logbook\":{\"startTotal\":\"9\"}}",
                          "{\"logbook\":{\"startConfirmed\":1000000}}", "{\"logbook\":{\"milestone\":99}}", "{\"logbook\":{\"milestone\":1000001}}",
                          "{\"logbook\":{\"source\":\"qrz\"}}", "{\"logbook\":{\"source\":\"nope\"}}", "{\"logbook\":{\"showConfirmed\":1}}",
                          "{\"logbook\":{\"countWsjtx\":\"yes\"}}"}) {
    SettingsStore st;
    TEST_ASSERT_FALSE_MESSAGE(postS(st, bad).ok, bad);   // a post with a bad value applies nothing
    SettingsStore ld;   // loading the same bad value falls back to the default for that key
    TEST_ASSERT_FALSE_MESSAGE(loadS(ld, bad).errors.empty(), bad);
    TEST_ASSERT_EQUAL_MESSAGE(0, ld.get().startTotal, bad);
    TEST_ASSERT_EQUAL_MESSAGE(0, ld.get().startConfirmed, bad);
    TEST_ASSERT_EQUAL_MESSAGE(10000, ld.get().milestone, bad);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("manual", ld.get().logbookSource.c_str(), bad);
    TEST_ASSERT_TRUE_MESSAGE(ld.get().showConfirmed && ld.get().countWsjtx, bad);
  }
  TEST_ASSERT_EQUAL(999999, settingsWith("{\"logbook\":{\"startTotal\":999999}}").startTotal);
  TEST_ASSERT_EQUAL(100, settingsWith("{\"logbook\":{\"milestone\":100}}").milestone);
  TEST_ASSERT_EQUAL(1000000, settingsWith("{\"logbook\":{\"milestone\":1000000}}").milestone);
}

static void test_p4_qrz_key_is_a_secret() {
  SettingsStore st;
  TEST_ASSERT_TRUE(postS(st, "{\"logbook\":{\"qrzKey\":\"ABCD-1234\"}}").ok);
  TEST_ASSERT_EQUAL_STRING("ABCD-1234", st.get().qrzKey.c_str());
  TEST_ASSERT_EQUAL_STRING("set", parse(st.toJson(SettingsJson::Masked))["logbook"]["qrzKey"]);
  TEST_ASSERT_TRUE(parse(st.toJson(SettingsJson::Backup))["logbook"]["qrzKey"].isNull());
  // posting the masked "set" back keeps the key; "" clears it
  TEST_ASSERT_TRUE(postS(st, "{\"logbook\":{\"qrzKey\":\"set\",\"startTotal\":5}}").ok);
  TEST_ASSERT_EQUAL_STRING("ABCD-1234", st.get().qrzKey.c_str());
  TEST_ASSERT_EQUAL(5, st.get().startTotal);
  TEST_ASSERT_FALSE(postS(st, "{\"logbook\":{\"qrzKey\":123}}").ok);
  TEST_ASSERT_TRUE(postS(st, "{\"logbook\":{\"qrzKey\":\"\"}}").ok);
  TEST_ASSERT_EQUAL_STRING("", st.get().qrzKey.c_str());
  TEST_ASSERT_EQUAL_STRING("", parse(st.toJson(SettingsJson::Masked))["logbook"]["qrzKey"]);
}

// v4 -> v5: one call list. DX and POTA call lists join wsjtx.watchCalls (no duplicates, at most 30); parks stay.
static void test_settings_migrate_watch_lists() {
  SettingsStore st;
  const char *v4 = "{\"v\":4,\"wsjtx\":{\"watchCalls\":[\"K1ABC\",\"VP8PJ\"]},\"spots\":{\"potaWatch\":[\"US-0660\",\"n1abc\","
                   "\"K-0001\"],\"dxWatchCalls\":[\"vp8pj\",\"3Y0K\"],\"dxWatchDxcc\":[\"JA\"]}}";
  const SettingsStore::LoadResult r = loadS(st, v4);
  TEST_ASSERT_TRUE(r.migrated && r.needsSave && r.errors.empty());
  const Settings &s = st.get();
  const char *want[] = {"K1ABC", "VP8PJ", "3Y0K", "N1ABC"};
  TEST_ASSERT_EQUAL(4, (int)s.watchCalls.size());
  for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL_STRING(want[i], s.watchCalls[i].c_str());
  TEST_ASSERT_EQUAL(2, (int)s.potaWatch.size());
  TEST_ASSERT_EQUAL_STRING("US-0660", s.potaWatch[0].c_str());
  TEST_ASSERT_EQUAL_STRING("K-0001", s.potaWatch[1].c_str());
  TEST_ASSERT_EQUAL_STRING("JA", s.dxWatchDxcc[0].c_str());
  JsonDocument f = parse(st.toJson(SettingsJson::File));
  TEST_ASSERT_EQUAL(5, f["v"].as<int>());
  TEST_ASSERT_TRUE(f["spots"]["dxWatchCalls"].isNull());
  // 20 + 20 + 20 calls: the first 30 are kept (WSJT-X, then DX, then POTA)
  std::string many = "{\"v\":4,\"wsjtx\":{\"watchCalls\":[";
  for (int i = 0; i < 20; i++) many += (i ? ",\"W" : "\"W") + std::to_string(i) + "AA\"";
  many += "]},\"spots\":{\"dxWatchCalls\":[";
  for (int i = 0; i < 20; i++) many += (i ? ",\"K" : "\"K") + std::to_string(i) + "BB\"";
  many += "],\"potaWatch\":[";
  for (int i = 0; i < 20; i++) many += (i ? ",\"N" : "\"N") + std::to_string(i) + "CC\"";
  many += "]}}";
  SettingsStore m;
  TEST_ASSERT_TRUE(loadS(m, many.c_str()).errors.empty());
  TEST_ASSERT_EQUAL(30, (int)m.get().watchCalls.size());
  TEST_ASSERT_EQUAL_STRING("K9BB", m.get().watchCalls[29].c_str());
  TEST_ASSERT_TRUE(m.get().potaWatch.empty());
  // an old page posting the DX list adds to the current list
  SettingsStore p;
  TEST_ASSERT_TRUE(postS(p, "{\"wsjtx\":{\"watchCalls\":[\"K1ABC\"]}}").ok);
  TEST_ASSERT_TRUE(postS(p, "{\"spots\":{\"dxWatchCalls\":[\"3Y0K\"]}}").ok);
  TEST_ASSERT_EQUAL(2, (int)p.get().watchCalls.size());
  TEST_ASSERT_EQUAL_STRING("3Y0K", p.get().watchCalls[1].c_str());
  // a call in the parks list is refused now (the page only takes parks)
  SettingsStore q;
  TEST_ASSERT_FALSE(loadS(q, "{\"v\":5,\"spots\":{\"potaWatch\":[\"N1ABC\"]}}").errors.empty());
}

static void test_p4_spots() {
  const Settings s = settingsWith(
      "{\"spots\":{\"potaEnabled\":false,\"dxEnabled\":false,\"bands\":[\"20\",\"6\",\"160\",\"20\"],\"modes\":[\"CW\"],"
      "\"potaWatch\":[\"us-1234\",\"w1aw\",\"K-0001\"],\"dxWatchCalls\":[\"vp8dx\"],\"dxWatchDxcc\":[\"ja\",\"VP8\"],"
      "\"maxSpotAgeMin\":60,\"hideRbn\":true}}");
  TEST_ASSERT_FALSE(s.potaEnabled);
  TEST_ASSERT_FALSE(s.dxEnabled);
  TEST_ASSERT_EQUAL(3, (int)s.spotBands.size());   // the repeated 20 is dropped
  TEST_ASSERT_EQUAL(20, s.spotBands[0]);
  TEST_ASSERT_EQUAL(6, s.spotBands[1]);
  TEST_ASSERT_EQUAL(160, s.spotBands[2]);
  TEST_ASSERT_TRUE(s.spotModeCw);
  TEST_ASSERT_FALSE(s.spotModeSsb || s.spotModeData);
  // an old page's call lists join Stations to watch (v5): DX calls, then the POTA calls; parks stay
  TEST_ASSERT_EQUAL(2, (int)s.potaWatch.size());
  TEST_ASSERT_EQUAL_STRING("US-1234", s.potaWatch[0].c_str());   // upper-cased
  TEST_ASSERT_EQUAL_STRING("K-0001", s.potaWatch[1].c_str());
  TEST_ASSERT_EQUAL(2, (int)s.watchCalls.size());
  TEST_ASSERT_EQUAL_STRING("VP8DX", s.watchCalls[0].c_str());
  TEST_ASSERT_EQUAL_STRING("W1AW", s.watchCalls[1].c_str());
  TEST_ASSERT_EQUAL_STRING("JA", s.dxWatchDxcc[0].c_str());
  TEST_ASSERT_EQUAL(60, s.maxSpotAgeMin);
  TEST_ASSERT_TRUE(s.hideRbn);
  TEST_ASSERT_EQUAL(5, settingsWith("{\"spots\":{\"maxSpotAgeMin\":5}}").maxSpotAgeMin);
  TEST_ASSERT_TRUE(settingsWith("{\"spots\":{\"bands\":[],\"modes\":[]}}").spotBands.empty());   // none selected is allowed
  for (const char *bad : {"{\"spots\":{\"bands\":[\"25\"]}}", "{\"spots\":{\"bands\":[40]}}", "{\"spots\":{\"bands\":\"40\"}}",
                          "{\"spots\":{\"modes\":[\"FM\"]}}", "{\"spots\":{\"potaWatch\":[\"US 1234\"]}}", "{\"spots\":{\"potaWatch\":[\"US-12\"]}}",
                          "{\"spots\":{\"potaWatch\":[\"US-1\"]}}", "{\"wsjtx\":{\"watchCalls\":[\"X\"]}}", "{\"spots\":{\"dxWatchDxcc\":[\"TOOLONG\"]}}",
                          "{\"spots\":{\"dxWatchDxcc\":[\"J-A\"]}}", "{\"spots\":{\"maxSpotAgeMin\":4}}", "{\"spots\":{\"maxSpotAgeMin\":61}}",
                          "{\"spots\":{\"hideRbn\":\"no\"}}", "{\"spots\":{\"potaEnabled\":0}}"}) {
    SettingsStore st;
    TEST_ASSERT_FALSE_MESSAGE(postS(st, bad).ok, bad);
    SettingsStore ld;
    TEST_ASSERT_FALSE_MESSAGE(loadS(ld, bad).errors.empty(), bad);
    const Settings &d = ld.get();   // the bad key is back at its default
    TEST_ASSERT_EQUAL_MESSAGE(7, (int)d.spotBands.size(), bad);
    TEST_ASSERT_TRUE_MESSAGE(d.spotModeCw && d.spotModeSsb && d.spotModeData, bad);
    TEST_ASSERT_TRUE_MESSAGE(d.potaWatch.empty() && d.watchCalls.empty() && d.dxWatchDxcc.empty(), bad);
    TEST_ASSERT_EQUAL_MESSAGE(15, d.maxSpotAgeMin, bad);
    TEST_ASSERT_TRUE_MESSAGE(!d.potaEnabled && !d.hideRbn, bad);
  }
  std::string many = "{\"spots\":{\"potaWatch\":[";
  for (int i = 0; i < 21; i++) many += (i ? ",\"US-1234\"" : "\"US-1234\"");
  many += "]}}";
  SettingsStore st;
  TEST_ASSERT_FALSE(postS(st, many.c_str()).ok);
}

static void test_p4_nets() {
  const Settings s = settingsWith(
      "{\"nets\":{\"alertMin\":10,\"list\":["
      "{\"name\":\"Club net\",\"day\":\"wed\",\"time\":\"20:30\",\"freq\":\"146.940\",\"offset\":\"-\",\"tone\":\"100.0\",\"junk\":1},"
      "{\"name\":\"Sunday 80\",\"day\":\"sun\",\"time\":\"08:00\",\"freq\":\"3.950\"}]}}");
  TEST_ASSERT_EQUAL(10, s.netAlertMin);
  TEST_ASSERT_EQUAL(2, (int)s.nets.size());
  TEST_ASSERT_EQUAL_STRING("Club net", s.nets[0].name.c_str());
  TEST_ASSERT_EQUAL_STRING("wed", s.nets[0].day.c_str());
  TEST_ASSERT_EQUAL(20 * 60 + 30, s.nets[0].timeMin);
  TEST_ASSERT_EQUAL_STRING("146.940", s.nets[0].freq.c_str());
  TEST_ASSERT_EQUAL_STRING("-", s.nets[0].offset.c_str());
  TEST_ASSERT_EQUAL_STRING("100.0", s.nets[0].tone.c_str());
  TEST_ASSERT_EQUAL_STRING("none", s.nets[1].offset.c_str());   // missing optional columns take their defaults
  TEST_ASSERT_EQUAL_STRING("", s.nets[1].tone.c_str());
  SettingsStore st;   // unknown row keys are dropped from the stored document
  TEST_ASSERT_TRUE(postS(st, "{\"nets\":{\"list\":[{\"name\":\"A\",\"day\":\"daily\",\"time\":\"07:00\",\"freq\":\"7.2\",\"junk\":1}]}}").ok);
  TEST_ASSERT_TRUE(parse(st.toJson(SettingsJson::File))["nets"]["list"][0]["junk"].isNull());
  TEST_ASSERT_TRUE(postS(st, "{\"nets\":{\"list\":[]}}").ok);   // a posted list replaces the old one
  TEST_ASSERT_TRUE(st.get().nets.empty());
  TEST_ASSERT_EQUAL(0, settingsWith("{\"nets\":{\"alertMin\":0}}").netAlertMin);
  TEST_ASSERT_EQUAL(30, settingsWith("{\"nets\":{\"alertMin\":30}}").netAlertMin);
  const char *ok = "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950\"}";
  const char *badRows[] = {
      "{\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950\"}",                                            // no name
      "{\"name\":\"\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950\"}",                               // empty name
      "{\"name\":\"This name is far too long\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950\"}",    // over 16
      "{\"name\":\"N\",\"day\":\"funday\",\"time\":\"19:00\",\"freq\":\"3.950\"}",                           // day
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"25:00\",\"freq\":\"3.950\"}",                              // time
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"7pm\",\"freq\":\"3.950\"}",
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"19:00\"}",                                                  // no freq
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3,950\"}",                              // freq
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950 MHz\"}",
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950\",\"offset\":\"x\"}",             // offset
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950\",\"tone\":\"100\"}",             // tone
      "{\"name\":\"N\",\"day\":\"mon\",\"time\":\"19:00\",\"freq\":\"3.950\",\"tone\":\"abc\"}",
      "\"just text\"", "42"};
  for (const char *row : badRows) {
    const std::string body = std::string("{\"nets\":{\"list\":[") + ok + "," + row + "]}}";
    SettingsStore p;
    const SettingsStore::ApplyResult r = postS(p, body.c_str());
    TEST_ASSERT_FALSE_MESSAGE(r.ok, row);
    TEST_ASSERT_TRUE_MESSAGE(hasError(r.errors, "nets.list"), row);
    TEST_ASSERT_TRUE_MESSAGE(p.get().nets.empty(), row);   // nothing applied
    SettingsStore ld;   // a bad list in a stored file falls back to the default (empty) list
    TEST_ASSERT_FALSE_MESSAGE(loadS(ld, body.c_str()).errors.empty(), row);
    TEST_ASSERT_TRUE_MESSAGE(ld.get().nets.empty(), row);
  }
  SettingsStore e;   // the row number is in the message
  const SettingsStore::ApplyResult r = postS(e, (std::string("{\"nets\":{\"list\":[") + ok + "," + badRows[3] + "]}}").c_str());
  TEST_ASSERT_TRUE(r.errors[0].msg.find("row 2") != std::string::npos);
  TEST_ASSERT_FALSE(postS(e, "{\"nets\":{\"list\":{}}}").ok);
  std::string nine = "{\"nets\":{\"list\":[";
  for (int i = 0; i < 9; i++) nine += std::string(i ? "," : "") + ok;
  nine += "]}}";
  TEST_ASSERT_FALSE(postS(e, nine.c_str()).ok);
  std::string eight = "{\"nets\":{\"list\":[";
  for (int i = 0; i < 8; i++) eight += std::string(i ? "," : "") + ok;
  eight += "]}}";
  TEST_ASSERT_TRUE(postS(e, eight.c_str()).ok);
  TEST_ASSERT_EQUAL(8, (int)e.get().nets.size());
  TEST_ASSERT_FALSE(postS(e, "{\"nets\":{\"alertMin\":31}}").ok);
  TEST_ASSERT_FALSE(postS(e, "{\"nets\":{\"alertMin\":-1}}").ok);
}

static void test_p4_contests() {
  const Settings s = settingsWith(
      "{\"contests\":{\"builtin\":false,\"own\":[{\"name\":\"Club sprint\",\"start\":\"2026-12-19T14:00Z\",\"end\":\"2026-12-20T14:00Z\"}]}}");
  TEST_ASSERT_FALSE(s.contestsBuiltin);
  TEST_ASSERT_EQUAL(1, (int)s.ownContests.size());
  TEST_ASSERT_EQUAL_STRING("Club sprint", s.ownContests[0].name.c_str());
  TEST_ASSERT_EQUAL_STRING("2026-12-19T14:00Z", s.ownContests[0].start.c_str());
  TEST_ASSERT_EQUAL_STRING("2026-12-20T14:00Z", s.ownContests[0].end.c_str());
  const char *badRows[] = {
      "{\"name\":\"X\",\"start\":\"2026-12-19T14:00Z\"}",                                          // no end
      "{\"name\":\"\",\"start\":\"2026-12-19T14:00Z\",\"end\":\"2026-12-20T14:00Z\"}",             // no name
      "{\"name\":\"X\",\"start\":\"2026-12-19 14:00\",\"end\":\"2026-12-20T14:00Z\"}",             // format
      "{\"name\":\"X\",\"start\":\"2026-12-19T14:00\",\"end\":\"2026-12-20T14:00Z\"}",             // no Z
      "{\"name\":\"X\",\"start\":\"2026-13-19T14:00Z\",\"end\":\"2026-12-20T14:00Z\"}",            // month
      "{\"name\":\"X\",\"start\":\"2026-02-30T14:00Z\",\"end\":\"2026-12-20T14:00Z\"}",            // day
      "{\"name\":\"X\",\"start\":\"2026-12-19T24:00Z\",\"end\":\"2026-12-20T14:00Z\"}",            // hour
      "{\"name\":\"X\",\"start\":\"2026-12-19T14:00Z\",\"end\":\"2026-12-19T14:00Z\"}",            // end == start
      "{\"name\":\"X\",\"start\":\"2026-12-20T14:00Z\",\"end\":\"2026-12-19T14:00Z\"}",            // end before start
      "{\"name\":\"This name is far too long\",\"start\":\"2026-12-19T14:00Z\",\"end\":\"2026-12-20T14:00Z\"}"};
  for (const char *row : badRows) {
    const std::string body = std::string("{\"contests\":{\"own\":[") + row + "]}}";
    SettingsStore p;
    const SettingsStore::ApplyResult r = postS(p, body.c_str());
    TEST_ASSERT_FALSE_MESSAGE(r.ok, row);
    TEST_ASSERT_TRUE_MESSAGE(hasError(r.errors, "contests.own"), row);
    SettingsStore ld;
    TEST_ASSERT_FALSE_MESSAGE(loadS(ld, body.c_str()).errors.empty(), row);
    TEST_ASSERT_TRUE_MESSAGE(ld.get().ownContests.empty(), row);
    TEST_ASSERT_TRUE_MESSAGE(ld.get().contestsBuiltin, row);
  }
  SettingsStore e;
  TEST_ASSERT_FALSE(postS(e, "{\"contests\":{\"builtin\":\"yes\"}}").ok);
  std::string nine = "{\"contests\":{\"own\":[";
  for (int i = 0; i < 9; i++) nine += std::string(i ? "," : "") + "{\"name\":\"X\",\"start\":\"2026-12-19T14:00Z\",\"end\":\"2026-12-20T14:00Z\"}";
  nine += "]}}";
  TEST_ASSERT_FALSE(postS(e, nine.c_str()).ok);
}

static void test_p4_chimes() {
  const Settings s = settingsWith(
      "{\"alerts\":{\"chime\":false,\"volume\":0,\"chimeCalling\":false,\"chimeWatch\":false,\"chimeNet\":false,\"chimeSevere\":false,\"chimeMilestone\":false}}");
  TEST_ASSERT_FALSE(s.chime);
  TEST_ASSERT_EQUAL(0, s.volume);
  TEST_ASSERT_FALSE(s.chimeCalling || s.chimeWatch || s.chimeNet || s.chimeSevere || s.chimeMilestone);
  TEST_ASSERT_EQUAL(100, settingsWith("{\"alerts\":{\"volume\":100}}").volume);
  for (const char *bad : {"{\"alerts\":{\"volume\":101}}", "{\"alerts\":{\"volume\":-1}}", "{\"alerts\":{\"volume\":\"loud\"}}",
                          "{\"alerts\":{\"chime\":\"on\"}}", "{\"alerts\":{\"chimeNet\":1}}", "{\"alerts\":{\"chimeSevere\":null}}"}) {
    SettingsStore st;
    TEST_ASSERT_FALSE_MESSAGE(postS(st, bad).ok, bad);
    SettingsStore ld;
    TEST_ASSERT_FALSE_MESSAGE(loadS(ld, bad).errors.empty(), bad);
    TEST_ASSERT_EQUAL_MESSAGE(50, ld.get().volume, bad);
    TEST_ASSERT_TRUE_MESSAGE(ld.get().chime && ld.get().chimeNet && ld.get().chimeSevere, bad);
  }
  TEST_ASSERT_EQUAL(5, SettingsStore().get().kThreshold);   // the existing alert settings are untouched
}

static void test_p4_schema_shape() {
  bool nets = false, own = false;   // tables carry their columns; every column pattern compiles
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++) {
    const SchemaKey &k = SCHEMA_KEYS[i];
    if (k.type != SType::Table) continue;
    TEST_ASSERT_TRUE(k.colCount > 0);
    TEST_ASSERT_TRUE(k.colFirst + k.colCount <= (int)COLUMN_KEY_COUNT);
    nets = nets || !strcmp(k.section, "nets");
    own = own || !strcmp(k.section, "contests");
    for (int c = 0; c < k.colCount; c++) {
      const SchemaKey &col = COLUMN_KEYS[k.colFirst + c];
      TEST_ASSERT_TRUE(col.type != SType::Table);
      if (col.pattern) TEST_ASSERT_TRUE_MESSAGE(minireValid(col.pattern), col.pattern);
    }
  }
  TEST_ASSERT_TRUE(nets && own);
}

static void test_minire() {
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++)
    if (SCHEMA_KEYS[i].pattern) TEST_ASSERT_TRUE_MESSAGE(minireValid(SCHEMA_KEYS[i].pattern), SCHEMA_KEYS[i].pattern);
  const char *grid = "^([A-Z]{2}[0-9]{2}([A-Z]{2})?)?$";
  for (const char *s : {"", "FN20", "FN20AB"}) TEST_ASSERT_TRUE_MESSAGE(minireMatch(grid, s), s);
  for (const char *s : {"FN2", "FN20A", "fn20", "FN20ABC", "1N20"}) TEST_ASSERT_FALSE_MESSAGE(minireMatch(grid, s), s);
  TEST_ASSERT_TRUE(minireMatch("^[A-Z0-9/]+$", "VP2E/W2MXL"));
  TEST_ASSERT_FALSE(minireMatch("^[A-Z0-9/]+$", "W2MXL-1"));
  TEST_ASSERT_FALSE(minireMatch("^[A-Z0-9/]+$", ""));
  TEST_ASSERT_TRUE(minireMatch("^[a-z0-9-]+$", "w2mxl-shack"));
  TEST_ASSERT_TRUE(minireMatch("b", "abc"));          // unanchored = search (JavaScript test())
  TEST_ASSERT_TRUE(minireMatch("^(ab|cd)*e$", "abcdabe"));
  TEST_ASSERT_FALSE(minireMatch("^(ab|cd)*e$", "abce"));
  TEST_ASSERT_TRUE(minireMatch("^a{2,3}$", "aaa"));
  TEST_ASSERT_FALSE(minireMatch("^a{2,3}$", "aaaa"));
  TEST_ASSERT_TRUE(minireMatch("^[^x]\\d.$", "a7z"));
  TEST_ASSERT_TRUE(minireMatch("^a.*c$", "abbbc"));
  for (const char *bad : {"(", "[a", "a{2", "*a", "a)", "a{3,1}"}) TEST_ASSERT_FALSE_MESSAGE(minireValid(bad), bad);
  TEST_ASSERT_TRUE(minireMatch("(", "anything"));   // invalid pattern never blocks a save
}

static const char *schemaPattern(const char *section, const char *key) {
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++)
    if (!strcmp(SCHEMA_KEYS[i].section, section) && !strcmp(SCHEMA_KEYS[i].key, key)) return SCHEMA_KEYS[i].pattern;
  return nullptr;
}

static void expectPattern(const char *section, const char *key, std::initializer_list<const char *> good,
                          std::initializer_list<const char *> bad) {
  const char *pat = schemaPattern(section, key);
  TEST_ASSERT_NOT_NULL_MESSAGE(pat, key);
  char msg[200];
  for (const char *s : good) {
    snprintf(msg, sizeof msg, "%s.%s should accept \"%s\"", section, key, s);
    TEST_ASSERT_TRUE_MESSAGE(minireMatch(pat, s), msg);
  }
  for (const char *s : bad) {
    snprintf(msg, sizeof msg, "%s.%s should reject \"%s\"", section, key, s);
    TEST_ASSERT_FALSE_MESSAGE(minireMatch(pat, s), msg);
  }
}

static void test_minire_schema_patterns() {
  expectPattern("station", "call", {"W2MXL", "VP2E/W2MXL", "W2MXL/P", "K1A"}, {"", "W2MXL-1", "W2 MXL", "w2mxl"});
  expectPattern("station", "grid", {"", "FN20", "FN20XR", "AA00"}, {"FN2", "FN20X", "fn20", "FN20XRA", "F120", "FN20 "});
  expectPattern("station", "hostname", {"w2mxl", "shack-board-2", "a"}, {"", "W2MXL", "shack.board", "shack board"});
  expectPattern("location", "lat", {"", "40.7128", "-40.7128", "90", "-90.000000", "0", "8", "89.999999", "07.5"},
                {"90.1", "91", "100", "-", "40.", "40.1234567", "+40", "4O.1", " 40", "--40"});
  expectPattern("location", "lon", {"", "-74.006", "180", "-180.0", "179.999999", "99", "0", "105.25"},
                {"180.5", "181", "190", "200", "-1800", "74.", "-74.0060001", "1.2.3", "74,0"});
  expectPattern("wsjtx", "addr", {"224.0.0.1", "239.255.255.255", "230.10.200.9", "224.0.0.0"},
                {"192.168.1.1", "223.0.0.1", "240.0.0.1", "224.0.0.256", "224.0.0", "224.0.0.1.1", "224.00.0.1",
                 "224.0.0.01", "224.0.0.1 ", "", "2240.0.0.1"});
  expectPattern("wsjtx", "highlightCall", {"", "K1ABC", "VE3/W2MXL"}, {"K1-ABC", "k1abc"});
  expectPattern("wsjtx", "watchDxcc", {"JA", "VP2E", "3D2C", "W"}, {"", "VP2EAB", "JA-", "ja"});
  expectPattern("wsjtx", "watchGrids", {"IL", "IL18", "RR99", "AA00"}, {"", "IL1", "SL18", "IL18AA", "il18", "I"});
}

static void test_minire_js_semantics() {
  // unanchored unless ^ / $ (RegExp.test())
  TEST_ASSERT_TRUE(minireMatch("MXL", "W2MXL"));
  TEST_ASSERT_TRUE(minireMatch("^W2", "W2MXL"));
  TEST_ASSERT_FALSE(minireMatch("^MXL", "W2MXL"));
  TEST_ASSERT_TRUE(minireMatch("MXL$", "W2MXL"));
  TEST_ASSERT_FALSE(minireMatch("W2$", "W2MXL"));
  TEST_ASSERT_TRUE(minireMatch("", "anything"));
  TEST_ASSERT_TRUE(minireMatch("", ""));
  TEST_ASSERT_TRUE(minireMatch("^$", ""));
  TEST_ASSERT_FALSE(minireMatch("^$", "x"));
  TEST_ASSERT_TRUE(minireMatch("x*", "abc"));    // empty match anywhere
  TEST_ASSERT_FALSE(minireMatch("a", nullptr));
  // alternation, top level and nested
  TEST_ASSERT_TRUE(minireMatch("^cat|dog$", "catfish"));    // | binds loosest: (^cat)|(dog$)
  TEST_ASSERT_TRUE(minireMatch("^cat|dog$", "hotdog"));
  TEST_ASSERT_FALSE(minireMatch("^cat|dog$", "dogcat"));
  TEST_ASSERT_TRUE(minireMatch("^(a|b(c|d(e|f)))+$", "abcbdebdfa"));
  TEST_ASSERT_FALSE(minireMatch("^(a|b(c|d(e|f)))+$", "abdg"));
  TEST_ASSERT_TRUE(minireMatch("^(?:ab|a)(?:bc|c)$", "abc"));    // needs the second alternative path
  TEST_ASSERT_TRUE(minireMatch("^(a|)+$", "aaa"));               // empty alternative inside a loop
  TEST_ASSERT_TRUE(minireMatch("^(a*)*b$", "aaab"));             // nested stars terminate
  TEST_ASSERT_FALSE(minireMatch("^(a*)*b$", "aaac"));
  // counted repetition
  TEST_ASSERT_TRUE(minireMatch("^a{3}$", "aaa"));
  TEST_ASSERT_FALSE(minireMatch("^a{3}$", "aa"));
  TEST_ASSERT_TRUE(minireMatch("^a{2,}$", "aaaaaaa"));
  TEST_ASSERT_FALSE(minireMatch("^a{2,}$", "a"));
  TEST_ASSERT_TRUE(minireMatch("^(ab){1,2}c$", "ababc"));
  TEST_ASSERT_FALSE(minireMatch("^(ab){1,2}c$", "abababc"));
  TEST_ASSERT_TRUE(minireMatch("^a{0}b$", "b"));
  TEST_ASSERT_TRUE(minireMatch("^x{0,2}$", ""));
  TEST_ASSERT_TRUE(minireMatch("^(a{1,2}){2}$", "aaa"));
  TEST_ASSERT_FALSE(minireMatch("^(a{1,2}){2}$", "aaaaa"));
  // classes, negation, escapes
  TEST_ASSERT_TRUE(minireMatch("^[^0-9]+$", "abc"));
  TEST_ASSERT_FALSE(minireMatch("^[^0-9]+$", "ab1"));
  TEST_ASSERT_TRUE(minireMatch("^[]a]+$", "]a]"));               // ] first in a class is literal
  TEST_ASSERT_TRUE(minireMatch("^[a\\]-]+$", "a]-"));             // escaped ] and trailing -
  TEST_ASSERT_TRUE(minireMatch("^[\\-x]$", "-"));
  TEST_ASSERT_TRUE(minireMatch("^\\.\\*\\($", ".*("));
  TEST_ASSERT_FALSE(minireMatch("^\\.$", "x"));
  TEST_ASSERT_TRUE(minireMatch("^.$", "x"));
  TEST_ASSERT_FALSE(minireMatch("^.$", "\n"));
  TEST_ASSERT_TRUE(minireMatch("^\\d{3}-\\d{4}$", "555-1212"));
  TEST_ASSERT_FALSE(minireMatch("^\\d{3}-\\d{4}$", "555-12a2"));
  // limits: too many NFA states or too deep nesting = invalid, which matches everything
  TEST_ASSERT_FALSE(minireValid("(a{100}){30}"));
  TEST_ASSERT_TRUE(minireMatch("(a{100}){30}", "b"));
  TEST_ASSERT_FALSE(minireValid("a{99999}"));
  std::string deep(200, '(');
  deep += "a";
  deep += std::string(200, ')');
  TEST_ASSERT_FALSE(minireValid(deep.c_str()));
}

static void test_minire_long_input() {
  // A 5000-char value must not recurse per character (the old backtracker overflowed the 8 KB loop task stack).
  std::string s(5000, 'A');
  for (size_t i = 0; i < s.size(); i += 7) s[i] = '/';
  TEST_ASSERT_TRUE(minireMatch("^[A-Z0-9/]*$", s.c_str()));
  s.back() = 'a';
  TEST_ASSERT_FALSE(minireMatch("^[A-Z0-9/]*$", s.c_str()));
  TEST_ASSERT_FALSE(minireMatch("^(A|A)*$", s.c_str()));      // exponential for a backtracker, linear here
  TEST_ASSERT_TRUE(minireMatch("a$", s.c_str()));
  const char *addr = schemaPattern("wsjtx", "addr");
  TEST_ASSERT_FALSE(minireMatch(addr, s.c_str()));
}

static void test_schema_payload() {
  JsonDocument d = parse(SCHEMA_JSON);
  TEST_ASSERT_EQUAL_STRING("My call sign", d["station"]["call"]["label"]);
  TEST_ASSERT_TRUE(d["station"]["call"]["help"].as<std::string>().size() > 20);
  TEST_ASSERT_EQUAL(90, d["display"]["brightDay"]["cap"].as<int>());
  TEST_ASSERT_TRUE(d["screens"]["dwell"].is<JsonObject>());
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++) TEST_ASSERT_TRUE(SCHEMA_KEYS[i].label && *SCHEMA_KEYS[i].label);
}

// ------------------------------------------------------------------ rotation + demo + app
static void test_rotation_boot_then_clock() {
  const Settings s = settingsWith(nullptr);
  const Clock c = clockAt(T_MOCK);
  DataStore data;
  const ScreenCtx probe{s, c, data, 0, false};
  Rotation r;
  r.begin(1000, true);
  ScreenPick p = r.update(1000, probe);
  TEST_ASSERT_EQUAL_STRING("boot", p.def->id);
  p = r.update(1000 + 5199, probe);   // 3 calls x 900 ms + boot_end 2500 ms
  TEST_ASSERT_EQUAL_STRING("boot", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(5199, p.msInScreen);
  p = r.update(1000 + 5200, probe);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(0, p.msInScreen);
  // clock alone stays up past its dwell
  p = r.update(1000 + 5200 + 25000, probe);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);
  // without the greeting
  r.begin(0, false);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(0, probe).def->id);
}

static void test_rotation_playlist_order_dwell_and_show_now() {
  const Settings s = settingsWith(
      "{\"screens\":[{\"id\":\"clock\",\"enabled\":true,\"order\":0,\"dwell\":20},"
      "{\"id\":\"boot\",\"enabled\":true,\"order\":1,\"dwell\":5},{\"id\":\"test\",\"enabled\":false,\"order\":2}]}");
  const Clock c = clockAt(T_MOCK);
  DataStore data;
  const ScreenCtx probe{s, c, data, 0, false};
  Rotation r;
  r.begin(0, false);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(0, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(19999, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("boot", r.update(20000, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("boot", r.update(24999, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(25000, probe).def->id);   // test is disabled: skipped
  // show now: the test card from page 1; its 4 pages need 4 x 4 s, more than its 8 s dwell, so it stays 16 s;
  // then back to the playlist after clock
  TEST_ASSERT_TRUE(r.showNow("test", 30000, s));
  ScreenPick p = r.update(30000, probe);
  TEST_ASSERT_EQUAL_STRING("test", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(0, p.msInScreen);
  TEST_ASSERT_EQUAL(0, p.page);
  TEST_ASSERT_EQUAL(1, r.update(34000, probe).page);
  TEST_ASSERT_EQUAL(3, r.update(45999, probe).page);
  TEST_ASSERT_EQUAL_STRING("test", r.update(45999, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("boot", r.update(46000, probe).def->id);
  TEST_ASSERT_FALSE(r.showNow("nope", 40000, s));
  // show now during the power-on greeting ends it
  r.begin(0, true);
  TEST_ASSERT_TRUE(r.showNow("clock", 100, s));
  TEST_ASSERT_FALSE(r.booting());
  TEST_ASSERT_EQUAL_STRING("clock", r.update(200, probe).def->id);
}

static void test_rotation_pages_split_the_dwell() {
  TEST_ASSERT_EQUAL_UINT32(4000, pageMsFor(8000, 2));    // the default 8 s: two 4 s pages
  TEST_ASSERT_EQUAL_UINT32(4000, pageMsFor(3000, 2));    // never under 4 s a page ...
  TEST_ASSERT_EQUAL_UINT32(8000, screenMsFor(3000, 2));  // ... so the screen stays longer than its dwell
  TEST_ASSERT_EQUAL_UINT32(10000, pageMsFor(20000, 2));
  TEST_ASSERT_EQUAL_UINT32(20000, screenMsFor(20000, 1));
  TEST_ASSERT_EQUAL_UINT32(3000, screenMsFor(3000, 1));   // one page: the dwell as set
  TEST_ASSERT_EQUAL(1, pageAt(10000, 20000, 2));
  const Settings s = settingsWith(
      "{\"screens\":[{\"id\":\"clock\",\"enabled\":true,\"order\":0,\"dwell\":3},"
      "{\"id\":\"test\",\"enabled\":true,\"order\":1,\"dwell\":20}]}");
  Clock c = clockAt(T_MOCK);
  c.source = TimeSource::None;   // the clock without a time has one page (with one: time, then date)
  DataStore data;
  const ScreenCtx probe{s, c, data, 0, false};
  Rotation r;
  r.begin(0, false);
  ScreenPick p = r.update(0, probe);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);   // one page: exactly its dwell
  TEST_ASSERT_EQUAL(0, p.page);
  p = r.update(3000, probe);
  TEST_ASSERT_EQUAL_STRING("test", p.def->id);    // 20 s over 4 pages = 5 s each
  TEST_ASSERT_EQUAL(0, p.page);
  TEST_ASSERT_EQUAL(0, r.update(7999, probe).page);
  TEST_ASSERT_EQUAL(1, r.update(8000, probe).page);
  TEST_ASSERT_EQUAL(3, r.update(22999, probe).page);
  p = r.update(23000, probe);
  TEST_ASSERT_EQUAL_STRING("clock", p.def->id);
  p = r.update(26000, probe);
  TEST_ASSERT_EQUAL_STRING("test", p.def->id);    // a new turn starts at page 1 again
  TEST_ASSERT_EQUAL(0, p.page);
}

static void test_rotation_empty_playlist_falls_back_to_clock() {
  const Settings s = settingsWith("{\"screens\":[{\"id\":\"clock\",\"enabled\":false}]}");
  const Clock c = clockAt(T_MOCK);
  DataStore data;
  const ScreenCtx probe{s, c, data, 0, false};
  Rotation r;
  r.begin(0, false);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(0, probe).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(100000, probe).def->id);
}

static void test_rotation_settings_change_mid_screen() {
  SettingsStore st;
  postS(st, "{\"screens\":[{\"id\":\"boot\",\"enabled\":true,\"dwell\":5}]}");
  const Clock c = clockAt(T_MOCK);
  DataStore data;
  Rotation r;
  r.begin(0, false);
  {
    const ScreenCtx probe{st.get(), c, data, 0, false};
    TEST_ASSERT_EQUAL_STRING("clock", r.update(0, probe).def->id);
    TEST_ASSERT_EQUAL_STRING("boot", r.update(20000, probe).def->id);
  }
  postS(st, "{\"screens\":[{\"id\":\"boot\",\"enabled\":false}]}");   // turned off while showing
  const ScreenCtx probe{st.get(), c, data, 0, false};
  TEST_ASSERT_EQUAL_STRING("clock", r.update(21000, probe).def->id);
}

static void test_demo_cycles_every_screen_with_fake_clock() {
  const Settings s = settingsWith(nullptr);
  DataStore data;
  demoFeedData(data, DEMO_EPOCH);
  DemoMode d;
  d.begin(5000);
  Clock c;
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  uint32_t t = 5000;
  for (size_t i = 0; i < n * 2; i++) {
    ScreenPick p = d.update(t, s, data, c);
    TEST_ASSERT_EQUAL_STRING(all[i % n]->id, p.def->id);
    TEST_ASSERT_EQUAL(0, p.page);
    TEST_ASSERT_TRUE(c.valid());
    const ScreenCtx probe{s, c, data, 0, true};
    const int pages = screenPages(all[i % n], probe);
    const uint32_t step = DemoMode::stepMs(all[i % n], probe);
    if (all[i % n] != &SCREEN_BOOT) {   // every page shown, at least 4 s each; custom text: one pass of each line
      const uint32_t want = screenMsFor(DEMO_DWELL_MS, pages);
      const uint32_t min = screenMinMs(all[i % n], probe);
      TEST_ASSERT_EQUAL_UINT32(min > want ? min : want, step);
      p = d.update(t + step - 1, s, data, c);
      TEST_ASSERT_EQUAL(pages - 1, p.page);
    }
    t += step;
  }
  // fake clock: starts at the mockup time, 60x
  d.begin(5000);
  d.update(5000, s, data, c);
  TEST_ASSERT_EQUAL_INT64(DEMO_EPOCH, c.epoch);
  d.update(6000, s, data, c);
  TEST_ASSERT_EQUAL_INT64(DEMO_EPOCH + 60, c.epoch);
}

static void test_app_priorities_and_brightness() {
  App app;
  app.begin(0, true);
  const Clock c = clockAt(T_MOCK);
  app.tick(0, c);
  TEST_ASSERT_EQUAL_STRING("boot", app.screenId().c_str());
  app.tick(6000, c);
  TEST_ASSERT_EQUAL_STRING("clock", app.screenId().c_str());
  assertFrameEquals(EXPECTED_clock, app.frame, "app clock");
  app.setTestPattern(true);
  app.tick(4100, c);
  TEST_ASSERT_EQUAL_STRING("test", app.screenId().c_str());
  app.setOverlay(Overlay::SafeMode);
  app.tick(4200, c);
  TEST_ASSERT_EQUAL_STRING("test", app.screenId().c_str());   // test pattern is above safe mode
  app.setTestPattern(false);
  app.tick(4300, c);
  TEST_ASSERT_EQUAL_STRING("safe-mode", app.screenId().c_str());
  app.setOverlay(Overlay::WifiSetup);
  app.setTestPattern(true);
  app.tick(4400, c);
  TEST_ASSERT_EQUAL_STRING("test", app.screenId().c_str());   // first light happens before WiFi: test card wins
  app.setTestPattern(false);
  app.tick(4450, c);
  TEST_ASSERT_EQUAL_STRING("wifi-setup", app.screenId().c_str());
  app.setTestPattern(true);
  app.setOverlay(Overlay::Updating, 40);
  app.tick(4500, c);
  TEST_ASSERT_EQUAL_STRING("updating", app.screenId().c_str());
  app.setOverlay(Overlay::None);
  app.setTestPattern(false);
  app.setDemo(true, 5000);
  TEST_ASSERT_TRUE(app.demo());
  app.tick(5000, c);
  TEST_ASSERT_EQUAL_STRING("clock", app.screenId().c_str());
  TEST_ASSERT_TRUE(app.showNow("boot", 5100));
  TEST_ASSERT_FALSE(app.demo());
  app.tick(5100, c);
  TEST_ASSERT_EQUAL_STRING("boot", app.screenId().c_str());
  // brightness: 16:34 EST = day; 23:00 EST = night; no clock = day
  TEST_ASSERT_EQUAL(90, app.brightnessTarget(c));
  TEST_ASSERT_EQUAL(38, app.brightnessTarget(clockAt(T_MOCK + 6 * 3600 + 26 * 60)));
  TEST_ASSERT_EQUAL(90, app.brightnessTarget(clockAt(0, TimeSource::None)));
}

// ------------------------------------------------------------------ HTTP API
class FakePlatform : public Platform {
 public:
  PlatformStatus st;
  std::string saved;
  int saves = 0, reboots = 0, resets = 0, checks = 0, applied = 0;
  bool saveOk = true;
  PlatformStatus status() override { return st; }
  bool saveSettings(const std::string &j) override {
    saves++;
    saved = j;
    return saveOk;
  }
  void requestReboot() override { reboots++; }
  void requestFactoryReset() override { resets++; }
  void requestUpdateCheck() override { checks++; }
  bool chimeOk = false;
  int chimes = 0;
  int lastChimeVol = -1;
  bool chimeTest(int volume) override {
    chimes++;
    lastChimeVol = volume;
    return chimeOk;
  }
  void settingsApplied(const Settings &, const Settings &) override { applied++; }
};

static HttpReply call(App &app, FakePlatform &pf, const char *method, const char *path, const char *body = "",
                      const char *auth = "") {
  return apiHandle(app, pf, method, path, body, auth, 1000);
}

static void test_api_settings_and_schema() {
  App app;
  FakePlatform pf;
  HttpReply r = call(app, pf, "GET", "/api/settings");
  TEST_ASSERT_EQUAL(200, r.status);
  TEST_ASSERT_EQUAL_STRING("application/json", r.contentType.c_str());
  TEST_ASSERT_EQUAL_STRING("W2MXL", parse(r.body)["station"]["call"]);
  r = call(app, pf, "GET", "/api/schema");
  TEST_ASSERT_EQUAL_STRING(SCHEMA_JSON, r.body.c_str());
  // good post: saved, applied, masked settings echoed
  r = call(app, pf, "POST", "/api/settings", "{\"station\":{\"call\":\"k1abc\"},\"system\":{\"pagePassword\":\"pw\"}}");
  JsonDocument d = parse(r.body);
  TEST_ASSERT_TRUE(d["ok"].as<bool>());
  TEST_ASSERT_EQUAL(0, (int)d["errors"].size());
  TEST_ASSERT_EQUAL_STRING("K1ABC", d["settings"]["station"]["call"]);
  TEST_ASSERT_EQUAL_STRING("set", d["settings"]["system"]["pagePassword"]);
  TEST_ASSERT_EQUAL(1, pf.saves);
  TEST_ASSERT_EQUAL(1, pf.applied);
  TEST_ASSERT_TRUE(pf.saved.find("\"pw\"") != std::string::npos);   // the file keeps the secret
  // bad post (now with auth): nothing applied, not saved, current settings echoed
  const std::string auth = "Basic " + base64Encode((const uint8_t *)"admin:pw", 8);
  r = call(app, pf, "POST", "/api/settings", "{\"station\":{\"call\":\"K9XYZ\",\"tz\":\"Nowhere\"}}", auth.c_str());
  d = parse(r.body);
  TEST_ASSERT_EQUAL(200, r.status);
  TEST_ASSERT_FALSE(d["ok"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("station.tz", d["errors"][0]["key"]);
  TEST_ASSERT_TRUE(d["errors"][0]["msg"].as<std::string>().size() > 5);
  TEST_ASSERT_EQUAL_STRING("K1ABC", d["settings"]["station"]["call"]);
  TEST_ASSERT_EQUAL(1, pf.saves);
  // save failure is reported
  pf.saveOk = false;
  r = call(app, pf, "POST", "/api/settings", "{\"station\":{\"call\":\"K9XYZ\"}}", auth.c_str());
  TEST_ASSERT_FALSE(parse(r.body)["ok"].as<bool>());
  // restore applies the valid keys
  pf.saveOk = true;
  r = call(app, pf, "POST", "/api/restore", "{\"station\":{\"call\":\"N2AAA\",\"clock24\":3}}", auth.c_str());
  d = parse(r.body);
  TEST_ASSERT_FALSE(d["ok"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("N2AAA", d["settings"]["station"]["call"]);
  TEST_ASSERT_EQUAL_STRING("station.clock24", d["errors"][0]["key"]);
  // backup: download, secrets omitted
  r = call(app, pf, "GET", "/api/backup");
  TEST_ASSERT_TRUE(parse(r.body)["system"]["pagePassword"].isNull());
  bool disp = false;
  for (auto &h : r.headers) disp |= h.first == "Content-Disposition" && h.second.find("attachment") != std::string::npos;
  TEST_ASSERT_TRUE(disp);
}

static void test_api_password() {
  App app;
  FakePlatform pf;
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/demo", "{\"on\":false}").status);   // no password: open
  call(app, pf, "POST", "/api/settings", "{\"system\":{\"pagePassword\":\"s3cret\"}}");
  HttpReply r = call(app, pf, "POST", "/api/demo", "{\"on\":true}");
  TEST_ASSERT_EQUAL(401, r.status);
  bool www = false;
  for (auto &h : r.headers) www |= h.first == "WWW-Authenticate" && h.second == "Basic realm=\"W2MXL\"";
  TEST_ASSERT_TRUE(www);
  TEST_ASSERT_FALSE(app.demo());
  const std::string wrong = "Basic " + base64Encode((const uint8_t *)"admin:nope", 10);
  TEST_ASSERT_EQUAL(401, call(app, pf, "POST", "/api/demo", "{\"on\":true}", wrong.c_str()).status);
  const std::string user = "Basic " + base64Encode((const uint8_t *)"bob:s3cret", 10);
  TEST_ASSERT_EQUAL(401, call(app, pf, "POST", "/api/demo", "{\"on\":true}", user.c_str()).status);
  TEST_ASSERT_EQUAL(401, call(app, pf, "POST", "/api/demo", "{\"on\":true}", "Basic !!!").status);
  const std::string good = "Basic " + base64Encode((const uint8_t *)"admin:s3cret", 12);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/demo", "{\"on\":true}", good.c_str()).status);
  TEST_ASSERT_TRUE(app.demo());
  // GETs stay open (secrets are masked anyway)
  TEST_ASSERT_EQUAL(200, call(app, pf, "GET", "/api/status").status);
  TEST_ASSERT_EQUAL(200, call(app, pf, "GET", "/api/frame").status);
}

// /api/status "panel": the self-heal counters (the only panel telemetry from a board without USB).
static void test_api_status_panel() {
  App app;
  FakePlatform pf;
  pf.st.clock = clockAt(T_MOCK);
  app.begin(0, false);
  JsonDocument d = parse(call(app, pf, "GET", "/api/status").body);
  JsonObjectConst p = d["panel"];
  TEST_ASSERT_FALSE(p.isNull());   // defaults (the simulator): nothing yet, nulls for "never"
  TEST_ASSERT_FALSE(p["ok"].as<bool>());
  TEST_ASSERT_EQUAL(0, p["restarts"].as<int>());
  TEST_ASSERT_TRUE(p["lastRestartAgoS"].isNull());
  TEST_ASSERT_TRUE(p["lastFailAgoS"].isNull());
  TEST_ASSERT_EQUAL_STRING("", p["lastResult"]);
  pf.st.panel.ok = true;
  pf.st.panel.restarts = 290;
  pf.st.panel.timerRestarts = 287;
  pf.st.panel.healthRestarts = 2;
  pf.st.panel.manualRestarts = 1;
  pf.st.panel.inPlace = 3;
  pf.st.panel.failed = 0;
  pf.st.panel.lastResult = "rebuilt";
  pf.st.panel.lastDarkUs = 15012;
  pf.st.panel.maxDarkUs = 18340;
  pf.st.panel.lastRestartAgoS = 120;
  pf.st.panel.bootTest = "rebuilt";
  pf.st.panel.healthOk = true;
  pf.st.panel.health = "ok";
  pf.st.panel.healthChecks = 86400;
  pf.st.panel.healthFails = 4;
  pf.st.panel.lastFail = "GPIO2 routed to signal 256 / IO_MUX func 1 (want 154 / 1)";
  pf.st.panel.lastFailAgoS = 3600;
  d = parse(call(app, pf, "GET", "/api/status").body);
  p = d["panel"];
  TEST_ASSERT_TRUE(p["ok"].as<bool>());
  TEST_ASSERT_EQUAL(290, p["restarts"].as<int>());
  TEST_ASSERT_EQUAL(287, p["timerRestarts"].as<int>());
  TEST_ASSERT_EQUAL(2, p["healthRestarts"].as<int>());
  TEST_ASSERT_EQUAL(1, p["manualRestarts"].as<int>());
  TEST_ASSERT_EQUAL(3, p["inPlace"].as<int>());
  TEST_ASSERT_EQUAL(0, p["failed"].as<int>());
  TEST_ASSERT_EQUAL_STRING("rebuilt", p["lastResult"]);
  TEST_ASSERT_EQUAL(15012, p["lastDarkUs"].as<int>());
  TEST_ASSERT_EQUAL(18340, p["maxDarkUs"].as<int>());
  TEST_ASSERT_EQUAL(120, p["lastRestartAgoS"].as<int>());
  TEST_ASSERT_EQUAL_STRING("rebuilt", p["bootTest"]);
  TEST_ASSERT_TRUE(p["healthOk"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("ok", p["health"]);
  TEST_ASSERT_EQUAL(86400, p["healthChecks"].as<int>());
  TEST_ASSERT_EQUAL(4, p["healthFails"].as<int>());
  TEST_ASSERT_EQUAL_STRING("GPIO2 routed to signal 256 / IO_MUX func 1 (want 154 / 1)", p["lastFail"]);
  TEST_ASSERT_EQUAL(3600, p["lastFailAgoS"].as<int>());
}

static void test_api_status_frame_screens_and_actions() {
  App app;
  FakePlatform pf;
  pf.st.clock = clockAt(T_MOCK);
  pf.st.ssid = "HomeNet";
  pf.st.ip = "192.168.1.50";
  pf.st.rssi = -60;
  pf.st.uptimeS = 42;
  pf.st.heapFree = 123456;
  pf.st.heap.internalFree = 123456;
  pf.st.heap.internalLargest = 45000;
  pf.st.heap.internalMin = 30000;
  pf.st.heap.psramFree = 16000000;
  pf.st.heap.psramLargest = 15000000;
  pf.st.heap.tlsInPsram = true;
  pf.st.selfHealRestarts = 2;
  app.begin(0, false);
  app.tick(0, pf.st.clock);
  JsonDocument d = parse(call(app, pf, "GET", "/api/status").body);
  TEST_ASSERT_EQUAL_STRING(FW_VERSION, d["fw"]);
  TEST_ASSERT_EQUAL_STRING(SB_CHANNEL, d["channel"]);
  TEST_ASSERT_EQUAL(42, d["uptimeS"].as<int>());
  TEST_ASSERT_EQUAL_STRING("HomeNet", d["wifi"]["ssid"]);
  TEST_ASSERT_EQUAL(-60, d["wifi"]["rssi"].as<int>());
  TEST_ASSERT_EQUAL_STRING("192.168.1.50", d["wifi"]["ip"]);
  TEST_ASSERT_EQUAL_STRING("ntp", d["time"]["source"]);
  TEST_ASSERT_EQUAL_INT64(T_MOCK, d["time"]["epoch"].as<int64_t>());
  TEST_ASSERT_EQUAL_STRING("clock", d["screen"]);
  TEST_ASSERT_FALSE(d["demo"].as<bool>());
  TEST_ASSERT_FALSE(d["testPattern"].as<bool>());
  TEST_ASSERT_FALSE(d["safeMode"].as<bool>());
  TEST_ASSERT_TRUE(d["feeds"].is<JsonObject>());
  TEST_ASSERT_EQUAL(123456, d["heapFree"].as<int>());
  TEST_ASSERT_EQUAL(123456, d["heap"]["internalFree"].as<int>());
  TEST_ASSERT_EQUAL(45000, d["heap"]["internalLargest"].as<int>());
  TEST_ASSERT_EQUAL(30000, d["heap"]["internalMinFree"].as<int>());
  TEST_ASSERT_EQUAL(16000000, d["heap"]["psramFree"].as<int>());
  TEST_ASSERT_EQUAL(15000000, d["heap"]["psramLargest"].as<int>());
  TEST_ASSERT_TRUE(d["heap"]["tlsInPsram"].as<bool>());
  TEST_ASSERT_EQUAL(2, d["selfHealRestarts"].as<int>());
  // frame: 4096 bytes RGB565 LE of the current frame
  HttpReply r = call(app, pf, "GET", "/api/frame");
  TEST_ASSERT_EQUAL(4096, (int)r.body.size());
  TEST_ASSERT_EQUAL_STRING("application/octet-stream", r.contentType.c_str());
  uint8_t want[FRAME_RGB565_BYTES];
  frameToRgb565(app.frame, want);
  TEST_ASSERT_EQUAL_MEMORY(want, r.body.data(), sizeof want);
  // screens
  d = parse(call(app, pf, "GET", "/api/screens").body);
  size_t nReg;
  allScreens(nReg);
  TEST_ASSERT_EQUAL((int)nReg, (int)d.size());
  TEST_ASSERT_EQUAL_STRING("clock", d[0]["id"]);
  TEST_ASSERT_EQUAL_STRING("Clock", d[0]["title"]);
  TEST_ASSERT_EQUAL(3, d[0]["tier"].as<int>());
  TEST_ASSERT_EQUAL(20, d[0]["defaultDwell"].as<int>());
  TEST_ASSERT_EQUAL_STRING("[]", d[0]["optionsSchema"]);
  TEST_ASSERT_TRUE(d[0]["available"].as<bool>());
  TEST_ASSERT_EQUAL(0, d[0]["group"].as<int>());   // setup page sections (2026-12-20)
  TEST_ASSERT_EQUAL_STRING("Station", d[0]["groupTitle"]);
  TEST_ASSERT_FALSE(d[0]["interrupts"].as<bool>());
  for (JsonVariantConst e : d.as<JsonArrayConst>())
    if (!strcmp(e["id"] | "", "severe")) TEST_ASSERT_TRUE(e["interrupts"].as<bool>() && e["group"].as<int>() == 1);
  // show now, test pattern, demo
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/screen/boot/show", "{}").status);   // at millis 1000
  app.tick(1010, pf.st.clock);
  TEST_ASSERT_EQUAL_STRING("boot", app.screenId().c_str());
  TEST_ASSERT_EQUAL(404, call(app, pf, "POST", "/api/screen/nope/show", "{}").status);
  TEST_ASSERT_EQUAL(404, call(app, pf, "GET", "/api/screen/boot/show").status);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/test-pattern", "{\"on\":true}").status);
  TEST_ASSERT_TRUE(parse(call(app, pf, "GET", "/api/status").body)["testPattern"].as<bool>());
  TEST_ASSERT_EQUAL(400, call(app, pf, "POST", "/api/test-pattern", "{\"on\":1}").status);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/test-pattern", "{\"on\":false}").status);
  TEST_ASSERT_FALSE(app.testPattern());
  d = parse(call(app, pf, "POST", "/api/demo", "{\"on\":true}").body);
  TEST_ASSERT_TRUE(d["on"].as<bool>());
  TEST_ASSERT_TRUE(app.demo());
  // update check, reboot, factory reset
  d = parse(call(app, pf, "POST", "/api/update/check", "{}").body);
  TEST_ASSERT_TRUE(d["started"].as<bool>());
  TEST_ASSERT_EQUAL(1, pf.checks);
  TEST_ASSERT_TRUE(parse(call(app, pf, "POST", "/api/reboot", "{}").body)["ok"].as<bool>());
  TEST_ASSERT_EQUAL(1, pf.reboots);
  TEST_ASSERT_EQUAL(400, call(app, pf, "POST", "/api/factory-reset", "{}").status);
  TEST_ASSERT_EQUAL(400, call(app, pf, "POST", "/api/factory-reset", "{\"confirm\":\"reset\"}").status);
  TEST_ASSERT_EQUAL(0, pf.resets);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/factory-reset", "{\"confirm\":\"RESET\"}").status);
  TEST_ASSERT_EQUAL(1, pf.resets);
  // chime test: 503 without audio, 200 with; the status reports the audio state
  TEST_ASSERT_EQUAL(503, call(app, pf, "POST", "/api/chime-test", "{}").status);
  pf.chimeOk = true;
  TEST_ASSERT_TRUE(parse(call(app, pf, "POST", "/api/chime-test", "{}").body)["ok"].as<bool>());
  TEST_ASSERT_EQUAL(2, pf.chimes);
  pf.st.audioOk = false;
  pf.st.audioError = "ES8311 did not answer at 0x18";
  d = parse(call(app, pf, "GET", "/api/status").body);
  TEST_ASSERT_FALSE(d["audio"]["ok"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("ES8311 did not answer at 0x18", d["audio"]["lastError"]);
  // unknown
  TEST_ASSERT_EQUAL(404, call(app, pf, "GET", "/api/nope").status);
  TEST_ASSERT_EQUAL(405, call(app, pf, "DELETE", "/api/settings").status);
  TEST_ASSERT_EQUAL(200, call(app, pf, "GET", "/api/status?x=1").status);   // query strings ignored
}

static void test_p4_chime_test_volume_param() {
  App app;
  FakePlatform pf;
  pf.chimeOk = true;
  call(app, pf, "POST", "/api/chime-test", "");
  TEST_ASSERT_EQUAL(50, pf.lastChimeVol);   // no body: the saved volume (default 50)
  call(app, pf, "POST", "/api/chime-test", "{}");
  TEST_ASSERT_EQUAL(50, pf.lastChimeVol);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/chime-test", "{\"volume\":80}").status);
  TEST_ASSERT_EQUAL(80, pf.lastChimeVol);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/chime-test", "{\"volume\":0}").status);
  TEST_ASSERT_EQUAL(0, pf.lastChimeVol);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/chime-test", "{\"volume\":100}").status);
  TEST_ASSERT_EQUAL(100, pf.lastChimeVol);
  TEST_ASSERT_EQUAL(50, app.settings.get().volume);   // trying a volume never saves it
  TEST_ASSERT_EQUAL(0, pf.saves);
  const int before = pf.chimes;
  for (const char *bad : {"{\"volume\":101}", "{\"volume\":-1}", "{\"volume\":\"loud\"}", "{\"volume\":true}", "{\"volume\":12.5}", "not json"}) {
    HttpReply r = call(app, pf, "POST", "/api/chime-test", bad);
    TEST_ASSERT_EQUAL_MESSAGE(400, r.status, bad);
    TEST_ASSERT_TRUE_MESSAGE(parse(r.body)["error"].is<const char *>(), bad);
  }
  TEST_ASSERT_EQUAL(before, pf.chimes);   // none of them reached the speaker
}

static void test_p4_chime_test_route() {
  App app;
  FakePlatform pf;
  pf.chimeOk = true;
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/chime-test", "{}").status);
  TEST_ASSERT_EQUAL(404, call(app, pf, "GET", "/api/chime-test").status);
  call(app, pf, "POST", "/api/settings", "{\"system\":{\"pagePassword\":\"s3cret\"}}");
  TEST_ASSERT_EQUAL(401, call(app, pf, "POST", "/api/chime-test", "{}").status);   // behind the page password
  const std::string good = "Basic " + base64Encode((const uint8_t *)"admin:s3cret", 12);
  TEST_ASSERT_EQUAL(200, call(app, pf, "POST", "/api/chime-test", "{}", good.c_str()).status);
  TEST_ASSERT_EQUAL(2, pf.chimes);   // the refused request never reached the speaker
}

static void test_base64() {
  TEST_ASSERT_EQUAL_STRING("YWRtaW46cHc=", base64Encode((const uint8_t *)"admin:pw", 8).c_str());
  TEST_ASSERT_EQUAL_STRING("", base64Encode(nullptr, 0).c_str());
  std::string out;
  TEST_ASSERT_TRUE(base64Decode("YWRtaW46cHc=", out));
  TEST_ASSERT_EQUAL_STRING("admin:pw", out.c_str());
  TEST_ASSERT_TRUE(base64Decode("YWI=", out));
  TEST_ASSERT_EQUAL_STRING("ab", out.c_str());
  for (const char *bad : {"YWI", "Y=WI", "!!!!", "YW==YW=="}) TEST_ASSERT_FALSE_MESSAGE(base64Decode(bad, out), bad);
}

// ------------------------------------------------------------------ ported from the Bills Board
static bool semver(const char *s, SemVer *out = nullptr) {
  SemVer v;
  const bool ok = semverParse(s, v);
  if (out) *out = v;
  return ok;
}

static void test_semver_parse() {
  SemVer v;
  TEST_ASSERT_TRUE(semver("1.2.3", &v));
  TEST_ASSERT_EQUAL_UINT32(1, v.major);
  TEST_ASSERT_EQUAL_UINT32(2, v.minor);
  TEST_ASSERT_EQUAL_UINT32(3, v.patch);
  TEST_ASSERT_EQUAL_STRING("", v.pre);
  TEST_ASSERT_TRUE(semver("0.2.0-beta.1", &v));
  TEST_ASSERT_EQUAL_STRING("beta.1", v.pre);
  TEST_ASSERT_TRUE(semver("0.3.0-bad.1"));
  TEST_ASSERT_TRUE(semver("1.0.0-rc.1+build.5", &v));   // build metadata is accepted and ignored
  TEST_ASSERT_EQUAL_STRING("rc.1", v.pre);
  TEST_ASSERT_TRUE(semver("1.0.0+001"));
  TEST_ASSERT_TRUE(semver("0.2.0-beta.1-bad"));
  TEST_ASSERT_TRUE(semver("0.2.0-0"));
  const char *bad[] = {"",        "1",        "1.2",        "1.2.3.4",     "v1.2.3",     "01.2.3",  "1.02.3",
                       "1.2.03",  "1.2.3-",   "1.2.3-.a",   "1.2.3-a..b",  "1.2.3-01",   "1.2.3+",  "1.2.3-a_b",
                       "1.2.x",   " 1.2.3",   "1.2.3 ",     "1.2.3-a.",    "-1.2.3",     "1.2.-3",  "9999999999.0.0"};
  for (const char *b : bad) TEST_ASSERT_FALSE_MESSAGE(semver(b), b);
  TEST_ASSERT_FALSE(semverParse(nullptr, v));
  // a failed parse leaves the output untouched
  SemVer keep;
  keep.major = 7;
  TEST_ASSERT_FALSE(semverParse("nope", keep));
  TEST_ASSERT_EQUAL_UINT32(7, keep.major);
}

static int cmpStr(const char *a, const char *b) {
  SemVer x, y;
  TEST_ASSERT_TRUE_MESSAGE(semverParse(a, x), a);
  TEST_ASSERT_TRUE_MESSAGE(semverParse(b, y), b);
  const int c = semverCompare(x, y);
  return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

static void test_semver_precedence() {
  // SemVer 2.0 section 11 example chain, each strictly lower than the next.
  const char *chain[] = {"1.0.0-alpha",   "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
                         "1.0.0-beta.2",  "1.0.0-beta.11", "1.0.0-rc.1",       "1.0.0",
                         "1.0.1",         "1.1.0",         "2.0.0"};
  const int n = sizeof chain / sizeof chain[0];
  for (int i = 0; i < n; i++)
    for (int j = 0; j < n; j++) TEST_ASSERT_EQUAL_MESSAGE(i < j ? -1 : (i > j ? 1 : 0), cmpStr(chain[i], chain[j]), chain[i]);
  // the cases from the brief
  TEST_ASSERT_EQUAL(-1, cmpStr("0.2.0-beta.1", "0.2.0-beta.2"));
  TEST_ASSERT_EQUAL(-1, cmpStr("0.2.0-beta.2", "0.2.0"));
  TEST_ASSERT_EQUAL(1, cmpStr("0.2.0", "0.2.0-beta.9"));
  TEST_ASSERT_EQUAL(-1, cmpStr("0.2.0-beta.9", "0.2.0-beta.10"));   // numeric, not lexical
  TEST_ASSERT_EQUAL(-1, cmpStr("0.1.1", "0.1.10"));
  TEST_ASSERT_EQUAL(-1, cmpStr("0.9.0", "0.10.0"));
  TEST_ASSERT_EQUAL(1, cmpStr("10.0.0", "9.99.99"));
  TEST_ASSERT_EQUAL(0, cmpStr("1.0.0+a", "1.0.0+b"));               // build metadata ignored
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-1", "1.0.0-a"));              // numeric < alphanumeric
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-a", "1.0.0-a.1"));            // shorter is lower
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-9", "1.0.0-10"));
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-a-b", "1.0.0-a-c"));
  // a "-bad" tag above the running version still compares by the normal rules
  TEST_ASSERT_TRUE(semverIsNewer("0.3.0-bad.1", "0.2.0"));
  TEST_ASSERT_FALSE(semverIsNewer("0.2.0-bad.1", "0.2.0"));
}

static void test_semver_is_newer() {
  TEST_ASSERT_TRUE(semverIsNewer("0.1.2", "0.1.1"));
  TEST_ASSERT_FALSE(semverIsNewer("0.1.1", "0.1.1"));
  TEST_ASSERT_FALSE(semverIsNewer("0.1.0", "0.1.1"));
  TEST_ASSERT_TRUE(semverIsNewer("0.2.0-beta.1", "0.1.1"));
  TEST_ASSERT_FALSE(semverIsNewer("0.2.0-beta.1", "0.2.0"));   // a beta never replaces its own release
  TEST_ASSERT_FALSE(semverIsNewer("garbage", "0.1.1"));         // invalid on either side: never update
  TEST_ASSERT_FALSE(semverIsNewer("0.2.0", "garbage"));
  TEST_ASSERT_FALSE(semverIsNewer(nullptr, "0.1.1"));
}

static const char *GOOD_SHA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

static ManifestError manifestOf(const char *json, OtaManifest *m = nullptr) {
  OtaManifest tmp;
  return parseOtaManifest(json, strlen(json), m ? *m : tmp);
}

static void test_manifest_validation() {
  char json[600];
  OtaManifest m;
  snprintf(json, sizeof json,
           "{\"version\":\"0.2.0-beta.1\",\"url\":\"https://github.com/RobP614/shack-board/releases/download/"
           "v0.2.0-beta.1/firmware-beta.bin\",\"sha256\":\"%s\"}",
           GOOD_SHA);
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_EQUAL_STRING("0.2.0-beta.1", m.version);
  TEST_ASSERT_EQUAL_STRING("https://github.com/RobP614/shack-board/releases/download/v0.2.0-beta.1/firmware-beta.bin", m.url);
  TEST_ASSERT_EQUAL_STRING(GOOD_SHA, m.sha256);

  // uppercase hex is accepted and normalised; unknown extra fields are ignored
  snprintf(json, sizeof json, "{\"version\":\"1.0.0\",\"url\":\"https://x.example/f.bin\",\"sha256\":\"%s\",\"extra\":1}",
           "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF");
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_EQUAL_STRING(GOOD_SHA, m.sha256);

  const char *fmt = "{\"version\":%s,\"url\":%s,\"sha256\":%s}";
  char sha[80], v[80], u[80];
  snprintf(sha, sizeof sha, "\"%s\"", GOOD_SHA);
  auto build = [&](const char *ver, const char *url, const char *shaField) {
    snprintf(json, sizeof json, fmt, ver, url, shaField);
    return manifestOf(json);
  };
  snprintf(v, sizeof v, "\"1.0.0\"");
  snprintf(u, sizeof u, "\"https://x.example/f.bin\"");
  TEST_ASSERT_EQUAL(ManifestError::None, build(v, u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("\"v1.0.0\"", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("\"1.0\"", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("1", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("null", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"http://x.example/f.bin\"", sha));    // https only
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"ftp://x.example/f.bin\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"https://\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"https:///f.bin\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"https://x.example/a b\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "null", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, "\"\""));
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, "\"abc\""));
  snprintf(sha, sizeof sha, "\"%sa\"", GOOD_SHA);   // 65 chars
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, sha));
  snprintf(sha, sizeof sha, "\"g%s\"", GOOD_SHA + 1);   // not hex
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, "null"));

  // too-long url
  static char longUrl[400];
  strcpy(longUrl, "https://x.example/");
  memset(longUrl + strlen(longUrl), 'a', 300);
  longUrl[18 + 300] = 0;
  char big[900];
  snprintf(big, sizeof big, "{\"version\":\"1.0.0\",\"url\":\"%s\",\"sha256\":\"%s\"}", longUrl, GOOD_SHA);
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, manifestOf(big));

  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf(""));
  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf("<html>not json"));
  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf("[1,2]"));
  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf("{\"version\":"));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, manifestOf("{}"));   // missing fields

  // a failed parse never writes the output
  OtaManifest keep;
  strcpy(keep.version, "keep");
  TEST_ASSERT_NOT_EQUAL(ManifestError::None, parseOtaManifest("{}", 2, keep));
  TEST_ASSERT_EQUAL_STRING("keep", keep.version);
}

static OtaManifest manifestVer(const char *version) {
  OtaManifest m;
  strcpy(m.version, version);
  strcpy(m.url, "https://x.example/f.bin");
  strcpy(m.sha256, GOOD_SHA);
  return m;
}

static OtaContext idleCtx() {
  OtaContext c;
  c.currentVersion = "0.1.1";
  c.lastPollGood = true;
  return c;
}


static void test_ota_attempt_counter() {
  OtaAttempts a;
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.0"));
  otaAttemptRecord(a, "0.2.0");
  TEST_ASSERT_EQUAL(1, otaAttemptCount(a, "0.2.0"));
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.1"));   // the count belongs to one version
  otaAttemptRecord(a, "0.2.0");
  TEST_ASSERT_EQUAL(2, otaAttemptCount(a, "0.2.0"));

  // below the limit the version is still installed; at the limit it is skipped
  OtaManifest m = manifestVer("0.2.0");
  OtaContext c = idleCtx();
  c.failedAttempts = otaAttemptCount(a, m.version);
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(m, c));
  otaAttemptRecord(a, "0.2.0");   // 3rd failed install (e.g. a crash-loop revert counts like any other)
  TEST_ASSERT_EQUAL(OTA_MAX_ATTEMPTS, otaAttemptCount(a, "0.2.0"));
  c.failedAttempts = otaAttemptCount(a, m.version);
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecide(m, c));
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(m, c));   // u!

  // a new version resets the counter
  m = manifestVer("0.2.1");
  c.force = false;
  c.failedAttempts = otaAttemptCount(a, m.version);
  TEST_ASSERT_EQUAL(0, c.failedAttempts);
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(m, c));
  otaAttemptRecord(a, "0.2.1");
  TEST_ASSERT_EQUAL(1, otaAttemptCount(a, "0.2.1"));
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.0"));   // the old version's strikes are forgotten

  // validation clears it
  otaAttemptClear(a);
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.1"));
  TEST_ASSERT_EQUAL(0, a.count);
  otaAttemptRecord(a, "0.2.1");
  TEST_ASSERT_EQUAL(1, otaAttemptCount(a, "0.2.1"));
}

// ---- owner "update now" switch ----------------------------------------------------------------------
static void test_manifest_now_flag() {
  char json[400];
  OtaManifest m;
  const char *fmt = "{\"version\":\"1.0.0\",\"url\":\"https://x.example/f.bin\",\"sha256\":\"%s\"%s}";
  snprintf(json, sizeof json, fmt, GOOD_SHA, "");
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_FALSE(m.now);   // absent = nightly only
  snprintf(json, sizeof json, fmt, GOOD_SHA, ",\"now\":true");
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_TRUE(m.now);
  // only the JSON boolean true counts; anything else is ignored and the manifest stays valid
  const char *notNow[] = {",\"now\":false", ",\"now\":\"true\"", ",\"now\":1", ",\"now\":null", ",\"now\":{}", ",\"now\":[true]"};
  for (const char *extra : notNow) {
    snprintf(json, sizeof json, fmt, GOOD_SHA, extra);
    m.now = true;
    TEST_ASSERT_EQUAL_MESSAGE(ManifestError::None, manifestOf(json, &m), extra);
    TEST_ASSERT_FALSE_MESSAGE(m.now, extra);
  }
}

static OtaNowContext nowCtx() {
  OtaNowContext c;
  c.currentVersion = "0.4.0-beta.2";
  c.lastPollGood = true;
  return c;
}

static OtaManifest urgent(const char *version) {
  OtaManifest m = manifestVer(version);
  m.now = true;
  return m;
}

static void test_ota_decide_now() {
  OtaNowContext c = nowCtx();
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.3"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0"), c));
  // no flag: nothing happens outside the nightly path
  TEST_ASSERT_EQUAL(OtaVerdict::SkipNotUrgent, otaDecideNow(manifestVer("0.4.0-beta.3"), c));
  // same or older version: never (re)installed, flag or not
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(urgent("0.4.0-beta.2"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(urgent("0.4.0-beta.1"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(urgent("0.3.9"), c));
  // pending verify: let the running image prove itself first
  c.pendingVerify = true;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipPendingVerify, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c = nowCtx();
  // the attempt limit is NOT ignored (unlike u!)
  c.failedAttempts = OTA_MAX_ATTEMPTS - 1;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c.failedAttempts = OTA_MAX_ATTEMPTS;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c = nowCtx();
  c.downloadFailures = OTA_NOW_MAX_DL_FAILS - 1;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c.downloadFailures = OTA_NOW_MAX_DL_FAILS;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipDownloadFailures, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c = nowCtx();
  c.lastPollGood = false;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipPollFailed, otaDecideNow(urgent("0.4.0-beta.3"), c));
}

// A version that keeps rolling back is installed at most OTA_MAX_ATTEMPTS times, then the switch is ignored;
// a successful install ends it (same version); a newer flagged version starts again.
static void test_ota_now_cannot_loop() {
  OtaAttempts nvs;
  const OtaManifest m = urgent("0.4.0-beta.3");
  int installs = 0;
  for (int cycle = 0; cycle < 10; cycle++) {
    OtaNowContext c = nowCtx();   // old image, booted again after each rollback: valid, not pending
    c.failedAttempts = otaAttemptCount(nvs, m.version);
    if (otaDecideNow(m, c) != OtaVerdict::Update) break;
    otaAttemptRecord(nvs, m.version);   // counted before the reboot; the new image then never validates
    installs++;
  }
  TEST_ASSERT_EQUAL(OTA_MAX_ATTEMPTS, installs);

  // the new image boots pending verify: no second urgent install while it proves itself
  OtaNowContext c = nowCtx();
  c.currentVersion = "0.4.0-beta.3";
  c.pendingVerify = true;
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(m, c));
  // validated (counter cleared): the flag stays in the manifest but the version is no longer newer
  otaAttemptClear(nvs);
  c.pendingVerify = false;
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(m, c));
  // a newer flagged version starts again at 0
  c.failedAttempts = otaAttemptCount(nvs, "0.4.0-beta.4");
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.4"), c));
}

static void test_ota_now_check_interval() {
  TEST_ASSERT_EQUAL_UINT32(5UL * 60 * 1000, otaNowCheckDelayMs(0));
  TEST_ASSERT_EQUAL_UINT32(5UL * 60 * 1000 + 60000, otaNowCheckDelayMs(60000));
  for (uint32_t r : {1u, 12345u, 60001u, 0xFFFFFFFFu}) {
    const uint32_t d = otaNowCheckDelayMs(r);
    TEST_ASSERT_TRUE(d >= OTA_NOW_INTERVAL_MS && d <= OTA_NOW_INTERVAL_MS + OTA_NOW_JITTER_MAX_MS);
  }
}


static void test_poll_backoff_cap_when_pending_verify() {
  // normal: 10, 20, 40, then capped at 60 s so a recovered network is noticed within a minute
  TEST_ASSERT_EQUAL_UINT32(60, BACKOFF_MAX_S);
  TEST_ASSERT_EQUAL_UINT32(10, pollBackoffSeconds(1, false));
  TEST_ASSERT_EQUAL_UINT32(20, pollBackoffSeconds(2, false));
  TEST_ASSERT_EQUAL_UINT32(40, pollBackoffSeconds(3, false));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(4, false));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(6, false));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(50, false));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(1000000, false));   // no shift overflow
  // pending verify: never above 60 s, small values unchanged
  TEST_ASSERT_EQUAL_UINT32(10, pollBackoffSeconds(1, true));
  TEST_ASSERT_EQUAL_UINT32(40, pollBackoffSeconds(3, true));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(4, true));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(6, true));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(50, true));
  TEST_ASSERT_EQUAL_UINT32(10, pollBackoffSeconds(0, true));   // defensive: fails < 1
}


static void test_rollback_gate() {
  RollbackGate g;
  TEST_ASSERT_EQUAL_UINT32(20UL * 60 * 1000, OTA_VALIDATE_TIMEOUT_MS);   // validation window: 20 minutes
  // not a pending image (USB flash / already valid): nothing ever happens
  g.begin(0, false, false);
  g.screenPresented();
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(10));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(OTA_VALIDATE_TIMEOUT_MS + 1));

  // pending: needs BOTH a screen and a good poll
  g.begin(1000, true, false);
  TEST_ASSERT_TRUE(g.pending());
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000));
  g.screenPresented();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(5000));
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Validate, g.update(6000));
  TEST_ASSERT_FALSE(g.pending());
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(6001));   // once only
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS + 5));

  // poll but no screen -> reverts at the timeout
  g.begin(1000, true, false);
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS - 1));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS + 1));

  // screen but no poll -> reverts
  g.begin(0, true, false);
  g.screenPresented();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(OTA_VALIDATE_TIMEOUT_MS));

  // validated just before the deadline is still valid
  g.begin(0, true, false);
  g.screenPresented();
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Validate, g.update(OTA_VALIDATE_TIMEOUT_MS - 1));

  // BB_FAIL_VALIDATION: everything is satisfied but it never validates; the timeout reverts it
  g.begin(0, true, true);
  g.screenPresented();
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(OTA_VALIDATE_TIMEOUT_MS - 1));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(OTA_VALIDATE_TIMEOUT_MS));

  // millis() wrap-around
  g.begin(0xFFFFFF00u, true, false);
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(100));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(0xFFFFFF00u + OTA_VALIDATE_TIMEOUT_MS));
}




// ---- crash fallback
static const uint32_t FW_A = 0xAAAA0001;

// One boot: the previous boot ran `ranS` seconds (ticked once a second, last tick at ranS), then `reason`.
static CrashBootResult bootAfter(CrashRecord &r, uint32_t ranS, ResetReason reason, uint32_t fw = FW_A) {
  crashGuardTick(r, ranS);
  return crashGuardBoot(r, reason, fw);
}
static CrashRecord freshRecord() {
  CrashRecord r;
  memset(&r, 0xA5, sizeof r);   // RTC_NOINIT contents are garbage after a power loss
  crashGuardBoot(r, ResetReason::PowerOn, FW_A);
  return r;
}


// Three quick power-cycles open Wi-Fi setup (core/quick_power.h). `run` = one boot: reason, how long it stayed on.
// Returns whether it triggered; `nvs` is the stored count, written only when update() says so.
static bool quickBoot(uint8_t &nvs, ResetReason reason, uint32_t onMs, int *writes = nullptr) {
  QuickPower q;
  const bool trigger = q.begin(nvs, reason);
  for (uint32_t t = 0; t <= onMs; t += 100)
    if (q.update(t)) {
      nvs = q.value();
      if (writes) (*writes)++;
    }
  return trigger;
}

static void test_quick_power_cycles() {
  uint8_t nvs = 0;
  // on 2-10 s, three times: the third power-on opens Wi-Fi setup, and the count starts over
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
  TEST_ASSERT_EQUAL(1, nvs);
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 9900));
  TEST_ASSERT_EQUAL(2, nvs);
  TEST_ASSERT_TRUE(quickBoot(nvs, ResetReason::PowerOn, 500));
  TEST_ASSERT_EQUAL(0, nvs);
  // ... the reboot into the portal is a software reset: nothing
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::Software, 5000));
  TEST_ASSERT_EQUAL(0, nvs);
  // on 10 s or more: not quick, the count goes back to 0
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 10000));
  TEST_ASSERT_EQUAL(0, nvs);
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
  TEST_ASSERT_EQUAL(2, nvs);
  TEST_ASSERT_TRUE(quickBoot(nvs, ResetReason::PowerOn, 60000));
  // under 2 s (a plug bounce, or off before the panel lit): not counted, and the count is kept
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 1900));
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 300));
  TEST_ASSERT_EQUAL(1, nvs);
  TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
  TEST_ASSERT_TRUE(quickBoot(nvs, ResetReason::PowerOn, 5000));
  // only power-on resets count: an OTA or self-heal restart (software), a crash, a brownout, the reset button or a
  // watchdog in between breaks the run
  for (ResetReason r : {ResetReason::Software, ResetReason::Panic, ResetReason::TaskWdt, ResetReason::IntWdt,
                        ResetReason::Wdt, ResetReason::Brownout, ResetReason::External, ResetReason::Unknown,
                        ResetReason::DeepSleep, ResetReason::Other}) {
    nvs = 0;
    TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
    TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
    TEST_ASSERT_EQUAL(2, nvs);
    TEST_ASSERT_FALSE(quickBoot(nvs, r, 5000));   // never a trigger, whatever the count
    TEST_ASSERT_EQUAL(0, nvs);
    TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
    TEST_ASSERT_EQUAL(1, nvs);
  }
  // a damaged stored value never triggers
  for (uint8_t bad : {3, 7, 255}) {
    nvs = bad;
    TEST_ASSERT_FALSE(quickBoot(nvs, ResetReason::PowerOn, 5000));
    TEST_ASSERT_EQUAL(1, nvs);
  }
  // flash wear: a normal power-on writes twice (2 s, 10 s), a long-running restart at most once, and nothing at all
  // when the count is already 0
  int writes = 0;
  nvs = 0;
  quickBoot(nvs, ResetReason::PowerOn, 60000, &writes);
  TEST_ASSERT_EQUAL(2, writes);
  writes = 0;
  quickBoot(nvs, ResetReason::Software, 60000, &writes);
  TEST_ASSERT_EQUAL(0, writes);
  nvs = 2;
  quickBoot(nvs, ResetReason::Panic, 60000, &writes);
  TEST_ASSERT_EQUAL(1, writes);
}

static void test_crash_reason_classes() {
  for (ResetReason r : {ResetReason::Panic, ResetReason::IntWdt, ResetReason::TaskWdt, ResetReason::Wdt, ResetReason::Brownout})
    TEST_ASSERT_TRUE(resetIsAbnormal(r));
  for (ResetReason r : {ResetReason::PowerOn, ResetReason::External, ResetReason::Software, ResetReason::DeepSleep,
                        ResetReason::Unknown, ResetReason::Other})
    TEST_ASSERT_FALSE(resetIsAbnormal(r));
  TEST_ASSERT_TRUE(resetClearsHistory(ResetReason::PowerOn));
  TEST_ASSERT_TRUE(resetClearsHistory(ResetReason::External));
  TEST_ASSERT_FALSE(resetClearsHistory(ResetReason::Software));
  TEST_ASSERT_FALSE(resetClearsHistory(ResetReason::Panic));
  TEST_ASSERT_EQUAL_STRING("TASK_WDT", resetReasonName(ResetReason::TaskWdt));
  TEST_ASSERT_EQUAL_STRING("BROWNOUT", resetReasonName(ResetReason::Brownout));
}

static void test_crash_power_on_starts_clean() {
  CrashRecord r;
  memset(&r, 0xFF, sizeof r);   // garbage
  CrashBootResult b = crashGuardBoot(r, ResetReason::PowerOn, FW_A);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_FALSE(b.safe);
  TEST_ASSERT_FALSE(b.abnormal);
  TEST_ASSERT_TRUE(crashRecordValid(r));
  // garbage record after a panic (RTC memory lost): start over but still count this crash
  memset(&r, 0x5A, sizeof r);
  b = crashGuardBoot(r, ResetReason::Panic, FW_A);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_TRUE(b.abnormal);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_three_in_ten_minutes_enters_safe_mode() {
  CrashRecord r = freshRecord();
  CrashBootResult b = bootAfter(r, 120, ResetReason::Panic);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
  TEST_ASSERT_FALSE(b.safe);
  b = bootAfter(r, 90, ResetReason::TaskWdt);
  TEST_ASSERT_EQUAL(2, b.recentCrashes);
  TEST_ASSERT_FALSE(b.safe);
  b = bootAfter(r, 60, ResetReason::Brownout);
  TEST_ASSERT_EQUAL(3, b.recentCrashes);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_TRUE(b.enteredNow);
  TEST_ASSERT_TRUE(b.brownout);
  TEST_ASSERT_EQUAL_UINT32(1, r.safeEntries);
  TEST_ASSERT_EQUAL_UINT32(3, r.abnormalTotal);
  // a normal (software) reboot in safe mode stays in safe mode; entering is not repeated
  b = bootAfter(r, 30, ResetReason::Software);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_FALSE(b.enteredNow);
  TEST_ASSERT_EQUAL_UINT32(1, r.safeEntries);
}

static void test_crash_spread_out_does_not_enter_safe_mode() {
  CrashRecord r = freshRecord();
  CrashBootResult b;
  for (int i = 0; i < 6; i++) {   // one crash every 400 s: never 3 inside 600 s
    b = bootAfter(r, 400, ResetReason::Panic);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_TRUE(b.recentCrashes <= 2);
  }
  TEST_ASSERT_EQUAL_UINT32(6, r.abnormalTotal);
  // exactly on the window edge counts, one second later does not
  r = freshRecord();
  bootAfter(r, 0, ResetReason::Panic);                 // t = 0
  bootAfter(r, 300, ResetReason::Panic);               // t = 300
  b = bootAfter(r, CRASH_WINDOW_S - 300, ResetReason::Panic);   // t = 600
  TEST_ASSERT_TRUE(b.safe);
  r = freshRecord();
  bootAfter(r, 0, ResetReason::Panic);
  bootAfter(r, 300, ResetReason::Panic);
  b = bootAfter(r, CRASH_WINDOW_S - 300 + 1, ResetReason::Panic);   // t = 601
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_software_resets_do_not_count() {
  CrashRecord r = freshRecord();
  for (int i = 0; i < 10; i++) {   // OTA reboots, WiFi-setup restarts, rollbacks: normal
    const CrashBootResult b = bootAfter(r, 20, ResetReason::Software);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_EQUAL(0, b.recentCrashes);
  }
  // history survives a software reset in between
  bootAfter(r, 20, ResetReason::Panic);
  bootAfter(r, 20, ResetReason::Software);
  const CrashBootResult b = bootAfter(r, 20, ResetReason::Panic);
  TEST_ASSERT_EQUAL(2, b.recentCrashes);
}

static void test_crash_power_cycle_and_reset_button_clear() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  CrashBootResult b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 10, ResetReason::PowerOn);   // unplugged and plugged in again
  TEST_ASSERT_FALSE(b.safe);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_EQUAL_UINT32(0, r.abnormalTotal);
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 10, ResetReason::External);   // RESET button or a USB flash
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_new_firmware_and_corruption_start_over() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  CrashBootResult b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 10, ResetReason::Software, 0xBBBB0002);   // OTA delivered a different version
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_FALSE(b.safe);
  // corrupted record (checksum): start over
  r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  crashGuardTick(r, 20);
  r.crashS[0] ^= 1;
  TEST_ASSERT_FALSE(crashRecordValid(r));
  b = crashGuardBoot(r, ResetReason::Panic, FW_A);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
  TEST_ASSERT_EQUAL_UINT32(crashFwHash("0.3.0"), crashFwHash("0.3.0"));
  TEST_ASSERT_TRUE(crashFwHash("0.3.0") != crashFwHash("0.3.1"));
}

static void test_crash_safe_mode_ends_after_30_min_without_crash() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  CrashBootResult b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_EQUAL_UINT32(SAFE_EXIT_S, crashSafeRemainingS(r, 0));
  TEST_ASSERT_FALSE(crashGuardTick(r, SAFE_EXIT_S - 1));
  TEST_ASSERT_TRUE(r.safe);
  TEST_ASSERT_EQUAL_UINT32(1, crashSafeRemainingS(r, SAFE_EXIT_S - 1));
  TEST_ASSERT_TRUE(crashGuardTick(r, SAFE_EXIT_S));   // exactly 30 min: leaves, reported once
  TEST_ASSERT_FALSE(r.safe);
  TEST_ASSERT_EQUAL_UINT32(0, crashSafeRemainingS(r, SAFE_EXIT_S));
  TEST_ASSERT_FALSE(crashGuardTick(r, SAFE_EXIT_S + 1));
  // and the history is gone: it takes 3 fresh crashes to come back
  b = bootAfter(r, SAFE_EXIT_S + 5, ResetReason::Panic);
  TEST_ASSERT_FALSE(b.safe);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
}

static void test_crash_crash_in_safe_mode_restarts_the_30_minutes() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(r.safe);
  // 25 min later it crashes again: the old crashes have left the 10-min window, but safe mode stays
  CrashBootResult b = bootAfter(r, 25 * 60, ResetReason::TaskWdt);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_FALSE(b.enteredNow);
  TEST_ASSERT_EQUAL_UINT32(SAFE_EXIT_S, crashSafeRemainingS(r, 0));   // the clock restarted at this crash
  TEST_ASSERT_FALSE(crashGuardTick(r, SAFE_EXIT_S - 1));
  TEST_ASSERT_TRUE(crashGuardTick(r, SAFE_EXIT_S));
  // a software reboot after the 30 min has passed (power-fail-free): the boot itself clears safe mode
  r = freshRecord();
  bootAfter(r, 5, ResetReason::Panic);
  bootAfter(r, 5, ResetReason::Panic);
  bootAfter(r, 5, ResetReason::Panic);
  TEST_ASSERT_TRUE(r.safe);
  b = bootAfter(r, SAFE_EXIT_S - 10, ResetReason::Software);   // 29:50 since the last crash: still safe
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 20, ResetReason::Software);                 // now past 30 min
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_keeps_only_the_newest_crashes() {
  CrashRecord r = freshRecord();
  for (int i = 0; i < 20; i++) bootAfter(r, 1000, ResetReason::Panic);   // far apart: never safe
  TEST_ASSERT_TRUE(r.nCrash <= CRASH_LIMIT);
  TEST_ASSERT_EQUAL_UINT32(20, r.abnormalTotal);
  TEST_ASSERT_FALSE(r.safe);
}

// ---- self-heal restarts
static HealInputs healIn(uint32_t nowMs, bool wifiUp, bool failing, uint32_t largest = 100000) {
  HealInputs in;
  in.nowMs = nowMs;
  in.wifiUp = wifiUp;
  in.relayFailing = failing;
  in.largestInternal = largest;
  return in;
}

static void test_self_heal_relay_stuck_after_15_min() {
  SelfHeal h;
  const uint32_t t0 = 5000;
  uint32_t t = t0;
  for (; t < t0 + HEAL_RELAY_STUCK_MS; t += 1000)
    TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(healIn(t, true, true)));
  TEST_ASSERT_EQUAL_UINT32(HEAL_RELAY_STUCK_MS - 1000, h.relayStuckForMs(t - 1000));
  TEST_ASSERT_EQUAL((int)HealReason::RelayStuck, (int)h.update(healIn(t, true, true)));
  TEST_ASSERT_EQUAL_STRING("relay stuck", healReasonName(HealReason::RelayStuck));
  TEST_ASSERT_EQUAL_STRING("low memory", healReasonName(HealReason::LowMemory));
}

static void test_self_heal_good_poll_or_wifi_down_starts_over() {
  SelfHeal h;
  uint32_t t = 1000;
  for (; t < 1000 + HEAL_RELAY_STUCK_MS - 60000; t += 1000) h.update(healIn(t, true, true));
  h.update(healIn(t, true, false));   // one good poll
  TEST_ASSERT_EQUAL_UINT32(0, h.relayStuckForMs(t));
  for (uint32_t end = t + HEAL_RELAY_STUCK_MS - 60000; t < end; t += 1000)
    TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(healIn(t, true, true)));
  h.update(healIn(t, false, true));   // WiFi dropped: WiFi recovery's business, not ours
  TEST_ASSERT_EQUAL_UINT32(0, h.relayStuckForMs(t));
  for (uint32_t end = t + 2 * HEAL_RELAY_STUCK_MS; t < end; t += 1000)   // WiFi stays down: never
    TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(healIn(t, false, true)));
  // no relay poll at all (every feed switched off): never "failing", never a restart
  SelfHeal idle;
  for (uint32_t u = 1000; u < 3 * HEAL_RELAY_STUCK_MS; u += 1000)
    TEST_ASSERT_EQUAL((int)HealReason::None, (int)idle.update(healIn(u, true, false)));
}

static void test_self_heal_busy_and_hourly_limit() {
  SelfHeal h;
  uint32_t t = 1000;
  HealInputs in = healIn(t, true, true);
  in.busy = true;   // OTA download / pending verify / portal: never now
  for (; t <= 1000 + 2 * HEAL_RELAY_STUCK_MS; t += 1000) {
    in.nowMs = t;
    TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(in));
  }
  in.busy = false;
  in.nowMs = t;
  TEST_ASSERT_EQUAL((int)HealReason::RelayStuck, (int)h.update(in));   // at once when the update is done
  // the last relay restart was 59 min 59 s ago: held, and says so
  in.sinceRelayHealS = HEAL_MIN_GAP_S - 1;
  TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(in));
  TEST_ASSERT_TRUE(h.relayHeld());
  in.sinceRelayHealS = HEAL_MIN_GAP_S;
  TEST_ASSERT_EQUAL((int)HealReason::RelayStuck, (int)h.update(in));
  // the memory limit is separate
  in.sinceMemHealS = 0;
  TEST_ASSERT_EQUAL((int)HealReason::RelayStuck, (int)h.update(in));
}

static void test_self_heal_low_memory_for_10_min() {
  SelfHeal h;
  uint32_t t = 1000;
  for (; t < 1000 + HEAL_LOW_MEM_MS - 120000; t += 1000)
    TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(healIn(t, true, false, HEAL_LOW_BLOCK_BYTES - 1)));
  h.update(healIn(t, true, false, HEAL_LOW_BLOCK_BYTES));   // one sample at the limit: starts over
  TEST_ASSERT_EQUAL_UINT32(0, h.lowMemForMs(t));
  t += 1000;
  const uint32_t start = t;
  for (; t < start + HEAL_LOW_MEM_MS; t += 1000)
    TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(healIn(t, false, false, 4000)));   // WiFi state irrelevant
  TEST_ASSERT_EQUAL((int)HealReason::LowMemory, (int)h.update(healIn(t, false, false, 4000)));
  HealInputs in = healIn(t, false, false, 4000);
  in.sinceMemHealS = 600;   // restarted for memory 10 min ago: held
  TEST_ASSERT_EQUAL((int)HealReason::None, (int)h.update(in));
  TEST_ASSERT_TRUE(h.memHeld());
  // both due: memory first
  SelfHeal both;
  uint32_t u = 1000;
  for (; u < 1000 + HEAL_RELAY_STUCK_MS; u += 1000) both.update(healIn(u, true, true, 4000));
  TEST_ASSERT_EQUAL((int)HealReason::LowMemory, (int)both.update(healIn(u, true, true, 4000)));
}

// The relay is down for good: the board restarts once, then at most once an hour, across the restarts themselves,
// and the restarts never count as crashes.
static void test_self_heal_relay_down_restarts_at_most_hourly() {
  CrashRecord r = freshRecord();
  bootAfter(r, 0, ResetReason::Software);
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, crashSinceHealS(r, 1, 0));
  int restarts = 0;
  uint32_t totalS = 0, lastRestartAtS = 0;
  for (int boot = 0; boot < 6; boot++) {
    SelfHeal h;
    uint32_t up = 0;
    HealReason why = HealReason::None;
    for (up = 1; up < 4 * 3600 && why == HealReason::None; up++) {
      crashGuardTick(r, up);
      HealInputs in = healIn(up * 1000, true, true);
      in.sinceRelayHealS = crashSinceHealS(r, 1, up);
      in.sinceMemHealS = crashSinceHealS(r, 2, up);
      why = h.update(in);
    }
    TEST_ASSERT_EQUAL((int)HealReason::RelayStuck, (int)why);
    up--;
    if (restarts) TEST_ASSERT_TRUE(totalS + up - lastRestartAtS >= HEAL_MIN_GAP_S);
    else TEST_ASSERT_EQUAL_UINT32(1 + HEAL_RELAY_STUCK_MS / 1000, up);   // the first one 15 min after the first failure
    crashNoteHealRestart(r, (uint8_t)why, up);
    totalS += up;
    lastRestartAtS = totalS;
    restarts++;
    const CrashBootResult b = crashGuardBoot(r, ResetReason::Software, FW_A);   // ESP.restart()
    TEST_ASSERT_FALSE(b.abnormal);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_EQUAL(0, b.recentCrashes);
    TEST_ASSERT_EQUAL((int)HealReason::RelayStuck, (int)crashTakeHealPending(r));
    TEST_ASSERT_EQUAL(0, (int)crashTakeHealPending(r));   // read once
    TEST_ASSERT_TRUE(crashRecordValid(r));
  }
  TEST_ASSERT_EQUAL_UINT32(6, r.healTotal);
  TEST_ASSERT_EQUAL_UINT32(0, r.abnormalTotal);
  // a crash in between does not reset the hourly limit; a power cycle does
  crashNoteHealRestart(r, 1, 100);
  bootAfter(r, 100, ResetReason::Panic);
  TEST_ASSERT_TRUE(crashSinceHealS(r, 1, 10) < HEAL_MIN_GAP_S);
  bootAfter(r, 10, ResetReason::PowerOn);
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, crashSinceHealS(r, 1, 0));
  TEST_ASSERT_EQUAL_UINT32(0, r.healTotal);
}

// ---- watchdog supervision of blocked tasks
static void test_block_guard() {
  BlockGuard g;
  TEST_ASSERT_EQUAL(-1, g.overdue(1000000, WDT_BLOCKING_MAX_MS));
  g.enter(0, 1000);
  g.enter(1, 50000);
  TEST_ASSERT_TRUE(g.blocked(0));
  TEST_ASSERT_EQUAL(-1, g.overdue(1000 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));       // exactly at the limit: ok
  TEST_ASSERT_EQUAL(0, g.overdue(1001 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));
  g.leave(0);
  TEST_ASSERT_FALSE(g.blocked(0));
  TEST_ASSERT_EQUAL(-1, g.overdue(1001 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));
  TEST_ASSERT_EQUAL(1, g.overdue(50001 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));
  g.enter(2, 0);   // time 0 is stored as 1: still counts as blocked
  TEST_ASSERT_TRUE(g.blocked(2));
  g.enter(9, 5);   // out of range: ignored
  g.leave(-1);
  // wrap-around of millis()
  BlockGuard w;
  w.enter(0, 0xFFFFFFF0u);
  TEST_ASSERT_EQUAL(-1, w.overdue(100, WDT_BLOCKING_MAX_MS));
  TEST_ASSERT_EQUAL(0, w.overdue(WDT_BLOCKING_MAX_MS + 0x20u, WDT_BLOCKING_MAX_MS));
  TEST_ASSERT_TRUE(WDT_BLOCKING_MAX_MS > WDT_TIMEOUT_S * 1000);   // supervision is a longer leash than a plain feed
}


static void test_wifi_recovery_reconnect_schedule() {
  WifiRecovery r;
  const uint32_t t0 = 50000;
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0 - 1000, true, true));   // up: nothing
  TEST_ASSERT_EQUAL_UINT32(0, r.downForMs(t0));
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0, false, true));         // outage starts
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0 + WIFI_RECONNECT_AFTER_MS - 1, false, true));
  TEST_ASSERT_EQUAL(WifiAction::Reconnect, r.update(t0 + WIFI_RECONNECT_AFTER_MS, false, true));
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0 + WIFI_RECONNECT_AFTER_MS + 1, false, true));   // once, not every loop
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0 + WIFI_RECONNECT_AFTER_MS + WIFI_RECONNECT_EVERY_MS - 1, false, true));
  TEST_ASSERT_EQUAL(WifiAction::Reconnect, r.update(t0 + WIFI_RECONNECT_AFTER_MS + WIFI_RECONNECT_EVERY_MS, false, true));
  TEST_ASSERT_EQUAL_UINT32(2, r.reconnects());
  TEST_ASSERT_EQUAL_UINT32(WIFI_RECONNECT_AFTER_MS + WIFI_RECONNECT_EVERY_MS, r.downForMs(t0 + WIFI_RECONNECT_AFTER_MS + WIFI_RECONNECT_EVERY_MS));
}

static void test_wifi_recovery_restart_after_15_min() {
  TEST_ASSERT_EQUAL_UINT32(15UL * 60 * 1000, WIFI_RESTART_AFTER_MS);
  TEST_ASSERT_EQUAL_UINT32(30000, WIFI_RECONNECT_AFTER_MS);
  TEST_ASSERT_EQUAL_UINT32(30000, WIFI_RECONNECT_EVERY_MS);
  WifiRecovery r;
  const uint32_t t0 = 1000;
  int reconnects = 0;
  for (uint32_t t = t0; t < t0 + WIFI_RESTART_AFTER_MS; t += 100) {   // a loop every 100 ms
    const WifiAction a = r.update(t, false, true);
    TEST_ASSERT_TRUE(a != WifiAction::Restart);
    if (a == WifiAction::Reconnect) reconnects++;
  }
  TEST_ASSERT_EQUAL(29, reconnects);   // at 30 s, 60 s ... 870 s
  TEST_ASSERT_EQUAL(WifiAction::Restart, r.update(t0 + WIFI_RESTART_AFTER_MS, false, true));
  TEST_ASSERT_EQUAL(WifiAction::Restart, r.update(t0 + WIFI_RESTART_AFTER_MS + 5, false, true));   // until it happens
}

static void test_wifi_recovery_reconnect_clears_the_outage() {
  WifiRecovery r;
  r.update(1000, false, true);
  TEST_ASSERT_EQUAL(WifiAction::Reconnect, r.update(1000 + WIFI_RECONNECT_AFTER_MS, false, true));
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(10UL * 60 * 1000, true, true));   // back up after ~10 min
  TEST_ASSERT_EQUAL_UINT32(0, r.downForMs(10UL * 60 * 1000));
  TEST_ASSERT_EQUAL_UINT32(0, r.reconnects());
  // a new outage starts its own timers: no restart 15 min after the FIRST outage began
  const uint32_t t1 = 11UL * 60 * 1000;
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t1, false, true));
  TEST_ASSERT_EQUAL(WifiAction::Reconnect, r.update(t1 + WIFI_RECONNECT_AFTER_MS, false, true));
  TEST_ASSERT_TRUE(r.update(1000 + WIFI_RESTART_AFTER_MS, false, true) != WifiAction::Restart);
  TEST_ASSERT_TRUE(r.update(t1 + WIFI_RESTART_AFTER_MS - 1, false, true) != WifiAction::Restart);
  TEST_ASSERT_EQUAL(WifiAction::Restart, r.update(t1 + WIFI_RESTART_AFTER_MS, false, true));
}

static void test_wifi_recovery_idle_while_portal_or_no_credentials() {
  WifiRecovery r;
  // portal open / no saved network: never act, however long the link is down
  for (uint32_t t = 0; t <= 2 * WIFI_RESTART_AFTER_MS; t += 1000) TEST_ASSERT_EQUAL(WifiAction::None, r.update(t, false, false));
  TEST_ASSERT_EQUAL_UINT32(0, r.downForMs(2 * WIFI_RESTART_AFTER_MS));
  // canAct again: the outage timer starts fresh
  const uint32_t t0 = 2 * WIFI_RESTART_AFTER_MS + 1000;
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0, false, true));
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0 + WIFI_RECONNECT_AFTER_MS - 1, false, true));
  TEST_ASSERT_EQUAL(WifiAction::Reconnect, r.update(t0 + WIFI_RECONNECT_AFTER_MS, false, true));
  // the portal opening mid-outage stops it (the portal for unverified credentials, core/new_wifi.h)
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0 + WIFI_RESTART_AFTER_MS, false, false));
}

static void test_wifi_recovery_millis_wrap() {
  WifiRecovery r;
  const uint32_t t0 = 0xFFFFFFFFu - 10000;   // millis() wraps ~10 s into the outage
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0, false, true));
  TEST_ASSERT_EQUAL(WifiAction::None, r.update(t0 + 20000, false, true));
  TEST_ASSERT_EQUAL(WifiAction::Reconnect, r.update(t0 + WIFI_RECONNECT_AFTER_MS, false, true));
  TEST_ASSERT_EQUAL_UINT32(WIFI_RECONNECT_AFTER_MS, r.downForMs(t0 + WIFI_RECONNECT_AFTER_MS));
  TEST_ASSERT_EQUAL(WifiAction::Restart, r.update(t0 + WIFI_RESTART_AFTER_MS, false, true));
  // an outage that starts at millis() == 0 is still tracked (0 is the "no outage" marker, so it counts from 1 ms)
  WifiRecovery z;
  TEST_ASSERT_EQUAL(WifiAction::None, z.update(0, false, true));
  TEST_ASSERT_EQUAL(WifiAction::Reconnect, z.update(WIFI_RECONNECT_AFTER_MS + 1, false, true));
}

// ---- new (unverified) Wi-Fi credentials: core/new_wifi.h
static void test_new_wifi_constants() {
  TEST_ASSERT_EQUAL_UINT32(2UL * 60 * 1000, NEW_WIFI_GIVEUP_MS);
  TEST_ASSERT_EQUAL_UINT32(5UL * 60 * 1000, NEW_WIFI_PORTAL_IDLE_MS);
  TEST_ASSERT_EQUAL_UINT32(15UL * 60 * 1000, NEW_WIFI_PORTAL_MAX_MS);
  TEST_ASSERT_TRUE(NEW_WIFI_GIVEUP_MS < WIFI_RESTART_AFTER_MS);   // the portal comes back long before a restart
}

static void test_new_wifi_unverified_opens_portal_after_giveup() {
  NewWifiGuard g;
  g.begin(false);
  const uint32_t t0 = 1500;   // first loop after boot
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t0, false, true, false, false));
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t0 + NEW_WIFI_GIVEUP_MS - 1, false, true, false, false));
  TEST_ASSERT_FALSE(g.savedNetworkFailed());
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal, g.update(t0 + NEW_WIFI_GIVEUP_MS, false, true, false, false));
  TEST_ASSERT_EQUAL_UINT32(1, g.reopens());
  // the portal is open now: once, not every loop, and the panel shows CHECK PASSWORD
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t0 + NEW_WIFI_GIVEUP_MS + 5, false, true, true, false));
  TEST_ASSERT_TRUE(g.savedNetworkFailed());
  TEST_ASSERT_FALSE(g.verified());
}

static void test_new_wifi_verified_never_opens_portal() {
  NewWifiGuard g;
  g.begin(true);   // connected once before: a router reboot or power cut must never send it back to setup
  for (uint32_t t = 0; t <= 4UL * 3600 * 1000; t += 1000)
    TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t, false, true, false, false));
  TEST_ASSERT_EQUAL_UINT32(0, g.reopens());
  TEST_ASSERT_FALSE(g.savedNetworkFailed());
  // up again: nothing to store, it was verified already
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(5UL * 3600 * 1000, true, true, false, false));
}

static void test_new_wifi_connect_before_giveup_verifies() {
  NewWifiGuard g;
  g.begin(false);
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(1000, false, true, false, false));
  TEST_ASSERT_EQUAL(NewWifiAction::Verified, g.update(1000 + NEW_WIFI_GIVEUP_MS - 1, true, true, false, false));
  TEST_ASSERT_TRUE(g.verified());
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(1000 + NEW_WIFI_GIVEUP_MS, true, true, false, false));   // once
  // it drops later (router reboot): the portal never comes back, however long
  for (uint32_t t = 10UL * 60 * 1000; t <= 3UL * 3600 * 1000; t += 1000)
    TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t, false, true, false, false));
  TEST_ASSERT_EQUAL_UINT32(0, g.reopens());
}

static void test_new_wifi_idle_portal_closes_and_retries() {
  NewWifiGuard g;
  g.begin(false);
  uint32_t t = 1000;
  g.update(t, false, true, false, false);
  t += NEW_WIFI_GIVEUP_MS;
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal, g.update(t, false, true, false, false));
  const uint32_t open1 = t + 10;
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(open1, false, true, true, false));
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(open1 + NEW_WIFI_PORTAL_IDLE_MS - 1, false, true, true, false));
  TEST_ASSERT_EQUAL(NewWifiAction::ClosePortal, g.update(open1 + NEW_WIFI_PORTAL_IDLE_MS, false, true, true, false));
  TEST_ASSERT_FALSE(g.savedNetworkFailed());
  // the saved network gets another NEW_WIFI_GIVEUP_MS from the close, then the portal again: the cycle repeats
  const uint32_t closed = open1 + NEW_WIFI_PORTAL_IDLE_MS + 1000;   // shutdownConfigPortal takes ~1 s
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(closed, false, true, false, false));
  TEST_ASSERT_EQUAL(NewWifiAction::None,
                    g.update(open1 + NEW_WIFI_PORTAL_IDLE_MS + NEW_WIFI_GIVEUP_MS - 1, false, true, false, false));
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal,
                    g.update(open1 + NEW_WIFI_PORTAL_IDLE_MS + NEW_WIFI_GIVEUP_MS, false, true, false, false));
  TEST_ASSERT_EQUAL_UINT32(2, g.reopens());
  // this time the router is back during the retry window: verified, and the cycle ends for good
  NewWifiGuard h;
  h.begin(false);
  h.update(0, false, true, false, false);
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal, h.update(NEW_WIFI_GIVEUP_MS, false, true, false, false));
  TEST_ASSERT_EQUAL(NewWifiAction::None, h.update(NEW_WIFI_GIVEUP_MS + 1, false, true, true, false));
  TEST_ASSERT_EQUAL(NewWifiAction::ClosePortal,
                    h.update(NEW_WIFI_GIVEUP_MS + 1 + NEW_WIFI_PORTAL_IDLE_MS, false, true, true, false));
  TEST_ASSERT_EQUAL(NewWifiAction::Verified,
                    h.update(NEW_WIFI_GIVEUP_MS + NEW_WIFI_PORTAL_IDLE_MS + 30000, true, true, false, false));
  for (uint32_t u = 30UL * 60 * 1000; u <= 3UL * 3600 * 1000; u += 1000)
    TEST_ASSERT_EQUAL(NewWifiAction::None, h.update(u, false, true, false, false));
}

static void test_new_wifi_phone_keeps_portal_open_until_max() {
  NewWifiGuard g;
  g.begin(false);
  g.update(0, false, true, false, false);
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal, g.update(NEW_WIFI_GIVEUP_MS, false, true, false, false));
  const uint32_t open = NEW_WIFI_GIVEUP_MS + 5;
  g.update(open, false, true, true, false);
  // a phone joins after 4 min and stays: no idle close while it is there
  uint32_t t = open + 4UL * 60 * 1000;
  for (; t < open + NEW_WIFI_PORTAL_MAX_MS; t += 1000)
    TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t, false, true, true, true));
  // ... but never longer than NEW_WIFI_PORTAL_MAX_MS (a phone that rejoins the open network by itself cannot hold it)
  TEST_ASSERT_EQUAL(NewWifiAction::ClosePortal, g.update(open + NEW_WIFI_PORTAL_MAX_MS, false, true, true, true));
  // the phone leaves mid-way: the idle time counts from when it was last seen
  NewWifiGuard h;
  h.begin(false);
  h.update(0, false, true, false, false);
  h.update(NEW_WIFI_GIVEUP_MS, false, true, false, false);
  const uint32_t o = NEW_WIFI_GIVEUP_MS + 5;
  h.update(o, false, true, true, false);
  h.update(o + 3UL * 60 * 1000, false, true, true, true);   // last seen 3 min in
  TEST_ASSERT_EQUAL(NewWifiAction::None,
                    h.update(o + 3UL * 60 * 1000 + NEW_WIFI_PORTAL_IDLE_MS - 1, false, true, true, false));
  TEST_ASSERT_EQUAL(NewWifiAction::ClosePortal,
                    h.update(o + 3UL * 60 * 1000 + NEW_WIFI_PORTAL_IDLE_MS, false, true, true, false));
}

static void test_new_wifi_first_setup_portal() {
  NewWifiGuard g;
  g.begin(false);
  // no saved network: the first-setup portal stays open, used or not (there is nothing to retry)
  for (uint32_t t = 0; t <= 2UL * 3600 * 1000; t += 1000)
    TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t, false, false, true, false));
  TEST_ASSERT_FALSE(g.savedNetworkFailed());
  // a network saved there that does not connect (WiFiManager keeps the portal open and the network saved): it is
  // treated like the reopened portal, CHECK PASSWORD, closes when idle and the saved network is tried again
  const uint32_t t1 = 2UL * 3600 * 1000 + 60000;
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t1, false, true, true, true));
  TEST_ASSERT_TRUE(g.savedNetworkFailed());
  TEST_ASSERT_EQUAL(NewWifiAction::ClosePortal, g.update(t1 + NEW_WIFI_PORTAL_IDLE_MS, false, true, true, false));
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal,
                    g.update(t1 + NEW_WIFI_PORTAL_IDLE_MS + NEW_WIFI_GIVEUP_MS, false, true, false, false));
  // a network saved there that works: verified (net.cpp then restarts)
  NewWifiGuard h;
  h.begin(false);
  h.update(0, false, false, true, false);
  TEST_ASSERT_EQUAL(NewWifiAction::Verified, h.update(90000, true, true, true, true));
}

static void test_new_wifi_reopened_portal_closes_without_saved_flag() {
  // In the portal the STA is switched off; if "saved network?" then reads false, the portal this unit opened must
  // still close and retry, never strand the board in a portal nobody uses.
  NewWifiGuard g;
  g.begin(false);
  g.update(0, false, true, false, false);
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal, g.update(NEW_WIFI_GIVEUP_MS, false, true, false, false));
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(NEW_WIFI_GIVEUP_MS + 5, false, false, true, false));
  TEST_ASSERT_TRUE(g.savedNetworkFailed());
  TEST_ASSERT_EQUAL(NewWifiAction::ClosePortal,
                    g.update(NEW_WIFI_GIVEUP_MS + 5 + NEW_WIFI_PORTAL_IDLE_MS, false, false, true, false));
}

static void test_new_wifi_millis_wrap() {
  NewWifiGuard g;
  g.begin(false);
  const uint32_t t0 = 0xFFFFFFFFu - 30000;   // millis() wraps 30 s into the attempt
  g.update(t0, false, true, false, false);
  TEST_ASSERT_EQUAL(NewWifiAction::None, g.update(t0 + 60000, false, true, false, false));
  TEST_ASSERT_EQUAL(NewWifiAction::OpenPortal, g.update(t0 + NEW_WIFI_GIVEUP_MS, false, true, false, false));
  const uint32_t o = t0 + NEW_WIFI_GIVEUP_MS;
  g.update(o, false, true, true, false);
  TEST_ASSERT_EQUAL(NewWifiAction::ClosePortal, g.update(o + NEW_WIFI_PORTAL_IDLE_MS, false, true, true, false));
}

// Both units together, as net.cpp drives them: unverified credentials cycle attempt / portal and never restart the
// board (WifiRecovery stands down while the portal is open); a verified network never sees the portal.
static void simulateWifi(bool verifiedAtBoot, uint32_t hours, uint32_t &opens, uint32_t &restarts) {
  NewWifiGuard g;
  WifiRecovery r;
  g.begin(verifiedAtBoot);
  bool portal = false;
  opens = restarts = 0;
  for (uint32_t t = 1500; t < hours * 3600UL * 1000; t += 500) {
    switch (g.update(t, false, true, portal, false)) {
      case NewWifiAction::OpenPortal:
        portal = true;
        opens++;
        break;
      case NewWifiAction::ClosePortal: portal = false; break;
      default: break;
    }
    if (r.update(t, false, !portal) == WifiAction::Restart) {
      restarts++;
      r = WifiRecovery();   // the board would restart here
    }
  }
}

static void test_new_wifi_with_recovery() {
  uint32_t opens = 0, restarts = 0;
  simulateWifi(false, 2, opens, restarts);
  TEST_ASSERT_EQUAL_UINT32(0, restarts);
  // attempt 2 min, portal 5 min (nobody joins), attempt 2 min, ...: 7 min a cycle
  TEST_ASSERT_EQUAL_UINT32(1 + (2 * 3600UL * 1000 - 1500 - NEW_WIFI_GIVEUP_MS) / (NEW_WIFI_GIVEUP_MS + NEW_WIFI_PORTAL_IDLE_MS),
                           opens);
  simulateWifi(true, 2, opens, restarts);
  TEST_ASSERT_EQUAL_UINT32(0, opens);
  TEST_ASSERT_EQUAL_UINT32(7, restarts);   // the patient recovery, unchanged: a restart every 15 min down
}

static void test_rising_edge() {
  RisingEdge e;
  TEST_ASSERT_FALSE(e.update(false));
  TEST_ASSERT_TRUE(e.update(true));    // link came up
  TEST_ASSERT_FALSE(e.update(true));
  TEST_ASSERT_FALSE(e.update(false));  // went down
  TEST_ASSERT_TRUE(e.update(true));    // came back
  RisingEdge first;
  TEST_ASSERT_TRUE(first.update(true));   // up on the very first check counts
}



// ------------------------------------------------------------------ OTA (station.tz), brightness, feeds
static const TzRule NY = tzRuleFor("America/New_York");
static int64_t et(int y, int mo, int d, int h, int mi = 0, int s = 0) { return tzToEpoch(NY, y, mo, d, h, mi, s); }

static void test_ota_decide() {
  const OtaManifest newer = manifestVer("0.2.0");
  OtaContext c = idleCtx();
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.0"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1-beta.3"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(manifestVer("0.2.0-beta.1"), c));
  c.currentVersion = "0.2.0-beta.1";
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(manifestVer("0.2.0"), c));   // beta board takes the stable release
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.2.0-beta.1"), c));
  c.currentVersion = "garbage";
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(newer, c));
  // 3 strikes (u! overrides)
  c = idleCtx();
  c.failedAttempts = OTA_MAX_ATTEMPTS - 1;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.failedAttempts = OTA_MAX_ATTEMPTS;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecide(newer, c));
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  // only download right after a good poll (manifest fetch); u! overrides
  c = idleCtx();
  c.lastPollGood = false;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipPollFailed, otaDecide(newer, c));
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1"), c));   // never a non-newer version
}

static void test_ota_manifest_url() {
  char u[200];
  otaManifestUrl("beta", u, sizeof u);
  TEST_ASSERT_EQUAL_STRING("https://github.com/RobP614/shack-board/releases/download/channels/beta.json", u);
  otaManifestUrl("stable", u, sizeof u);
  TEST_ASSERT_EQUAL_STRING("https://github.com/RobP614/shack-board/releases/download/channels/stable.json", u);
  otaManifestUrl("../evil", u, sizeof u);
  TEST_ASSERT_EQUAL_STRING("https://github.com/RobP614/shack-board/releases/download/channels/stable.json", u);
  otaManifestUrl(nullptr, u, sizeof u);
  TEST_ASSERT_TRUE(strstr(u, "stable.json") != nullptr);
}

static void test_ota_schedule() {
  TEST_ASSERT_EQUAL(20261204, otaNightKey(et(2026, 12, 4, 3, 10), NY));
  TEST_ASSERT_EQUAL(20261204, otaNightKey(et(2026, 12, 4, 23, 59), NY));
  TEST_ASSERT_EQUAL(20261205, otaNightKey(et(2026, 12, 5, 0, 1), NY));
  TEST_ASSERT_EQUAL(0, otaPickJitter(0));
  TEST_ASSERT_EQUAL(OTA_JITTER_MAX_S, otaPickJitter(OTA_JITTER_MAX_S));
  TEST_ASSERT_EQUAL(0, otaPickJitter(OTA_JITTER_MAX_S + 1));
  TEST_ASSERT_TRUE(otaPickJitter(0xFFFFFFFFu) <= OTA_JITTER_MAX_S);
  const int jit = 20 * 60;
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 2, 59, 59), NY, 0, 0));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 3, 0, 0), NY, 0, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 3, 19, 59), NY, jit, 0));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 3, 20, 0), NY, jit, 0));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 4, 29, 59), NY, jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 4, 30, 0), NY, jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 15, 0, 0), NY, jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 3, 30, 0), NY, jit, 20261204));   // once per night
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 5, 3, 30, 0), NY, jit, 20261204));
  TEST_ASSERT_FALSE(otaCheckDue(0, NY, 0, 0));
  // DST change nights
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 3, 8, 3, 30), NY, jit, 0));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 11, 1, 3, 30), NY, jit, 0));
  // the window follows station.tz, not Eastern: 03:30 in Los Angeles is 06:30 in New York
  const TzRule LA = tzRuleFor("America/Los_Angeles");
  const int64_t la0330 = tzToEpoch(LA, 2026, 12, 4, 3, 30, 0);
  TEST_ASSERT_TRUE(otaCheckDue(la0330, LA, jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(la0330, NY, jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 3, 30), LA, jit, 0));
  const TzRule UTCZ = tzRuleFor("UTC");
  TEST_ASSERT_TRUE(otaCheckDue(1796614200, UTCZ, 0, 0));   // 2026-12-07 03:30 UTC
}

static void test_ota_schedule_fires_once_per_night_and_retries() {
  for (int jit : {0, 1, 1234, OTA_JITTER_MAX_S}) {
    int lastDone = 0, fired = 0;
    const int64_t start = et(2026, 12, 4, 0, 0);
    for (int64_t t = start; t < start + 86400; t += 60)
      if (otaCheckDue(t, NY, jit, lastDone)) {
        fired++;
        lastDone = otaNightKey(t, NY);
      }
    TEST_ASSERT_EQUAL(1, fired);
  }
  const int jit = 10 * 60;
  int64_t lastFail = 0;
  int attempts = 0;
  const int64_t start = et(2026, 12, 4, 0, 0);
  for (int64_t t = start; t < start + 86400; t += 30)
    if (otaCheckDue(t, NY, jit, 0, lastFail)) {
      lastFail = t;
      attempts++;
    }
  TEST_ASSERT_EQUAL(8, attempts);   // 03:10, 03:20 ... 04:20
}

static void test_brightness_quiet_hours() {
  TEST_ASSERT_TRUE(inTimeWindow(22 * 60, 22 * 60, 7 * 60));
  TEST_ASSERT_TRUE(inTimeWindow(0, 22 * 60, 7 * 60));
  TEST_ASSERT_TRUE(inTimeWindow(7 * 60 - 1, 22 * 60, 7 * 60));
  TEST_ASSERT_FALSE(inTimeWindow(7 * 60, 22 * 60, 7 * 60));
  TEST_ASSERT_FALSE(inTimeWindow(22 * 60 - 1, 22 * 60, 7 * 60));
  TEST_ASSERT_TRUE(inTimeWindow(13 * 60, 12 * 60, 14 * 60));   // a daytime window
  TEST_ASSERT_FALSE(inTimeWindow(14 * 60, 12 * 60, 14 * 60));
  TEST_ASSERT_FALSE(inTimeWindow(600, 600, 600));               // start == end: never
  // the sun: day level above the horizon, night level from 6 degrees below, linear in between
  TEST_ASSERT_EQUAL(90, brightnessForSun(30, 90, 38));
  TEST_ASSERT_EQUAL(90, brightnessForSun(-0.833, 90, 38));
  TEST_ASSERT_EQUAL(38, brightnessForSun(-6, 90, 38));
  TEST_ASSERT_EQUAL(38, brightnessForSun(-40, 90, 38));
  TEST_ASSERT_EQUAL(64, brightnessForSun((-0.833 - 6) / 2, 90, 38));   // halfway: (90 + 38) / 2
  int prev = 90;
  for (double alt = -0.833; alt >= -6; alt -= 0.1) {   // never brighter as it gets darker
    const int v = brightnessForSun(alt, 90, 38);
    TEST_ASSERT_TRUE(v <= prev);
    prev = v;
  }
  TEST_ASSERT_EQUAL(BRIGHTNESS_CAP, brightnessForSun(10, 255, 38));
  TEST_ASSERT_EQUAL(20, brightnessForSun(-10, 20, 38));   // night never above day
  TEST_ASSERT_EQUAL(1, brightnessForSun(10, 0, 0));
  // no location: 06:00-17:59 day, else night; no clock: day
  TEST_ASSERT_EQUAL(90, brightnessForClock(true, 12 * 60, 90, 38));
  TEST_ASSERT_EQUAL(38, brightnessForClock(true, 18 * 60, 90, 38));
  TEST_ASSERT_EQUAL(38, brightnessForClock(true, 5 * 60 + 59, 90, 38));
  TEST_ASSERT_EQUAL(90, brightnessForClock(false, 23 * 60, 90, 38));
  TEST_ASSERT_EQUAL(90, BRIGHTNESS_CAP);
  TEST_ASSERT_EQUAL(38, BRIGHTNESS_NIGHT_DEFAULT);
}

// App::brightnessTarget follows sunset and civil dusk at the station (FN20, 2026-12-14: sunset about 16:30 EST, civil
// dusk about 17:00), and the clock rule without a location.
static void test_brightness_follows_the_sun() {
  App a;
  Clock c;
  c.source = TimeSource::Ntp;
  c.epoch = et(2026, 12, 14, 12, 0);
  TEST_ASSERT_EQUAL(90, a.brightnessTarget(c));   // no location, noon
  c.epoch = et(2026, 12, 14, 19, 0);
  TEST_ASSERT_EQUAL(38, a.brightnessTarget(c));   // no location, 19:00
  TEST_ASSERT_TRUE(postS(a.settings, "{\"station\":{\"grid\":\"FN20\"}}").ok);
  const Settings &s = a.settings.get();
  const SunDay sd = sunDay(et(2026, 12, 14, 0, 0), et(2026, 12, 15, 0, 0), s.lat, s.lon);
  c.epoch = et(2026, 12, 14, 12, 0);
  TEST_ASSERT_EQUAL(90, a.brightnessTarget(c));
  c.epoch = sd.set - 60;
  TEST_ASSERT_EQUAL(90, a.brightnessTarget(c));   // before sunset: day
  c.epoch = (sd.set + sd.civilDusk) / 2;
  const int mid = a.brightnessTarget(c);
  TEST_ASSERT_TRUE(mid > 45 && mid < 85);         // fading
  c.epoch = sd.civilDusk + 60;
  TEST_ASSERT_EQUAL(38, a.brightnessTarget(c));   // dark: night level
  c.epoch = et(2026, 12, 15, 2, 0);
  TEST_ASSERT_EQUAL(38, a.brightnessTarget(c));
  c.epoch = (sd.civilDawn + sd.rise) / 2;
  const int morning = a.brightnessTarget(c);
  TEST_ASSERT_TRUE(morning > 45 && morning < 85);
  c.epoch = sd.rise + 60;
  TEST_ASSERT_EQUAL(90, a.brightnessTarget(c));
  c.source = TimeSource::None;
  TEST_ASSERT_EQUAL(90, a.brightnessTarget(c));   // no clock yet: day
}

static void test_brightness_fader() {
  BrightnessFader f;
  f.begin(90);
  TEST_ASSERT_EQUAL_UINT8(90, f.update(90, 1000));
  uint8_t prev = f.update(38, 5000);
  TEST_ASSERT_EQUAL_UINT8(90, prev);
  for (uint32_t t = 5000; t <= 5000 + BRIGHTNESS_FADE_MS; t += 50) {
    const uint8_t v = f.update(38, t);
    TEST_ASSERT_TRUE(v <= prev && v >= 38);
    prev = v;
  }
  TEST_ASSERT_EQUAL_UINT8(38, prev);
  f.update(255, 100000);   // a target above the cap is clamped (fades up to the cap)
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_CAP, f.update(255, 100000 + BRIGHTNESS_FADE_MS));
  f.jumpTo(90);
  f.update(38, 0xFFFFFF00u);
  TEST_ASSERT_EQUAL_UINT8(38, f.update(38, 0xFFFFFF00u + BRIGHTNESS_FADE_MS));
}

static void test_feed_age() {
  FeedState f;
  TEST_ASSERT_EQUAL_INT64(-1, feedAgeS(f, T_MOCK));
  f.lastOkEpoch = T_MOCK - 90;
  TEST_ASSERT_EQUAL_INT64(90, feedAgeS(f, T_MOCK));
  TEST_ASSERT_TRUE(feedFresh(f, T_MOCK, 90));
  TEST_ASSERT_FALSE(feedFresh(f, T_MOCK, 89));
  TEST_ASSERT_EQUAL_INT64(-1, feedAgeS(f, T_MOCK - 100));   // clock behind the data
}

// Power cut in the save fallback (remove settings.json, rename settings.tmp) leaves only settings.tmp: load it.
static void test_settings_file_choice() {
  TEST_ASSERT_TRUE(settingsFileToLoad(false, false) == SettingsFile::None);
  TEST_ASSERT_TRUE(settingsFileToLoad(true, false) == SettingsFile::Main);
  TEST_ASSERT_TRUE(settingsFileToLoad(false, true) == SettingsFile::Tmp);
  TEST_ASSERT_TRUE(settingsFileToLoad(true, true) == SettingsFile::Main);   // a leftover tmp may be half-written
}

static void test_pcf85063_codec() {
  uint8_t r[PCF_TIME_REGS];
  TEST_ASSERT_TRUE(pcfEncode(T_MOCK, r));   // 2026-12-07 21:34:00 Monday
  const uint8_t want[PCF_TIME_REGS] = {0x00, 0x34, 0x21, 0x07, 1, 0x12, 0x26};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, r, PCF_TIME_REGS);
  int64_t e = 0;
  TEST_ASSERT_TRUE(pcfDecode(r, e));
  TEST_ASSERT_EQUAL_INT64(T_MOCK, e);
  for (int64_t t : {(int64_t)946684800, (int64_t)1709251199, (int64_t)4102444799}) {   // 2000, leap day, 2099
    TEST_ASSERT_TRUE(pcfEncode(t, r));
    TEST_ASSERT_TRUE(pcfDecode(r, e));
    TEST_ASSERT_EQUAL_INT64(t, e);
  }
  TEST_ASSERT_FALSE(pcfEncode(946684799, r));   // 1999: out of the chip's range
  // oscillator-stop flag = not valid (never set, battery flat); garbage rejected
  uint8_t os[PCF_TIME_REGS] = {0x80, 0x34, 0x21, 0x07, 1, 0x12, 0x26};
  TEST_ASSERT_FALSE(pcfDecode(os, e));
  uint8_t bad1[PCF_TIME_REGS] = {0x5A, 0x34, 0x21, 0x07, 1, 0x12, 0x26};   // 0x5A not BCD
  TEST_ASSERT_FALSE(pcfDecode(bad1, e));
  uint8_t feb31[PCF_TIME_REGS] = {0x00, 0x00, 0x00, 0x31, 0, 0x02, 0x26};
  TEST_ASSERT_FALSE(pcfDecode(feb31, e));
  uint8_t ff[PCF_TIME_REGS] = {0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  TEST_ASSERT_FALSE(pcfDecode(ff, e));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_clock_matches_mockup);
  RUN_TEST(test_clock_variants);
  RUN_TEST(test_clock_date_page);
  RUN_TEST(test_boot_stages_match_mockups);
  RUN_TEST(test_boot_timing_from_v2_py);
  RUN_TEST(test_boot_uses_settings);
  RUN_TEST(test_test_card_pages);
  RUN_TEST(test_system_screens_render);
  RUN_TEST(test_fonts_and_text);
  RUN_TEST(test_tz_against_system_tzdata);
  RUN_TEST(test_tz_covers_every_schema_zone);
  RUN_TEST(test_tz_parse_and_convert);
  RUN_TEST(test_time_formatting);
  RUN_TEST(test_settings_defaults);
  RUN_TEST(test_settings_load_bad_json_keeps_defaults);
  RUN_TEST(test_settings_load_per_key_fallback);
  RUN_TEST(test_settings_unknown_keys_are_kept);
  RUN_TEST(test_settings_secrets);
  RUN_TEST(test_settings_post_is_all_or_nothing);
  RUN_TEST(test_settings_restore_applies_valid_keys);
  RUN_TEST(test_settings_ranges_cap_and_case);
  RUN_TEST(test_settings_screens);
  RUN_TEST(test_settings_migrate);
  RUN_TEST(test_settings_migrate_chime_night_mute);
  RUN_TEST(test_p4_defaults);
  RUN_TEST(test_p4_old_file_loads_with_defaults);
  RUN_TEST(test_p4_logbook);
  RUN_TEST(test_p4_qrz_key_is_a_secret);
  RUN_TEST(test_p4_spots);
  RUN_TEST(test_settings_migrate_watch_lists);
  RUN_TEST(test_p4_nets);
  RUN_TEST(test_p4_contests);
  RUN_TEST(test_p4_chimes);
  RUN_TEST(test_p4_chime_test_route);
  RUN_TEST(test_p4_chime_test_volume_param);
  RUN_TEST(test_p4_schema_shape);
  RUN_TEST(test_minire);
  RUN_TEST(test_minire_schema_patterns);
  RUN_TEST(test_minire_js_semantics);
  RUN_TEST(test_minire_long_input);
  RUN_TEST(test_schema_payload);
  RUN_TEST(test_rotation_boot_then_clock);
  RUN_TEST(test_rotation_playlist_order_dwell_and_show_now);
  RUN_TEST(test_rotation_pages_split_the_dwell);
  RUN_TEST(test_rotation_empty_playlist_falls_back_to_clock);
  RUN_TEST(test_rotation_settings_change_mid_screen);
  RUN_TEST(test_demo_cycles_every_screen_with_fake_clock);
  RUN_TEST(test_app_priorities_and_brightness);
  RUN_TEST(test_api_settings_and_schema);
  RUN_TEST(test_api_password);
  RUN_TEST(test_api_status_panel);
  RUN_TEST(test_api_status_frame_screens_and_actions);
  RUN_TEST(test_base64);
  RUN_TEST(test_semver_parse);
  RUN_TEST(test_semver_precedence);
  RUN_TEST(test_semver_is_newer);
  RUN_TEST(test_manifest_validation);
  RUN_TEST(test_ota_attempt_counter);
  RUN_TEST(test_manifest_now_flag);
  RUN_TEST(test_ota_decide_now);
  RUN_TEST(test_ota_now_cannot_loop);
  RUN_TEST(test_ota_now_check_interval);
  RUN_TEST(test_poll_backoff_cap_when_pending_verify);
  RUN_TEST(test_rollback_gate);
  RUN_TEST(test_quick_power_cycles);
  RUN_TEST(test_crash_reason_classes);
  RUN_TEST(test_crash_power_on_starts_clean);
  RUN_TEST(test_crash_three_in_ten_minutes_enters_safe_mode);
  RUN_TEST(test_crash_spread_out_does_not_enter_safe_mode);
  RUN_TEST(test_crash_software_resets_do_not_count);
  RUN_TEST(test_crash_power_cycle_and_reset_button_clear);
  RUN_TEST(test_crash_new_firmware_and_corruption_start_over);
  RUN_TEST(test_crash_safe_mode_ends_after_30_min_without_crash);
  RUN_TEST(test_crash_crash_in_safe_mode_restarts_the_30_minutes);
  RUN_TEST(test_crash_keeps_only_the_newest_crashes);
  RUN_TEST(test_self_heal_relay_stuck_after_15_min);
  RUN_TEST(test_self_heal_good_poll_or_wifi_down_starts_over);
  RUN_TEST(test_self_heal_busy_and_hourly_limit);
  RUN_TEST(test_self_heal_low_memory_for_10_min);
  RUN_TEST(test_self_heal_relay_down_restarts_at_most_hourly);
  RUN_TEST(test_block_guard);
  RUN_TEST(test_wifi_recovery_reconnect_schedule);
  RUN_TEST(test_wifi_recovery_restart_after_15_min);
  RUN_TEST(test_wifi_recovery_reconnect_clears_the_outage);
  RUN_TEST(test_wifi_recovery_idle_while_portal_or_no_credentials);
  RUN_TEST(test_wifi_recovery_millis_wrap);
  RUN_TEST(test_new_wifi_constants);
  RUN_TEST(test_new_wifi_unverified_opens_portal_after_giveup);
  RUN_TEST(test_new_wifi_verified_never_opens_portal);
  RUN_TEST(test_new_wifi_connect_before_giveup_verifies);
  RUN_TEST(test_new_wifi_idle_portal_closes_and_retries);
  RUN_TEST(test_new_wifi_phone_keeps_portal_open_until_max);
  RUN_TEST(test_new_wifi_first_setup_portal);
  RUN_TEST(test_new_wifi_reopened_portal_closes_without_saved_flag);
  RUN_TEST(test_new_wifi_millis_wrap);
  RUN_TEST(test_new_wifi_with_recovery);
  RUN_TEST(test_rising_edge);
  RUN_TEST(test_ota_decide);
  RUN_TEST(test_ota_manifest_url);
  RUN_TEST(test_ota_schedule);
  RUN_TEST(test_ota_schedule_fires_once_per_night_and_retries);
  RUN_TEST(test_brightness_quiet_hours);
  RUN_TEST(test_brightness_follows_the_sun);
  RUN_TEST(test_brightness_fader);
  RUN_TEST(test_feed_age);
  RUN_TEST(test_pcf85063_codec);
  RUN_TEST(test_settings_file_choice);
  return UNITY_END();
}
