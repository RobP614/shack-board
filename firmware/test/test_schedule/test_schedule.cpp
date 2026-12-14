// Native tests for core/schedule: net scheduling (local time, DST), built-in contest rules, own entries, text helpers.
//
// Contest reference dates. Sponsor-published (read from the sponsor pages on 2026-12-13):
//   CQ WW SSB / CW   https://www.cqww.com/        2026 Oct 24-25 / Nov 28-29; 2027 Oct 30-31 / Nov 27-28; 2028 Oct 28-29 / Nov 25-26
//   CQ WPX SSB / CW  https://www.cqwpx.com/       2026 Mar 28-29 / May 30-31; 2027 Mar 27-28 / May 29-30; 2028 Mar 25-26 / May 27-28
//   CQ WW RTTY       https://www.cqwwrtty.com/    2026 Sep 26-27
//   CQ 160 CW        https://www.cq160.com/       2026 2200Z Jan 23 - Jan 25; 2027 Jan 29-31; 2028 Jan 28-30
//   ARRL Field Day   https://www.arrl.org/field-day  2026 Jun 27-28 (1800Z Sat - 2059Z Sun)
//   NAQP             https://ncjweb.com/NAQP-Rules.pdf  2026 CW Jan 10-11, SSB Jan 17-18, CW Aug 1-2, SSB Aug 15-16
//   ARRL 10 m 2026 Dec 12-13 0000Z and ARRL 160 2026 Dec 4-6 (2200Z Fri - 1559Z Sun): from the ARRL calendar rules.
// Every other row of kCases (the ARRL rows and the Jul IARU HF in 2026-2028, and the NAQP 2027-2028 rows) is derived
// from the sponsor's "nth full weekend" rule by independent calendar arithmetic (Python calendar module), not copied
// from the implementation.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "core/frame.h"
#include "core/schedule.h"
#include "core/timeutil.h"

void setUp() {}
void tearDown() {}

struct Case { const char *name; int y, m, d, hhmm, hours; };   // start (UTC) and duration
static const Case kCases[] = {
    {"CQ 160 CW", 2026, 1, 23, 2200, 48},
    {"ARRL RTTY", 2026, 1, 3, 1800, 30},
    {"NAQP CW", 2026, 1, 10, 1800, 12},
    {"NAQP SSB", 2026, 1, 17, 1800, 12},
    {"ARRL DX CW", 2026, 2, 21, 0, 48},
    {"ARRL DX SSB", 2026, 3, 7, 0, 48},
    {"CQ WPX SSB", 2026, 3, 28, 0, 48},
    {"CQ WPX CW", 2026, 5, 30, 0, 48},
    {"FIELD DAY", 2026, 6, 27, 1800, 27},
    {"IARU HF", 2026, 7, 11, 1200, 24},
    {"NAQP CW", 2026, 8, 1, 1800, 12},
    {"NAQP SSB", 2026, 8, 15, 1800, 12},
    {"CQ WW RTTY", 2026, 9, 26, 0, 48},
    {"CQ WW SSB", 2026, 10, 24, 0, 48},
    {"ARRL SS CW", 2026, 11, 7, 2100, 30},
    {"ARRL SS SSB", 2026, 11, 21, 2100, 30},
    {"CQ WW CW", 2026, 11, 28, 0, 48},
    {"ARRL 160M", 2026, 12, 4, 2200, 42},
    {"ARRL 10M", 2026, 12, 12, 0, 48},
    {"CQ 160 CW", 2027, 1, 29, 2200, 48},
    {"ARRL RTTY", 2027, 1, 2, 1800, 30},
    {"NAQP CW", 2027, 1, 9, 1800, 12},
    {"NAQP SSB", 2027, 1, 16, 1800, 12},
    {"ARRL DX CW", 2027, 2, 20, 0, 48},
    {"ARRL DX SSB", 2027, 3, 6, 0, 48},
    {"CQ WPX SSB", 2027, 3, 27, 0, 48},
    {"CQ WPX CW", 2027, 5, 29, 0, 48},
    {"FIELD DAY", 2027, 6, 26, 1800, 27},
    {"IARU HF", 2027, 7, 10, 1200, 24},
    {"NAQP CW", 2027, 8, 7, 1800, 12},
    {"NAQP SSB", 2027, 8, 21, 1800, 12},
    {"CQ WW RTTY", 2027, 9, 25, 0, 48},
    {"CQ WW SSB", 2027, 10, 30, 0, 48},
    {"ARRL SS CW", 2027, 11, 6, 2100, 30},
    {"ARRL SS SSB", 2027, 11, 20, 2100, 30},
    {"CQ WW CW", 2027, 11, 27, 0, 48},
    {"ARRL 160M", 2027, 12, 3, 2200, 42},
    {"ARRL 10M", 2027, 12, 11, 0, 48},
    {"CQ 160 CW", 2028, 1, 28, 2200, 48},
    {"ARRL RTTY", 2028, 1, 8, 1800, 30},
    {"NAQP CW", 2028, 1, 8, 1800, 12},
    {"NAQP SSB", 2028, 1, 15, 1800, 12},
    {"ARRL DX CW", 2028, 2, 19, 0, 48},
    {"ARRL DX SSB", 2028, 3, 4, 0, 48},
    {"CQ WPX SSB", 2028, 3, 25, 0, 48},
    {"CQ WPX CW", 2028, 5, 27, 0, 48},
    {"FIELD DAY", 2028, 6, 24, 1800, 27},
    {"IARU HF", 2028, 7, 8, 1200, 24},
    {"NAQP CW", 2028, 8, 5, 1800, 12},
    {"NAQP SSB", 2028, 8, 19, 1800, 12},
    {"CQ WW RTTY", 2028, 9, 23, 0, 48},
    {"CQ WW SSB", 2028, 10, 28, 0, 48},
    {"ARRL SS CW", 2028, 11, 4, 2100, 30},
    {"ARRL SS SSB", 2028, 11, 18, 2100, 30},
    {"CQ WW CW", 2028, 11, 25, 0, 48},
    {"ARRL 160M", 2028, 12, 1, 2200, 42},
    {"ARRL 10M", 2028, 12, 9, 0, 48},
};

static int64_t utc(int y, int m, int d, int hh = 0, int mm = 0) { return daysFromCivil(y, m, d) * 86400 + hh * 3600 + mm * 60; }

static const ContestRule *findRule(const char *name, int startMonth) {
  size_t n;
  const ContestRule *r = contestRules(n);
  for (size_t i = 0; i < n; i++) {
    int64_t s, e;
    if (strcmp(r[i].name, name) != 0) continue;
    // match the month the rule is defined for (Friday starts stay in the same month in 2026-2028)
    if (r[i].month == startMonth && contestOccurrence(r[i], 2026, s, e)) return &r[i];
  }
  return nullptr;
}

// ---------------------------------------------------------------- contest table
void test_table_dates_2026_2028() {
  for (const Case &c : kCases) {
    const ContestRule *r = findRule(c.name, c.m);
    char msg[96];
    snprintf(msg, sizeof msg, "rule %s month %d", c.name, c.m);
    TEST_ASSERT_NOT_NULL_MESSAGE(r, msg);
    int64_t s = 0, e = 0;
    TEST_ASSERT_TRUE(contestOccurrence(*r, c.y, s, e));
    snprintf(msg, sizeof msg, "%s %d-%02d-%02d %04dZ", c.name, c.y, c.m, c.d, c.hhmm);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(utc(c.y, c.m, c.d, c.hhmm / 100, c.hhmm % 100), s, msg);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(s + (int64_t)c.hours * 3600, e, msg);
  }
}

void test_every_rule_covered_and_names_fit() {
  size_t n;
  const ContestRule *r = contestRules(n);
  TEST_ASSERT_GREATER_OR_EQUAL(18, (int)n);
  for (size_t i = 0; i < n; i++) {
    TEST_ASSERT_LESS_OR_EQUAL(16, (int)strlen(r[i].name));
    // the display names of v2.py CONTEST_NAMES: one 62 px row each (the contest screen's name row)
    static const char *const DESIGN[] = {"CQ WW CW", "CQ WW SSB", "CQ WW RTTY", "CQ WPX CW", "CQ WPX SSB", "CQ 160 CW",
                                         "CQ 160 SSB", "ARRL DX CW", "ARRL DX SSB", "ARRL 10M", "ARRL 160M", "ARRL SS CW",
                                         "ARRL SS SSB", "ARRL RTTY", "IARU HF", "FIELD DAY", "WINTER FD", "NAQP CW",
                                         "NAQP SSB", "NAQP RTTY", "WAE CW", "WAE SSB", "STEW PERRY"};
    bool inDesign = false;
    for (const char *d : DESIGN) inDesign |= !strcmp(d, r[i].name);
    TEST_ASSERT_TRUE_MESSAGE(inDesign, r[i].name);
    TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(62, textWidth(r[i].name), r[i].name);
    int hits = 0;
    for (const Case &c : kCases) hits += strcmp(c.name, r[i].name) == 0 && c.m == r[i].month;
    TEST_ASSERT_EQUAL_MESSAGE(3, hits, r[i].name);   // one per year 2026, 2027, 2028
  }
}

void test_known_sponsor_dates() {
  int64_t s, e;
  size_t n;
  const ContestRule *r = contestRules(n);
  const ContestRule *ten = findRule("ARRL 10M", 12), *oneSixty = findRule("ARRL 160M", 12);
  TEST_ASSERT_NOT_NULL(ten);
  TEST_ASSERT_NOT_NULL(oneSixty);
  TEST_ASSERT_TRUE(contestOccurrence(*ten, 2026, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 12, 0, 0), s);
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 14, 0, 0), e);   // ends 2359Z Sunday Dec 13
  TEST_ASSERT_TRUE(contestOccurrence(*oneSixty, 2026, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 4, 22, 0), s);
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 6, 16, 0), e);   // 1559Z Sunday Dec 6
  (void)r;
}

void test_full_weekend_edges() {
  // Saturday on the 31st is not a full weekend: CQ WW SSB 2026 is Oct 24, not Oct 31.
  const ContestRule *ssb = findRule("CQ WW SSB", 10);
  int64_t s, e;
  TEST_ASSERT_TRUE(contestOccurrence(*ssb, 2026, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2026, 10, 24), s);
  // Sunday on the 31st is fine: CQ WPX SSB 2030 is Mar 30-31 (published on cqwpx.com).
  const ContestRule *wpx = findRule("CQ WPX SSB", 3);
  TEST_ASSERT_TRUE(contestOccurrence(*wpx, 2030, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2030, 3, 30), s);
  // cqww.com 2029 table: Oct 27-28, Nov 24-25; cq160.com 2029/2030 Jan: Fri Jan 26 / Fri Jan 25.
  TEST_ASSERT_TRUE(contestOccurrence(*ssb, 2029, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2029, 10, 27), s);
  TEST_ASSERT_TRUE(contestOccurrence(*findRule("CQ 160 CW", 1), 2029, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2029, 1, 26, 22), s);
  TEST_ASSERT_TRUE(contestOccurrence(*findRule("CQ 160 CW", 1), 2030, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2030, 1, 25, 22), s);
  // RTTY Roundup never starts Jan 1 (2028: Saturday Jan 1 -> Jan 8).
  TEST_ASSERT_TRUE(contestOccurrence(*findRule("ARRL RTTY", 1), 2028, s, e));
  TEST_ASSERT_EQUAL_INT64(utc(2028, 1, 8, 18), s);
}

// ---------------------------------------------------------------- nextContest
void test_next_contest_year_boundary() {
  NextContest nc;
  // Dec 31 2026 -> next is the January 2027 contests: CQ 160 CW starts Jan 29, RTTY Roundup Jan 2 1800Z comes first.
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2026, 12, 31, 12), nc));
  TEST_ASSERT_EQUAL_STRING("ARRL RTTY", nc.name);
  TEST_ASSERT_FALSE(nc.live);
  TEST_ASSERT_EQUAL_INT64(utc(2027, 1, 2, 18), nc.startEpoch);
  TEST_ASSERT_EQUAL_INT32(2 * 86400 + 6 * 3600, nc.secs);
  // Just after ARRL 10m ends (Dec 14 2026 0000Z): next in line is that same RTTY Roundup.
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2026, 12, 14, 0, 0), nc));
  TEST_ASSERT_EQUAL_STRING("ARRL RTTY", nc.name);
}

void test_next_contest_live_window() {
  NextContest nc;
  // During ARRL 10m 2026 (Dec 12 0000Z - Dec 14 0000Z).
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2026, 12, 13, 12), nc));
  TEST_ASSERT_EQUAL_STRING("ARRL 10M", nc.name);
  TEST_ASSERT_TRUE(nc.live);
  TEST_ASSERT_EQUAL_INT32(12 * 3600, nc.secs);   // to end
  // Exactly at start: live. One second before: not live.
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2026, 12, 12), nc));
  TEST_ASSERT_TRUE(nc.live);
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2026, 12, 12) - 1, nc));
  TEST_ASSERT_FALSE(nc.live);
  TEST_ASSERT_EQUAL_INT32(1, nc.secs);
  // At the end instant it is over.
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2026, 12, 14), nc));
  TEST_ASSERT_FALSE(nc.live);
}

void test_next_contest_overlap_prefers_live() {
  NextContest nc;
  // Jan 2028: NAQP CW and RTTY Roundup both start Sat Jan 8 1800Z; RTTY runs 30 h, NAQP 12 h. At 20:00Z both are
  // live; the one ending soonest (NAQP CW) is shown.
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2028, 1, 8, 20), nc));
  TEST_ASSERT_TRUE(nc.live);
  TEST_ASSERT_EQUAL_STRING("NAQP CW", nc.name);
  // After NAQP ends, RTTY remains.
  TEST_ASSERT_TRUE(nextContest(nullptr, 0, true, utc(2028, 1, 9, 7), nc));
  TEST_ASSERT_EQUAL_STRING("ARRL RTTY", nc.name);
  TEST_ASSERT_TRUE(nc.live);
}

void test_own_entries_merge_and_override() {
  NextContest nc;
  ContestDef own[2] = {};
  snprintf(own[0].name, sizeof own[0].name, "%s", "CLUB SPRINT");
  own[0].startEpoch = utc(2026, 12, 20, 18);
  own[0].endEpoch = utc(2026, 12, 20, 20);
  // Now = Dec 14 2026: RTTY Roundup (Jan 2) is later than the club sprint (Dec 20): own wins.
  TEST_ASSERT_TRUE(nextContest(own, 1, true, utc(2026, 12, 14, 1), nc));
  TEST_ASSERT_EQUAL_STRING("CLUB SPRINT", nc.name);
  TEST_ASSERT_TRUE(nc.own);
  TEST_ASSERT_EQUAL_INT32(6 * 86400 + 17 * 3600, nc.secs);
  // builtin off: only own; after it ends nothing is left.
  TEST_ASSERT_TRUE(nextContest(own, 1, false, utc(2026, 12, 1), nc));
  TEST_ASSERT_FALSE(nextContest(own, 1, false, utc(2026, 12, 21), nc));
  TEST_ASSERT_FALSE(nextContest(nullptr, 0, false, utc(2026, 12, 1), nc));
  // Override: Dad's "arrl 10m" (case-insensitive) with different times replaces the built-in Dec 12 occurrence.
  snprintf(own[1].name, sizeof own[1].name, "%s", "arrl 10m");
  own[1].startEpoch = utc(2026, 12, 12, 6);
  own[1].endEpoch = utc(2026, 12, 12, 8);
  TEST_ASSERT_TRUE(nextContest(&own[1], 1, true, utc(2026, 12, 12, 7), nc));
  TEST_ASSERT_TRUE(nc.own);
  TEST_ASSERT_TRUE(nc.live);
  TEST_ASSERT_EQUAL_INT32(3600, nc.secs);
  // At 09:00Z the override is over and the built-in occurrence stays suppressed (not "live again").
  TEST_ASSERT_TRUE(nextContest(&own[1], 1, true, utc(2026, 12, 12, 9), nc));
  TEST_ASSERT_EQUAL_STRING("ARRL RTTY", nc.name);
  // An own entry far from the built-in date does not suppress it.
  own[1].startEpoch = utc(2026, 11, 1);
  own[1].endEpoch = utc(2026, 11, 2);
  TEST_ASSERT_TRUE(nextContest(&own[1], 1, true, utc(2026, 12, 12, 7), nc));
  TEST_ASSERT_EQUAL_STRING("ARRL 10M", nc.name);
  // Bad own entry (end <= start) is ignored.
  own[1].endEpoch = own[1].startEpoch;
  TEST_ASSERT_TRUE(nextContest(&own[1], 1, false, utc(2026, 1, 1), nc) == false);
}

void test_live_own_beats_upcoming_builtin() {
  NextContest nc;
  ContestDef own[1] = {};
  snprintf(own[0].name, sizeof own[0].name, "%s", "MY EVENT");
  own[0].startEpoch = utc(2026, 12, 14, 12);
  own[0].endEpoch = utc(2026, 12, 14, 18);
  TEST_ASSERT_TRUE(nextContest(own, 1, true, utc(2026, 12, 14, 13), nc));
  TEST_ASSERT_EQUAL_STRING("MY EVENT", nc.name);
  TEST_ASSERT_TRUE(nc.live);
  TEST_ASSERT_EQUAL_INT32(5 * 3600, nc.secs);
}

// ---------------------------------------------------------------- nets
static NetDef mkNet(const char *name, int day, int hh, int mm) {
  NetDef n = {};
  snprintf(n.name, sizeof n.name, "%s", name);
  n.day = (int8_t)day;
  n.minuteOfDay = (int16_t)(hh * 60 + mm);
  snprintf(n.freq, sizeof n.freq, "%s", "146.520");
  return n;
}
static int64_t ny(int y, int m, int d, int hh, int mm) { return tzToEpoch(tzRuleFor("America/New_York"), y, m, d, hh, mm, 0); }

void test_next_net_weekly_and_daily() {
  const TzRule tz = tzRuleFor("America/New_York");
  NetDef nets[3] = {mkNet("WED NET", 3, 20, 0), mkNet("DAILY", -1, 7, 30), mkNet("SUN NET", 0, 9, 0)};
  NextNet nn;
  // Tue 2026-12-15 21:00 local: next is the daily 07:30 Wednesday (10.5 h), before the Wed 20:00 net.
  TEST_ASSERT_TRUE(nextNet(nets, 3, ny(2026, 12, 15, 21, 0), tz, nn));
  TEST_ASSERT_EQUAL(1, nn.index);
  TEST_ASSERT_FALSE(nn.live);
  TEST_ASSERT_EQUAL_INT32(10 * 3600 + 30 * 60, nn.secsUntil);
  // Wed 08:00: the Wed 20:00 net is next.
  TEST_ASSERT_TRUE(nextNet(nets, 3, ny(2026, 12, 16, 8, 0), tz, nn));
  TEST_ASSERT_EQUAL(0, nn.index);
  TEST_ASSERT_EQUAL_INT32(12 * 3600, nn.secsUntil);
  // Only a weekly net, asked right after it started a week's wait: Wed 20:11 -> next Wed.
  TEST_ASSERT_TRUE(nextNet(nets, 1, ny(2026, 12, 16, 20, 11), tz, nn));
  TEST_ASSERT_EQUAL_INT64(ny(2026, 12, 23, 20, 0), nn.startEpoch);
  TEST_ASSERT_FALSE(nn.live);
}

void test_next_net_live_window() {
  const TzRule tz = tzRuleFor("America/New_York");
  NetDef nets[1] = {mkNet("WED NET", 3, 20, 0)};
  NextNet nn;
  TEST_ASSERT_TRUE(nextNet(nets, 1, ny(2026, 12, 16, 20, 0), tz, nn));   // exactly at start
  TEST_ASSERT_TRUE(nn.live);
  TEST_ASSERT_EQUAL_INT32(0, nn.secsUntil);
  TEST_ASSERT_TRUE(nextNet(nets, 1, ny(2026, 12, 16, 20, 9) + 59, tz, nn));   // 9:59 in
  TEST_ASSERT_TRUE(nn.live);
  TEST_ASSERT_TRUE(nextNet(nets, 1, ny(2026, 12, 16, 20, 10), tz, nn));   // 10:00 in: over
  TEST_ASSERT_FALSE(nn.live);
  TEST_ASSERT_EQUAL_INT64(ny(2026, 12, 23, 20, 0), nn.startEpoch);
  // Live across local midnight: a 23:55 daily net at 00:03 the next day.
  NetDef late[1] = {mkNet("LATE", -1, 23, 55)};
  TEST_ASSERT_TRUE(nextNet(late, 1, ny(2026, 12, 17, 0, 3), tz, nn));
  TEST_ASSERT_TRUE(nn.live);
  TEST_ASSERT_EQUAL_INT64(ny(2026, 12, 16, 23, 55), nn.startEpoch);
}

void test_next_net_same_time_stable_order() {
  const TzRule tz = tzRuleFor("America/New_York");
  NetDef nets[3] = {mkNet("A", 3, 20, 0), mkNet("B", 3, 20, 0), mkNet("C", -1, 20, 0)};
  NextNet nn;
  TEST_ASSERT_TRUE(nextNet(nets, 3, ny(2026, 12, 16, 12, 0), tz, nn));
  TEST_ASSERT_EQUAL(0, nn.index);
  NetDef rev[2] = {nets[2], nets[0]};
  TEST_ASSERT_TRUE(nextNet(rev, 2, ny(2026, 12, 16, 12, 0), tz, nn));
  TEST_ASSERT_EQUAL(0, nn.index);
}

void test_next_net_dst() {
  const TzRule tz = tzRuleFor("America/New_York");
  NextNet nn;
  // Spring forward Sun 2027-03-14 (02:00 EST -> 03:00 EDT): Sat 20:00 EST to Sun 08:00 EDT is 11 h elapsed, not 12.
  NetDef sun[1] = {mkNet("SUN", 0, 8, 0)};
  TEST_ASSERT_TRUE(nextNet(sun, 1, ny(2027, 3, 13, 20, 0), tz, nn));
  TEST_ASSERT_EQUAL_INT32(11 * 3600, nn.secsUntil);
  // Skip-forward rule: a 02:30 Sunday net on spring-forward day starts at 03:30 EDT (= 07:30Z).
  NetDef gap[1] = {mkNet("GAP", 0, 2, 30)};
  TEST_ASSERT_TRUE(nextNet(gap, 1, ny(2027, 3, 13, 12, 0), tz, nn));
  TEST_ASSERT_EQUAL_INT64(utc(2027, 3, 14, 7, 30), nn.startEpoch);
  LocalTime lt = tzLocal(tz, nn.startEpoch);
  TEST_ASSERT_EQUAL(3, lt.hour);
  TEST_ASSERT_EQUAL(30, lt.minute);
  TEST_ASSERT_TRUE(lt.dst);
  // ... and it is live for 10 minutes from there, not from 02:30.
  TEST_ASSERT_TRUE(nextNet(gap, 1, utc(2027, 3, 14, 7, 35), tz, nn));
  TEST_ASSERT_TRUE(nn.live);
  // The day before, the same net is at 02:30 EST and a week later at 02:30 EDT (Mar 21).
  TEST_ASSERT_TRUE(nextNet(gap, 1, utc(2027, 3, 14, 7, 41), tz, nn));
  TEST_ASSERT_EQUAL_INT64(ny(2027, 3, 21, 2, 30), nn.startEpoch);
  // Fall back Sun 2026-11-01: 01:30 happens twice; the net starts at the first (EDT) one = 05:30Z.
  NetDef dup[1] = {mkNet("DUP", 0, 1, 30)};
  TEST_ASSERT_TRUE(nextNet(dup, 1, ny(2026, 10, 31, 12, 0), tz, nn));
  TEST_ASSERT_EQUAL_INT64(utc(2026, 11, 1, 5, 30), nn.startEpoch);
  // Saturday 20:00 to Sunday 20:00 across fall back: 25 h elapsed.
  NetDef sat20[1] = {mkNet("S", 0, 20, 0)};
  TEST_ASSERT_TRUE(nextNet(sat20, 1, ny(2026, 10, 31, 20, 0), tz, nn));
  TEST_ASSERT_EQUAL_INT32(25 * 3600, nn.secsUntil);
  // Daily 02:30 net on the spring-forward night: from Sat 12:00 EST the next start is Sun 03:30 EDT (14.5 h).
  NetDef daily[1] = {mkNet("D", -1, 2, 30)};
  TEST_ASSERT_TRUE(nextNet(daily, 1, ny(2027, 3, 13, 12, 0), tz, nn));
  TEST_ASSERT_EQUAL_INT64(utc(2027, 3, 14, 7, 30), nn.startEpoch);
}

void test_next_net_other_zone_and_invalid() {
  NextNet nn;
  const TzRule la = tzRuleFor("America/Los_Angeles");
  NetDef nets[1] = {mkNet("W", 3, 20, 0)};
  TEST_ASSERT_TRUE(nextNet(nets, 1, utc(2026, 12, 16, 0, 0), la, nn));   // Tue 16:00 PST
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 17, 4, 0), nn.startEpoch);       // Wed 20:00 PST = 04:00Z Thu
  NetDef bad[3] = {mkNet("X", 7, 20, 0), mkNet("Y", 2, 24 * 60, 0), mkNet("Z", -2, 5, 0)};
  bad[1].minuteOfDay = 1440;
  TEST_ASSERT_FALSE(nextNet(bad, 3, utc(2026, 12, 16), la, nn));
  TEST_ASSERT_FALSE(nextNet(nullptr, 0, utc(2026, 12, 16), la, nn));
  // Invalid entries do not hide valid ones.
  NetDef mix[2] = {bad[0], mkNet("OK", 4, 6, 0)};
  TEST_ASSERT_TRUE(nextNet(mix, 2, utc(2026, 12, 16), la, nn));
  TEST_ASSERT_EQUAL(1, nn.index);
}

// ---------------------------------------------------------------- text (docs/LEGIBILITY.md "Phase 4 screens")
static void expectFits(const char *s) {
  char msg[48];
  snprintf(msg, sizeof msg, "'%s' is %d px", s, textWidth(s));
  TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(62, textWidth(s), msg);
}

// v2.py contest_when(minutes, live), the same cases as phase4_fit_tests() plus the unit boundaries.
void test_contest_when_text() {
  char b[32];
  const struct {
    int64_t min;
    bool live;
    const char *want;
  } cases[] = {
      {45, false, "IN 45 MIN"},        {45, true, "45 MIN LEFT"},       {0, false, "IN 0 MIN"},
      {59, false, "IN 59 MIN"},        {60, false, "IN 1 HR"},          {30 * 60, false, "IN 30 HR"},
      {47 * 60 + 59, false, "IN 47 HR"}, {48 * 60, false, "IN 2 DAYS"}, {3 * 1440 + 600, false, "IN 3 DAYS"},
      {6 * 60 + 5, true, "6 HR LEFT"}, {3 * 1440, true, "3 DAYS LEFT"}, {9 * 1440, true, "9 DAYS LEFT"},
      {12 * 1440, true, "12D LEFT"},   {12 * 1440, false, "IN 12 DAYS"}, {30 * 1440, false, "IN 30 DAYS"},
      {99 * 1440, true, "99D LEFT"},
  };
  for (const auto &c : cases) {
    contestWhen(c.min, c.live, b, sizeof b);
    TEST_ASSERT_EQUAL_STRING(c.want, b);
  }
  for (int64_t m : {0LL, 59LL, 60LL, 47LL * 60 + 59, 48LL * 60, 30LL * 24 * 60, 99LL * 24 * 60, 400LL * 1440})
    for (int live = 0; live < 2; live++) {
      contestWhen(m, live, b, sizeof b);
      expectFits(b);
    }
  // from seconds: rounded up to the minute
  fmtContestWhen(30, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("IN 1 MIN", b);
  fmtContestWhen(44 * 60 + 1, true, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("45 MIN LEFT", b);
  fmtContestWhen(3 * 86400 + 4 * 3600, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("IN 3 DAYS", b);
  for (int64_t s = 0; s < 40 * 86400; s += 997)
    for (int live = 0; live < 2; live++) {
      fmtContestWhen(s, live, b, sizeof b);
      expectFits(b);
    }
}

void test_net_day_and_time_text() {
  const TzRule tz = tzRuleFor("America/New_York");
  char b[32];
  const int64_t mon1634 = ny(2026, 12, 7, 16, 34);   // Monday 4:34 PM EST
  netDayWord(ny(2026, 12, 7, 20, 0), mon1634, tz, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("TODAY", b);
  netDayWord(ny(2026, 12, 8, 0, 5), mon1634, tz, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("TMRW", b);
  netDayWord(ny(2026, 12, 9, 20, 0), mon1634, tz, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("WED", b);
  netDayWord(ny(2026, 12, 14, 9, 0), mon1634, tz, b, sizeof b);   // next Monday: its day name
  TEST_ASSERT_EQUAL_STRING("MON", b);
  netDayWord(ny(2026, 12, 7, 16, 30), mon1634, tz, b, sizeof b);  // started 4 min ago (live)
  TEST_ASSERT_EQUAL_STRING("TODAY", b);

  netTimeText(ny(2026, 12, 9, 20, 0), mon1634, tz, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("8:00 PM", b);
  netTimeText(ny(2026, 12, 9, 20, 0), mon1634, tz, true, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("20:00", b);
  netTimeText(ny(2026, 12, 8, 0, 5), mon1634, tz, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("12:05 AM", b);
  netTimeText(ny(2026, 12, 8, 12, 30), mon1634, tz, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("12:30 PM", b);
  netTimeText(ny(2026, 12, 7, 17, 19), mon1634, tz, false, b, sizeof b);   // in the last hour: a countdown
  TEST_ASSERT_EQUAL_STRING("IN 45 MIN", b);
  netTimeText(mon1634 + 3600, mon1634, tz, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("IN 60 MIN", b);
  netTimeText(mon1634 + 3601, mon1634, tz, true, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("17:34", b);
  netTimeText(mon1634 + 30, mon1634, tz, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("IN 1 MIN", b);
  netTimeText(mon1634, mon1634, tz, false, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("ON NOW", b);

  netSoonText(300, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("IN 5 MIN", b);
  netSoonText(241, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("IN 5 MIN", b);
  netSoonText(1, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("IN 1 MIN", b);
  netSoonText(0, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("STARTING", b);
  netSoonText(-20, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("STARTING", b);

  // every day word / time / countdown fits beside "NET" (v2.py phase4_fit_tests)
  for (int64_t at = mon1634; at < mon1634 + 8 * 86400; at += 1777) {
    for (int c24 = 0; c24 < 2; c24++) {
      netTimeText(at, mon1634, tz, c24, b, sizeof b);
      expectFits(b);
    }
    netDayWord(at, mon1634, tz, b, sizeof b);
    TEST_ASSERT_LESS_OR_EQUAL(62, textWidth("NET") + 4 + textWidth(b));
  }
  for (int64_t s = -60; s <= 30 * 60; s += 7) {
    netSoonText(s, b, sizeof b);
    expectFits(b);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_table_dates_2026_2028);
  RUN_TEST(test_every_rule_covered_and_names_fit);
  RUN_TEST(test_known_sponsor_dates);
  RUN_TEST(test_full_weekend_edges);
  RUN_TEST(test_next_contest_year_boundary);
  RUN_TEST(test_next_contest_live_window);
  RUN_TEST(test_next_contest_overlap_prefers_live);
  RUN_TEST(test_own_entries_merge_and_override);
  RUN_TEST(test_live_own_beats_upcoming_builtin);
  RUN_TEST(test_next_net_weekly_and_daily);
  RUN_TEST(test_next_net_live_window);
  RUN_TEST(test_next_net_same_time_stable_order);
  RUN_TEST(test_next_net_dst);
  RUN_TEST(test_next_net_other_zone_and_invalid);
  RUN_TEST(test_contest_when_text);
  RUN_TEST(test_net_day_and_time_text);
  return UNITY_END();
}
