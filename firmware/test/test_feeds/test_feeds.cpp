// Native tests for core/feeds (ARCHITECTURE sections 7 and 8): payload parsing against the relay's real board
// fixtures (relay/test/fixtures/board) and hand-written edge cases (firmware/sim/fixtures), the poll schedule and
// backoff, data age, the /api/status summary, the Phase 2 settings (location, alerts) and the OTA manifest source.
#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>
#include <string>

#include "../gen/fixtures.h"
#include "config.h"
#include "core/feeds.h"
#include "core/ota_policy.h"
#include "core/screens/views.h"
#include "core/settings.h"

void setUp() {}
void tearDown() {}

static const int64_t NOW = 1796690520;   // 2026-12-07 19:42 EST

static bool parse(FeedId id, const char *json, DataStore &d, bool si = false) {
  int poll;
  bool stale;
  std::string err;
  return parseFeed(id, json, strlen(json), d, si, poll, stale, err);
}

static Settings settingsWith(const char *json) {
  SettingsStore st;
  if (json) {
    const SettingsStore::ApplyResult r = st.post(json, strlen(json));
    TEST_ASSERT_TRUE_MESSAGE(r.ok, json);
  }
  return st.get();
}

// ---------------------------------------------------------------- parsing
static void test_relay_wx_fixture() {
  DataStore d;
  TEST_ASSERT_TRUE(parse(FEED_WX, RELAY_WX, d));
  const WxData &w = d.wx;
  TEST_ASSERT_EQUAL_INT64(1796699820, w.ts);
  TEST_ASSERT_TRUE(w.cur.have);
  TEST_ASSERT_EQUAL_FLOAT(42, w.cur.t);
  TEST_ASSERT_EQUAL_FLOAT(57, w.cur.rh);
  TEST_ASSERT_EQUAL_FLOAT(8, w.cur.wind);
  TEST_ASSERT_EQUAL_FLOAT(24, w.cur.gust);
  TEST_ASSERT_EQUAL_STRING("WNW", w.cur.dir);
  TEST_ASSERT_EQUAL(0, w.cur.code);
  TEST_ASSERT_FALSE(w.cur.day);
  TEST_ASSERT_EQUAL(3, w.nDaily);
  TEST_ASSERT_EQUAL_STRING("MON", w.daily[0].dow);
  TEST_ASSERT_EQUAL_FLOAT(66, w.daily[0].hi);
  TEST_ASSERT_EQUAL_FLOAT(40, w.daily[0].lo);
  TEST_ASSERT_EQUAL(63, w.daily[0].code);
  TEST_ASSERT_EQUAL(100, w.daily[0].pop);
  TEST_ASSERT_EQUAL(NIGHT_HOURS, w.nCloud);
  TEST_ASSERT_EQUAL(2, w.cloud[2]);
  TEST_ASSERT_EQUAL(0, w.cloudAvg);
  TEST_ASSERT_TRUE(w.haveOffset);
  TEST_ASSERT_EQUAL(-18000, w.utcOffset);
  TEST_ASSERT_EQUAL_STRING("clear_night", wmoKind(w.cur.code, w.cur.day));
}

static void test_relay_alerts_fixtures() {
  DataStore d;
  TEST_ASSERT_TRUE(parse(FEED_ALERTS, RELAY_ALERTS_NONE, d));
  TEST_ASSERT_EQUAL(0, d.alerts.n);
  TEST_ASSERT_TRUE(parse(FEED_ALERTS, RELAY_ALERTS_ACTIVE, d));
  TEST_ASSERT_EQUAL(2, d.alerts.n);
  TEST_ASSERT_EQUAL_STRING("FLOOD WARNING", d.alerts.a[0].event);
  TEST_ASSERT_EQUAL(3, d.alerts.a[0].sev);
  TEST_ASSERT_EQUAL_STRING("Immediate", d.alerts.a[0].urg);
  TEST_ASSERT_EQUAL_INT64(1796692680, d.alerts.a[0].onset);
  TEST_ASSERT_EQUAL_INT64(0, d.alerts.a[0].ends);   // until further notice
  TEST_ASSERT_EQUAL_STRING("HIGH WIND WATCH", d.alerts.a[1].event);
  TEST_ASSERT_EQUAL_INT64(1796842800, d.alerts.a[1].ends);
  // a later empty list clears them
  TEST_ASSERT_TRUE(parse(FEED_ALERTS, RELAY_ALERTS_NONE, d));
  TEST_ASSERT_EQUAL(0, d.alerts.n);
}

static void test_relay_bands_and_space_fixtures() {
  DataStore d;
  TEST_ASSERT_TRUE(parse(FEED_BANDS, RELAY_BANDS, d));
  TEST_ASSERT_EQUAL(125, d.bands.sfi);
  TEST_ASSERT_EQUAL(9, d.bands.a);
  TEST_ASSERT_EQUAL(1, d.bands.k);
  TEST_ASSERT_EQUAL_INT64(1796699820, d.bands.updated);
  TEST_ASSERT_EQUAL_MEMORY("FGGF", d.bands.day, 4);
  TEST_ASSERT_EQUAL_MEMORY("GGGP", d.bands.night, 4);
  TEST_ASSERT_TRUE(parse(FEED_SPACE, RELAY_SPACE, d));
  TEST_ASSERT_EQUAL_FLOAT(0, d.space.kp);
  TEST_ASSERT_EQUAL_FLOAT(3, d.space.kpMax24);
  TEST_ASSERT_EQUAL_STRING("C1.0", d.space.xray);
  TEST_ASSERT_EQUAL_STRING("C1.6", d.space.xrayMax6h);
  TEST_ASSERT_EQUAL(0, d.space.g);
  TEST_ASSERT_EQUAL(0, d.space.r);
}

static void test_nulls_and_missing_fields() {
  DataStore d;
  int poll;
  bool stale;
  std::string err;
  TEST_ASSERT_TRUE(parseFeed(FEED_WX, SIM_WX_NULLS, strlen(SIM_WX_NULLS), d, true, poll, stale, err));
  TEST_ASSERT_TRUE(stale);
  TEST_ASSERT_EQUAL(600, poll);
  TEST_ASSERT_TRUE(d.wx.siUnits);
  TEST_ASSERT_TRUE(d.wx.cur.have);
  TEST_ASSERT_FALSE(d.wx.cur.haveRh);   // missing
  TEST_ASSERT_EQUAL(2, d.wx.nDaily);
  TEST_ASSERT_TRUE(d.wx.daily[0].haveHi);
  TEST_ASSERT_FALSE(d.wx.daily[0].haveLo);   // null
  TEST_ASSERT_EQUAL(-1, d.wx.daily[0].pop);
  TEST_ASSERT_EQUAL(-1, d.wx.daily[1].pop);  // missing
  TEST_ASSERT_EQUAL(-1, d.wx.cloud[0]);
  TEST_ASSERT_EQUAL(80, d.wx.cloud[2]);
  TEST_ASSERT_EQUAL(-1, d.wx.cloudAvg);
  // a bare {"v":1} is a valid (empty) reply for every feed
  for (int i = 0; i < FEED_COUNT; i++) {
    DataStore e;
    TEST_ASSERT_TRUE(parse((FeedId)i, "{\"v\":1}", e));
  }
  DataStore e;
  parse(FEED_WX, "{\"v\":1}", e);
  TEST_ASSERT_FALSE(e.wx.cur.have);
  parse(FEED_SPACE, "{\"v\":1,\"kp\":null,\"xray\":\"junk\",\"g\":\"2\"}", e);
  TEST_ASSERT_EQUAL_FLOAT(-1, e.space.kp);
  TEST_ASSERT_EQUAL_STRING("", e.space.xray);
  TEST_ASSERT_EQUAL(-1, e.space.g);
  parse(FEED_BANDS, "{\"v\":1,\"bands\":{\"80-40\":{\"d\":\"Good\",\"n\":\"P\"}}}", e);
  TEST_ASSERT_EQUAL(0, e.bands.day[0]);
  TEST_ASSERT_EQUAL('P', e.bands.night[0]);
  TEST_ASSERT_EQUAL(-1, e.bands.sfi);
}

static void test_bad_payloads() {
  DataStore d;
  int poll;
  bool stale;
  std::string err;
  for (const char *bad : {"", "not json", "[1,2]", "{\"ts\":1}", "{\"v\":2}", "{\"v\":\"1\"}"}) {
    err.clear();
    TEST_ASSERT_FALSE_MESSAGE(parseFeed(FEED_BANDS, bad, strlen(bad), d, false, poll, stale, err), bad);
    TEST_ASSERT_FALSE(err.empty());
  }
}

static void test_older_reply_does_not_replace_newer() {
  DataStore d;
  TEST_ASSERT_TRUE(parse(FEED_BANDS, "{\"v\":1,\"ts\":2000000000,\"sfi\":150}", d));
  TEST_ASSERT_TRUE(parse(FEED_BANDS, "{\"v\":1,\"ts\":1900000000,\"sfi\":99}", d));
  TEST_ASSERT_EQUAL(150, d.bands.sfi);
  TEST_ASSERT_TRUE(parse(FEED_BANDS, "{\"v\":1,\"ts\":2000000100,\"sfi\":151}", d));
  TEST_ASSERT_EQUAL(151, d.bands.sfi);
  // weather in other units is not "older": a units change always takes the new reply
  TEST_ASSERT_TRUE(parse(FEED_WX, "{\"v\":1,\"ts\":2000000000,\"cur\":{\"t\":50}}", d, false));
  TEST_ASSERT_TRUE(parse(FEED_WX, "{\"v\":1,\"ts\":1999999000,\"cur\":{\"t\":10}}", d, true));
  TEST_ASSERT_EQUAL_FLOAT(10, d.wx.cur.t);
  TEST_ASSERT_TRUE(d.wx.siUnits);
}

// ---------------------------------------------------------------- age and status
static void test_data_age_uses_relay_ts() {
  DataStore d;
  TEST_ASSERT_EQUAL_INT64(-1, dataAgeS(d, FEED_WX, NOW));
  FeedRunner r;
  FeedRequest q;
  q.id = FEED_BANDS;
  // relay built this 2 h ago (stale copy): the age is 2 h even though it just arrived
  char body[120];
  snprintf(body, sizeof body, "{\"v\":1,\"ts\":%lld,\"poll\":60,\"stale\":true,\"sfi\":120}", (long long)(NOW - 7200));
  TEST_ASSERT_TRUE(r.complete(d, q, 200, body, strlen(body), 1000, NOW));
  TEST_ASSERT_EQUAL_INT64(7200, dataAgeS(d, FEED_BANDS, NOW));
  TEST_ASSERT_TRUE(d.feed[FEED_BANDS].stale);
  TEST_ASSERT_TRUE(dataFresh(d, FEED_BANDS, NOW));               // bands: 6 h limit
  TEST_ASSERT_FALSE(dataFresh(d, FEED_BANDS, NOW + 4 * 3600 + 1));
  // no ts: the board's receive time
  q.id = FEED_SPACE;
  TEST_ASSERT_TRUE(r.complete(d, q, 200, "{\"v\":1,\"kp\":2}", 14, 1000, NOW - 100));
  TEST_ASSERT_EQUAL_INT64(100, dataAgeS(d, FEED_SPACE, NOW));
  // relay clock ahead of ours: age 0
  snprintf(body, sizeof body, "{\"v\":1,\"ts\":%lld,\"alerts\":[]}", (long long)(NOW + 30));
  q.id = FEED_ALERTS;
  TEST_ASSERT_TRUE(r.complete(d, q, 200, body, strlen(body), 1000, NOW));
  TEST_ASSERT_EQUAL_INT64(0, dataAgeS(d, FEED_ALERTS, NOW));
  // no clock: unknown age, nothing is fresh
  TEST_ASSERT_EQUAL_INT64(-1, dataAgeS(d, FEED_ALERTS, 0));
  // limits (ARCHITECTURE section 8)
  TEST_ASSERT_EQUAL_INT64(7200, feedMaxAgeS(FEED_WX));
  TEST_ASSERT_EQUAL_INT64(900, feedMaxAgeS(FEED_ALERTS));
  TEST_ASSERT_EQUAL_INT64(6 * 3600, feedMaxAgeS(FEED_BANDS));
  TEST_ASSERT_EQUAL_INT64(3600, feedMaxAgeS(FEED_SPACE));
}

static void test_status_json() {
  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"nwsAlerts\":false}}");
  DataStore d;
  FeedRunner r;
  FeedRequest q;
  q.id = FEED_WX;
  TEST_ASSERT_TRUE(r.complete(d, q, 200, SIM_WX_MOCKUP, strlen(SIM_WX_MOCKUP), 0, NOW));
  q.id = FEED_BANDS;
  TEST_ASSERT_FALSE(r.complete(d, q, 503, SIM_ERROR_503, strlen(SIM_ERROR_503), 0, NOW));
  JsonDocument j;
  TEST_ASSERT_FALSE(deserializeJson(j, feedsStatusJson(s, d, NOW)));
  TEST_ASSERT_TRUE(j["wx"]["ok"].as<bool>());
  TEST_ASSERT_EQUAL(720, j["wx"]["ageS"].as<int>());   // ts 19:30, now 19:42
  TEST_ASSERT_FALSE(j["wx"]["stale"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("", j["wx"]["err"]);
  TEST_ASSERT_FALSE(j["bands"]["ok"].as<bool>());
  TEST_ASSERT_TRUE(j["bands"]["ageS"].isNull());
  TEST_ASSERT_EQUAL_STRING("relay answered 503", j["bands"]["err"]);
  TEST_ASSERT_EQUAL_STRING("turned off", j["alerts"]["err"]);
  TEST_ASSERT_TRUE(j["space"].is<JsonObject>());
  const Settings none = settingsWith(nullptr);
  TEST_ASSERT_FALSE(deserializeJson(j, feedsStatusJson(none, d, NOW)));
  TEST_ASSERT_EQUAL_STRING("no location set", j["wx"]["err"]);
}

// ---------------------------------------------------------------- schedule
static void test_paths_and_enabling() {
  char p[112];
  const Settings none = settingsWith(nullptr);   // no grid, no lat/lon
  TEST_ASSERT_FALSE(feedPath(FEED_WX, none, p, sizeof p));
  TEST_ASSERT_FALSE(feedPath(FEED_ALERTS, none, p, sizeof p));
  TEST_ASSERT_TRUE(feedPath(FEED_BANDS, none, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/bands", p);
  TEST_ASSERT_TRUE(feedPath(FEED_SPACE, none, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/space", p);
  // grid square center, rounded to 2 decimals
  const Settings g = settingsWith("{\"station\":{\"grid\":\"FN31pr\"}}");
  TEST_ASSERT_TRUE(feedPath(FEED_WX, g, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/wx?lat=41.73&lon=-72.71&units=us", p);
  TEST_ASSERT_TRUE(feedPath(FEED_ALERTS, g, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/alerts?lat=41.73&lon=-72.71", p);
  // typed lat/lon win over the grid; SI units; alerts off
  const Settings t = settingsWith("{\"station\":{\"grid\":\"FN31pr\"},\"location\":{\"lat\":\"43.16789\",\"lon\":\"-77.6049\","
                                  "\"units\":\"si\",\"nwsAlerts\":false}}");
  TEST_ASSERT_TRUE(feedPath(FEED_WX, t, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/wx?lat=43.17&lon=-77.60&units=si", p);
  TEST_ASSERT_FALSE(feedPath(FEED_ALERTS, t, p, sizeof p));
  const Settings z = settingsWith("{\"location\":{\"lat\":\"-0.001\",\"lon\":\"0\"}}");
  TEST_ASSERT_TRUE(feedPath(FEED_ALERTS, z, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/alerts?lat=0.00&lon=0.00", p);
}

static void test_runner_schedule_backoff_and_recovery() {
  // the spot feeds (60 s polls) have their own test below
  Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"spots\":{\"potaEnabled\":false,\"dxEnabled\":false}}");
  DataStore d;
  FeedRunner r;
  FeedRequest q;
  // first pass: every enabled feed is due, one at a time, in order
  const char *order[] = {"wx", "alerts", "bands", "space"};
  for (const char *want : order) {
    TEST_ASSERT_TRUE(r.due(s, d, 0, q));
    TEST_ASSERT_EQUAL_STRING(want, feedName(q.id));
    TEST_ASSERT_TRUE(r.complete(d, q, 200, "{\"v\":1,\"poll\":5}", 16, 0, NOW));
  }
  TEST_ASSERT_FALSE(r.due(s, d, 1000, q));
  // poll 5 s is raised to the per-feed minimum (alerts 60 s)
  TEST_ASSERT_FALSE(r.due(s, d, 59999, q));
  TEST_ASSERT_TRUE(r.due(s, d, 60000, q));
  TEST_ASSERT_EQUAL_STRING("alerts", feedName(q.id));
  // failures: 10, 20, 40, 60, 60 s; data and lastOk are kept
  const int64_t okAt = d.feed[FEED_ALERTS].lastOkEpoch;
  uint32_t t = 60000;
  for (uint32_t want : {10u, 20u, 40u, 60u, 60u}) {
    TEST_ASSERT_FALSE(r.complete(d, q, -1, "", 0, t, NOW));
    TEST_ASSERT_EQUAL_UINT32(want, d.feed[FEED_ALERTS].backoffS);
    TEST_ASSERT_FALSE(r.due(s, d, t + want * 1000 - 1, q));
    t += want * 1000;
    TEST_ASSERT_TRUE(r.due(s, d, t, q));
    TEST_ASSERT_EQUAL_STRING("alerts", feedName(q.id));
  }
  TEST_ASSERT_FALSE(r.lastPollGood());
  TEST_ASSERT_TRUE(r.anyGoodPoll());
  TEST_ASSERT_EQUAL_INT64(okAt, d.feed[FEED_ALERTS].lastOkEpoch);
  TEST_ASSERT_EQUAL_STRING("no connection to the relay", d.feed[FEED_ALERTS].err);
  // bad JSON and wrong version are failures too
  TEST_ASSERT_FALSE(r.complete(d, q, 200, "<html>", 6, t, NOW));
  TEST_ASSERT_FALSE(r.complete(d, q, 200, "{\"v\":3}", 7, t, NOW));
  // while the new image is pending verify the backoff stays within 60 s
  TEST_ASSERT_FALSE(r.complete(d, q, 500, "", 0, t, NOW, true));
  TEST_ASSERT_TRUE(d.feed[FEED_ALERTS].backoffS <= 60);
  // WiFi back: everything due at once, backoff forgotten
  r.networkUp(d);
  TEST_ASSERT_EQUAL(0, d.feed[FEED_ALERTS].fails);
  int due = 0;
  while (r.due(s, d, t, q)) {
    due++;
    TEST_ASSERT_TRUE(r.complete(d, q, 200, "{\"v\":1}", 7, t, NOW));
  }
  TEST_ASSERT_EQUAL(4, due);
  TEST_ASSERT_TRUE(r.lastPollGood());
  // default poll when the reply has none: the relay TTL (wx 10 min)
  TEST_ASSERT_FALSE(r.due(s, d, t + 179999, q));
  // a settings change that alters a path polls that feed at once
  s = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"units\":\"si\"}}");
  TEST_ASSERT_TRUE(r.due(s, d, t + 1, q));
  TEST_ASSERT_EQUAL_STRING("wx", feedName(q.id));
  TEST_ASSERT_TRUE(q.siUnits);
  // alerts turned off: never due, old alerts dropped
  d.alerts.n = 1;
  s = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"nwsAlerts\":false}}");
  r.networkUp(d);
  while (r.due(s, d, t, q)) {
    TEST_ASSERT_NOT_EQUAL(FEED_ALERTS, q.id);
    r.complete(d, q, 200, "{\"v\":1}", 7, t, NOW);
  }
  TEST_ASSERT_EQUAL(0, d.alerts.n);
  // millis() wrap: a poll scheduled across the wrap still comes due
  DataStore w;
  FeedRunner r2;
  const Settings none = settingsWith("{\"spots\":{\"potaEnabled\":false,\"dxEnabled\":false}}");
  TEST_ASSERT_TRUE(r2.due(none, w, 0xFFFFF000u, q));
  r2.complete(w, q, 200, "{\"v\":1,\"poll\":600}", 18, 0xFFFFF000u, NOW);
  TEST_ASSERT_TRUE(r2.due(none, w, 0xFFFFF000u, q));   // the other always-on feed
  r2.complete(w, q, 200, "{\"v\":1,\"poll\":600}", 18, 0xFFFFF000u, NOW);
  TEST_ASSERT_FALSE(r2.due(none, w, 0x00090000u, q));
  TEST_ASSERT_TRUE(r2.due(none, w, 0xFFFFF000u + 600000u, q));
}

// ---------------------------------------------------------------- helpers
// ---------------------------------------------------------------- spots (Phase 4)
static const int64_t SPOT_TS = 1797202800;   // ts of relay/test/fixtures/board/{pota,dx}.json

static void test_relay_spot_fixtures() {
  DataStore d;
  TEST_ASSERT_TRUE(parse(FEED_POTA, RELAY_POTA, d));
  TEST_ASSERT_EQUAL_INT64(SPOT_TS, d.pota.ts);
  TEST_ASSERT_EQUAL(11, d.pota.n);
  const Spot &p = d.pota.s[0];
  TEST_ASSERT_EQUAL_STRING("KG7PRD", p.call);
  TEST_ASSERT_EQUAL_STRING("US-4398", p.ref);
  TEST_ASSERT_EQUAL_STRING("ID", p.tag);
  TEST_ASSERT_EQUAL_STRING("SSB", p.mode);
  TEST_ASSERT_EQUAL_UINT32(143370, p.freqKhz10);
  TEST_ASSERT_EQUAL_INT64(1797202694, p.time);
  TEST_ASSERT_TRUE(p.relayWatch);
  TEST_ASSERT_FALSE(d.pota.s[1].relayWatch);
  TEST_ASSERT_EQUAL_STRING("JO4MJO/4", d.pota.s[8].call);
  TEST_ASSERT_EQUAL_STRING("", d.pota.s[8].tag);   // outside US / CA: no state
  TEST_ASSERT_EQUAL_STRING("", p.country);

  TEST_ASSERT_TRUE(parse(FEED_DX, RELAY_DX, d));
  TEST_ASSERT_EQUAL(20, d.dx.n);
  const Spot &x = d.dx.s[1];
  TEST_ASSERT_EQUAL_STRING("CX5UA", x.call);
  TEST_ASSERT_EQUAL_UINT32(280523, x.freqKhz10);   // 0.1 kHz kept
  TEST_ASSERT_EQUAL_STRING("10M", x.tag);
  TEST_ASSERT_EQUAL_STRING("URUGUAY", x.country);
  TEST_ASSERT_EQUAL(144, x.dxcc);
  TEST_ASSERT_EQUAL_STRING("DOMINICAN", d.dx.s[7].country);   // "Dominican Rep." -> v2.py DX_SHORT
  TEST_ASSERT_EQUAL_STRING("USA", d.dx.s[12].country);
  TEST_ASSERT_EQUAL_STRING("", d.dx.s[1].ref);
  char f[12];
  spotFreqText(x.freqKhz10, f, sizeof f);
  TEST_ASSERT_EQUAL_STRING("28.052", f);
  spotFreqText(d.dx.s[7].freqKhz10, f, sizeof f);   // 28496.3 -> nearest kHz
  TEST_ASSERT_EQUAL_STRING("28.496", f);
  spotFreqText(35150, f, sizeof f);
  TEST_ASSERT_EQUAL_STRING("3.515", f);
  spotFreqText(18305, f, sizeof f);
  TEST_ASSERT_EQUAL_STRING("1.831", f);
}

static void test_spot_payload_edges() {
  DataStore d;
  // malformed entries skipped (no call, no frequency, no time, not an object); missing optional fields are ""
  const char *j = "{\"v\":1,\"ts\":1797202800,\"poll\":60,\"stale\":false,\"spots\":[{\"call\":\"\",\"freqKhz\":14000,"
                  "\"time\":1797202700},{\"call\":\"K1ABC\",\"time\":1797202700},{\"call\":\"K1ABC\",\"freqKhz\":14000},"
                  "7,{\"call\":\"k1abc/p\",\"freqKhz\":\"x\",\"time\":1797202700},{\"call\":\"w1aw\",\"freqKhz\":7030.4,"
                  "\"time\":1797202700,\"mode\":\"msk144\",\"park\":\"a very long park name the board never keeps\"}]}";
  TEST_ASSERT_TRUE(parse(FEED_POTA, j, d));
  TEST_ASSERT_EQUAL(1, d.pota.n);
  TEST_ASSERT_EQUAL_STRING("W1AW", d.pota.s[0].call);
  TEST_ASSERT_EQUAL_STRING("MSK144", d.pota.s[0].mode);
  TEST_ASSERT_EQUAL_STRING("", d.pota.s[0].ref);
  // more than 20: the first 20 kept
  std::string many = "{\"v\":1,\"ts\":1797202800,\"spots\":[";
  for (int i = 0; i < 25; i++) many += (i ? "," : "") + std::string("{\"call\":\"K") + std::to_string(i) +
                                       "AB\",\"freqKhz\":14025,\"time\":1797202700,\"country\":\"Japan\"}";
  many += "]}";
  TEST_ASSERT_TRUE(parse(FEED_DX, many.c_str(), d));
  TEST_ASSERT_EQUAL(SPOTS_MAX, d.dx.n);
  TEST_ASSERT_EQUAL_STRING("K19AB", d.dx.s[19].call);
  // an older reply never replaces a newer one; an empty list does
  TEST_ASSERT_TRUE(parse(FEED_DX, "{\"v\":1,\"ts\":1797202000,\"spots\":[]}", d));
  TEST_ASSERT_EQUAL(SPOTS_MAX, d.dx.n);
  TEST_ASSERT_TRUE(parse(FEED_DX, "{\"v\":1,\"ts\":1797202900,\"spots\":[]}", d));
  TEST_ASSERT_EQUAL(0, d.dx.n);
  // not a v:1 reply
  TEST_ASSERT_FALSE(parse(FEED_POTA, "{\"v\":2,\"spots\":[]}", d));
  TEST_ASSERT_FALSE(parse(FEED_POTA, "[]", d));
}

static void test_spot_paths() {
  char p[FEED_PATH_MAX];
  TEST_ASSERT_FALSE(feedPath(FEED_POTA, settingsWith(nullptr), p, sizeof p));   // the spot feeds are off when new
  TEST_ASSERT_FALSE(feedPath(FEED_DX, settingsWith(nullptr), p, sizeof p));
  const Settings def = settingsWith("{\"spots\":{\"potaEnabled\":true,\"dxEnabled\":true}}");
  TEST_ASSERT_TRUE(feedPath(FEED_POTA, def, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/pota?bands=40,30,20,17,15,12,10&modes=CW,SSB,DATA&rbn=1", p);
  TEST_ASSERT_TRUE(feedPath(FEED_DX, def, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/dx?bands=40,30,20,17,15,12,10&modes=CW,SSB,DATA", p);
  // watch lists (v5): POTA calls= parks then Stations to watch; DX calls= Stations to watch, pfx= the prefixes
  const Settings w = settingsWith(
      "{\"spots\":{\"potaEnabled\":true,\"dxEnabled\":true,\"bands\":[\"20\",\"160\"],\"modes\":[\"CW\"],\"hideRbn\":true,\"potaWatch\":[\"US-0660\"],"
      "\"dxWatchDxcc\":[\"JA\",\"VK9\"]},\"wsjtx\":{\"watchCalls\":[\"K3CBK\",\"ZL4TT\",\"3Y0K\"]}}");
  TEST_ASSERT_TRUE(feedPath(FEED_POTA, w, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/pota?bands=20,160&modes=CW&rbn=0&calls=US-0660,K3CBK,ZL4TT,3Y0K", p);
  TEST_ASSERT_TRUE(feedPath(FEED_DX, w, p, sizeof p));
  TEST_ASSERT_EQUAL_STRING("/v1/dx?bands=20,160&modes=CW&calls=K3CBK,ZL4TT,3Y0K&pfx=JA,VK9", p);
  // off, or nothing picked: no feed
  const Settings off = settingsWith("{\"spots\":{\"potaEnabled\":false,\"dxEnabled\":true}}");
  TEST_ASSERT_FALSE(feedPath(FEED_POTA, off, p, sizeof p));
  TEST_ASSERT_TRUE(feedPath(FEED_DX, off, p, sizeof p));
  const Settings none = settingsWith("{\"spots\":{\"bands\":[]}}");
  TEST_ASSERT_FALSE(feedPath(FEED_POTA, none, p, sizeof p));
  TEST_ASSERT_FALSE(feedPath(FEED_DX, none, p, sizeof p));
  // the longest possible path fits: 30 calls of 10 characters, 20 prefixes, every band
  std::string big = "{\"spots\":{\"dxEnabled\":true,\"bands\":[\"160\",\"80\",\"60\",\"40\",\"30\",\"20\",\"17\",\"15\",\"12\",\"10\",\"6\"],"
                    "\"dxWatchDxcc\":[";
  for (int i = 0; i < 20; i++) big += (i ? ",\"" : "\"") + std::string("AB") + std::to_string(100 + i) + "\"";
  big += "]},\"wsjtx\":{\"watchCalls\":[";
  for (int i = 0; i < 30; i++) big += (i ? ",\"" : "\"") + std::string("VP2V/K") + std::to_string(10 + i) + "A\"";
  big += "]}}";
  const Settings b = settingsWith(big.c_str());
  TEST_ASSERT_TRUE(feedPath(FEED_DX, b, p, sizeof p));
  int commas = 0;
  for (const char *q = strstr(p, "calls="); *q && *q != '&'; q++) commas += *q == ',';
  TEST_ASSERT_EQUAL(29, commas);   // the relay takes at most 30 calls
  char small[64];
  TEST_ASSERT_FALSE(feedPath(FEED_DX, b, small, sizeof small));   // too long for the buffer: refused, not cut
}

static void test_spot_schedule_freshness_and_status() {
  Settings s = settingsWith("{\"spots\":{\"maxSpotAgeMin\":5,\"potaEnabled\":true,\"dxEnabled\":true}}");
  DataStore d;
  FeedRunner r;
  FeedRequest q;
  // bands, space, pota, dx (no location): the spot feeds poll every 60 s (the relay's TTL), never faster
  const char *order[] = {"bands", "space", "pota", "dx"};
  for (const char *want : order) {
    TEST_ASSERT_TRUE(r.due(s, d, 0, q));
    TEST_ASSERT_EQUAL_STRING(want, feedName(q.id));
    const char *body = q.id == FEED_POTA ? RELAY_POTA : q.id == FEED_DX ? RELAY_DX : "{\"v\":1}";
    TEST_ASSERT_TRUE(r.complete(d, q, 200, body, strlen(body), 0, SPOT_TS));
  }
  TEST_ASSERT_FALSE(r.due(s, d, 59999, q));
  TEST_ASSERT_TRUE(r.due(s, d, 60000, q));
  TEST_ASSERT_EQUAL_STRING("pota", feedName(q.id));
  // fresh = within spots.maxSpotAgeMin (5 min): 7 of the 11 POTA spots, all 20 DX but CX5UA (6) and CX5A (8 min)
  const Spot *o[SPOTS_MAX];
  TEST_ASSERT_EQUAL(18, freshSpots(d, s, SpotKind::Dx, SPOT_TS, o));
  TEST_ASSERT_EQUAL(7, freshSpots(d, s, SpotKind::Pota, SPOT_TS, o));
  // screen order: newest first (no watch list: the relay's leftover watch flags do not count)
  TEST_ASSERT_EQUAL_STRING("WC1D", o[0]->call);
  // feed data older than 15 min: nothing
  TEST_ASSERT_EQUAL(0, freshSpots(d, s, SpotKind::Pota, SPOT_TS + 15 * 60 + 1, o));
  // turned off: nothing, and the list goes on the next scheduling pass
  const Settings off = settingsWith("{\"spots\":{\"potaEnabled\":false,\"dxEnabled\":true}}");
  TEST_ASSERT_EQUAL(0, freshSpots(d, off, SpotKind::Pota, SPOT_TS, o));
  r.due(off, d, 60000, q);
  TEST_ASSERT_EQUAL(0, d.pota.n);
  TEST_ASSERT_EQUAL(20, d.dx.n);
  // /api/status
  JsonDocument st;
  TEST_ASSERT_FALSE(deserializeJson(st, feedsStatusJson(off, d, SPOT_TS)));
  TEST_ASSERT_EQUAL_STRING("turned off", st["pota"]["err"] | "?");
  TEST_ASSERT_EQUAL(20, st["dx"]["spots"] | -1);
  TEST_ASSERT_EQUAL(20, st["dx"]["fresh"] | -1);   // default 15 min
  TEST_ASSERT_EQUAL_STRING("", st["dx"]["err"] | "?");
  TEST_ASSERT_FALSE(deserializeJson(st, feedsStatusJson(settingsWith("{\"spots\":{\"dxEnabled\":true,\"modes\":[]}}"), d, SPOT_TS)));
  TEST_ASSERT_EQUAL_STRING("no band or mode picked", st["dx"]["err"] | "?");
}

static Spot mkSpot(const char *call, const char *ref = "", bool relay = false) {
  Spot s;
  snprintf(s.call, sizeof s.call, "%s", call);
  snprintf(s.ref, sizeof s.ref, "%s", ref);
  s.relayWatch = relay;
  return s;
}

static void test_spot_watch_matching() {
  bool park = false;
  const Settings p = settingsWith("{\"spots\":{\"potaWatch\":[\"US-0660\"]},\"wsjtx\":{\"watchCalls\":[\"N1ABC\"]}}");
  TEST_ASSERT_TRUE(potaWatched(mkSpot("N1ABC/P", "US-1234"), p, &park));   // home call
  TEST_ASSERT_FALSE(park);
  TEST_ASSERT_TRUE(potaWatched(mkSpot("WC1D", "US-0660"), p, &park));
  TEST_ASSERT_TRUE(park);
  TEST_ASSERT_FALSE(potaWatched(mkSpot("WC1D", "US-0661"), p));
  TEST_ASSERT_TRUE(potaWatched(mkSpot("KG7PRD", "US-4398", true), p, &park));   // the relay: another park of a 3-fer
  TEST_ASSERT_TRUE(park);
  TEST_ASSERT_FALSE(potaWatched(mkSpot("KG7PRD", "US-4398", true), settingsWith(nullptr)));   // no list: flag ignored
  const Settings callsOnly = settingsWith("{\"wsjtx\":{\"watchCalls\":[\"N1ABC\"]}}");
  TEST_ASSERT_TRUE(potaWatched(mkSpot("N1ABC/P", "US-4398", true), callsOnly, &park));   // no parks: a call match
  TEST_ASSERT_FALSE(park);
  // DX: Stations to watch, prefixes on the DX part of the call
  const Settings d = settingsWith("{\"spots\":{\"dxWatchDxcc\":[\"JA\",\"VP8\"]},"
                                  "\"wsjtx\":{\"watchCalls\":[\"VP8PJ\",\"3Y0K\"]}}");
  TEST_ASSERT_TRUE(dxWatched(mkSpot("VP8PJ"), d));
  TEST_ASSERT_TRUE(dxWatched(mkSpot("3Y0K/P"), d));
  TEST_ASSERT_TRUE(dxWatched(mkSpot("JA1XYZ"), d));
  TEST_ASSERT_FALSE(dxWatched(mkSpot("JH1XYZ"), d));        // a prefix is a prefix, as in the WSJT-X watch
  TEST_ASSERT_TRUE(dxWatched(mkSpot("VP8/G4ABC"), d));      // the DX part
  TEST_ASSERT_FALSE(dxWatched(mkSpot("G4ABC/VP8"), d));     // home call G4ABC
  TEST_ASSERT_FALSE(dxWatched(mkSpot("K1JA"), d));
  TEST_ASSERT_TRUE(dxWatched(mkSpot("CX1RK", "", true), d));   // relay flag (dxcc= / pfx=)
  TEST_ASSERT_FALSE(dxWatched(mkSpot("CX1RK", "", true), settingsWith(nullptr)));
  // ordering: watched first, newest first in each group
  SpotList l;
  const char *calls[] = {"K1AAA", "JA1OLD", "K1BBB", "JA1NEW"};
  const int64_t times[] = {SPOT_TS - 60, SPOT_TS - 600, SPOT_TS - 30, SPOT_TS - 120};
  for (int i = 0; i < 4; i++) {
    l.s[l.n] = mkSpot(calls[i]);
    l.s[l.n].time = times[i];
    l.s[l.n++].freqKhz10 = 140250;
  }
  const Spot *o[SPOTS_MAX];
  TEST_ASSERT_EQUAL(4, orderedSpots(SpotKind::Dx, l, d, SPOT_TS, o));
  const char *want[] = {"JA1NEW", "JA1OLD", "K1BBB", "K1AAA"};
  for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL_STRING(want[i], o[i]->call);
  // spot identity: call + whole kHz + park
  Spot a = mkSpot("K1ABC", "US-1"), b = a;
  a.freqKhz10 = 140621;
  b.freqKhz10 = 140619;
  TEST_ASSERT_EQUAL_UINT32(spotKey(a), spotKey(b));
  b.freqKhz10 = 140700;
  TEST_ASSERT_NOT_EQUAL(spotKey(a), spotKey(b));
  // freshness
  Spot f = mkSpot("K1ABC");
  f.time = SPOT_TS - 15 * 60;
  TEST_ASSERT_TRUE(spotFresh(f, SPOT_TS, 15));
  TEST_ASSERT_FALSE(spotFresh(f, SPOT_TS + 1, 15));
  TEST_ASSERT_FALSE(spotFresh(f, 0, 15));   // no clock
  f.time = SPOT_TS + 600;
  TEST_ASSERT_FALSE(spotFresh(f, SPOT_TS, 15));   // from the future
}

static void test_xray_and_wmo() {
  TEST_ASSERT_EQUAL(2, xrayRank("C1.0"));
  TEST_ASSERT_EQUAL(3, xrayRank("M1.2"));
  TEST_ASSERT_EQUAL(4, xrayRank("X10"));
  TEST_ASSERT_EQUAL(0, xrayRank("A9.9"));
  TEST_ASSERT_EQUAL(-1, xrayRank(""));
  TEST_ASSERT_EQUAL(-1, xrayRank("Q1"));
  TEST_ASSERT_EQUAL_STRING("clear", wmoKind(0, true));
  TEST_ASSERT_EQUAL_STRING("clear_night", wmoKind(1, false));
  TEST_ASSERT_EQUAL_STRING("partly_night", wmoKind(2, false));
  TEST_ASSERT_EQUAL_STRING("cloudy", wmoKind(3, true));
  TEST_ASSERT_EQUAL_STRING("fog", wmoKind(48, true));
  TEST_ASSERT_EQUAL_STRING("drizzle", wmoKind(56, true));
  TEST_ASSERT_EQUAL_STRING("rain", wmoKind(65, true));
  TEST_ASSERT_EQUAL_STRING("rain", wmoKind(81, false));
  TEST_ASSERT_EQUAL_STRING("snow", wmoKind(75, true));
  TEST_ASSERT_EQUAL_STRING("snow", wmoKind(86, true));
  TEST_ASSERT_EQUAL_STRING("thunder", wmoKind(99, true));
  TEST_ASSERT_EQUAL_STRING("cloudy", wmoKind(-1, true));
  TEST_ASSERT_EQUAL_STRING("clear", wmoForecastKind(1));
  TEST_ASSERT_EQUAL_STRING("partly", wmoForecastKind(2));
  TEST_ASSERT_EQUAL_STRING("rain", wmoForecastKind(63));
  // every kind names an icon
  for (int c : {0, 1, 2, 3, 45, 51, 61, 71, 95, -1}) {
    TEST_ASSERT_NOT_NULL(findIcon(WX_ICONS, WX_ICON_COUNT, wmoKind(c, true)));
    TEST_ASSERT_NOT_NULL(findIcon(WX_ICONS, WX_ICON_COUNT, wmoKind(c, false)));
    TEST_ASSERT_NOT_NULL(findIcon(WX_ICONS, WX_ICON_COUNT, wmoForecastKind(c)));
  }
}

static void test_night_cloud_during_dark() {
  DataStore d;
  TEST_ASSERT_TRUE(parse(FEED_WX, SIM_WX_MOCKUP, d));   // ts 2026-12-07 19:30 EST: night from 18:00 EST
  const int64_t six = 1796684400;                       // 2026-12-07 18:00 EST
  // dark 19:00 .. 05:00: hours 19..04 -> 15 12 10 12 12 10 12 14 12 10 = 11.9 -> 12
  TEST_ASSERT_EQUAL(12, nightCloudPercent(d.wx, six + 3600, six + 11 * 3600));
  // 18:30 .. 19:10 overlaps the 18:00 and 19:00 hours -> (20 + 15) / 2 = 17.5 -> 18
  TEST_ASSERT_EQUAL(18, nightCloudPercent(d.wx, six + 1800, six + 4200));
  // no overlap / no dark window: the relay's whole-night average
  TEST_ASSERT_EQUAL(13, nightCloudPercent(d.wx, six + 20 * 3600, six + 21 * 3600));
  TEST_ASSERT_EQUAL(13, nightCloudPercent(d.wx, 0, 0));
  // nulls skipped; all-null + null average = unknown
  TEST_ASSERT_TRUE(parse(FEED_WX, SIM_WX_NULLS, d));
  TEST_ASSERT_EQUAL(70, nightCloudPercent(d.wx, six, six + 13 * 3600));
  TEST_ASSERT_EQUAL(-1, nightCloudPercent(d.wx, six + 6 * 3600, six + 8 * 3600));
  // after midnight the relay's night is the one in progress (started yesterday 18:00)
  DataStore e;
  char body[200];
  snprintf(body, sizeof body, "{\"v\":1,\"ts\":%lld,\"night\":{\"cloud\":[90,90,90,90,90,90,90,90,90,10,10,10,10],"
           "\"cloudAvg\":50},\"utcOffset\":-18000}", (long long)(six + 9 * 3600 + 600));   // 03:10 EST
  TEST_ASSERT_TRUE(parse(FEED_WX, body, e));
  TEST_ASSERT_EQUAL(10, nightCloudPercent(e.wx, six + 9 * 3600, six + 12 * 3600));
}

// /v1/wx hourly (2026-12-20): optional; an older relay without it leaves nHourly 0 and night.cloud is used.
static void test_wx_hourly_optional() {
  DataStore d;
  TEST_ASSERT_TRUE(parse(FEED_WX, RELAY_WX, d));
  TEST_ASSERT_EQUAL(WX_HOURLY, d.wx.nHourly);
  TEST_ASSERT_EQUAL_INT64(1796576400, d.wx.hourlyT0);   // 2026-12-06 12:00 EST
  d = DataStore();   // (an older reply than the one held is not taken)
  TEST_ASSERT_TRUE(parse(FEED_WX, SIM_WX_MOCKUP, d));
  TEST_ASSERT_EQUAL(0, d.wx.nHourly);
  d = DataStore();
  TEST_ASSERT_TRUE(parse(FEED_WX, "{\"v\":1,\"ts\":1796689800,\"hourly\":{\"cloud\":[1,2]}}", d));   // no t0
  TEST_ASSERT_EQUAL(0, d.wx.nHourly);
  d = DataStore();
  TEST_ASSERT_TRUE(parse(FEED_WX, "{\"v\":1,\"ts\":1796689800,\"hourly\":{\"t0\":1796576400,\"cloud\":[null,150,-3,7]}}", d));
  TEST_ASSERT_EQUAL(4, d.wx.nHourly);
  TEST_ASSERT_EQUAL(-1, d.wx.hourly[0]);
  TEST_ASSERT_EQUAL(100, d.wx.hourly[1]);
  TEST_ASSERT_EQUAL(-1, d.wx.hourly[2]);
  TEST_ASSERT_EQUAL(7, d.wx.hourly[3]);
  // clearHours on the hourly grid: hours 1 and 3 (t0 + 1 h, t0 + 3 h) clear at 10 %, unknown hour 2 breaks the run
  const int64_t t0 = 1796576400;
  ClearHours c = clearHours(d.wx, t0, t0 + 4 * 3600, 10);
  TEST_ASSERT_TRUE(c.known);
  TEST_ASSERT_EQUAL(1, c.clear);   // 7 % at hour 3 only (hour 1 is 100 %)
  TEST_ASSERT_EQUAL_INT64(t0 + 3 * 3600, c.runStart);
  TEST_ASSERT_EQUAL_INT64(t0 + 4 * 3600, c.runEnd);
  c = clearHours(d.wx, t0, t0 + 3600, 10);   // only the null hour
  TEST_ASSERT_FALSE(c.known);
  c = clearHours(d.wx, t0 + 3 * 3600 + 1800, t0 + 3 * 3600 + 2000, 10);   // part of an hour counts
  TEST_ASSERT_EQUAL(1, c.clear);
  TEST_ASSERT_FALSE(clearHours(d.wx, 0, 0, 10).known);   // no dark window
}

// ---------------------------------------------------------------- settings
static void test_location_settings() {
  Settings s = settingsWith(nullptr);
  TEST_ASSERT_FALSE(s.haveLocation);
  TEST_ASSERT_TRUE(s.units == Units::Us);
  TEST_ASSERT_TRUE(s.nwsAlerts);
  TEST_ASSERT_EQUAL(15, s.imagingCloudMax);   // 30 before 2026-12-20
  TEST_ASSERT_EQUAL(5, s.kThreshold);
  TEST_ASSERT_EQUAL('M', s.flareClass);
  s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  TEST_ASSERT_TRUE(s.haveLocation && s.locationFromGrid);
  TEST_ASSERT_EQUAL_FLOAT(40.5, (float)s.lat);
  TEST_ASSERT_EQUAL_FLOAT(-75.0, (float)s.lon);
  s = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"location\":{\"lat\":\"43.16\",\"lon\":\"-77.61\"}}");
  TEST_ASSERT_TRUE(s.haveLocation);
  TEST_ASSERT_FALSE(s.locationFromGrid);
  TEST_ASSERT_EQUAL_FLOAT(43.16, (float)s.lat);
  s = settingsWith("{\"location\":{\"units\":\"si\",\"imagingCloudMax\":0},\"alerts\":{\"kThreshold\":4,\"flareClass\":\"X\"}}");
  TEST_ASSERT_TRUE(s.units == Units::Si);
  TEST_ASSERT_EQUAL(0, s.imagingCloudMax);
  TEST_ASSERT_EQUAL(4, s.kThreshold);
  TEST_ASSERT_EQUAL('X', s.flareClass);

  SettingsStore st;
  struct {
    const char *json, *key;
  } bad[] = {
      {"{\"location\":{\"lat\":\"91\",\"lon\":\"0\"}}", "location.lat"},
      {"{\"location\":{\"lat\":\"45\",\"lon\":\"-181\"}}", "location.lon"},
      {"{\"location\":{\"lat\":\"45 N\",\"lon\":\"-75\"}}", "location.lat"},
      {"{\"location\":{\"lat\":\"45\",\"lon\":\"\"}}", "location.lon"},   // both or neither
      {"{\"location\":{\"lat\":\"\",\"lon\":\"-75\"}}", "location.lat"},
      {"{\"location\":{\"lat\":45,\"lon\":-75}}", "location.lat"},      // numbers are not accepted (text field)
      {"{\"location\":{\"units\":\"F\"}}", "location.units"},
      {"{\"location\":{\"imagingCloudMax\":101}}", "location.imagingCloudMax"},
      {"{\"location\":{\"nwsAlerts\":\"yes\"}}", "location.nwsAlerts"},
      {"{\"alerts\":{\"kThreshold\":0}}", "alerts.kThreshold"},
      {"{\"alerts\":{\"kThreshold\":10}}", "alerts.kThreshold"},
      {"{\"alerts\":{\"flareClass\":\"B\"}}", "alerts.flareClass"},
  };
  for (const auto &b : bad) {
    const SettingsStore::ApplyResult r = st.post(b.json, strlen(b.json));
    TEST_ASSERT_FALSE_MESSAGE(r.ok, b.json);
    bool found = false;
    for (const SettingsError &e : r.errors) found |= e.key == b.key;
    TEST_ASSERT_TRUE_MESSAGE(found, b.json);
  }
  {   // a badly formatted latitude gets its own message, not also the "both or neither" one
    const char *j = "{\"location\":{\"lat\":\"95\",\"lon\":\"-77.6\"}}";
    const SettingsStore::ApplyResult r = st.post(j, strlen(j));
    TEST_ASSERT_EQUAL(1, (int)r.errors.size());
    TEST_ASSERT_EQUAL_STRING("location.lat", r.errors[0].key.c_str());
    TEST_ASSERT_TRUE(r.errors[0].msg.find("Fill in both") == std::string::npos);
  }
  for (const char *ok : {"{\"location\":{\"lat\":\"90\",\"lon\":\"-180\"}}", "{\"location\":{\"lat\":\"-33.8688\",\"lon\":\"151.2093\"}}",
                         "{\"location\":{\"lat\":\"0\",\"lon\":\"0.5\"}}", "{\"location\":{\"lat\":\"\",\"lon\":\"\"}}"})
    TEST_ASSERT_TRUE_MESSAGE(st.post(ok, strlen(ok)).ok, ok);
  // a file with only one of the pair loads with both cleared (grid square used)
  SettingsStore st2;
  const char *file = "{\"v\":1,\"station\":{\"grid\":\"FN20\"},\"location\":{\"lat\":\"43\",\"lon\":\"\"}}";
  const SettingsStore::LoadResult lr = st2.load(file, strlen(file));
  TEST_ASSERT_FALSE(lr.errors.empty());
  TEST_ASSERT_TRUE(st2.get().locationFromGrid);
}

// ---------------------------------------------------------------- OTA manifest source
static void test_ota_manifest_from_relay_with_github_fallback() {
  char u[160];
  otaRelayManifestUrl(SB_RELAY_BASE, "beta", u, sizeof u);
  TEST_ASSERT_EQUAL_STRING(SB_RELAY_BASE "/v1/firmware/beta.json", u);
  otaRelayManifestUrl("http://localhost:8787", "anything", u, sizeof u);
  TEST_ASSERT_EQUAL_STRING("http://localhost:8787/v1/firmware/stable.json", u);
  TEST_ASSERT_FALSE(otaUseGithubFallback(200, ManifestError::None));
  for (int st : {503, 404, 500, 302, 0, -1, -11})   // any non-2xx or transport error -> GitHub direct
    TEST_ASSERT_TRUE(otaUseGithubFallback(st, ManifestError::None));
  TEST_ASSERT_TRUE(otaUseGithubFallback(200, ManifestError::BadJson));
  TEST_ASSERT_TRUE(otaUseGithubFallback(200, ManifestError::BadSha));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_relay_wx_fixture);
  RUN_TEST(test_relay_alerts_fixtures);
  RUN_TEST(test_relay_bands_and_space_fixtures);
  RUN_TEST(test_nulls_and_missing_fields);
  RUN_TEST(test_bad_payloads);
  RUN_TEST(test_older_reply_does_not_replace_newer);
  RUN_TEST(test_data_age_uses_relay_ts);
  RUN_TEST(test_status_json);
  RUN_TEST(test_paths_and_enabling);
  RUN_TEST(test_runner_schedule_backoff_and_recovery);
  RUN_TEST(test_relay_spot_fixtures);
  RUN_TEST(test_spot_payload_edges);
  RUN_TEST(test_spot_paths);
  RUN_TEST(test_spot_schedule_freshness_and_status);
  RUN_TEST(test_spot_watch_matching);
  RUN_TEST(test_xray_and_wmo);
  RUN_TEST(test_night_cloud_during_dark);
  RUN_TEST(test_wx_hourly_optional);
  RUN_TEST(test_location_settings);
  RUN_TEST(test_ota_manifest_from_relay_with_github_fallback);
  return UNITY_END();
}
