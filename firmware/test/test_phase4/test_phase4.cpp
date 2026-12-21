// Native tests for the Phase 4 screens and events (docs/SPEC.md section 11, phase 4; docs/LEGIBILITY.md "Phase 4
// screens"): pixel-exact goldens for every page, pulse half and fallback variant of pota, pota_watch, dx_spot,
// dx_watch, net, net_soon, contest, milestone and logbook (tools/mockups/v2.py via tools/gen_expected.py); the text-fit
// helpers against v2.py's own answers (test/gen/phase4_cases.h, mirroring v2.py phase4_fit_tests); the full path from
// relay spot JSON; one-spot-per-turn cycling; watch / net_soon / milestone alerts (once each, chime once, queued
// behind the ON AIR hold); the playlist defaults and append; and ScreenPick::turn.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <set>
#include <string>
#include <vector>

#include "../gen/expected_frames.h"
#include "../gen/fixtures.h"
#include "../gen/phase4_cases.h"
#include "../screen_util.h"
#include "../wsjtx_builder.h"
#include "core/app.h"
#include "core/chime.h"
#include "core/demo.h"
#include "core/events.h"
#include "core/rotation.h"
#include "core/schedule.h"
#include "core/screens/system.h"

static std::vector<ChimeKind> chimes;
static bool recordChime(ChimeKind k, int) {
  chimes.push_back(k);
  return true;
}
void setUp() {
  chimeResetForTest();
  chimes.clear();
}
void tearDown() { chimeResetForTest(); }

static const int64_t SPOT_TS = 1797202800;   // ts of relay/test/fixtures/board/{pota,dx}.json

template <size_t N>
static void cpy(char (&dst)[N], const char *s) {
  snprintf(dst, N, "%s", s);
}

static Spot spot(const char *call, const char *ref, const char *tag, uint32_t khz10, const char *mode,
                 const char *country = "", int64_t time = SPOT_TS) {
  Spot s;
  cpy(s.call, call);
  cpy(s.ref, ref);
  cpy(s.tag, tag);
  cpy(s.mode, mode);
  countryShort(country, s.country, sizeof s.country);
  s.freqKhz10 = khz10;
  s.time = time;
  return s;
}

// ---------------------------------------------------------------- goldens
static void assertPota(const Spot &s, WatchHit w, const uint8_t *const want[4], const char *name) {
  PotaView v;
  potaViewFrom(s, v);
  v.watch = w;
  Frame f;
  const char *suf[] = {"", " dim", " p2", " p2 dim"};
  for (int i = 0; i < 4; i++) {
    if (!want[i]) continue;
    v.bright = i % 2 == 0;
    drawPota(f, v, i / 2);
    std::string n = std::string(name) + suf[i];
    assertFrameEquals(want[i], f, n.c_str());
  }
}

static void assertDx(const Spot &s, int64_t now, bool watch, const uint8_t *const want[4], const char *name) {
  DxView v;
  dxViewFrom(s, now, v);
  v.watch = watch;
  Frame f;
  const char *suf[] = {"", " dim", " p2", " p2 dim"};
  for (int i = 0; i < 4; i++) {
    if (!want[i]) continue;
    v.bright = i % 2 == 0;
    drawDx(f, v, i / 2);
    std::string n = std::string(name) + suf[i];
    assertFrameEquals(want[i], f, n.c_str());
  }
}

static void test_spot_mockups() {
  const Spot n1abc = spot("N1ABC", "US-1234", "NY", 140620, "CW");
  {
    const uint8_t *const w[4] = {EXPECTED_pota, nullptr, EXPECTED_pota_p2, nullptr};
    assertPota(n1abc, WatchHit::None, w, "pota");
  }
  {
    const uint8_t *const w[4] = {EXPECTED_pota_watch, EXPECTED_pota_watch_dim, EXPECTED_pota_watch_p2,
                                 EXPECTED_pota_watch_p2dim};
    assertPota(n1abc, WatchHit::Call, w, "pota_watch");
  }
  {
    const uint8_t *const w[4] = {EXPECTED_pota_watch_park, EXPECTED_pota_watch_park_dim, EXPECTED_pota_watch_park_p2,
                                 EXPECTED_pota_watch_park_p2dim};
    assertPota(n1abc, WatchHit::Park, w, "pota_watch park");
  }
  {   // a 5-digit park and a portable call: the state word drops for the star
    const uint8_t *const w[4] = {EXPECTED_pota_watch_dx, EXPECTED_pota_watch_dx_dim, EXPECTED_pota_watch_dx_p2,
                                 EXPECTED_pota_watch_dx_p2dim};
    assertPota(spot("VE3/W2MXL", "US-12345", "VE3", 140620, "SSB"), WatchHit::Park, w, "pota_watch long");
  }
  {
    const uint8_t *const w[4] = {EXPECTED_pota_rtty, nullptr, nullptr, nullptr};
    assertPota(spot("N1ABC", "US-1234", "NY", 280740, "RTTY"), WatchHit::None, w, "freq_mode tight gap");
    const uint8_t *const m[4] = {EXPECTED_pota_msk, nullptr, nullptr, nullptr};
    assertPota(spot("N1ABC", "US-1234", "", 280740, "MSK144"), WatchHit::None, m, "freq_mode MSK144 -> MSK");
    const uint8_t *const e[4] = {EXPECTED_pota_nomode, nullptr, nullptr, nullptr};
    assertPota(spot("N1ABC", "US-1234", "NY", 70740, ""), WatchHit::None, e, "freq_mode no mode");
  }
  {
    const uint8_t *const w[4] = {EXPECTED_dx_spot, nullptr, EXPECTED_dx_spot_p2, nullptr};
    assertDx(spot("JA1XYZ", "", "20M", 140250, "CW", "Japan", SPOT_TS - 180), SPOT_TS, false, w, "dx_spot");
  }
  {
    const uint8_t *const w[4] = {EXPECTED_dx_watch, EXPECTED_dx_watch_dim, EXPECTED_dx_watch_p2,
                                 EXPECTED_dx_watch_p2dim};
    assertDx(spot("VP8PJ", "", "20M", 140230, "CW", "South Orkney Islands"), SPOT_TS + 20, true, w, "dx_watch");
  }
  {
    const uint8_t *const w[4] = {EXPECTED_dx_long, nullptr, EXPECTED_dx_long_p2, nullptr};
    assertDx(spot("VP2V/W2MXL", "", "10M", 280740, "FT8", "Tristan da Cunha & Gough Islands", SPOT_TS - 59 * 60 - 30),
             SPOT_TS, false, w, "dx long call and country");
    const uint8_t *const nb[4] = {EXPECTED_dx_noband, nullptr, EXPECTED_dx_noband_p2, nullptr};
    assertDx(spot("KH6/W9XYZ/QRP", "", "", 18300, "OLIVIA", "Sov Mil Order of Malta", SPOT_TS - 7200), SPOT_TS, false,
             nb, "dx no band");
    const uint8_t *const w160[4] = {EXPECTED_dx_watch_160, EXPECTED_dx_watch_160_dim, EXPECTED_dx_watch_160_p2,
                                    EXPECTED_dx_watch_160_p2dim};
    assertDx(spot("KH6/W9XYZ/QRP", "", "160M", 18300, "RTTY", "Sov Mil Order of Malta"), SPOT_TS, true, w160,
             "dx_watch 160M");
  }
}

static NetView netView(const char *name, const char *day, const char *when, const char *freq, char offset,
                       const char *tone, bool alert) {
  NetView v;
  v.nRows = nameRows(name, v.rows);
  cpy(v.day, day);
  cpy(v.when, when);
  cpy(v.freq, freq);
  v.offset[0] = offset;
  cpy(v.tone, tone);
  v.alert = alert;
  return v;
}

static void assertNet(NetView v, const uint8_t *const want[4], const char *name) {
  Frame f;
  const char *suf[] = {"", " dim", " p2", " p2 dim"};
  TEST_ASSERT_EQUAL_MESSAGE(want[2] ? 2 : 1, netPages(v), name);
  for (int i = 0; i < 4; i++) {
    if (!want[i]) continue;
    v.bright = i % 2 == 0;
    drawNet(f, v, i / 2);
    std::string n = std::string(name) + suf[i];
    assertFrameEquals(want[i], f, n.c_str());
  }
}

static void test_net_contest_logbook_mockups() {
  {
    const uint8_t *const w[4] = {EXPECTED_net, nullptr, EXPECTED_net_p2, nullptr};
    assertNet(netView("ARES NET", "WED", "8:00 PM", "146.940", '-', "PL 100.0", false), w, "net");
    const uint8_t *const l[4] = {EXPECTED_net_long, nullptr, EXPECTED_net_long_p2, nullptr};
    assertNet(netView("HUDSON VALLEY NET", "TODAY", "IN 45 MIN", "147.255", '+', "PL 123.0", false), l, "net long");
    const uint8_t *const s[4] = {EXPECTED_net_24h_simplex, nullptr, EXPECTED_net_24h_simplex_p2, nullptr};
    assertNet(netView("ARES NET", "TMRW", "20:00", "3.920", 0, "", false), s, "net simplex, no tone");
    const uint8_t *const o[4] = {EXPECTED_net_long_notone, nullptr, EXPECTED_net_long_notone_p2, nullptr};
    assertNet(netView("W2MXL SUNDAY NET", "SUN", "ON NOW", "1296.000", '+', "", false), o, "net on now");
    const uint8_t *const a[4] = {EXPECTED_net_soon, EXPECTED_net_soon_dim, EXPECTED_net_soon_p2,
                                 EXPECTED_net_soon_p2dim};
    assertNet(netView("ARES NET", "", "IN 5 MIN", "146.940", '-', "PL 100.0", true), a, "net_soon");
    const uint8_t *const st[4] = {EXPECTED_net_soon_starting, EXPECTED_net_soon_starting_dim,
                                  EXPECTED_net_soon_starting_p2, EXPECTED_net_soon_starting_p2dim};
    assertNet(netView("HUDSON VALLEY NET", "", "STARTING", "147.255", '+', "PL 123.0", true), st, "net_soon starting");
    // one row, no frequency, no tone: one page
    TEST_ASSERT_EQUAL(1, netPages(netView("ARES NET", "WED", "8:00 PM", "", 0, "", false)));
  }
  Frame f;
  {
    const struct {
      const char *name, *when;
      bool live;
      const uint8_t *p1, *p2;
    } cs[] = {{"CQ WW CW", "IN 3 DAYS", false, EXPECTED_contest, nullptr},
              {"ARRL DX SSB", "6 HR LEFT", true, EXPECTED_contest_live, nullptr},
              {"WINTER FIELD DAY", "IN 30 HR", false, EXPECTED_contest_long, EXPECTED_contest_long_p2},
              {"MY SPRINT 2027 X", "12D LEFT", true, EXPECTED_contest_days_left, EXPECTED_contest_days_left_p2}};
    for (const auto &k : cs) {
      ContestView v;
      v.nRows = nameRows(k.name, v.rows);
      cpy(v.when, k.when);
      v.live = k.live;
      TEST_ASSERT_EQUAL_MESSAGE(k.p2 ? 2 : 1, v.nRows, k.name);
      drawContest(f, v, 0);
      assertFrameEquals(k.p1, f, k.name);
      if (k.p2) {
        drawContest(f, v, 1);
        assertFrameEquals(k.p2, f, k.name);
      }
    }
    char w[16];
    contestWhen(12 * 1440, true, w, sizeof w);
    TEST_ASSERT_EQUAL_STRING("12D LEFT", w);   // "12 DAYS LEFT" is too wide
  }
  drawMilestone(f, "10,000", true);
  assertFrameEquals(EXPECTED_milestone, f, "milestone");
  drawMilestone(f, "10,000", false);
  assertFrameEquals(EXPECTED_milestone_dim, f, "milestone dim");
  drawMilestone(f, "1,000,000", true);
  assertFrameEquals(EXPECTED_milestone_million, f, "milestone 7 digits");
  {
    struct {
      const char *total;
      uint32_t toGo;
      const char *target;
      uint32_t cfm;   // 0: none
      double frac;
      const uint8_t *p1, *p2;
      const char *name;
    } ls[] = {{"9,842", 158, "10K", 5544, 0.9842, EXPECTED_logbook, EXPECTED_logbook_p2, "logbook"},
              {"9,842", 158, "10K", 0, 0.9842, EXPECTED_logbook_total, nullptr, "logbook no confirmed"},
              {"12,345", 7655, "20K", 0, 12345 / 20000.0, EXPECTED_logbook_big, nullptr, "logbook 10,000+"},
              {"12", 9988, "10K", 0, 12 / 10000.0, EXPECTED_logbook_small, nullptr, "logbook small (2 px fill)"},
              {"1,234,567", 765433, "2M", 1234567, 1234567 / 2000000.0, EXPECTED_logbook_million,
               EXPECTED_logbook_million_p2, "logbook 7 digits"}};
    for (const auto &k : ls) {
      LogbookView v;
      cpy(v.total, k.total);
      logbookTogo(k.toGo, k.target, v.togo, sizeof v.togo);
      if (k.cfm) logbookCfm(k.cfm, v.cfm, sizeof v.cfm);
      v.frac = k.frac;
      drawLogbook(f, v, 0);
      assertFrameEquals(k.p1, f, k.name);
      if (k.p2) {
        drawLogbook(f, v, 1);
        assertFrameEquals(k.p2, f, k.name);
      }
    }
  }
}

// ---------------------------------------------------------------- text fit helpers (v2.py phase4_fit_tests)
static void test_text_helpers_match_v2() {
  char out[32];
  for (const StrCase &k : COUNTRY_CASES) {
    countryShort(k.in, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(k.want, out, k.in);
    TEST_ASSERT_TRUE_MESSAGE(textWidth(out) <= TEXT_W, k.in);
  }
  for (const StrCase &k : CALL_CASES) {
    fitDxCall(k.in, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(k.want, out, k.in);
    TEST_ASSERT_TRUE_MESSAGE(textWidth(out) <= TEXT_W, k.in);
  }
  for (const RowsCase &k : NAME_CASES) {
    char rows[2][24];
    TEST_ASSERT_EQUAL_MESSAGE(k.n, nameRows(k.in, rows), k.in);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(k.r0, rows[0], k.in);
    if (k.n > 1) TEST_ASSERT_EQUAL_STRING_MESSAGE(k.r1, rows[1], k.in);
    for (int r = 0; r < k.n; r++) TEST_ASSERT_TRUE_MESSAGE(textWidth(rows[r]) <= TEXT_W, k.in);
  }
  for (const TogoCase &k : TOGO_CASES) {
    logbookTogo(k.n, k.target, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(k.want, out);
  }
  for (const CfmCase &k : CFM_CASES) {
    logbookCfm(k.n, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(k.want, out);
  }
  for (const WhenCase &k : WHEN_CASES) {
    contestWhen(k.minutes, k.live, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(k.want, out);
    TEST_ASSERT_TRUE(textWidth(out) <= TEXT_W);
  }
  for (const AgeCase &k : AGE_CASES) {
    spotAgeText(k.minutes, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(k.want, out);
  }
  // every country the feeds send fits one row once fitted (B8: the long tail of cty.dat names)
  for (const char *n : {"Fed. Rep. of Germany", "Antigua & Barbuda", "Saint Vincent and the Grenadines",
                        "Heard & McDonald Islands", "Republic of South Sudan", "Democratic Republic of the Congo"}) {
    countryShort(n, out, sizeof out);
    TEST_ASSERT_TRUE_MESSAGE(out[0] && textWidth(out) <= TEXT_W, n);
  }
  // thousands
  fmtThousands(1234567, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("1,234,567", out);
  fmtThousands(999, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("999", out);
}

// The POTA and DX spot feeds are off when the board is new (spots.potaEnabled / dxEnabled); spot tests switch them on.
static const char *const SPOTS_ON = "{\"spots\":{\"potaEnabled\":true,\"dxEnabled\":true}}";

// ---------------------------------------------------------------- full path: relay JSON -> screens
// A moment on the board: owns its clock, so the ScreenCtx it hands out (references) never dangles. Assignable.
struct At {
  const Settings *s;
  Clock c;
  const DataStore *d;
  uint32_t nowMs = 0, msInScreen = 0;
  int page = 0;
  At(const Settings &st, int64_t epoch, const DataStore &data, uint32_t ms = 0)
      : s(&st), c(clockAt(epoch)), d(&data), nowMs(ms) {}
  ScreenCtx x() const {
    ScreenCtx k{*s, c, *d, msInScreen, false};
    k.nowMs = nowMs;
    k.page = page;
    return k;
  }
};

static void test_full_path_spots_and_cycle() {
  const Settings s = settingsWith(SPOTS_ON);
  DataStore d;
  feed(d, FEED_POTA, RELAY_POTA, SPOT_TS);
  feed(d, FEED_DX, RELAY_DX, SPOT_TS);
  At a(s, SPOT_TS, d);
  // before the first turn: the newest fresh spot
  PotaView pv;
  TEST_ASSERT_TRUE(buildPota(a.x(), pv, false));
  TEST_ASSERT_EQUAL_STRING("WC1D", pv.call);
  TEST_ASSERT_EQUAL_STRING("US-0660", pv.ref);
  TEST_ASSERT_EQUAL_STRING("FL", pv.st);
  TEST_ASSERT_EQUAL_STRING("7.068", pv.freq);
  TEST_ASSERT_EQUAL_STRING("CW", pv.mode);
  TEST_ASSERT_TRUE(pv.watch == WatchHit::None);
  DxView dv;
  TEST_ASSERT_TRUE(buildDx(a.x(), dv, false));
  TEST_ASSERT_EQUAL_STRING("1 MIN AGO", dv.age);
  TEST_ASSERT_TRUE(SCREEN_POTA.available(a.x()) && SCREEN_DX_SPOT.available(a.x()));
  TEST_ASSERT_FALSE(SCREEN_POTA_WATCH.available(a.x()) || SCREEN_DX_WATCH.available(a.x()));   // no watch list
  // one spot per turn, no repeats until every fresh spot has had its turn (11 POTA spots, all under 15 min)
  std::set<std::string> seen;
  for (uint32_t turn = 1; turn <= 11; turn++) {
    ScreenPick p;
    p.def = &SCREEN_POTA;
    p.turn = turn;
    for (int frame = 0; frame < 3; frame++) eventsShown(d, p, a.x());   // the same turn keeps its spot
    TEST_ASSERT_TRUE(buildPota(a.x(), pv, false));
    TEST_ASSERT_TRUE_MESSAGE(seen.insert(pv.call).second, pv.call);
  }
  TEST_ASSERT_EQUAL(11, (int)seen.size());
  {
    ScreenPick p;
    p.def = &SCREEN_POTA;
    p.turn = 12;
    eventsShown(d, p, a.x());   // a new round
    TEST_ASSERT_TRUE(buildPota(a.x(), pv, false));
    TEST_ASSERT_TRUE(seen.count(pv.call) == 1);
  }
  // a spot that went stale is skipped; the feed older than 15 min drops both screens
  const At late(s, SPOT_TS + 15 * 60 + 1, d);
  TEST_ASSERT_FALSE(SCREEN_POTA.available(late.x()) || SCREEN_DX_SPOT.available(late.x()));
  // turned off: gone at once (the data is cleared at the next scheduling pass)
  const Settings off = settingsWith("{\"spots\":{\"potaEnabled\":false,\"dxEnabled\":false}}");
  const At z(off, SPOT_TS, d);
  TEST_ASSERT_FALSE(SCREEN_POTA.available(z.x()) || SCREEN_DX_SPOT.available(z.x()));
  // rendered: every page passes the bold and edge rules
  for (const ScreenDef *def : {&SCREEN_POTA, &SCREEN_DX_SPOT})
    for (int pg = 0; pg < 2; pg++) {
      Frame f;
      a.page = pg;
      def->render(f, a.x());
      assertBold(f, def->id);
      assertEdges(f, def->id, false);
    }
}

// A DX reply with the given spots (call, kHz x 10, age s) at relay time `ts`.
static std::string dxJson(int64_t ts, std::initializer_list<std::pair<const char *, int>> spots, int khz = 14023) {
  std::string j = "{\"v\":1,\"ts\":" + std::to_string(ts) + ",\"poll\":60,\"stale\":false,\"spots\":[";
  bool first = true;
  for (const auto &sp : spots) {
    j += std::string(first ? "" : ",") + "{\"call\":\"" + sp.first + "\",\"freqKhz\":" + std::to_string(khz) +
         ",\"mode\":\"CW\",\"band\":\"20M\",\"country\":\"South Orkney Islands\",\"time\":" +
         std::to_string(ts - sp.second) + "}";
    first = false;
  }
  return j + "]}";
}

struct Board {
  App app;
  int64_t t0;
  explicit Board(const char *settings, int64_t epoch = SPOT_TS) : t0(epoch) {
    TEST_ASSERT_TRUE(app.settings.post(SPOTS_ON, strlen(SPOTS_ON)).ok);   // the spot feeds are off when new
    if (settings) TEST_ASSERT_TRUE_MESSAGE(app.settings.post(settings, strlen(settings)).ok, settings);
    chimeBind(&app.settings, recordChime);
    app.begin(0, false);
  }
  Clock clock(uint32_t ms) const { return clockAt(t0 + ms / 1000); }
  const std::string &at(uint32_t ms) {
    app.tick(ms, clock(ms));
    return app.screenId();
  }
  void dx(const std::string &j, uint32_t ms) {
    FeedRunner r;
    FeedRequest q;
    q.id = FEED_DX;
    TEST_ASSERT_TRUE(r.complete(app.data, q, 200, j.c_str(), j.size(), ms, t0 + ms / 1000));
  }
  void wsjtx(const Buf &b, uint32_t ms) { TEST_ASSERT_EQUAL(WsjtxParse::Ok, app.wsjtxPacket(b.data(), b.size(), ms)); }
};

static int countChimes(ChimeKind k) {
  int n = 0;
  for (ChimeKind c : chimes) n += c == k;
  return n;
}

static void test_watch_alert_once_per_spot() {
  Board b("{\"spots\":{\"dxWatchCalls\":[\"VP8PJ\"]}}");
  TEST_ASSERT_EQUAL_STRING("clock", b.at(0).c_str());
  b.dx(dxJson(SPOT_TS + 1, {{"VP8PJ", 30}, {"JA1XYZ", 60}}), 1000);
  TEST_ASSERT_EQUAL_STRING("dx_watch", b.at(1000).c_str());
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Watch));
  TEST_ASSERT_EQUAL_STRING("VP8PJ", b.app.data.ev.dxWatch.spot.call);
  // its 10 s (two pages, both pulsing for the first 10 s), then the playlist resumes
  TEST_ASSERT_EQUAL_STRING("dx_watch", b.at(10999).c_str());
  TEST_ASSERT_TRUE(b.at(11000) != "dx_watch");
  // the same spot in the next replies never alerts again, nor chimes
  for (uint32_t t = 12000; t < 200000; t += 1000) {
    if (t % 60000 == 0) b.dx(dxJson(SPOT_TS + t / 1000, {{"VP8PJ", 30}, {"JA1XYZ", 60}}), t);
    TEST_ASSERT_TRUE(b.at(t) != "dx_watch");
  }
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Watch));
  // the same station on another frequency is a new spot: alert and chime again
  b.dx(dxJson(SPOT_TS + 200, {{"VP8PJ", 10}}, 7023), 200000);
  TEST_ASSERT_EQUAL_STRING("dx_watch", b.at(200000).c_str());
  TEST_ASSERT_EQUAL(2, countChimes(ChimeKind::Watch));
  // the tier-2 DX screen is in the rotation only while fresh spots exist
  const At fresh(b.app.settings.get(), SPOT_TS + 300, b.app.data, 300000);
  TEST_ASSERT_TRUE(SCREEN_DX_SPOT.available(fresh.x()));
  const At stale(b.app.settings.get(), SPOT_TS + 200 + 16 * 60, b.app.data, 200000 + 16 * 60000);
  TEST_ASSERT_FALSE(SCREEN_DX_SPOT.available(stale.x()));
  // the watch alert switched off in the playlist: raised, never shown, never chimes
  Board off("{\"spots\":{\"dxWatchCalls\":[\"VP8PJ\"]},\"screens\":[{\"id\":\"dx_watch\",\"enabled\":false}]}");
  chimes.clear();
  off.dx(dxJson(SPOT_TS, {{"VP8PJ", 30}}), 0);
  for (uint32_t t = 0; t < 30000; t += 500) TEST_ASSERT_TRUE(off.at(t) != "dx_watch");
  TEST_ASSERT_EQUAL(0, (int)chimes.size());
}

static void test_watch_alert_waits_for_onair() {
  Board b("{\"spots\":{\"dxWatchCalls\":[\"VP8PJ\"]}}");
  b.at(0);
  b.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 1000);
  TEST_ASSERT_EQUAL_STRING("onair", b.at(1000).c_str());
  // a watched spot during the QSO: ON AIR keeps the panel; no chime yet
  b.dx(dxJson(SPOT_TS + 2, {{"VP8PJ", 30}}), 2000);
  for (uint32_t t = 2000; t < 13000; t += 500) TEST_ASSERT_EQUAL_STRING("onair", b.at(t).c_str());
  TEST_ASSERT_EQUAL(0, (int)chimes.size());
  // the hold ends (Enable TX off): the alert shows, from its start, and chimes
  b.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 13000);
  TEST_ASSERT_EQUAL_STRING("dx_watch", b.at(13000).c_str());
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Watch));
  TEST_ASSERT_EQUAL_STRING("dx_watch", b.at(22999).c_str());
  TEST_ASSERT_TRUE(b.at(23000) != "dx_watch");

  // the spot goes stale during a long QSO: dropped, never shown, never chimes
  Board s("{\"spots\":{\"dxWatchCalls\":[\"VP8PJ\"],\"maxSpotAgeMin\":5}}");
  chimes.clear();
  s.at(0);
  s.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), 1000);
  s.dx(dxJson(SPOT_TS + 2, {{"VP8PJ", 30}}), 2000);
  uint32_t t = 2000;
  for (; t < 280000; t += 500) {   // transmitting every 15 s slot keeps the hold
    if (t % 15000 == 0) s.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", true), t);
    TEST_ASSERT_EQUAL_STRING("onair", s.at(t).c_str());
  }
  TEST_ASSERT_FALSE(s.app.data.ev.dxWatch.active);   // 30 s old + 278 s > 5 min
  s.wsjtx(statusPkt("WSJT-X", 14074000, "FT8", false, "", false), t);
  for (; t < 300000; t += 500) TEST_ASSERT_TRUE(s.at(t) != "dx_watch");
  TEST_ASSERT_EQUAL(0, (int)chimes.size());
}

// The severe weather chime: warnings only (watches, advisories, statements show but never chime), once per alert,
// and silent during the silent hours (an old backup's display.quietAlerts "chime" turns them off).
static std::string alertsJson(int64_t ts, std::initializer_list<const char *> events) {
  std::string j = "{\"v\":1,\"ts\":" + std::to_string(ts) + ",\"poll\":180,\"stale\":false,\"alerts\":[";
  bool first = true;
  for (const char *e : events) {
    j += std::string(first ? "" : ",") + "{\"event\":\"" + e + "\",\"sev\":\"Severe\",\"urg\":\"Expected\",\"onset\":" +
         std::to_string(ts - 600) + ",\"ends\":" + std::to_string(ts + 7200) + "}";
    first = false;
  }
  return j + "]}";
}

// Demo mode's logbook uses obviously sample figures (1,234 / 567), not anyone's real log.
static void test_demo_logbook_sample_figures() {
  const Settings s = settingsWith(nullptr);
  DataStore d;
  const Clock c = clockAt(T_WX);
  const ScreenCtx x{s, c, d, 0, true};
  LogbookView v;
  TEST_ASSERT_TRUE(buildLogbook(x, v));
  TEST_ASSERT_EQUAL_STRING("1,234", v.total);
  TEST_ASSERT_EQUAL_STRING("8,766 TO 10K", v.togo);
  TEST_ASSERT_EQUAL_STRING("567 CFM", v.cfm);
  Frame f;
  for (int pg = 0; pg < 2; pg++) {
    drawLogbook(f, v, pg);
    assertBold(f, "demo logbook");
    assertEdges(f, "demo logbook", false);
  }
}

static void test_severe_chime_warnings_only() {
  WxAlert w;
  for (const char *e : {"Tornado Warning", "WINTER STORM WARNING", "Red Flag Warning", "warning"}) {
    snprintf(w.event, sizeof w.event, "%s", e);
    TEST_ASSERT_TRUE_MESSAGE(alertIsWarning(w), e);
  }
  for (const char *e : {"Winter Storm Watch", "Wind Chill Advisory", "Special Weather Statement", "Forewarning", ""}) {
    snprintf(w.event, sizeof w.event, "%s", e);
    TEST_ASSERT_FALSE_MESSAGE(alertIsWarning(w), e);
  }

  const Settings s = settingsWith("{\"station\":{\"grid\":\"FN20\"}}");
  SettingsStore chimeSettings;   // chimes on (defaults)
  chimeBind(&chimeSettings, recordChime);
  ScreenPick p;
  p.def = &SCREEN_SEVERE;
  const int64_t t = T_WX;   // 19:42 EST: not night
  {
    DataStore d;
    const std::string j = alertsJson(t, {"Wind Chill Advisory", "Winter Storm Watch"});
    feed(d, FEED_ALERTS, j.c_str(), t);
    const At a(s, t, d, 1000);
    TEST_ASSERT_TRUE(SCREEN_SEVERE.available(a.x()));   // shown ...
    eventsShown(d, p, a.x());
    TEST_ASSERT_EQUAL(0, countChimes(ChimeKind::Severe));   // ... but no chime
    // a warning joins: one chime, once
    const std::string j2 = alertsJson(t, {"Wind Chill Advisory", "Winter Storm Watch", "Blizzard Warning"});
    feed(d, FEED_ALERTS, j2.c_str(), t);
    const At b(s, t, d, 100000);
    eventsShown(d, p, b.x());
    TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Severe));
    const At c(s, t, d, 300000);
    eventsShown(d, p, c.x());
    TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Severe));
  }
  chimeResetForTest();
  chimes.clear();
  chimeBind(&chimeSettings, recordChime);
  {
    DataStore d;   // the same warning at 22:42 EST, inside the night hours: silent
    const int64_t night = t + 3 * 3600;
    const std::string j = alertsJson(night, {"Tornado Warning"});
    feed(d, FEED_ALERTS, j.c_str(), night);
    const At a(s, night, d, 1000);
    eventsShown(d, p, a.x());
    TEST_ASSERT_EQUAL(0, countChimes(ChimeKind::Severe));
    // "Show them with a chime" chimes (a new alert: the first one is already marked)
    const Settings loud = settingsWith("{\"station\":{\"grid\":\"FN20\"},\"display\":{\"quietAlerts\":\"chime\"}}");
    const std::string j2 = alertsJson(night, {"Tornado Warning", "Flash Flood Warning"});
    feed(d, FEED_ALERTS, j2.c_str(), night);
    const At b(loud, night, d, 100000);
    eventsShown(d, p, b.x());
    TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Severe));
  }
}

// Severe and space weather interrupt once per new or raised notice, then come round as ordinary rotation screens
// (owner decision 2026-12-20). The loop as App::tick runs it: eventsUpdate, the rotation, eventsShown.
struct WxRig {
  SettingsStore st;
  DataStore d;
  Rotation r;
  Logbook lb;
  const ScreenDef *last = nullptr;   // the screen at the last at()
  explicit WxRig(const char *extra = nullptr) {
    const char *j = "{\"station\":{\"grid\":\"FN20\"}}";
    TEST_ASSERT_TRUE(st.post(j, strlen(j)).ok);
    if (extra) TEST_ASSERT_TRUE_MESSAGE(st.post(extra, strlen(extra)).ok, extra);
    chimeResetForTest();
    chimes.clear();
    chimeBind(&st, recordChime);
    r.begin(0, false);
  }
  int64_t epoch(uint32_t t) const { return T_WX + t / 1000; }
  ScreenPick at(uint32_t t) {
    const Clock c = clockAt(epoch(t));
    eventsUpdate(d, st.get(), c, t, lb);
    ScreenCtx probe{st.get(), c, d, 0, false};
    probe.nowMs = t;
    const ScreenPick p = r.update(t, probe);
    ScreenCtx shown{st.get(), c, d, p.msInScreen, false};
    shown.nowMs = t;
    shown.page = p.page;
    eventsShown(d, p, shown);
    last = p.def;
    return p;
  }
  void alerts(uint32_t t, std::initializer_list<std::pair<const char *, const char *>> list) {   // {event, sev}
    const int64_t ts = epoch(t);
    std::string j = "{\"v\":1,\"ts\":" + std::to_string(ts) + ",\"poll\":180,\"stale\":false,\"alerts\":[";
    bool first = true;
    for (const auto &e : list) {
      j += std::string(first ? "" : ",") + "{\"event\":\"" + e.first + "\",\"sev\":\"" + e.second +
           "\",\"urg\":\"Expected\",\"onset\":" + std::to_string(ts - 600) + ",\"ends\":" + std::to_string(ts + 86400) + "}";
      first = false;
    }
    j += "]}";
    feed(d, FEED_ALERTS, j.c_str(), ts);
  }
  void space(uint32_t t, float kp, const char *xray) {
    char j[200];
    snprintf(j, sizeof j, "{\"v\":1,\"ts\":%lld,\"poll\":900,\"stale\":false,\"kp\":%.2f,\"kpMax24\":%.2f,\"xray\":\"%s\"}",
             (long long)epoch(t), (double)kp, (double)kp, xray);
    feed(d, FEED_SPACE, j, epoch(t));
  }
  // Runs from..to; returns how many times `id` started as an interrupt and how many times it came round in the playlist.
  void run(uint32_t from, uint32_t to, const char *id, int &interrupts, int &rounds) {
    interrupts = rounds = 0;
    for (uint32_t t = from; t < to; t += 500) {   // a start: a new screen, or the same one now as an interrupt
      const ScreenDef *prev = last;
      const bool wasInterrupt = r.interrupted();
      const ScreenPick p = at(t);
      if (strcmp(p.def->id, id)) continue;
      if (prev != p.def || (r.interrupted() && !wasInterrupt)) (r.interrupted() ? interrupts : rounds)++;
    }
  }
};

static void test_severe_interrupts_once() {
  WxAlert w;
  for (const char *e : {"Tornado Watch", "WINTER STORM WATCH", "watch"}) {
    snprintf(w.event, sizeof w.event, "%s", e);
    TEST_ASSERT_TRUE_MESSAGE(alertIsWatch(w), e);
  }
  for (const char *e : {"Tornado Warning", "Neighborhood Watchman Statement", "Swatch", ""}) {
    snprintf(w.event, sizeof w.event, "%s", e);
    TEST_ASSERT_FALSE_MESSAGE(alertIsWatch(w), e);
  }
  WxRig g;
  TEST_ASSERT_EQUAL_STRING("clock", g.at(0).def->id);
  // a watch: interrupts at once, no chime
  g.alerts(1000, {{"Winter Storm Watch", "Moderate"}});
  ScreenPick p = g.at(1000);
  TEST_ASSERT_EQUAL_STRING("severe", p.def->id);
  TEST_ASSERT_TRUE(g.r.interrupted());
  TEST_ASSERT_EQUAL(0, countChimes(ChimeKind::Severe));
  // then it comes round in the rotation, never interrupting again, with no pulse
  int ints, rounds;
  g.run(1500, 400000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints);
  TEST_ASSERT_TRUE(rounds >= 2);
  // (the feed stays fresh: refed below at each step)
  // an advisory joins: straight into the rotation, no interrupt
  g.alerts(400000, {{"Winter Storm Watch", "Moderate"}, {"Wind Chill Advisory", "Moderate"}});
  g.run(400000, 500000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints);
  // a warning joins: interrupts once, with the chime
  g.alerts(500000, {{"Winter Storm Watch", "Moderate"}, {"Winter Storm Warning", "Severe"}});
  g.run(500000, 800000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(1, ints);
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Severe));
  // the watch raised to a higher severity interrupts again (no chime: a watch)
  g.alerts(800000, {{"Winter Storm Watch", "Severe"}, {"Winter Storm Warning", "Severe"}});
  g.run(800000, 1000000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(1, ints);
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Severe));
  // the same notices in later replies, or a lower severity: never again
  g.alerts(1000000, {{"Winter Storm Watch", "Moderate"}, {"Winter Storm Warning", "Severe"}});
  g.run(1000000, 1600000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints);
  TEST_ASSERT_TRUE(rounds >= 1);
  // the notices end; the same event 6 h later is a new notice
  g.alerts(1600000, {});
  g.run(1600000, 1601000, "severe", ints, rounds);
  const uint32_t later = 1600000 + NOTICE_FORGET_MS;
  for (uint32_t t = 1601000; t < later; t += 600000) {
    g.alerts(t, {});
    g.at(t);
  }
  g.alerts(later, {{"Winter Storm Warning", "Severe"}});
  TEST_ASSERT_EQUAL_STRING("severe", g.at(later).def->id);
  TEST_ASSERT_TRUE(g.r.interrupted());
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Severe));   // 02:10 local: inside the silent hours, no chime
}

// location.nwsLevel filters the screen; only warnings and watches interrupt at any level.
static void test_severe_nws_level() {
  WxRig all;
  all.alerts(0, {{"Special Weather Statement", "Moderate"}});
  int ints, rounds;
  all.run(0, 300000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints);   // a statement never interrupts
  TEST_ASSERT_TRUE(rounds >= 1);
  WxRig watches("{\"location\":{\"nwsLevel\":\"watches\"}}");
  TEST_ASSERT_TRUE(watches.st.get().nwsLevel == NwsLevel::Watches);
  watches.alerts(0, {{"Special Weather Statement", "Moderate"}, {"Wind Chill Advisory", "Moderate"}});
  watches.run(0, 300000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints + rounds);   // nothing to show
  watches.alerts(300000, {{"Wind Chill Advisory", "Moderate"}, {"Flood Watch", "Moderate"}});
  watches.run(300000, 600000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(1, ints);
  WxRig warnings("{\"location\":{\"nwsLevel\":\"warnings\"}}");
  warnings.alerts(0, {{"Flood Watch", "Moderate"}});
  warnings.run(0, 300000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints + rounds);
  warnings.alerts(300000, {{"Flood Watch", "Moderate"}, {"Flood Warning", "Severe"}});
  warnings.run(300000, 600000, "severe", ints, rounds);
  TEST_ASSERT_EQUAL(1, ints);
  // the screen then shows only the warning (two pages)
  const Clock c = clockAt(warnings.epoch(600000));
  const ScreenCtx x{warnings.st.get(), c, warnings.d, 0, false};
  TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_SEVERE, x));
  for (const char *bad : {"{\"location\":{\"nwsLevel\":\"some\"}}", "{\"location\":{\"nwsLevel\":1}}"}) {
    SettingsStore st;
    TEST_ASSERT_FALSE_MESSAGE(st.post(bad, strlen(bad)).ok, bad);
  }
  TEST_ASSERT_TRUE(SettingsStore().get().nwsLevel == NwsLevel::All);
}

static void test_space_interrupts_once() {
  WxRig g;   // kThreshold 5, flare class M; space chime off by default
  TEST_ASSERT_FALSE(g.st.get().chimeSpace);
  g.space(0, 5.33f, "C2.0");
  ScreenPick p = g.at(0);
  TEST_ASSERT_EQUAL_STRING("space", p.def->id);
  TEST_ASSERT_TRUE(g.r.interrupted());
  int ints, rounds;
  g.space(500, 5.67f, "C4.0");   // the same whole Kp: no new interrupt
  g.run(500, 300000, "space", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints);
  TEST_ASSERT_TRUE(rounds >= 1);
  g.space(300000, 6.0f, "C4.0");   // Kp 6: higher
  g.run(300000, 600000, "space", ints, rounds);
  TEST_ASSERT_EQUAL(1, ints);
  g.space(600000, 6.0f, "M1.5");   // an M flare: the flare level reached
  g.run(600000, 900000, "space", ints, rounds);
  TEST_ASSERT_EQUAL(1, ints);
  g.space(900000, 5.0f, "M9.9");   // lower Kp, the same flare class
  g.run(900000, 1200000, "space", ints, rounds);
  TEST_ASSERT_EQUAL(0, ints);
  TEST_ASSERT_EQUAL(0, countChimes(ChimeKind::Space));
  // quiet for 6 h, then a storm at the old level is new again
  for (uint32_t t = 1200000; t < 1200000 + NOTICE_FORGET_MS; t += 600000) {
    g.space(t, 3.0f, "B5.0");
    g.at(t);
  }
  const uint32_t later = 1200000 + NOTICE_FORGET_MS;
  g.space(later, 5.0f, "B5.0");
  TEST_ASSERT_EQUAL_STRING("space", g.at(later).def->id);
  TEST_ASSERT_TRUE(g.r.interrupted());
  // the space chime when switched on: once per interrupt
  WxRig loud("{\"alerts\":{\"chimeSpace\":true}}");
  loud.space(0, 7.0f, "");
  loud.run(0, 300000, "space", ints, rounds);
  TEST_ASSERT_EQUAL(1, ints);
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Space));
}

static void test_pota_watch_call_and_park() {
  const Settings s = settingsWith("{\"spots\":{\"potaEnabled\":true,\"potaWatch\":[\"K3CBK\",\"US-0660\"]}}");
  DataStore d;
  feed(d, FEED_POTA, RELAY_POTA, SPOT_TS);
  Logbook lb;
  const Clock c = clockAt(SPOT_TS);
  SettingsStore chimeSettings;   // chimes on (defaults)
  chimeBind(&chimeSettings, recordChime);
  // watched first, newest first: WC1D at the watched park US-0660 (51 s), then K3CBK (95 s)
  eventsUpdate(d, s, c, 1000, lb);
  const SpotAlert &w = d.ev.potaWatch;
  TEST_ASSERT_TRUE(w.active);
  TEST_ASSERT_EQUAL_STRING("WC1D", w.spot.call);
  TEST_ASSERT_TRUE(w.park);
  At a(s, SPOT_TS, d, 1000);
  TEST_ASSERT_TRUE(SCREEN_POTA_WATCH.available(a.x()));
  PotaView v;
  TEST_ASSERT_TRUE(buildPota(a.x(), v, true));
  TEST_ASSERT_TRUE(v.watch == WatchHit::Park);
  ScreenPick p;
  p.def = &SCREEN_POTA_WATCH;
  eventsShown(d, p, a.x());
  TEST_ASSERT_TRUE(w.shown);
  // its time over: the next watched spot is a new alert (after one frame without, for the rotation's rising edge)
  eventsUpdate(d, s, c, 1000 + alertShowMs(SCREEN_POTA_WATCH, a.x()), lb);
  TEST_ASSERT_FALSE(w.active);
  eventsUpdate(d, s, c, 12000, lb);
  TEST_ASSERT_TRUE(w.active);
  TEST_ASSERT_EQUAL_STRING("K3CBK", w.spot.call);
  TEST_ASSERT_FALSE(w.park);
  a.nowMs = 12000;
  TEST_ASSERT_TRUE(buildPota(a.x(), v, true));
  TEST_ASSERT_TRUE(v.watch == WatchHit::Call);
  Frame f;
  for (int pg = 0; pg < 2; pg++)
    for (uint32_t ms : {0u, 700u}) {
      a.page = pg;
      a.msInScreen = ms;
      SCREEN_POTA_WATCH.render(f, a.x());
      assertBold(f, "pota_watch from the relay fixture");
      assertEdges(f, "pota_watch from the relay fixture", false);
    }
  // potaEnabled off: the alert drops
  const Settings off = settingsWith("{\"spots\":{\"potaEnabled\":false,\"potaWatch\":[\"K3CBK\"]}}");
  eventsUpdate(d, off, c, 13000, lb);
  TEST_ASSERT_FALSE(w.active);
}

static void test_net_soon_and_net() {
  // Monday 2026-12-07; the net at 19:45 local (EST)
  const char *j = "{\"nets\":{\"alertMin\":5,\"list\":[{\"name\":\"HUDSON VLY NET\",\"day\":\"mon\",\"time\":\"19:45\","
                  "\"freq\":\"147.255\",\"offset\":\"+\",\"tone\":\"123.0\"}]}}";
  const Settings s = settingsWith(j);
  const int64_t start = T_WX + 3 * 60;   // 19:45
  DataStore d;
  Logbook lb;
  SettingsStore chimeSettings;   // chimes on (defaults)
  chimeBind(&chimeSettings, recordChime);
  eventsUpdate(d, s, clockAt(start - 301), 0, lb);
  TEST_ASSERT_FALSE(d.ev.netSoon.active);
  NetView v;
  At a(s, start - 3600 - 60, d);
  TEST_ASSERT_TRUE(buildNet(a.x(), v));
  TEST_ASSERT_EQUAL_STRING("TODAY", v.day);
  TEST_ASSERT_EQUAL_STRING("7:45 PM", v.when);
  TEST_ASSERT_EQUAL_STRING("PL 123.0", v.tone);
  TEST_ASSERT_EQUAL(2, v.nRows);
  // alertMin before: raised once for this occurrence
  eventsUpdate(d, s, clockAt(start - 300), 1000, lb);
  TEST_ASSERT_TRUE(d.ev.netSoon.active);
  a = At(s, start - 300, d, 1000);
  TEST_ASSERT_TRUE(SCREEN_NET_SOON.available(a.x()));
  TEST_ASSERT_TRUE(buildNetSoon(a.x(), v));
  TEST_ASSERT_EQUAL_STRING("IN 5 MIN", v.when);
  TEST_ASSERT_EQUAL_STRING("147.255", v.freq);
  Frame f;
  {
    const At st(s, start, d, 1000);
    TEST_ASSERT_TRUE(buildNetSoon(st.x(), v));
    TEST_ASSERT_EQUAL_STRING("STARTING", v.when);
    for (int pg = 0; pg < 2; pg++) {
      ScreenCtx k = st.x();
      k.page = pg;
      SCREEN_NET_SOON.render(f, k);
      assertBold(f, "net_soon from the settings");
      assertEdges(f, "net_soon from the settings", false);
    }
  }
  ScreenPick p;
  p.def = &SCREEN_NET_SOON;
  eventsShown(d, p, a.x());
  eventsShown(d, p, a.x());
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Net));
  const uint32_t showFor = alertShowMs(SCREEN_NET_SOON, a.x());
  eventsUpdate(d, s, clockAt(start - 290), 1000 + showFor, lb);
  TEST_ASSERT_FALSE(d.ev.netSoon.active);
  for (int64_t t = start - 280; t < start + 600; t += 30) {
    eventsUpdate(d, s, clockAt(t), 20000, lb);
    TEST_ASSERT_FALSE(d.ev.netSoon.active);
  }
  // the net screen: countdown in the last hour, then ON NOW
  a = At(s, start - 45 * 60, d);
  TEST_ASSERT_TRUE(buildNet(a.x(), v));
  TEST_ASSERT_EQUAL_STRING("IN 45 MIN", v.when);
  a = At(s, start + 60, d);
  TEST_ASSERT_TRUE(buildNet(a.x(), v));
  TEST_ASSERT_EQUAL_STRING("ON NOW", v.when);
  // next week's occurrence alerts again
  eventsUpdate(d, s, clockAt(start + 7 * 86400 - 120), 30000, lb);
  TEST_ASSERT_TRUE(d.ev.netSoon.active);
  // alertMin 0: off
  DataStore e;
  const Settings zero = settingsWith("{\"nets\":{\"alertMin\":0,\"list\":[{\"name\":\"ARES NET\",\"day\":\"mon\","
                                     "\"time\":\"19:45\",\"freq\":\"3.920\"}]}}");
  eventsUpdate(e, zero, clockAt(start - 120), 0, lb);
  TEST_ASSERT_FALSE(e.ev.netSoon.active);
  // no nets: the net screen is not in the rotation
  const Settings none = settingsWith(nullptr);
  a = At(none, start, e);
  TEST_ASSERT_FALSE(SCREEN_NET.available(a.x()));
  TEST_ASSERT_FALSE(SCREEN_NET_SOON.available(a.x()));
}

static void test_milestone_and_logbook() {
  const Settings s = settingsWith("{\"logbook\":{\"startTotal\":9842,\"startConfirmed\":5544}}");
  DataStore d;
  Logbook lb;
  SettingsStore chimeSettings;   // chimes on (defaults)
  chimeBind(&chimeSettings, recordChime);
  const Clock c = clockAt(T_WX);
  eventsUpdate(d, s, c, 0, lb);
  At a(s, T_WX, d);
  TEST_ASSERT_FALSE(SCREEN_MILESTONE.available(a.x()));
  TEST_ASSERT_TRUE(SCREEN_LOGBOOK.available(a.x()));
  TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_LOGBOOK, a.x()));
  Frame f;
  SCREEN_LOGBOOK.render(f, a.x());
  assertFrameEquals(EXPECTED_logbook, f, "logbook from the settings");
  a.page = 1;
  SCREEN_LOGBOOK.render(f, a.x());
  assertFrameEquals(EXPECTED_logbook_p2, f, "logbook page 2 from the settings");
  // a WSJT-X contact crosses 10,000: the milestone alert, once, with its chime
  lb.milestoneSeq = 1;
  lb.milestoneValue = 10000;
  eventsUpdate(d, s, c, 5000, lb);
  a = At(s, T_WX, d, 5000);
  TEST_ASSERT_TRUE(SCREEN_MILESTONE.available(a.x()));
  SCREEN_MILESTONE.render(f, a.x());
  assertFrameEquals(EXPECTED_milestone, f, "milestone 10,000");
  ScreenPick p;
  p.def = &SCREEN_MILESTONE;
  eventsShown(d, p, a.x());
  eventsShown(d, p, a.x());
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Milestone));
  eventsUpdate(d, s, c, 5000 + alertShowMs(SCREEN_MILESTONE, a.x()), lb);
  TEST_ASSERT_FALSE(d.ev.milestone.active);
  eventsUpdate(d, s, c, 60000, lb);
  TEST_ASSERT_FALSE(d.ev.milestone.active);   // the same seq never again
  // never shown within an hour (screen off, a long QSO): it lapses
  lb.milestoneSeq = 2;
  lb.milestoneValue = 20000;
  eventsUpdate(d, s, c, 100000, lb);
  TEST_ASSERT_TRUE(d.ev.milestone.active);
  eventsUpdate(d, s, c, 100000 + MILESTONE_MAX_WAIT_MS, lb);
  TEST_ASSERT_FALSE(d.ev.milestone.active);
  // no confirmed count: one page; a total of 0: not in the rotation
  const Settings noCfm = settingsWith("{\"logbook\":{\"startTotal\":9842,\"startConfirmed\":0}}");
  eventsUpdate(d, noCfm, c, 0, lb);
  a = At(noCfm, T_WX, d);
  TEST_ASSERT_EQUAL(1, screenPages(&SCREEN_LOGBOOK, a.x()));
  SCREEN_LOGBOOK.render(f, a.x());
  assertFrameEquals(EXPECTED_logbook_total, f, "logbook without a confirmed count");
  const Settings big = settingsWith("{\"logbook\":{\"startTotal\":12345,\"milestone\":20000}}");
  eventsUpdate(d, big, c, 0, lb);
  a = At(big, T_WX, d);
  SCREEN_LOGBOOK.render(f, a.x());
  assertFrameEquals(EXPECTED_logbook_big, f, "logbook 12,345 of 20K");
  const Settings zero = settingsWith(nullptr);
  eventsUpdate(d, zero, c, 0, lb);
  a = At(zero, T_WX, d);
  TEST_ASSERT_FALSE(SCREEN_LOGBOOK.available(a.x()));
}

static void test_contest_screen() {
   // 2026-12-07: the ARRL 10M contest is the coming weekend
  DataStore d;
  const Settings s = settingsWith(nullptr);
  At a(s, T_WX, d);
  ContestView v;
  TEST_ASSERT_TRUE(buildContest(a.x(), v));
  TEST_ASSERT_FALSE(v.live);
  TEST_ASSERT_TRUE(SCREEN_CONTEST.available(a.x()));
  Frame f;
  SCREEN_CONTEST.render(f, a.x());
  assertBold(f, "contest");
  assertEdges(f, "contest", false);
  // his own contest while it runs: CONTEST ON + time left; a two-row name pages the countdown
  const Settings own = settingsWith("{\"contests\":{\"builtin\":false,\"own\":[{\"name\":\"WINTER FIELD DAY\","
                                    "\"start\":\"2026-12-07T20:00Z\",\"end\":\"2026-12-08T02:00Z\"}]}}");
  a = At(own, T_WX + 3600, d);   // 2026-12-08 01:42Z
  TEST_ASSERT_TRUE(buildContest(a.x(), v));
  TEST_ASSERT_TRUE(v.live);
  TEST_ASSERT_EQUAL_STRING("18 MIN LEFT", v.when);
  TEST_ASSERT_EQUAL(2, screenPages(&SCREEN_CONTEST, a.x()));
  // more than 30 days away: hidden
  const Settings far = settingsWith("{\"contests\":{\"builtin\":false,\"own\":[{\"name\":\"MY SPRINT\","
                                    "\"start\":\"2027-03-01T00:00Z\",\"end\":\"2027-03-01T04:00Z\"}]}}");
  a = At(far, T_WX, d);
  TEST_ASSERT_FALSE(SCREEN_CONTEST.available(a.x()));
}

// ---------------------------------------------------------------- playlist defaults and append
static void test_playlist_defaults_and_append() {
  const char *phase4[] = {"pota", "pota_watch", "dx_spot", "dx_watch", "net", "net_soon", "contest", "milestone",
                          "logbook"};
  const Settings s = settingsWith(nullptr);
  for (const char *id : phase4) {
    const ScreenCfg *k = s.screen(id);
    TEST_ASSERT_NOT_NULL_MESSAGE(k, id);
    TEST_ASSERT_EQUAL_MESSAGE(strcmp(id, "contest") != 0, k->enabled, id);   // contest: off by default
  }
  // a settings file saved before Phase 4 (its own order and a screen switched off) keeps them; the new screens are
  // appended after it with their defaults
  SettingsStore st;
  const char *old = "{\"screens\":[{\"id\":\"weather_now\",\"enabled\":true,\"dwell\":12,\"order\":0},"
                    "{\"id\":\"clock\",\"enabled\":true,\"dwell\":8,\"order\":1},"
                    "{\"id\":\"bands\",\"enabled\":false,\"dwell\":8,\"order\":2}]}";
  st.load(old, strlen(old));
  const Settings &g = st.get();
  TEST_ASSERT_EQUAL_STRING("weather_now", g.screens[0].id.c_str());
  TEST_ASSERT_EQUAL(12, g.screens[0].dwell);
  TEST_ASSERT_FALSE(g.screen("bands")->enabled);
  int maxOld = -1, minNew = 1 << 30;
  for (const ScreenCfg &k : g.screens) {
    bool isNew = false;
    for (const char *id : phase4) isNew |= k.id == id;
    if (isNew) minNew = std::min(minNew, k.order);
    else if (k.id == "weather_now" || k.id == "clock" || k.id == "bands") maxOld = std::max(maxOld, k.order);
  }
  TEST_ASSERT_TRUE(minNew > maxOld);
  TEST_ASSERT_TRUE(g.screen("pota")->enabled);
  TEST_ASSERT_FALSE(g.screen("contest")->enabled);
  TEST_ASSERT_EQUAL(8, g.screen("pota")->dwell);
  TEST_ASSERT_EQUAL(10, g.screen("dx_watch")->dwell);
}

// ---------------------------------------------------------------- ScreenPick::turn
static void test_rotation_turns() {
  SettingsStore st;
  TEST_ASSERT_TRUE(st.post(SPOTS_ON, strlen(SPOTS_ON)).ok);
  DataStore d;
  feed(d, FEED_POTA, RELAY_POTA, SPOT_TS);
  Rotation r;
  r.begin(0, false);
  const Clock c = clockAt(SPOT_TS);
  auto at = [&](uint32_t t) {
    ScreenCtx probe{st.get(), c, d, 0, false};
    probe.nowMs = t;
    return r.update(t, probe);
  };
  ScreenPick p = at(0);
  const uint32_t t0 = p.turn;
  TEST_ASSERT_EQUAL(t0, at(5000).turn);   // the same turn through its dwell
  // clock -> ... -> pota: a new turn each step
  uint32_t last = t0, t = 0;
  bool sawPota = false;
  for (; t < 200000 && !sawPota; t += 250) {
    p = at(t);
    TEST_ASSERT_TRUE(p.turn >= last);
    last = p.turn;
    sawPota = p.def == &SCREEN_POTA;
  }
  TEST_ASSERT_TRUE(sawPota);
  const uint32_t potaTurn = p.turn;
  TEST_ASSERT_TRUE(potaTurn > t0);
  // ON AIR interrupts (a new turn); pota resumes with its turn (the same spot)
  const Settings &s = st.get();
  const uint32_t tx = t + 1000;
  at(tx - 500);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, d.wsjtx.packet(statusPkt("WSJT-X", 14074000, "FT8", true).data(),
                                                    statusPkt("WSJT-X", 14074000, "FT8", true).size(), tx, s));
  p = at(tx);
  TEST_ASSERT_EQUAL_STRING("onair", p.def->id);
  TEST_ASSERT_TRUE(p.turn != potaTurn);
  const Buf end = statusPkt("WSJT-X", 14074000, "FT8", false, "", false);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, d.wsjtx.packet(end.data(), end.size(), tx + 5000, s));
  p = at(tx + 5000);
  TEST_ASSERT_EQUAL_STRING("pota", p.def->id);
  TEST_ASSERT_EQUAL_UINT32(potaTurn, p.turn);
  // show now: a new turn
  TEST_ASSERT_TRUE(r.showNow("pota", tx + 6000, s));
  TEST_ASSERT_TRUE(at(tx + 6000).turn != potaTurn);
}

// display.theme (green, white) on every screen whose primary text follows it: the full path from the settings for each
// screen, against v2.py themed_screens(). Amber is the default and is what every other golden uses.
static void test_theme_on_every_screen() {
  struct Theme {
    const char *name;
    const uint8_t *clock, *bootEnd, *safe, *sun, *sun2, *onair, *onair2, *compact, *pota, *pota2, *pw, *pw2, *dx, *dx2,
        *dw, *dw2, *net, *net2, *ns, *ns2, *lb, *lb2;
  } themes[] = {
      {"green", EXPECTED_theme_green_clock, EXPECTED_theme_green_boot_end, EXPECTED_theme_green_safe_mode,
       EXPECTED_theme_green_sun_moon, EXPECTED_theme_green_sun_moon_p2, EXPECTED_theme_green_onair,
       EXPECTED_theme_green_onair_p2, EXPECTED_theme_green_decodes_compact, EXPECTED_theme_green_pota,
       EXPECTED_theme_green_pota_p2, EXPECTED_theme_green_pota_watch, EXPECTED_theme_green_pota_watch_p2,
       EXPECTED_theme_green_dx_spot, EXPECTED_theme_green_dx_spot_p2, EXPECTED_theme_green_dx_watch,
       EXPECTED_theme_green_dx_watch_p2, EXPECTED_theme_green_net, EXPECTED_theme_green_net_p2,
       EXPECTED_theme_green_net_soon, EXPECTED_theme_green_net_soon_p2, EXPECTED_theme_green_logbook,
       EXPECTED_theme_green_logbook_p2},
      {"white", EXPECTED_theme_white_clock, EXPECTED_theme_white_boot_end, EXPECTED_theme_white_safe_mode,
       EXPECTED_theme_white_sun_moon, EXPECTED_theme_white_sun_moon_p2, EXPECTED_theme_white_onair,
       EXPECTED_theme_white_onair_p2, EXPECTED_theme_white_decodes_compact, EXPECTED_theme_white_pota,
       EXPECTED_theme_white_pota_p2, EXPECTED_theme_white_pota_watch, EXPECTED_theme_white_pota_watch_p2,
       EXPECTED_theme_white_dx_spot, EXPECTED_theme_white_dx_spot_p2, EXPECTED_theme_white_dx_watch,
       EXPECTED_theme_white_dx_watch_p2, EXPECTED_theme_white_net, EXPECTED_theme_white_net_p2,
       EXPECTED_theme_white_net_soon, EXPECTED_theme_white_net_soon_p2, EXPECTED_theme_white_logbook,
       EXPECTED_theme_white_logbook_p2},
  };
  for (const Theme &t : themes) {
    char j[200];
    snprintf(j, sizeof j, "{\"display\":{\"theme\":\"%s\"},\"station\":{\"grid\":\"FN20\"}}", t.name);
    const Settings s = settingsWith(j);
    std::string n = t.name;
    Frame f;
    // demo data = the mockup inputs: clock, ON AIR, POTA, DX and their watch alerts
    DataStore demo;
    demoFeedData(demo, DEMO_EPOCH);
    const struct {
      const ScreenDef *def;
      int page;
      const uint8_t *want;
      const char *what;
    } demoCases[] = {{&SCREEN_CLOCK, 0, t.clock, "clock"},          {&SCREEN_ONAIR, 0, t.onair, "onair"},
                     {&SCREEN_ONAIR, 1, t.onair2, "onair p2"},      {&SCREEN_POTA, 0, t.pota, "pota"},
                     {&SCREEN_POTA, 1, t.pota2, "pota p2"},         {&SCREEN_POTA_WATCH, 0, t.pw, "pota_watch"},
                     {&SCREEN_POTA_WATCH, 1, t.pw2, "pota_watch p2"}, {&SCREEN_DX_SPOT, 0, t.dx, "dx_spot"},
                     {&SCREEN_DX_SPOT, 1, t.dx2, "dx_spot p2"},     {&SCREEN_DX_WATCH, 0, t.dw, "dx_watch"},
                     {&SCREEN_DX_WATCH, 1, t.dw2, "dx_watch p2"}};
    for (const auto &k : demoCases) {
      render(f, *k.def, s, demo, DEMO_EPOCH, k.page, 0, true);
      assertFrameEquals(k.want, f, (n + " " + k.what).c_str());
    }
    // the greeting's last stage and the safe mode screen
    render(f, SCREEN_BOOT, s, demo, DEMO_EPOCH, 0, bootDurationMs(s) - 1, true);
    assertFrameEquals(t.bootEnd, f, (n + " boot end").c_str());
    renderSafeMode(f, s);
    assertFrameEquals(t.safe, f, (n + " safe mode").c_str());
    // sun and moon at FN20 (the mockup's moment)
    DataStore none;
    render(f, SCREEN_SUN_MOON, s, none, T_SM, 0);
    assertFrameEquals(t.sun, f, (n + " sun_moon").c_str());
    render(f, SCREEN_SUN_MOON, s, none, T_SM, 1);
    assertFrameEquals(t.sun2, f, (n + " sun_moon p2").c_str());
    // compact decodes: the header (the demo is transmitting; the mockup is receiving, so TX / RX is left out)
    const Settings compact = settingsWith((std::string("{\"wsjtx\":{\"compactDecodes\":true},\"display\":{\"theme\":\"") +
                                           t.name + "\"}}").c_str());
    render(f, SCREEN_DECODES, compact, demo, DEMO_EPOCH, 0, 0, true);
    for (int y = 0; y < 7; y++)
      for (int x = 0; x < 40; x++)
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(&t.compact[(y * FRAME_W + x) * 3], &f.rgb[(y * FRAME_W + x) * 3], 3,
                                         (n + " compact decodes header").c_str());
    // nets and the logbook: the build functions take the theme, the mockup strings are drawn with it
    NetView nv;
    buildNet(At(s, DEMO_EPOCH, demo).x(), nv);   // no nets set: the theme is still taken
    TEST_ASSERT_EQUAL_HEX32(themeColor(s.theme), nv.primary);
    NetView nsv;
    buildNetSoon(At(s, DEMO_EPOCH, demo).x(), nsv);
    TEST_ASSERT_EQUAL_HEX32(themeColor(s.theme), nsv.primary);
    NetView v = netView("ARES NET", "WED", "8:00 PM", "146.940", '-', "PL 100.0", false);
    v.primary = nv.primary;
    drawNet(f, v, 0);
    assertFrameEquals(t.net, f, (n + " net").c_str());
    drawNet(f, v, 1);
    assertFrameEquals(t.net2, f, (n + " net p2").c_str());
    v = netView("ARES NET", "", "IN 5 MIN", "146.940", '-', "PL 100.0", true);
    v.primary = nsv.primary;
    drawNet(f, v, 0);
    assertFrameEquals(t.ns, f, (n + " net_soon").c_str());
    drawNet(f, v, 1);
    assertFrameEquals(t.ns2, f, (n + " net_soon p2").c_str());
    const Settings lbs = settingsWith((std::string("{\"logbook\":{\"startTotal\":9842,\"startConfirmed\":5544},"
                                                   "\"display\":{\"theme\":\"") + t.name + "\"}}").c_str());
    DataStore d;
    Logbook lb;
    eventsUpdate(d, lbs, clockAt(T_WX), 0, lb);
    At a(lbs, T_WX, d);
    SCREEN_LOGBOOK.render(f, a.x());
    assertFrameEquals(t.lb, f, (n + " logbook").c_str());
    a.page = 1;
    SCREEN_LOGBOOK.render(f, a.x());
    assertFrameEquals(t.lb2, f, (n + " logbook p2").c_str());
  }
}

// ---------------------------------------------------------------- Phase 5: custom text
static const char CUSTOM_LONG[] = "CLUB MEETING THURSDAY 7:30 PM AT THE FIREHOUSE - BRING A FRIEND!";   // v2.py CUSTOM_LONG

static void assertCustom(const char *raw, int offset, const uint8_t *want, const char *name) {
  CustomView v;
  customClean(raw, v.line, sizeof v.line);
  v.offset = offset;
  Frame f;
  drawCustomText(f, v);
  assertFrameEquals(want, f, name);
  assertBold(f, name);
  assertEdges(f, name, false);
}

static void test_custom_text_mockups() {
  assertCustom("73 to all", 0, EXPECTED_custom_text, "custom_text still");
  const int end = textWidth("CLUB MEETING THURSDAY 7:30 PM AT THE FIREHOUSE - BRING A FRIEND!") - TEXT_W;
  assertCustom(CUSTOM_LONG, 0, EXPECTED_custom_scroll, "custom scroll start");
  assertCustom(CUSTOM_LONG, end / 2, EXPECTED_custom_scroll_mid, "custom scroll middle");
  assertCustom(CUSTOM_LONG, end, EXPECTED_custom_scroll_end, "custom scroll end");
  assertCustom(CUSTOM_LONG, 1, EXPECTED_custom_scroll_1, "custom scroll +1");
  assertCustom(CUSTOM_LONG, 7, EXPECTED_custom_scroll_7, "custom scroll +7");
  assertCustom("73 DE W2MXL", 1, EXPECTED_custom_63_end, "a line 1 px too wide");
  assertCustom("Q&A at 7:30 pm*", 0, EXPECTED_custom_amp, "& -> AND, degree left out");
  char out[CUSTOM_LINE_LEN];
  customClean("  hello\tthere  ~#$ ok  ", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("HELLO THERE OK", out);
  customClean("&&&&", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("AND AND AND AND", out);
  // every scroll offset of the widest possible lines: whole glyphs only, edge columns dark
  for (const char *line : {CUSTOM_LONG, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
                           "&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&"}) {
    CustomView v;
    customClean(line, v.line, sizeof v.line);
    for (v.offset = 0; v.offset <= textWidth(v.line) - TEXT_W; v.offset++) {
      Frame f;
      drawCustomText(f, v);
      assertBold(f, "custom scroll sweep");
      assertEdges(f, "custom scroll sweep", false);
    }
  }
}

static void test_custom_text_timing_and_rotation() {
  // timing: a still line 4 s; a long one holds 1.5 s, scrolls at speed x 4 px/s, holds 1.5 s
  char lng[CUSTOM_LINE_LEN];
  customClean(CUSTOM_LONG, lng, sizeof lng);
  const int end = textWidth(lng) - TEXT_W;
  TEST_ASSERT_EQUAL_UINT32(4000, customLineMs("73 TO ALL", 12));
  TEST_ASSERT_EQUAL_UINT32(4000, customLineMs("73 DE W2MXL", 4));   // 1 px of scroll: still at least 4 s
  TEST_ASSERT_EQUAL_UINT32(3000 + (uint32_t)(end * 1000 + 19) / 20, customLineMs(lng, 20));
  const Settings s = settingsWith("{\"display\":{\"scrollSpeed\":5,\"customText\":[\"73 to all\",\""
                                  "CLUB MEETING THURSDAY 7:30 PM AT THE FIREHOUSE - BRING A FRIEND!\",\"   \"]}}");
  DataStore d;
  At a(s, T_WX, d);
  TEST_ASSERT_TRUE(SCREEN_CUSTOM_TEXT.available(a.x()));
  const uint32_t total = 4000 + customLineMs(lng, 20);   // the blank third line is skipped
  TEST_ASSERT_EQUAL_UINT32(total, customTextMs(a.x()));
  CustomView v;
  const struct {
    uint32_t ms;
    const char *line;
    int offset;
  } at[] = {{0, "73 TO ALL", 0},        {3999, "73 TO ALL", 0},       {4000, lng, 0},  {5500, lng, 0},
            {6500, lng, 20},             {5500 + (uint32_t)end * 50, lng, end}, {total - 1, lng, end},
            {total, "73 TO ALL", 0}};   // a dwell longer than one pass starts again
  for (const auto &k : at) {
    a.msInScreen = k.ms;
    TEST_ASSERT_TRUE(buildCustomText(a.x(), v));
    TEST_ASSERT_EQUAL_STRING(k.line, v.line);
    TEST_ASSERT_EQUAL(k.offset, v.offset);
    TEST_ASSERT_EQUAL_HEX32(COLOR_AMBER, v.primary);
  }
  // the full path, in the theme color
  const Settings green = settingsWith("{\"display\":{\"theme\":\"green\",\"customText\":[\"73 to all\"]}}");
  Frame f;
  render(f, SCREEN_CUSTOM_TEXT, green, d, T_WX);
  assertFrameEquals(EXPECTED_theme_green_custom_text, f, "custom text green");
  // no text: skipped (demo mode has samples); speed out of range falls back to the default
  const Settings none = settingsWith(nullptr);
  At b(none, T_WX, d);
  TEST_ASSERT_FALSE(SCREEN_CUSTOM_TEXT.available(b.x()));
  TEST_ASSERT_TRUE(screenEnabledByDefault("custom_text"));
  ScreenCtx demo = b.x();
  demo.demo = true;
  TEST_ASSERT_TRUE(SCREEN_CUSTOM_TEXT.available(demo));
  TEST_ASSERT_EQUAL(3, none.scrollSpeed);
  for (const char *bad : {"{\"display\":{\"scrollSpeed\":6}}", "{\"display\":{\"scrollSpeed\":0}}",
                          "{\"display\":{\"customText\":[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\"]}}"}) {
    SettingsStore st;
    TEST_ASSERT_FALSE_MESSAGE(st.post(bad, strlen(bad)).ok, bad);
  }
  // the rotation keeps it up for one pass of every line, past its 8 s dwell, then moves on
  SettingsStore st;
  std::string j = "{\"display\":{\"scrollSpeed\":5,\"customText\":[\"73 to all\",\"";
  j += CUSTOM_LONG;
  j += "\"]},\"screens\":[";
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  for (size_t i = 0; i < n; i++) {
    const bool on = all[i] == &SCREEN_CLOCK || all[i] == &SCREEN_CUSTOM_TEXT;
    j += std::string(i ? "," : "") + "{\"id\":\"" + all[i]->id + "\",\"enabled\":" + (on ? "true" : "false") + "}";
  }
  j += "]}";
  TEST_ASSERT_TRUE(st.post(j.c_str(), j.size()).ok);
  Rotation r;
  r.begin(0, false);
  At c(st.get(), T_WX, d);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(0, c.x()).def->id);
  TEST_ASSERT_EQUAL_STRING("custom_text", r.update(20000, c.x()).def->id);
  TEST_ASSERT_EQUAL_STRING("custom_text", r.update(20000 + 8000, c.x()).def->id);
  TEST_ASSERT_EQUAL_STRING("custom_text", r.update(20000 + total - 1, c.x()).def->id);
  TEST_ASSERT_EQUAL_STRING("clock", r.update(20000 + total, c.x()).def->id);
}

static void test_custom_text_settings_migrate() {
  struct {
    int in, want;
  } speeds[] = {{1, 1}, {2, 1}, {5, 3}, {6, 3}, {9, 5}, {10, 5}};
  for (const auto &k : speeds) {
    SettingsStore st;
    const std::string j = "{\"v\":2,\"display\":{\"scrollSpeed\":" + std::to_string(k.in) +
                          ",\"customText\":[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\"]}}";
    const SettingsStore::LoadResult r = st.load(j.c_str(), j.size());
    TEST_ASSERT_TRUE(r.migrated && r.errors.empty());
    TEST_ASSERT_EQUAL(k.want, st.get().scrollSpeed);
    TEST_ASSERT_EQUAL(5, (int)st.get().customText.size());
    TEST_ASSERT_EQUAL_STRING("5", st.get().customText[4].c_str());
  }
}

// ---------------------------------------------------------------- Phase 5: license anniversary
static void test_anniversary_mockups_and_dates() {
  const struct {
    int years, since;
    uint32_t primary;
    const uint8_t *bright, *dim;
    const char *name;
  } draws[] = {{60, 1969, COLOR_AMBER, EXPECTED_anniversary, EXPECTED_anniversary_dim, "anniversary 60"},
               {50, 1979, COLOR_AMBER, EXPECTED_anniversary_50, EXPECTED_anniversary_50_dim, "anniversary 50"},
               {110, 1919, COLOR_AMBER, EXPECTED_anniversary_110, EXPECTED_anniversary_110_dim, "anniversary 110"},
               {60, 1969, COLOR_GREEN, EXPECTED_theme_green_anniversary, EXPECTED_theme_green_anniversary_dim,
                "anniversary green"},
               {60, 1969, COLOR_WHITE, EXPECTED_theme_white_anniversary, EXPECTED_theme_white_anniversary_dim,
                "anniversary white"}};
  for (const auto &k : draws) {
    Frame f;
    drawAnniversary(f, k.years, k.since, k.primary, true);
    assertFrameEquals(k.bright, f, k.name);
    assertBold(f, k.name);
    drawAnniversary(f, k.years, k.since, k.primary, false);
    assertFrameEquals(k.dim, f, k.name);
  }
  // which days: the month and day of station.licensedDate, years a multiple of 5 and at least 50
  const Settings s = settingsWith("{\"station\":{\"licensedDate\":\"1969-03-15\"}}");
  TEST_ASSERT_EQUAL(60, anniversaryYearsOn(s, 2029, 3, 15));
  TEST_ASSERT_EQUAL(50, anniversaryYearsOn(s, 2019, 3, 15));
  TEST_ASSERT_EQUAL(55, anniversaryYearsOn(s, 2024, 3, 15));
  TEST_ASSERT_EQUAL(0, anniversaryYearsOn(s, 2026, 3, 15));   // 57
  TEST_ASSERT_EQUAL(0, anniversaryYearsOn(s, 2014, 3, 15));   // 45
  TEST_ASSERT_EQUAL(0, anniversaryYearsOn(s, 2029, 3, 16));
  TEST_ASSERT_EQUAL(0, anniversaryYearsOn(s, 2029, 3, 14));
  const Settings leap = settingsWith("{\"station\":{\"licensedDate\":\"1972-02-29\"}}");
  TEST_ASSERT_EQUAL(50, anniversaryYearsOn(leap, 2022, 2, 28));   // not a leap year: 28 February
  TEST_ASSERT_EQUAL(0, anniversaryYearsOn(leap, 2022, 3, 1));
  TEST_ASSERT_EQUAL(60, anniversaryYearsOn(leap, 2032, 2, 29));
  TEST_ASSERT_EQUAL(0, anniversaryYearsOn(leap, 2032, 2, 28));    // a leap year: the 29th only
  // the local date in station.tz, not UTC
  const int64_t day = daysFromCivil(2029, 3, 15) * 86400;   // 2029-03-15 00:00 UTC; EDT is UTC-4
  int y = 0;
  TEST_ASSERT_EQUAL(60, anniversaryYearsAt(s, true, day + 4 * 3600, &y));        // 00:00 EDT
  TEST_ASSERT_EQUAL(2029, y);
  TEST_ASSERT_EQUAL(60, anniversaryYearsAt(s, true, day + 27 * 3600 + 3599, &y));   // 23:59:59 EDT
  TEST_ASSERT_EQUAL(0, anniversaryYearsAt(s, true, day + 4 * 3600 - 1, &y));     // 23:59:59 on the 14th
  TEST_ASSERT_EQUAL(0, anniversaryYearsAt(s, true, day + 28 * 3600, &y));        // the 16th
  TEST_ASSERT_EQUAL(0, anniversaryYearsAt(s, false, day + 12 * 3600, &y));       // no clock
  const Settings utc = settingsWith("{\"station\":{\"licensedDate\":\"1969-03-15\",\"tz\":\"UTC\"}}");
  TEST_ASSERT_EQUAL(60, anniversaryYearsAt(utc, true, day + 3600, &y));
}

static int countId(Board &b, const char *id, uint32_t from, uint32_t to, uint32_t step = 500) {
  int n = 0;
  for (uint32_t ms = from; ms < to; ms += step) n += b.at(ms) == id;
  return n;
}

static void test_anniversary_alert_once_then_ambient() {
  const char *cfg = "{\"station\":{\"licensedDate\":\"1969-03-15\"}}";
  // 06:59 EDT, inside the silent hours (22:00-07:00): the alert comes up at once, without its chime
  const int64_t t0 = daysFromCivil(2029, 3, 15) * 86400 + 10 * 3600 + 59 * 60;
  chimes.clear();
  {
    Board q(cfg, t0);
    TEST_ASSERT_EQUAL_STRING("anniversary", q.at(0).c_str());
    TEST_ASSERT_EQUAL(0, countChimes(ChimeKind::Milestone));
  }
  // 07:00: the alert, with the milestone chime and the pulsing bar; the year is kept for a restart
  chimes.clear();
  Board b(cfg, t0 + 60);
  TEST_ASSERT_EQUAL_STRING("anniversary", b.at(0).c_str());
  TEST_ASSERT_EQUAL(60, b.app.data.ev.anniversaryYears);
  assertFrameEquals(EXPECTED_anniversary, b.app.frame, "anniversary alert, bright");
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Milestone));
  TEST_ASSERT_EQUAL(2029, b.app.logbook.anniversaryYear());
  TEST_ASSERT_TRUE(b.app.logbook.dirty());
  TEST_ASSERT_EQUAL_STRING("anniversary", b.at(700).c_str());
  assertFrameEquals(EXPECTED_anniversary_dim, b.app.frame, "anniversary alert, dim");
  TEST_ASSERT_EQUAL_STRING("anniversary", b.at(9999).c_str());
  TEST_ASSERT_TRUE(b.at(10000) != "anniversary");   // its 10 s are over (not straight back as an ambient turn)
  TEST_ASSERT_FALSE(b.app.data.ev.anniversary.active);
  // the rest of the day: an ambient screen in the rotation, steady bar, no chime
  uint32_t ms = 10000;
  while (b.at(ms) != "anniversary" && ms < 600000) ms += 500;
  TEST_ASSERT_EQUAL_STRING("anniversary", b.app.screenId().c_str());
  b.at(ms + 700);
  assertFrameEquals(EXPECTED_anniversary, b.app.frame, "anniversary ambient, steady");
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Milestone));
  // a restart the same day: /logbook.json says it was shown, so no alert; still in the rotation
  Logbook saved;
  TEST_ASSERT_TRUE(saved.fromJson(b.app.logbook.toJson().c_str(), b.app.logbook.toJson().size()));
  TEST_ASSERT_EQUAL(2029, saved.anniversaryYear());
  Board r(cfg, t0 + 3600);
  TEST_ASSERT_TRUE(r.app.logbook.fromJson(b.app.logbook.toJson().c_str(), b.app.logbook.toJson().size()));
  TEST_ASSERT_TRUE(r.at(0) != "anniversary");
  TEST_ASSERT_FALSE(r.app.data.ev.anniversary.active);
  TEST_ASSERT_TRUE(countId(r, "anniversary", 500, 600000) > 0);
  TEST_ASSERT_EQUAL(1, countChimes(ChimeKind::Milestone));
  // the next day: gone
  Board n(cfg, t0 + 86400);
  TEST_ASSERT_EQUAL(0, countId(n, "anniversary", 0, 600000));
  TEST_ASSERT_EQUAL(0, n.app.data.ev.anniversaryYears);
  // a year that is not a multiple of 5: nothing
  Board o(cfg, daysFromCivil(2027, 3, 15) * 86400 + 16 * 3600);
  TEST_ASSERT_EQUAL(0, countId(o, "anniversary", 0, 600000));
  // an older logbook.json (no anniversaryShown) still loads
  Logbook old;
  const char oldJson[] = "{\"v\":1,\"wsjtxAdded\":3,\"lastMilestone\":0,\"recent\":[]}";
  TEST_ASSERT_TRUE(old.fromJson(oldJson, strlen(oldJson)));
  TEST_ASSERT_EQUAL(0, old.anniversaryYear());
  TEST_ASSERT_EQUAL(3, (int)old.wsjtxAdded());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_spot_mockups);
  RUN_TEST(test_net_contest_logbook_mockups);
  RUN_TEST(test_text_helpers_match_v2);
  RUN_TEST(test_full_path_spots_and_cycle);
  RUN_TEST(test_watch_alert_once_per_spot);
  RUN_TEST(test_watch_alert_waits_for_onair);
  RUN_TEST(test_pota_watch_call_and_park);
  RUN_TEST(test_severe_chime_warnings_only);
  RUN_TEST(test_severe_interrupts_once);
  RUN_TEST(test_severe_nws_level);
  RUN_TEST(test_space_interrupts_once);
  RUN_TEST(test_demo_logbook_sample_figures);
  RUN_TEST(test_net_soon_and_net);
  RUN_TEST(test_milestone_and_logbook);
  RUN_TEST(test_contest_screen);
  RUN_TEST(test_playlist_defaults_and_append);
  RUN_TEST(test_rotation_turns);
  RUN_TEST(test_theme_on_every_screen);
  RUN_TEST(test_custom_text_mockups);
  RUN_TEST(test_custom_text_timing_and_rotation);
  RUN_TEST(test_custom_text_settings_migrate);
  RUN_TEST(test_anniversary_mockups_and_dates);
  RUN_TEST(test_anniversary_alert_once_then_ambient);
  return UNITY_END();
}
