// Helpers shared by the Phase 2 screens (views.h).
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

bool ctxLocation(const ScreenCtx &c, double &lat, double &lon) {
  if (c.s.haveLocation) {
    lat = c.s.lat;
    lon = c.s.lon;
    return true;
  }
  if (c.demo) return gridToLatLon("FN20", lat, lon);
  return false;
}

LocalDay localDay(const TzRule &tz, int64_t epoch, int addDays) {
  const LocalTime t = tzLocal(tz, epoch);
  const int64_t days = daysFromCivil(t.year, t.month, t.day) + addDays;
  int y, m, d;
  civilFromDays(days, y, m, d);
  LocalDay r;
  r.start = tzToEpoch(tz, y, m, d, 0, 0, 0);
  civilFromDays(days + 1, y, m, d);
  r.end = tzToEpoch(tz, y, m, d, 0, 0, 0);
  return r;
}

SunDay sunDayCached(const LocalDay &d, double lat, double lon) {
  struct Entry {
    int64_t start = 0;
    double lat = 0, lon = 0;
    SunDay v;
  };
  static Entry cache[4];
  static int next = 0;
  for (const Entry &e : cache)
    if (e.start == d.start && e.lat == lat && e.lon == lon) return e.v;
  Entry &e = cache[next];
  next = (next + 1) % 4;
  e.start = d.start;
  e.lat = lat;
  e.lon = lon;
  e.v = sunDay(d.start, d.end, lat, lon);
  return e.v;
}

void fmtLocal(const Settings &s, int64_t epoch, char *out, size_t n) {
  formatLocalShort(tzLocal(s.tzRule, epoch), s.clock24, out, n);
}

const Icon *findIcon(const Icon *table, size_t n, const char *name) {
  for (size_t i = 0; i < n; i++)
    if (!strcmp(table[i].name, name)) return &table[i];
  return nullptr;
}

void drawIcon(Frame &f, const Icon *icon, int x, int y, bool mirror) {
  if (!icon) return;
  for (uint16_t i = 0; i < icon->count; i++) {
    const IconPx &p = icon->px[i];
    f.set(x + (mirror ? -p.x : p.x), y + p.y, p.color);
  }
}

int wrapText(const char *s, char lines[][32], int maxLines, int maxW) {
  int n = 0;
  char word[32];
  while (s && *s) {
    while (*s == ' ') s++;
    if (!*s) break;
    size_t len = 0;
    while (s[len] && s[len] != ' ') len++;
    snprintf(word, sizeof word, "%.*s", (int)(len < sizeof word ? len : sizeof word - 1), s);
    s += len;
    if (n > 0) {
      char joined[64];
      snprintf(joined, sizeof joined, "%s %s", lines[n - 1], word);
      if (textWidth(joined) <= maxW && strlen(joined) < 32) {
        snprintf(lines[n - 1], 32, "%s", joined);
        continue;
      }
    }
    if (n >= maxLines) break;
    snprintf(lines[n++], 32, "%s", word);
  }
  return n;
}

uint32_t auroraColor(Aurora a) {
  switch (a) {
    case Aurora::High: return COLOR_GREEN;
    case Aurora::Medium: return COLOR_YELLOW;
    default: break;
  }
  return COLOR_GRAY;
}
