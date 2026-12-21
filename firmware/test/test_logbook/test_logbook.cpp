// Native tests for the logbook counter (core/logbook): totals, milestone math, dedupe, the startTotal reset, the
// milestone event, persistence round-trips and bad files, and the WSJT-X -> App -> /api/status path.
#include <ArduinoJson.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "../wsjtx_builder.h"
#include "core/api.h"
#include "core/app.h"
#include "core/logbook.h"

void setUp() {}
void tearDown() {}

static Settings cfg(const char *json) {
  SettingsStore st;
  const SettingsStore::ApplyResult r = st.post(json, strlen(json));
  TEST_ASSERT_TRUE_MESSAGE(r.ok, json);
  return st.get();
}

static WsjtxLoggedQso qso(const char *call, int64_t epoch, const char *band = "20M") {
  WsjtxLoggedQso q;
  snprintf(q.call, sizeof q.call, "%s", call);
  snprintf(q.band, sizeof q.band, "%s", band);
  q.offEpoch = epoch;
  return q;
}

static void test_total_and_confirmed() {
  Logbook lb;
  Settings s = cfg("{\"logbook\":{\"startTotal\":9842,\"startConfirmed\":6000}}");
  TEST_ASSERT_EQUAL_UINT32(9842, lb.total(s));
  TEST_ASSERT_TRUE(lb.onLogged(qso("K1ABC", 1000), s, 0));
  TEST_ASSERT_EQUAL_UINT32(9843, lb.total(s));
  LogbookInfo i = lb.info(s);
  TEST_ASSERT_TRUE(i.hasConfirmed);
  TEST_ASSERT_EQUAL_UINT32(6000, i.confirmed);
  s = cfg("{\"logbook\":{\"startTotal\":9842,\"startConfirmed\":6000,\"showConfirmed\":false}}");
  TEST_ASSERT_FALSE(lb.info(s).hasConfirmed);
  s = cfg("{\"logbook\":{\"startTotal\":9842,\"startConfirmed\":0}}");
  TEST_ASSERT_FALSE(lb.info(s).hasConfirmed);
  // countWsjtx off: not counted, and the stored count is not added
  s = cfg("{\"logbook\":{\"startTotal\":9842,\"countWsjtx\":false}}");
  TEST_ASSERT_FALSE(lb.onLogged(qso("K2XYZ", 5000), s, 0));
  TEST_ASSERT_EQUAL_UINT32(9842, lb.total(s));
}

// My station today (2026-12-20): contacts logged on the local date, kept across a restart, counted with countWsjtx off.
static void test_qsos_today() {
  Logbook lb;
  // 2026-12-20 23:30 EST = 2026-12-21 04:30 UTC
  const int64_t late = 1797741000, next = late + 3600, now = late + 600;
  const Settings s = cfg("{\"station\":{\"tz\":\"America/New_York\"}}");
  TEST_ASSERT_EQUAL_UINT32(0, lb.qsosToday(s, now));
  TEST_ASSERT_TRUE(lb.onLogged(qso("K1ABC", late), s, 0));
  TEST_ASSERT_FALSE(lb.onLogged(qso("K1ABC", late + 30), s, 0));   // a resend: counted once
  TEST_ASSERT_TRUE(lb.onLogged(qso("W9XYZ", late + 60, "40M"), s, 0));
  TEST_ASSERT_EQUAL_UINT32(2, lb.qsosToday(s, now));
  TEST_ASSERT_EQUAL_STRING("W9XYZ", lb.lastCallToday());
  TEST_ASSERT_EQUAL_UINT32(0, lb.qsosToday(s, 0));                  // no clock
  TEST_ASSERT_EQUAL_UINT32(0, lb.qsosToday(s, next));               // local midnight passed: a new day
  // the day is the local date (station.tz) when the contact was logged: in UTC 23:30 EST is already 2026-12-21
  const Settings utc = cfg("{\"station\":{\"tz\":\"UTC\"}}");
  TEST_ASSERT_EQUAL_UINT32(0, lb.qsosToday(utc, next));
  // countWsjtx off: today still counts, the total does not
  const Settings off = cfg("{\"station\":{\"tz\":\"America/New_York\"},\"logbook\":{\"countWsjtx\":false}}");
  TEST_ASSERT_FALSE(lb.onLogged(qso("N1AAA", late + 120), off, 0));
  TEST_ASSERT_EQUAL_UINT32(3, lb.qsosToday(off, now));
  TEST_ASSERT_EQUAL_UINT32(2, lb.wsjtxAdded());
  // the first contact of the next day restarts the count
  TEST_ASSERT_TRUE(lb.onLogged(qso("N2BBB", next), s, 0));
  TEST_ASSERT_EQUAL_UINT32(1, lb.qsosToday(s, next));
  TEST_ASSERT_EQUAL_UINT32(0, lb.qsosToday(s, now));
  // no time from WSJT-X: the fallback date, else not in today's count
  WsjtxLoggedQso q = qso("N3CCC", 0);
  TEST_ASSERT_TRUE(lb.onLogged(q, s, 5000, next + 60));
  TEST_ASSERT_EQUAL_UINT32(2, lb.qsosToday(s, next));
  TEST_ASSERT_TRUE(lb.onLogged(qso("N4DDD", 0), s, 900000));
  TEST_ASSERT_EQUAL_UINT32(2, lb.qsosToday(s, next));
  // kept across a restart (logbook.json "today")
  const std::string j = lb.toJson();
  Logbook r;
  TEST_ASSERT_TRUE(r.fromJson(j.data(), j.size()));
  TEST_ASSERT_EQUAL_UINT32(2, r.qsosToday(s, next));
  TEST_ASSERT_EQUAL_STRING("N3CCC", r.lastCallToday());
  // a bad "today" is dropped, the rest of the file still loads
  const char *badToday = "{\"wsjtxAdded\":4,\"today\":{\"day\":\"x\",\"qsos\":3}}";
  TEST_ASSERT_TRUE(r.fromJson(badToday, strlen(badToday)));
  TEST_ASSERT_EQUAL_UINT32(4, r.wsjtxAdded());
  TEST_ASSERT_EQUAL_UINT32(0, r.qsosToday(s, next));
  // WSJT-X off: nothing counts
  const Settings wOff = cfg("{\"wsjtx\":{\"enabled\":false}}");
  Logbook z;
  TEST_ASSERT_FALSE(z.onLogged(qso("K1ABC", late), wOff, 0));
  TEST_ASSERT_EQUAL_UINT32(0, z.qsosToday(wOff, late));
}

static void test_milestone_math() {
  TEST_ASSERT_EQUAL_UINT32(10000, Logbook::nextMilestone(9842, 10000));
  TEST_ASSERT_EQUAL_UINT32(20000, Logbook::nextMilestone(10000, 10000));   // exact multiple: strictly greater
  TEST_ASSERT_EQUAL_UINT32(10000, Logbook::nextMilestone(0, 10000));
  TEST_ASSERT_EQUAL_UINT32(0, Logbook::nextMilestone(5, 0));
  TEST_ASSERT_EQUAL_UINT32(1000000, Logbook::nextMilestone(999999, 1000000));
  TEST_ASSERT_EQUAL_UINT32(2000000, Logbook::nextMilestone(1000000, 1000000));
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, Logbook::nextMilestone(0xFFFFFFF0u, 1000000));   // clamps, no wrap

  Logbook lb;
  Settings s = cfg("{\"logbook\":{\"startTotal\":9842,\"milestone\":10000}}");
  LogbookInfo i = lb.info(s);
  TEST_ASSERT_EQUAL_UINT32(10000, i.next);
  TEST_ASSERT_EQUAL_UINT32(158, i.toGo);
  TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.9842f, i.frac);
  s = cfg("{\"logbook\":{\"startTotal\":10000,\"milestone\":10000}}");
  i = lb.info(s);
  TEST_ASSERT_EQUAL_UINT32(20000, i.next);
  TEST_ASSERT_EQUAL_UINT32(10000, i.toGo);
  TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, i.frac);
  s = cfg("{\"logbook\":{\"startTotal\":999999,\"milestone\":1000000}}");
  i = lb.info(s);
  TEST_ASSERT_EQUAL_UINT32(1, i.toGo);
  TEST_ASSERT_EQUAL_UINT32(1000000, i.next);

  TEST_ASSERT_EQUAL_STRING("10K", Logbook::label(10000).c_str());
  TEST_ASSERT_EQUAL_STRING("20K", Logbook::label(20000).c_str());
  TEST_ASSERT_EQUAL_STRING("1.5K", Logbook::label(1500).c_str());
  TEST_ASSERT_EQUAL_STRING("500", Logbook::label(500).c_str());
  TEST_ASSERT_EQUAL_STRING("1M", Logbook::label(1000000).c_str());
  TEST_ASSERT_EQUAL_STRING("1.5M", Logbook::label(1500000).c_str());
  TEST_ASSERT_EQUAL_STRING("12345", Logbook::label(12345).c_str());
}

static void test_dedupe() {
  Logbook lb;
  const Settings s = cfg("{\"logbook\":{\"startTotal\":100}}");
  TEST_ASSERT_TRUE(lb.onLogged(qso("K1ABC", 10000), s, 0));
  TEST_ASSERT_FALSE(lb.onLogged(qso("K1ABC", 10000), s, 0));         // resend
  TEST_ASSERT_FALSE(lb.onLogged(qso("K1ABC", 10090), s, 0));         // within 2 minutes
  TEST_ASSERT_TRUE(lb.onLogged(qso("K1ABC", 10000 + 121), s, 0));    // 121 s later: a new contact
  TEST_ASSERT_TRUE(lb.onLogged(qso("K1ABC", 10000, "40M"), s, 0));   // other band
  TEST_ASSERT_TRUE(lb.onLogged(qso("K1ABD", 10000), s, 0));          // other call
  TEST_ASSERT_EQUAL_UINT32(4, lb.wsjtxAdded());
  // the memory holds 8 keys: after 9 other contacts the old one is forgotten
  for (int k = 0; k < 9; k++) {
    char c[12];
    snprintf(c, sizeof c, "N%dX", k);
    lb.onLogged(qso(c, 50000), s, 0);
  }
  TEST_ASSERT_TRUE(lb.onLogged(qso("K1ABC", 10000), s, 0));
  // WSJT-X disabled: ignored
  Logbook lb2;
  const Settings off = cfg("{\"wsjtx\":{\"enabled\":false},\"logbook\":{\"startTotal\":100}}");
  TEST_ASSERT_FALSE(lb2.onLogged(qso("K1ABC", 1), off, 0));
  TEST_ASSERT_EQUAL_UINT32(0, lb2.wsjtxAdded());
  TEST_ASSERT_FALSE(lb2.dirty());
}

static void test_start_total_edit_resets_added() {
  Logbook lb;
  const Settings a = cfg("{\"logbook\":{\"startTotal\":500}}");
  lb.onLogged(qso("K1ABC", 100), a, 0);
  lb.onLogged(qso("K2ABC", 100), a, 0);
  TEST_ASSERT_EQUAL_UINT32(502, lb.total(a));
  lb.clearDirty();
  const Settings b = cfg("{\"logbook\":{\"startTotal\":900}}");
  lb.onSettingsApplied(a, b);
  TEST_ASSERT_EQUAL_UINT32(0, lb.wsjtxAdded());
  TEST_ASSERT_EQUAL_UINT32(900, lb.total(b));
  TEST_ASSERT_TRUE(lb.dirty());
  // other settings changes leave it alone
  lb.onLogged(qso("K3ABC", 100), b, 0);
  const Settings c = cfg("{\"logbook\":{\"startTotal\":900,\"milestone\":500}}");
  lb.onSettingsApplied(b, c);
  TEST_ASSERT_EQUAL_UINT32(1, lb.wsjtxAdded());
}

static void test_milestone_event() {
  Logbook lb;
  Settings s = cfg("{\"logbook\":{\"startTotal\":9998,\"milestone\":10000}}");
  lb.onLogged(qso("A1AA", 1), s, 0);   // 9999
  TEST_ASSERT_EQUAL_UINT32(0, lb.milestoneSeq);
  lb.onLogged(qso("B1BB", 1), s, 0);   // 10000: crossed
  TEST_ASSERT_EQUAL_UINT32(1, lb.milestoneSeq);
  TEST_ASSERT_EQUAL_UINT32(10000, lb.milestoneValue);
  lb.onLogged(qso("C1CC", 1), s, 0);   // 10001: not again
  TEST_ASSERT_EQUAL_UINT32(1, lb.milestoneSeq);

  // Dad types a total past a milestone: no event
  Logbook lb2;
  const Settings a = cfg("{\"logbook\":{\"startTotal\":100}}");
  const Settings b = cfg("{\"logbook\":{\"startTotal\":25000}}");
  lb2.onSettingsApplied(a, b);
  TEST_ASSERT_EQUAL_UINT32(0, lb2.milestoneSeq);
  lb2.onLogged(qso("D1DD", 1), b, 0);   // 25001: same milestone bucket, nothing
  TEST_ASSERT_EQUAL_UINT32(0, lb2.milestoneSeq);

  // reboot: state reloads and nothing is raised; the next contact is not a repeat either
  Logbook lb3;
  const std::string j = lb.toJson();
  TEST_ASSERT_TRUE(lb3.fromJson(j.data(), j.size()));
  TEST_ASSERT_EQUAL_UINT32(0, lb3.milestoneSeq);
  lb3.onLogged(qso("E1EE", 1), s, 0);
  TEST_ASSERT_EQUAL_UINT32(0, lb3.milestoneSeq);
  // and a restored dedupe memory rejects a resend after the reboot
  TEST_ASSERT_FALSE(lb3.onLogged(qso("C1CC", 1), s, 0));
}

static void test_json_round_trip_and_bad_files() {
  Logbook lb;
  const Settings s = cfg("{\"logbook\":{\"startTotal\":10}}");
  for (int k = 0; k < 10; k++) {
    char c[12];
    snprintf(c, sizeof c, "W%dAA", k);
    lb.onLogged(qso(c, 1000 + k * 500), s, 0);
  }
  const std::string j = lb.toJson();
  Logbook r;
  TEST_ASSERT_TRUE(r.fromJson(j.data(), j.size()));
  TEST_ASSERT_EQUAL_UINT32(10, r.wsjtxAdded());
  TEST_ASSERT_EQUAL_STRING(j.c_str(), r.toJson().c_str());
  TEST_ASSERT_FALSE(r.dirty());
  JsonDocument d;
  TEST_ASSERT_FALSE(deserializeJson(d, j));
  TEST_ASSERT_EQUAL(1, d["v"].as<int>());
  TEST_ASSERT_EQUAL(8, (int)d["recent"].as<JsonArray>().size());

  const char *bad[] = {"", "not json", "[1,2]", "{}", "{\"wsjtxAdded\":\"7\"}", "{\"wsjtxAdded\":-3}",
                       "{\"wsjtxAdded\":4000000000}", "{\"wsjtxAdded\":5,\"lastMilestone\":\"x\"}", "{\"wsjtxAdded\":5"};
  for (const char *b : bad) {
    Logbook x;
    x.onLogged(qso("K1ABC", 1), s, 0);
    TEST_ASSERT_FALSE_MESSAGE(x.fromJson(b, strlen(b)), b);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, x.wsjtxAdded(), b);   // defaults
    TEST_ASSERT_FALSE(x.dirty());
  }
  // junk inside "recent" is dropped, the count survives
  const char *odd = "{\"v\":1,\"wsjtxAdded\":5,\"recent\":[3,\"\",\"nobar\",\"K1ABC|20M|99\"]}";
  Logbook y;
  TEST_ASSERT_TRUE(y.fromJson(odd, strlen(odd)));
  TEST_ASSERT_EQUAL_UINT32(5, y.wsjtxAdded());
  TEST_ASSERT_FALSE(y.onLogged(qso("K1ABC", 99), s, 0));
}

// Whole path: WSJT-X datagram -> App -> logbook -> /api/status.
class TestPlatform : public Platform {
 public:
  PlatformStatus status() override { return PlatformStatus(); }
  bool saveSettings(const std::string &) override { return true; }
  void requestReboot() override {}
  void requestFactoryReset() override {}
  void requestUpdateCheck() override {}
};

static JsonDocument statusOf(App &app) {
  TestPlatform pf;
  const HttpReply r = apiHandle(app, pf, "GET", "/api/status", "", "", 1000);
  JsonDocument d;
  TEST_ASSERT_FALSE(deserializeJson(d, r.body));
  return d;
}

static void test_app_path_and_api() {
  App app;
  const char *body = "{\"logbook\":{\"startTotal\":9842,\"startConfirmed\":7000}}";
  TEST_ASSERT_TRUE(app.settings.post(body, strlen(body)).ok);
  JsonDocument d = statusOf(app);
  JsonObject lb = d["logbook"];
  TEST_ASSERT_EQUAL(9842, lb["total"].as<int>());
  TEST_ASSERT_EQUAL(7000, lb["confirmed"].as<int>());
  TEST_ASSERT_EQUAL(10000, lb["next"].as<int>());
  TEST_ASSERT_EQUAL(158, lb["toGo"].as<int>());
  TEST_ASSERT_EQUAL_STRING("10K", lb["nextLabel"].as<const char *>());
  TEST_ASSERT_EQUAL(0, lb["wsjtxAdded"].as<int>());

  const Buf p1 = loggedPkt("K9ABC");
  app.wsjtxPacket(p1.data(), p1.size(), 100);
  app.wsjtxPacket(p1.data(), p1.size(), 200);   // WSJT-X resend: counted once
  const Buf p2 = loggedPkt("K9ABD");
  app.wsjtxPacket(p2.data(), p2.size(), 300);
  TEST_ASSERT_TRUE(app.logbook.dirty());
  d = statusOf(app);
  TEST_ASSERT_EQUAL(9844, d["logbook"]["total"].as<int>());
  TEST_ASSERT_EQUAL(2, d["logbook"]["wsjtxAdded"].as<int>());
  TEST_ASSERT_EQUAL(156, d["logbook"]["toGo"].as<int>());

  // the setup page changes startTotal over the API: added count restarts
  TestPlatform pf;
  const HttpReply r = apiHandle(app, pf, "POST", "/api/settings", "{\"logbook\":{\"startTotal\":9900}}", "", 400);
  TEST_ASSERT_EQUAL(200, r.status);
  d = statusOf(app);
  TEST_ASSERT_EQUAL(9900, d["logbook"]["total"].as<int>());
  TEST_ASSERT_EQUAL(0, d["logbook"]["wsjtxAdded"].as<int>());
  TEST_ASSERT_TRUE(d["logbook"]["confirmed"].isNull() == false);   // still shown

  // confirmed hidden -> null
  const HttpReply r2 =
      apiHandle(app, pf, "POST", "/api/settings", "{\"logbook\":{\"showConfirmed\":false}}", "", 500);
  TEST_ASSERT_EQUAL(200, r2.status);
  d = statusOf(app);
  TEST_ASSERT_TRUE(d["logbook"]["confirmed"].isNull());
  TEST_ASSERT_EQUAL(9900, d["logbook"]["total"].as<int>());
}

// The backup carries the whole QSO total (startTotal + what WSJT-X added) as startTotal; restoring it on a new board
// or the same one brings the total back.
static void test_backup_keeps_wsjtx_total() {
  TestPlatform pf;
  App app;
  const char *body = "{\"logbook\":{\"startTotal\":1234}}";
  TEST_ASSERT_TRUE(app.settings.post(body, strlen(body)).ok);
  const Buf p1 = loggedPkt("K9ABC"), p2 = loggedPkt("K9ABD");
  app.wsjtxPacket(p1.data(), p1.size(), 100);
  app.wsjtxPacket(p2.data(), p2.size(), 200);
  TEST_ASSERT_EQUAL(1236, statusOf(app)["logbook"]["total"].as<int>());
  const HttpReply b = apiHandle(app, pf, "GET", "/api/backup", "", "", 300);
  TEST_ASSERT_EQUAL(200, b.status);
  JsonDocument d;
  TEST_ASSERT_FALSE(deserializeJson(d, b.body));
  TEST_ASSERT_EQUAL(1236, d["logbook"]["startTotal"].as<int>());
  // a new board
  App fresh;
  TEST_ASSERT_EQUAL(200, apiHandle(fresh, pf, "POST", "/api/restore", b.body, "", 400).status);
  TEST_ASSERT_EQUAL(1236, statusOf(fresh)["logbook"]["total"].as<int>());
  TEST_ASSERT_EQUAL(0, statusOf(fresh)["logbook"]["wsjtxAdded"].as<int>());
  // the same board: the total stays 1236 (not 1238)
  TEST_ASSERT_EQUAL(200, apiHandle(app, pf, "POST", "/api/restore", b.body, "", 500).status);
  TEST_ASSERT_EQUAL(1236, statusOf(app)["logbook"]["total"].as<int>());
  // nothing added: the backup has the typed number as it is
  const HttpReply b2 = apiHandle(fresh, pf, "GET", "/api/backup", "", "", 600);
  TEST_ASSERT_FALSE(deserializeJson(d, b2.body));
  TEST_ASSERT_EQUAL(1236, d["logbook"]["startTotal"].as<int>());
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_total_and_confirmed);
  RUN_TEST(test_milestone_math);
  RUN_TEST(test_qsos_today);
  RUN_TEST(test_dedupe);
  RUN_TEST(test_start_total_edit_resets_added);
  RUN_TEST(test_milestone_event);
  RUN_TEST(test_json_round_trip_and_bad_files);
  RUN_TEST(test_app_path_and_api);
  RUN_TEST(test_backup_keeps_wsjtx_total);
  return UNITY_END();
}
