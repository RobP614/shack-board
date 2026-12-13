#pragma once
// Time zones and clock formatting, portable (no libc timezone state), so everything that depends on local time
// (clock screen, quiet hours, nightly OTA window) is unit-tested with an injected "now".
//
// station.tz holds an IANA name from the schema.json enum; tzFind() maps it to a POSIX TZ string from the curated
// table in timeutil.cpp (US + common world zones). The POSIX string is evaluated here: std/dst names and offsets
// plus Mm.w.d[/time] rules (time may be negative or > 24 h, the POSIX.1-2024 extension used by Asia/Jerusalem).
#include <stddef.h>
#include <stdint.h>

struct TzZone {
  const char *iana;    // "America/New_York"
  const char *posix;   // "EST5EDT,M3.2.0,M11.1.0"
  const char *label;   // "Eastern (New York)"
};
const TzZone *tzZones(size_t &count);
const TzZone *tzFind(const char *iana);   // nullptr if not in the table

struct TzTransition {   // Mm.w.d/time: month 1..12, week 1..5 (5 = last), weekday 0 = Sunday
  int month = 0, week = 0, wday = 0;
  int32_t timeS = 7200;   // local wall-clock seconds after midnight (default 02:00)
};

struct TzRule {
  char stdName[12] = "UTC";
  char dstName[12] = "";
  int32_t stdOffsetS = 0;   // seconds EAST of UTC (local = utc + offset); POSIX strings use the opposite sign
  int32_t dstOffsetS = 0;
  bool hasDst = false;
  TzTransition start, end;  // DST starts at `start` (in standard time), ends at `end` (in DST)
};

// Parses "STDoffset[DST[offset][,start[/time],end[/time]]]" with Mm.w.d rules only (Jn / n are rejected).
bool tzParse(const char *posix, TzRule &out);
// tzParse(tzFind(iana)->posix), falling back to America/New_York (and then UTC) when the name is unknown.
TzRule tzRuleFor(const char *iana);

struct LocalTime {
  int year = 1970, month = 1, day = 1;   // month 1..12
  int hour = 0, minute = 0, second = 0;
  int wday = 4;                          // 0 = Sunday
  bool dst = false;
  int32_t offsetS = 0;                   // local - UTC
  const char *abbr = "UTC";              // points into the TzRule: keep the rule alive
};

LocalTime tzLocal(const TzRule &tz, int64_t epoch);
LocalTime utcTime(int64_t epoch);
// Epoch for a local wall-clock time (ambiguous fall-back hour: the first occurrence; a skipped spring-forward
// time: as if standard time).
int64_t tzToEpoch(const TzRule &tz, int year, int month, int day, int hour, int minute, int second);

// Civil date helpers (Howard Hinnant's algorithms).
int64_t daysFromCivil(int64_t y, int m, int d);
void civilFromDays(int64_t z, int &y, int &m, int &d);

// "Valid" wall clock: anything before 2025-01-01 means the board has no real time yet.
constexpr int64_t PLAUSIBLE_EPOCH = 1735689600;
inline bool epochPlausible(int64_t e) { return e >= PLAUSIBLE_EPOCH; }
// An RTC that was never set reads garbage that can land far in the future (first light read 2056): trust its time at
// boot only before 2055 (PLAUSIBLE_EPOCH + 30 years). NTP still corrects any time and rewrites the RTC.
inline bool rtcEpochPlausible(int64_t e) { return epochPlausible(e) && e < PLAUSIBLE_EPOCH + 30LL * 365 * 86400; }

inline int hour12(int hour24) { return hour24 % 12 == 0 ? 12 : hour24 % 12; }
// "21:34" (always 24 h, zero-padded hour).
void formatHHMM24(const LocalTime &t, char *out, size_t n);
// 24 h: "16:34"; 12 h: "4:34P" (clock mockup style: no leading zero, A/P suffix).
void formatLocalShort(const LocalTime &t, bool clock24, char *out, size_t n);
// "HH:MM" string -> minutes after midnight, -1 if malformed.
int parseHHMM(const char *s);
// "YYYY-MM-DD" -> year/month/day; false if not a real date.
bool parseDate(const char *s, int &y, int &m, int &d);
