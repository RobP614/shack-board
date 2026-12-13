#pragma once
// Nets and contests: "what is next" logic, portable (no Arduino, no settings dependency), tested natively with an
// injected "now". Callers copy their settings into the plain structs below.
//
// Nets are local-time weekly/daily events. Contests are UTC events: a built-in rule table (dates computed from the
// sponsors' published rules, see schedule.cpp for the sources) plus Dad's own one-off entries.
#include <stddef.h>
#include <stdint.h>

#include "timeutil.h"

// ---------------------------------------------------------------- nets
struct NetDef {
  char name[17];
  int8_t day;           // -1 = daily, 0 = Sunday .. 6 = Saturday (local)
  int16_t minuteOfDay;  // local wall clock, 0..1439
  char freq[12];
  char offset;          // 0, '+' or '-'
  char tone[8];
};

constexpr int NET_LIVE_WINDOW_S = 600;   // a net counts as "now" for its first 10 minutes

struct NextNet {
  int index = -1;           // into the NetDef array
  int64_t startEpoch = 0;
  int32_t secsUntil = 0;    // seconds until start; 0 while live
  bool live = false;        // started within the last NET_LIVE_WINDOW_S
};

// Next upcoming (or just-started) occurrence across all nets, evaluated in local time with DST. Nets with an invalid
// day or minute are ignored. Ties go to the lower index. A net whose local time does not exist that day (02:30 on the
// spring-forward day) is skipped forward: it starts at 03:30 local (same instant as 02:30 standard time). A time that
// happens twice (fall-back hour) starts at its first occurrence. Returns false if there is nothing valid.
bool nextNet(const NetDef *nets, size_t n, int64_t nowEpoch, const TzRule &tz, NextNet &out);

// ---------------------------------------------------------------- contests
// Built-in rule: the nth (or last) "full weekend" of a month, where a full weekend is a Saturday AND its Sunday both
// inside the month (matches how CQ and ARRL publish their dates). start = that Saturday + dayOffset days at startHHMM UTC.
struct ContestRule {
  const char *name;       // display-ready, <= 16 chars
  uint8_t month;          // 1..12
  int8_t nth;             // 1.. = nth full weekend, -1 = last full weekend
  int8_t dayOffset;       // 0 = starts Saturday, -1 = starts Friday
  uint16_t startHHMM;     // UTC, e.g. 1800
  uint16_t durationHours;
  bool skipJan1;          // ARRL RTTY Roundup: never held with Saturday on January 1
};
const ContestRule *contestRules(size_t &count);
// Start/end (end exclusive) of the rule's occurrence in `year`; false if the rule has none.
bool contestOccurrence(const ContestRule &r, int year, int64_t &startEpoch, int64_t &endEpoch);

struct ContestDef {   // Dad's own entry
  char name[17];
  int64_t startEpoch, endEpoch;   // endEpoch exclusive
};

struct NextContest {
  char name[17] = "";
  int64_t startEpoch = 0, endEpoch = 0;
  bool live = false;     // start <= now < end
  bool own = false;      // came from Dad's list
  int32_t secs = 0;      // upcoming: seconds to start; live: seconds to end
};

// Picks what to show: a live contest wins (the one ending soonest), else the soonest upcoming one. `own` entries
// are merged with the built-in rules (when `builtin`); an own entry replaces the built-in occurrence of the same
// name (case-insensitive) whose start is within 7 days of it. Entries with end <= start are ignored. Ties: own first.
bool nextContest(const ContestDef *own, size_t n, bool builtin, int64_t nowEpoch, NextContest &out);

// ---------------------------------------------------------------- text for the 64x32 rows (all <= 10 chars)
// Upcoming: "IN 3D 4H", "IN 5H 20M", "IN 12 MIN" ("IN 99D+" past 99 days). Live: "LIVE 1D 6H", "LIVE 6H", "LIVE 45M".
// `secs` is the NextNet/NextContest value; `live` selects the wording.
void fmtCountdown(int64_t secs, bool live, char *out, size_t n);
// "WED 8:00P" (12 h) or "WED 20:00" (clock24); daily nets read "DLY 8:00P".
void fmtNetWhen(const NetDef &net, bool clock24, char *out, size_t n);
