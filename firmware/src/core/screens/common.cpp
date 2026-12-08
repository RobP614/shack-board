// Helpers shared by the v2 screens (views.h). Drawing helpers are ports of tools/mockups/v2.py.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

uint32_t dim35(uint32_t c) {   // v2.py pct35(): int(v * 0.35), in double like Python
  return rgb((uint8_t)(int)(rgbR(c) * 0.35), (uint8_t)(int)(rgbG(c) * 0.35), (uint8_t)(int)(rgbB(c) * 0.35));
}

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

void fmtLocalLong(const Settings &s, int64_t epoch, char *out, size_t n) {
  const LocalTime t = tzLocal(s.tzRule, epoch);
  if (s.clock24) snprintf(out, n, "%02d:%02d", t.hour, t.minute);
  else snprintf(out, n, "%d:%02d %s", hour12(t.hour), t.minute, t.hour >= 12 ? "PM" : "AM");
}

const Icon *findIcon(const Icon *table, size_t n, const char *name) {
  for (size_t i = 0; i < n; i++)
    if (!strcmp(table[i].name, name)) return &table[i];
  return nullptr;
}

void drawIcon(Frame &f, const Icon *icon, int x, int y, int scale) {
  if (!icon) return;
  for (uint16_t i = 0; i < icon->count; i++) {
    const IconPx &p = icon->px[i];
    f.rect(x + p.x * scale, y + p.y * scale, x + p.x * scale + scale - 1, y + p.y * scale + scale - 1, p.color);
  }
}

void drawBar(Frame &f, uint32_t color) { f.rect(0, 0, FRAME_W - 1, 9, color); }

void drawMoonDisc(Frame &f, int x, int y, double frac, bool waxing, int d, bool south) {
  const double r = d / 2.0;
  const double k = 1 - 2 * frac;
  const bool right = waxing != south;
  for (int j = 0; j < d; j++) {
    const double yy = j + 0.5 - r;
    const double hw = sqrt(fmax(0.0, r * r - yy * yy));
    for (int i = 0; i < d; i++) {
      const double xx = i + 0.5 - r;
      if (fabs(xx) > hw + 0.15) continue;
      const double edge = fmin(k * hw, hw - 2);   // a crescent is never thinner than 2 px
      const bool lit = 0.03 < frac && (frac > 0.97 || (right ? xx : -xx) > edge);
      f.set(x + i, y + j, lit ? COLOR_MOON : COLOR_DGRAY);
    }
  }
}

int pickFit(const char *const *candidates, int n, char *out, size_t outN, int maxW) {
  for (int i = 0; i < n; i++)
    if (textWidth(candidates[i]) <= maxW) {
      snprintf(out, outN, "%s", candidates[i]);
      return i;
    }
  fitText(n > 0 ? candidates[n - 1] : "", out, outN, maxW);
  return n;
}

bool pulseBright(uint32_t msInScreen) {
  return msInScreen >= PULSE_FOR_MS || (msInScreen % PULSE_PERIOD_MS) < PULSE_ON_MS;
}

uint32_t auroraColor(Aurora a) {
  switch (a) {
    case Aurora::High: return COLOR_GREEN;
    case Aurora::Medium: return COLOR_YELLOW;
    default: break;
  }
  return COLOR_GRAY;
}

// "AURORA HIGH" is 63 px in B8, one too many; MEDIUM and UNLIKELY are wider still. Fixed short forms.
void auroraText(Aurora a, char *out, size_t n, uint32_t &color) {
  char full[24];
  snprintf(full, sizeof full, "AURORA %s", auroraWord(a));
  const char *shortForm = a == Aurora::High ? "AURORA HI" : a == Aurora::Medium ? "AURORA MED"
                          : a == Aurora::Unlikely                         ? "NO AURORA"
                                                                          : "AURORA LOW";
  const char *cands[] = {full, shortForm};
  pickFit(cands, 2, out, n);
  color = auroraColor(a);
}
