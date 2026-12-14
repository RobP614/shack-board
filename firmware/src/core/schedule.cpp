#include "schedule.h"

#include "frame.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int floorMod(int64_t a, int b) { int r = (int)(a % b); return r < 0 ? r + b : r; }
static int weekdayOfDays(int64_t days) { return floorMod(days + 4, 7); }   // 1970-01-01 was a Thursday

// ---------------------------------------------------------------- nets
bool nextNet(const NetDef *nets, size_t n, int64_t nowEpoch, const TzRule &tz, NextNet &out) {
  out = NextNet();
  if (!nets || n == 0) return false;
  const LocalTime now = tzLocal(tz, nowEpoch);
  const int64_t today = daysFromCivil(now.year, now.month, now.day);
  int64_t best = 0;
  // Yesterday (a net that started 23:58 is still "live" just after midnight) through eight days ahead covers every
  // weekly net.
  for (int64_t d = today - 1; d <= today + 8; d++) {
    int y, m, dd;
    civilFromDays(d, y, m, dd);
    const int wd = weekdayOfDays(d);
    for (size_t i = 0; i < n; i++) {
      const NetDef &nd = nets[i];
      if (nd.day < -1 || nd.day > 6 || nd.minuteOfDay < 0 || nd.minuteOfDay > 1439) continue;
      if (nd.day != -1 && nd.day != wd) continue;
      const int64_t start = tzToEpoch(tz, y, m, dd, nd.minuteOfDay / 60, nd.minuteOfDay % 60, 0);
      if (nowEpoch >= start + NET_LIVE_WINDOW_S) continue;   // over
      if (out.index < 0 || start < best) {   // strict: ties keep the lower index
        out.index = (int)i;
        best = start;
      }
    }
  }
  if (out.index < 0) return false;
  out.startEpoch = best;
  out.live = nowEpoch >= best;
  out.secsUntil = out.live ? 0 : (int32_t)(best - nowEpoch);
  return true;
}

// ---------------------------------------------------------------- contests
// Rules verified 2026-12 against the sponsors' published pages. "Full weekend" = Saturday and Sunday both in the month
// (CQ: cqww.com says SSB is "always the last full weekend of October"; its published 2026-2029 dates only fit that).
//   ARRL (generic calendar, all ARRL rows):   https://www.arrl.org/contest-calendar
//   ARRL RTTY Roundup (first full weekend of Jan, never on Jan 1; 1800Z Sat - 2359Z Sun = 30 h):
//                                              https://www.arrl.org/rtty-roundup
//   ARRL DX CW / SSB:                          https://www.arrl.org/arrl-dx
//   ARRL Field Day (1800Z Sat - 2059Z Sun):    https://www.arrl.org/field-day
//   CQ WW SSB / CW (last full weekend Oct / Nov, 0000Z Sat - 2359Z Sun):   https://www.cqww.com/
//   CQ WW RTTY (last full weekend Sep):        https://www.cqwwrtty.com/rules.htm (and https://www.cqww.com/)
//   CQ WPX SSB / CW (last full weekend Mar / May):   https://www.cqwpx.com/
//   CQ 160 CW (last full weekend Jan, 2200Z Fri - 2200Z Sun):  https://www.cq160.com/
//   NAQP (1800Z Sat - 0559Z Sun, 12 h; CW = 2nd full weekend Jan and 1st full weekend Aug, SSB = 3rd full weekend of
//   Jan and Aug):                              https://ncjweb.com/NAQP-Rules.pdf  (section "Contest calendar")
// Not included: CQ 160 SSB (its own 2026 date, Feb 27 - Mar 1, breaks the "Sat and Sun both in the month" rule that
// every other row follows, so a rule-computed date could be a week off); NAQP RTTY (not asked for).
static const ContestRule kRules[] = {
    // name              month nth off  hhmm  hrs  skipJan1
    {"CQ 160 CW",         1, -1, -1, 2200, 48, false},
    {"ARRL RTTY",         1,  1,  0, 1800, 30, true},
    {"NAQP CW",           1,  2,  0, 1800, 12, false},
    {"NAQP SSB",          1,  3,  0, 1800, 12, false},
    {"ARRL DX CW",        2,  3,  0,    0, 48, false},
    {"ARRL DX SSB",       3,  1,  0,    0, 48, false},
    {"CQ WPX SSB",        3, -1,  0,    0, 48, false},
    {"CQ WPX CW",         5, -1,  0,    0, 48, false},
    {"FIELD DAY",         6,  4,  0, 1800, 27, false},
    {"IARU HF",           7,  2,  0, 1200, 24, false},
    {"NAQP CW",           8,  1,  0, 1800, 12, false},
    {"NAQP SSB",          8,  3,  0, 1800, 12, false},
    {"CQ WW RTTY",        9, -1,  0,    0, 48, false},
    {"CQ WW SSB",        10, -1,  0,    0, 48, false},
    {"ARRL SS CW",       11,  1,  0, 2100, 30, false},
    {"ARRL SS SSB",      11,  3,  0, 2100, 30, false},
    {"CQ WW CW",         11, -1,  0,    0, 48, false},
    {"ARRL 160M",        12,  1, -1, 2200, 42, false},
    {"ARRL 10M",         12,  2,  0,    0, 48, false},
};

const ContestRule *contestRules(size_t &count) {
  count = sizeof kRules / sizeof kRules[0];
  return kRules;
}

static int daysInMonth(int y, int m) {
  const int64_t a = daysFromCivil(y, m, 1);
  const int64_t b = m == 12 ? daysFromCivil(y + 1, 1, 1) : daysFromCivil(y, m + 1, 1);
  return (int)(b - a);
}

bool contestOccurrence(const ContestRule &r, int year, int64_t &startEpoch, int64_t &endEpoch) {
  if (r.month < 1 || r.month > 12) return false;
  const int dim = daysInMonth(year, r.month);
  const int64_t first = daysFromCivil(year, r.month, 1);
  const int firstSat = 1 + floorMod(6 - weekdayOfDays(first), 7);   // day of month of the first Saturday
  int sat = 0;
  if (r.nth == -1) {
    sat = firstSat + 7 * ((dim - 1 - firstSat) / 7);   // last Saturday whose Sunday is still in the month
  } else if (r.nth >= 1) {
    sat = firstSat + 7 * (r.nth - 1);
    if (r.skipJan1 && r.month == 1 && firstSat == 1) sat += 7;
    if (sat + 1 > dim) return false;
  } else {
    return false;
  }
  const int64_t satDays = first + (sat - 1);
  startEpoch = (satDays + r.dayOffset) * 86400 + (r.startHHMM / 100) * 3600 + (r.startHHMM % 100) * 60;
  endEpoch = startEpoch + (int64_t)r.durationHours * 3600;
  return true;
}

static bool sameName(const char *a, const char *b) {
  for (; *a && *b; a++, b++)
    if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
  return *a == *b;
}

namespace {
struct Cand {
  const char *name = "";
  int64_t start = 0, end = 0;
  bool own = false;
  bool valid = false;
};
// true if `c` is a better pick than `best` at `now`.
bool better(const Cand &c, const Cand &best, int64_t now) {
  if (!best.valid) return true;
  const bool cl = c.start <= now, bl = best.start <= now;
  if (cl != bl) return cl;
  if (cl) return c.end < best.end || (c.end == best.end && c.own && !best.own);
  return c.start < best.start || (c.start == best.start && c.own && !best.own);
}
}  // namespace

bool nextContest(const ContestDef *own, size_t n, bool builtin, int64_t nowEpoch, NextContest &out) {
  out = NextContest();
  Cand best;
  if (own) {
    for (size_t i = 0; i < n; i++) {
      if (own[i].endEpoch <= own[i].startEpoch || own[i].endEpoch <= nowEpoch) continue;
      Cand c;
      c.name = own[i].name;
      c.start = own[i].startEpoch;
      c.end = own[i].endEpoch;
      c.own = true;
      c.valid = true;
      if (better(c, best, nowEpoch)) best = c;
    }
  }
  if (builtin) {
    const int year = utcTime(nowEpoch).year;
    size_t rn;
    const ContestRule *rules = contestRules(rn);
    for (int y = year - 1; y <= year + 1; y++) {
      for (size_t i = 0; i < rn; i++) {
        int64_t s, e;
        if (!contestOccurrence(rules[i], y, s, e) || e <= nowEpoch) continue;
        bool overridden = false;
        for (size_t k = 0; own && k < n && !overridden; k++) {
          const int64_t diff = own[k].startEpoch - s;
          overridden = sameName(own[k].name, rules[i].name) && diff > -7 * 86400 && diff < 7 * 86400;
        }
        if (overridden) continue;
        Cand c;
        c.name = rules[i].name;
        c.start = s;
        c.end = e;
        c.valid = true;
        if (better(c, best, nowEpoch)) best = c;
      }
    }
  }
  if (!best.valid) return false;
  snprintf(out.name, sizeof out.name, "%s", best.name);
  out.startEpoch = best.start;
  out.endEpoch = best.end;
  out.own = best.own;
  out.live = best.start <= nowEpoch;
  out.secs = (int32_t)((out.live ? best.end : best.start) - nowEpoch);
  return true;
}

// ---------------------------------------------------------------- text
void contestWhen(int64_t minutes, bool live, char *out, size_t n) {
  if (minutes < 0) minutes = 0;
  if (minutes > 9999LL * 1440) minutes = 9999LL * 1440;
  const char *u;
  long long v;
  if (minutes < 60) {
    v = minutes;
    u = "MIN";
  } else if (minutes < 48 * 60) {
    v = minutes / 60;
    u = "HR";
  } else {
    v = minutes / (24 * 60);
    u = "DAYS";
  }
  if (live) snprintf(out, n, "%lld %s LEFT", v, u);
  else snprintf(out, n, "IN %lld %s", v, u);
  if (textWidth(out) > 62) snprintf(out, n, "%lldD LEFT", v);   // "12 DAYS LEFT" is 65 px (only his own long events)
}

void fmtContestWhen(int64_t secs, bool live, char *out, size_t n) {
  contestWhen(secs <= 0 ? 0 : (secs + 59) / 60, live, out, n);
}

void netDayWord(int64_t startEpoch, int64_t nowEpoch, const TzRule &tz, char *out, size_t n) {
  static const char *const kDays[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  const LocalTime a = tzLocal(tz, startEpoch), b = tzLocal(tz, nowEpoch);
  const int64_t diff = daysFromCivil(a.year, a.month, a.day) - daysFromCivil(b.year, b.month, b.day);
  if (diff <= 0) snprintf(out, n, "TODAY");
  else if (diff == 1) snprintf(out, n, "TMRW");
  else snprintf(out, n, "%s", kDays[a.wday >= 0 && a.wday <= 6 ? a.wday : 0]);
}

void netTimeText(int64_t startEpoch, int64_t nowEpoch, const TzRule &tz, bool clock24, char *out, size_t n) {
  const int64_t secs = startEpoch - nowEpoch;
  if (secs <= 0) {
    snprintf(out, n, "ON NOW");
    return;
  }
  if (secs <= 3600) {
    snprintf(out, n, "IN %d MIN", (int)((secs + 59) / 60));
    return;
  }
  const LocalTime t = tzLocal(tz, startEpoch);
  if (clock24) snprintf(out, n, "%02d:%02d", t.hour, t.minute);
  else snprintf(out, n, "%d:%02d %s", hour12(t.hour), t.minute, t.hour >= 12 ? "PM" : "AM");
}

void netSoonText(int64_t secsUntil, char *out, size_t n) {
  if (secsUntil <= 0) snprintf(out, n, "STARTING");
  else snprintf(out, n, "IN %d MIN", (int)((secsUntil + 59) / 60));
}
