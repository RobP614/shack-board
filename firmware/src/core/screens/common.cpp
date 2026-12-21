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

MoonDay moonDayCached(const LocalDay &d, double lat, double lon) {
  struct Entry {
    int64_t start = 0;
    double lat = 0, lon = 0;
    MoonDay v;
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
  e.v = moonDay(d.start, d.end, lat, lon);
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

// ---------------------------------------------------------------- Phase 4 shared (v2.py)
uint32_t alertShowMs(const ScreenDef &def, const ScreenCtx &c) {
  const ScreenCfg *k = c.s.screen(def.id);
  return screenMsFor((uint32_t)(k ? k->dwell : def.defaultDwellS) * 1000, screenPages(&def, c));
}

static const char *const STAR[10] = {"......##......", ".....####.....", ".....####.....", "##############",
                                     ".############.", "...########...", "...########...", "..####..####..",
                                     "..###....###..", ".###......###."};

void drawStar(Frame &f, int x, int y, uint32_t color) {
  for (int gy = 0; gy < 10; gy++)
    for (int gx = 0; STAR[gy][gx]; gx++)
      if (STAR[gy][gx] == '#') f.set(x + gx, y + gy, color);
}

static int floorDiv2(int v) { return v >= 0 ? v / 2 : -((-v + 1) / 2); }   // Python v // 2

void drawWatchBar(Frame &f, const char *left, const char *right, bool on) {
  drawBar(f, on ? COLOR_MAGENTA35 : dim35(COLOR_MAGENTA35));
  const int lx = drawText(f, left, 1, ROW0, COLOR_WHITE) - 1;
  const bool haveRight = right && *right;
  int rx = haveRight ? 63 - textWidth(right) : 63;
  const bool keepRight = haveRight && rx - lx >= 16;
  if (!keepRight) rx = 63;
  if (keepRight) drawTextRight(f, right, 62, ROW0, COLOR_WHITE);
  drawStar(f, lx + floorDiv2(rx - lx - 14), 0, COLOR_WHITE);
}

void drawFreqMode(Frame &f, const char *freq, const char *mode, int y, uint32_t primary) {
  if (!mode || !*mode) return drawTextCentered(f, freq, y, primary);
  if (textWidth(freq) + 4 + textWidth(mode) <= 56) {   // v2.py spread(..., 4, 59): left at 4, right ending at 59
    drawText(f, freq, 4, y, primary);
    drawTextRight(f, mode, 59, y, COLOR_WHITE);
    return;
  }
  char noDigits[16];
  snprintf(noDigits, sizeof noDigits, "%s", mode);
  for (size_t i = strlen(noDigits); i > 0 && noDigits[i - 1] >= '0' && noDigits[i - 1] <= '9'; i--) noDigits[i - 1] = 0;
  const char *cands[2] = {mode, noDigits};
  for (const char *m : cands)
    if (*m && textWidth(freq) + 3 + textWidth(m) <= 62) {
      drawText(f, freq, 1, y, primary);
      drawTextRight(f, m, 62, y, COLOR_WHITE);
      return;
    }
  drawTextCentered(f, freq, y, primary);
}

int nameRows(const char *name, char rows[2][24], int maxW) {
  char up[64];
  size_t j = 0;
  for (const char *p = name ? name : ""; *p && j + 1 < sizeof up; p++) up[j++] = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
  up[j] = 0;
  int n = 0;
  rows[0][0] = rows[1][0] = 0;
  char *save = nullptr;
  for (char *tok = strtok_r(up, " \t", &save); tok && n <= 2; tok = strtok_r(nullptr, " \t", &save)) {
    char wd[24];
    snprintf(wd, sizeof wd, "%s", tok);
    while (*wd && textWidth(wd) > maxW) wd[strlen(wd) - 1] = 0;
    char joined[64];
    snprintf(joined, sizeof joined, "%s %s", n ? rows[n - 1] : "", wd);
    if (n && n <= 2 && textWidth(joined) <= maxW) snprintf(rows[n - 1], 24, "%s", joined);
    else if (n < 2) snprintf(rows[n++], 24, "%s", wd);
    else n++;   // a third row is dropped (v2.py rows[:2])
  }
  return n < 1 ? 1 : n > 2 ? 2 : n;
}

void drawFreqLine(Frame &f, const char *freq, const char *offset, int y, uint32_t primary) {
  const bool off = offset && *offset;
  char s[32];
  snprintf(s, sizeof s, "%s%s%s", freq, off ? " " : "", off ? offset : "");
  int x = FRAME_W / 2 - textWidth(s) / 2;
  x = drawText(f, freq, x, y, primary);
  if (off) drawText(f, offset, x + textWidth(" ") + 1, y, COLOR_WHITE);
}

void fmtThousands(uint32_t n, char *out, size_t sz) {
  char d[16];
  snprintf(d, sizeof d, "%u", (unsigned)n);
  const size_t len = strlen(d);
  char r[24];
  size_t j = 0;
  for (size_t i = 0; i < len; i++) {
    if (i && (len - i) % 3 == 0) r[j++] = ',';
    r[j++] = d[i];
  }
  r[j] = 0;
  snprintf(out, sz, "%s", r);
}
