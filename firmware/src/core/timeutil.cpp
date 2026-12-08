#include "timeutil.h"

#include <stdio.h>
#include <string.h>

// Curated zones. Every station.tz value in firmware/webdev/schema.json must be here (a native test checks it).
// POSIX strings follow the tzdata "TZ string" for each zone (zic's footer for 2026+).
static const TzZone ZONES[] = {
    {"UTC", "UTC0", "UTC"},
    {"Etc/UTC", "UTC0", "UTC"},
    // United States and territories
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0", "Eastern (New York)"},
    {"America/Detroit", "EST5EDT,M3.2.0,M11.1.0", "Eastern (Detroit)"},
    {"America/Indiana/Indianapolis", "EST5EDT,M3.2.0,M11.1.0", "Eastern (Indiana)"},
    {"America/Kentucky/Louisville", "EST5EDT,M3.2.0,M11.1.0", "Eastern (Louisville)"},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0", "Central (Chicago)"},
    {"America/Denver", "MST7MDT,M3.2.0,M11.1.0", "Mountain (Denver)"},
    {"America/Boise", "MST7MDT,M3.2.0,M11.1.0", "Mountain (Boise)"},
    {"America/Phoenix", "MST7", "Arizona (no daylight time)"},
    {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0", "Pacific (Los Angeles)"},
    {"America/Anchorage", "AKST9AKDT,M3.2.0,M11.1.0", "Alaska"},
    {"America/Adak", "HST10HDT,M3.2.0,M11.1.0", "Aleutian (Adak)"},
    {"Pacific/Honolulu", "HST10", "Hawaii"},
    {"America/Puerto_Rico", "AST4", "Puerto Rico / Virgin Islands"},
    {"Pacific/Guam", "ChST-10", "Guam"},
    {"Pacific/Pago_Pago", "SST11", "American Samoa"},
    // Canada, Mexico, South America
    {"America/Halifax", "AST4ADT,M3.2.0,M11.1.0", "Atlantic (Halifax)"},
    {"America/St_Johns", "NST3:30NDT,M3.2.0,M11.1.0", "Newfoundland"},
    {"America/Toronto", "EST5EDT,M3.2.0,M11.1.0", "Eastern (Toronto)"},
    {"America/Winnipeg", "CST6CDT,M3.2.0,M11.1.0", "Central (Winnipeg)"},
    {"America/Regina", "CST6", "Saskatchewan"},
    {"America/Mexico_City", "CST6", "Mexico City"},
    {"America/Sao_Paulo", "<-03>3", "Brazil (Sao Paulo)"},
    {"America/Argentina/Buenos_Aires", "<-03>3", "Argentina"},
    // Europe
    {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0", "United Kingdom"},
    {"Europe/Dublin", "GMT0IST,M3.5.0/1,M10.5.0", "Ireland"},
    {"Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0", "Portugal"},
    {"Europe/Berlin", "CET-1CEST,M3.5.0,M10.5.0/3", "Central Europe"},
    {"Europe/Paris", "CET-1CEST,M3.5.0,M10.5.0/3", "France"},
    {"Europe/Madrid", "CET-1CEST,M3.5.0,M10.5.0/3", "Spain"},
    {"Europe/Rome", "CET-1CEST,M3.5.0,M10.5.0/3", "Italy"},
    {"Europe/Amsterdam", "CET-1CEST,M3.5.0,M10.5.0/3", "Netherlands"},
    {"Europe/Stockholm", "CET-1CEST,M3.5.0,M10.5.0/3", "Sweden"},
    {"Europe/Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3", "Poland"},
    {"Europe/Athens", "EET-2EEST,M3.5.0/3,M10.5.0/4", "Greece"},
    {"Europe/Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4", "Finland"},
    {"Europe/Moscow", "MSK-3", "Moscow"},
    // Africa, Asia, Oceania
    {"Africa/Johannesburg", "SAST-2", "South Africa"},
    {"Asia/Jerusalem", "IST-2IDT,M3.4.4/26,M10.5.0", "Israel"},
    {"Asia/Dubai", "<+04>-4", "Gulf (Dubai)"},
    {"Asia/Kolkata", "IST-5:30", "India"},
    {"Asia/Shanghai", "CST-8", "China"},
    {"Asia/Hong_Kong", "HKT-8", "Hong Kong"},
    {"Asia/Singapore", "<+08>-8", "Singapore"},
    {"Asia/Tokyo", "JST-9", "Japan"},
    {"Asia/Seoul", "KST-9", "Korea"},
    {"Australia/Perth", "AWST-8", "Perth"},
    {"Australia/Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3", "Adelaide"},
    {"Australia/Brisbane", "AEST-10", "Brisbane"},
    {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3", "Sydney"},
    {"Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3", "New Zealand"},
};

const TzZone *tzZones(size_t &count) {
  count = sizeof(ZONES) / sizeof(ZONES[0]);
  return ZONES;
}

const TzZone *tzFind(const char *iana) {
  if (!iana) return nullptr;
  for (const TzZone &z : ZONES)
    if (!strcmp(z.iana, iana)) return &z;
  return nullptr;
}

// ---------------------------------------------------------------- civil dates
int64_t daysFromCivil(int64_t y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void civilFromDays(int64_t z, int &y, int &m, int &d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t yy = yoe + era * 400;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  y = (int)(yy + (m <= 2));
}

static int64_t floorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static int weekdayOfDays(int64_t days) {
  int w = (int)((days + 4) % 7);   // 1970-01-01 was a Thursday
  return w < 0 ? w + 7 : w;
}
static bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static int daysInMonth(int y, int m) {
  static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && isLeap(y) ? 29 : dim[m - 1];
}

// ---------------------------------------------------------------- POSIX TZ parsing
static bool parseName(const char *&p, char *out, size_t n) {
  size_t len = 0;
  if (*p == '<') {
    p++;
    while (*p && *p != '>') {
      if (len + 1 >= n) return false;
      out[len++] = *p++;
    }
    if (*p != '>') return false;
    p++;
  } else {
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
      if (len + 1 >= n) return false;
      out[len++] = *p++;
    }
  }
  out[len] = 0;
  return len >= 3;
}

// [+-]hh[:mm[:ss]] -> seconds. `maxH` bounds the hours.
static bool parseHms(const char *&p, int32_t &out, int maxH) {
  int sign = 1;
  if (*p == '+' || *p == '-') sign = *p++ == '-' ? -1 : 1;
  if (*p < '0' || *p > '9') return false;
  int h = 0, mi = 0, s = 0;
  while (*p >= '0' && *p <= '9') h = h * 10 + (*p++ - '0');
  if (h > maxH) return false;
  if (*p == ':') {
    p++;
    if (*p < '0' || *p > '9') return false;
    while (*p >= '0' && *p <= '9') mi = mi * 10 + (*p++ - '0');
    if (*p == ':') {
      p++;
      if (*p < '0' || *p > '9') return false;
      while (*p >= '0' && *p <= '9') s = s * 10 + (*p++ - '0');
    }
  }
  if (mi > 59 || s > 59) return false;
  out = sign * (h * 3600 + mi * 60 + s);
  return true;
}

static bool parseInt(const char *&p, int &out) {
  if (*p < '0' || *p > '9') return false;
  out = 0;
  while (*p >= '0' && *p <= '9') out = out * 10 + (*p++ - '0');
  return true;
}

static bool parseRule(const char *&p, TzTransition &t) {
  if (*p++ != 'M') return false;   // only Mm.w.d (what every curated zone uses)
  if (!parseInt(p, t.month) || *p++ != '.' || !parseInt(p, t.week) || *p++ != '.' || !parseInt(p, t.wday)) return false;
  if (t.month < 1 || t.month > 12 || t.week < 1 || t.week > 5 || t.wday < 0 || t.wday > 6) return false;
  t.timeS = 7200;
  if (*p == '/') {
    p++;
    if (!parseHms(p, t.timeS, 167)) return false;
  }
  return true;
}

bool tzParse(const char *posix, TzRule &out) {
  if (!posix) return false;
  TzRule r;
  const char *p = posix;
  int32_t off;
  if (!parseName(p, r.stdName, sizeof r.stdName) || !parseHms(p, off, 24)) return false;
  r.stdOffsetS = -off;
  if (*p == 0) {
    out = r;
    return true;
  }
  if (!parseName(p, r.dstName, sizeof r.dstName)) return false;
  r.hasDst = true;
  r.dstOffsetS = r.stdOffsetS + 3600;
  if (*p != ',' && *p != 0) {
    if (!parseHms(p, off, 24)) return false;
    r.dstOffsetS = -off;
  }
  if (*p != ',') return false;   // no rule: POSIX default rules are implementation-defined; refuse
  p++;
  if (!parseRule(p, r.start) || *p++ != ',' || !parseRule(p, r.end) || *p != 0) return false;
  out = r;
  return true;
}

TzRule tzRuleFor(const char *iana) {
  TzRule r;
  const TzZone *z = tzFind(iana);
  if (z && tzParse(z->posix, r)) return r;
  tzParse(tzFind("America/New_York")->posix, r);
  return r;
}

// ---------------------------------------------------------------- conversion
// UTC epoch of a transition in `year`; `offsetS` = the offset in force just before it.
static int64_t transitionUtc(const TzTransition &t, int year, int32_t offsetS) {
  const int w1 = weekdayOfDays(daysFromCivil(year, t.month, 1));
  int day = 1 + (t.wday - w1 + 7) % 7 + 7 * (t.week - 1);
  while (day > daysInMonth(year, t.month)) day -= 7;   // week 5 = last
  return daysFromCivil(year, t.month, day) * 86400 + t.timeS - offsetS;
}

static bool dstAt(const TzRule &tz, int64_t epoch) {
  if (!tz.hasDst) return false;
  int y, m, d;
  civilFromDays(floorDiv(epoch + tz.stdOffsetS, 86400), y, m, d);
  // Check this year's and the neighbours' windows (handles southern hemisphere and year edges).
  for (int yy = y - 1; yy <= y + 1; yy++) {
    const int64_t s = transitionUtc(tz.start, yy, tz.stdOffsetS);
    const int64_t e0 = transitionUtc(tz.end, yy, tz.dstOffsetS);
    const int64_t e = e0 > s ? e0 : transitionUtc(tz.end, yy + 1, tz.dstOffsetS);   // DST spans New Year
    if (epoch >= s && epoch < e) return true;
  }
  return false;
}

static LocalTime breakDown(int64_t local) {
  LocalTime t;
  const int64_t days = floorDiv(local, 86400);
  const int64_t sod = local - days * 86400;
  civilFromDays(days, t.year, t.month, t.day);
  t.hour = (int)(sod / 3600);
  t.minute = (int)(sod % 3600 / 60);
  t.second = (int)(sod % 60);
  t.wday = weekdayOfDays(days);
  return t;
}

LocalTime tzLocal(const TzRule &tz, int64_t epoch) {
  const bool dst = dstAt(tz, epoch);
  const int32_t off = dst ? tz.dstOffsetS : tz.stdOffsetS;
  LocalTime t = breakDown(epoch + off);
  t.dst = dst;
  t.offsetS = off;
  t.abbr = dst ? tz.dstName : tz.stdName;
  return t;
}

LocalTime utcTime(int64_t epoch) {
  LocalTime t = breakDown(epoch);
  t.abbr = "UTC";
  return t;
}

int64_t tzToEpoch(const TzRule &tz, int year, int month, int day, int hour, int minute, int second) {
  const int64_t local = daysFromCivil(year, month, day) * 86400 + hour * 3600 + minute * 60 + second;
  if (!tz.hasDst) return local - tz.stdOffsetS;
  const int64_t asDst = local - tz.dstOffsetS;
  if (dstAt(tz, asDst)) return asDst;   // fall-back hour: DST reading is the first occurrence
  return local - tz.stdOffsetS;
}

// ---------------------------------------------------------------- formatting
void formatHHMM24(const LocalTime &t, char *out, size_t n) { snprintf(out, n, "%02d:%02d", t.hour, t.minute); }

void formatLocalShort(const LocalTime &t, bool clock24, char *out, size_t n) {
  if (clock24) snprintf(out, n, "%02d:%02d", t.hour, t.minute);
  else snprintf(out, n, "%d:%02d%c", hour12(t.hour), t.minute, t.hour >= 12 ? 'P' : 'A');
}

int parseHHMM(const char *s) {
  if (!s || strlen(s) != 5 || s[2] != ':') return -1;
  static const int digits[] = {0, 1, 3, 4};
  for (int i : digits)
    if (s[i] < '0' || s[i] > '9') return -1;
  const int h = (s[0] - '0') * 10 + (s[1] - '0'), m = (s[3] - '0') * 10 + (s[4] - '0');
  if (h > 23 || m > 59) return -1;
  return h * 60 + m;
}

bool parseDate(const char *s, int &y, int &m, int &d) {
  if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return false;
  for (int i = 0; i < 10; i++)
    if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return false;
  const int yy = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
  const int mm = (s[5] - '0') * 10 + (s[6] - '0'), dd = (s[8] - '0') * 10 + (s[9] - '0');
  if (yy < 1900 || mm < 1 || mm > 12 || dd < 1 || dd > daysInMonth(yy, mm)) return false;
  y = yy;
  m = mm;
  d = dd;
  return true;
}
