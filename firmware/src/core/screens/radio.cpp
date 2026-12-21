// Band conditions and space weather: tools/mockups/v2.py bands() / space(), two pages each.
//   bands: SFI and K in the navy bar with a sun (day) or moon (night) between them; two bands a page with the rating
//          for now as a word (GOOD green / FAIR yellow / POOR red, '--' grey unknown). Day or night = the sun at the
//          station location (owner decision 4). Data /v1/bands.
//   space: SPACE WX bar (amber, red from G3); page 1 Kp + G level + its word, page 2 flare + aurora. Page 1's bar
//          pulses for the first 10 s. Alert screen: in rotation (first) only while Kp >= alerts.kThreshold or the
//          X-ray class >= alerts.flareClass. Data /v1/space.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

static int twoPages(const ScreenCtx &) { return 2; }

// ---------------------------------------------------------------- bands
bool bandsDaytime(const ScreenCtx &c) {
  if (!c.now.valid()) return true;
  double lat, lon;
  if (ctxLocation(c, lat, lon)) return sunAltitude(c.now.epoch, lat, lon) > SUN_RISESET_ALT;
  const LocalTime t = tzLocal(c.s.tzRule, c.now.epoch);
  return t.hour >= 6 && t.hour < 18;
}

bool buildBands(const ScreenCtx &c, BandsView &v) {
  const BandsData &b = c.data.bands;
  if (b.sfi >= 0) snprintf(v.sfi, sizeof v.sfi, "%d", b.sfi);
  if (b.k >= 0) snprintf(v.k, sizeof v.k, "%d", b.k);
  v.day = bandsDaytime(c);
  for (int i = 0; i < BAND_ROWS; i++) v.rating[i] = v.day ? b.day[i] : b.night[i];
  return true;
}

void drawBands(Frame &f, const BandsView &v, int page) {
  f.clear();
  drawBar(f, COLOR_NAVY);
  char sfi[12], k[8];
  snprintf(sfi, sizeof sfi, "SFI %s", v.sfi);
  snprintf(k, sizeof k, "K%s", v.k);
  const int left = drawText(f, sfi, 1, ROW0, COLOR_WHITE) - 1;
  const int kx = 63 - textWidth(k);   // first column of the K text
  drawTextRight(f, k, 62, ROW0, COLOR_WHITE);
  if (kx - left >= 16)
    drawIcon(f, findIcon(WX_ICONS, WX_ICON_COUNT, v.day ? "clear" : "clear_night"), left + (kx - left - ICON_W) / 2, 0);
  static const int rows[2] = {ROW1, ROW2};
  for (int i = 0; i < 2; i++) {
    const int b = page * 2 + i;
    if (b >= BAND_ROWS) break;
    drawText(f, BAND_NAMES[b], 1, rows[i], COLOR_WHITE);
    const char r = v.rating[b];
    const char *word = r == 'G' ? "GOOD" : r == 'F' ? "FAIR" : r == 'P' ? "POOR" : "--";
    const uint32_t col = r == 'G' ? COLOR_GREEN : r == 'F' ? COLOR_YELLOW : r == 'P' ? COLOR_RED : COLOR_GRAY;
    drawTextRight(f, word, 62, rows[i], col);
  }
}

static bool bandsAvailable(const ScreenCtx &c) { return c.demo || dataFresh(c.data, FEED_BANDS, c.now.epoch); }

static void bandsRender(Frame &f, const ScreenCtx &c) {
  BandsView v;
  buildBands(c, v);
  drawBands(f, v, c.page);
}

const ScreenDef SCREEN_BANDS = {"bands", "Band conditions", Tier::Ambient, 8, bandsAvailable, bandsRender, "[]",
                                twoPages};

// ---------------------------------------------------------------- space
static int flareClassRank(char c) { return c == 'C' ? 2 : c == 'X' ? 4 : 3; }

bool spaceAlertActive(const Settings &s, const SpaceData &d) {
  if (d.kp >= 0 && d.kp + 1e-6f >= (float)s.kThreshold) return true;
  const int r = xrayRank(d.xray);
  return r >= 0 && r >= flareClassRank(s.flareClass);
}

bool buildSpace(const ScreenCtx &c, SpaceView &v) {
  const SpaceData &d = c.data.space;
  if (d.kp >= 0) snprintf(v.kp, sizeof v.kp, "KP %.1f", (double)d.kp);
  else snprintf(v.kp, sizeof v.kp, "KP --");
  int g = d.g;
  if (g < 0 && d.kp >= 0) {   // NOAA G scale from Kp: 5 = G1 ... 9 = G5
    g = (int)floorf(d.kp + 1e-6f) - 4;
    if (g < 0) g = 0;
    if (g > 5) g = 5;
  }
  if (g > 5) g = 5;
  snprintf(v.g, sizeof v.g, "G%d", g < 0 ? 0 : g);
  static const char *const WORD[] = {"", "MINOR", "MODERATE", "STRONG", "SEVERE", "EXTREME"};
  if (g >= 1) snprintf(v.word, sizeof v.word, "%s", WORD[g]);
  else if (d.kp >= 4) snprintf(v.word, sizeof v.word, "ACTIVE");
  else if (d.kp >= 0) snprintf(v.word, sizeof v.word, "QUIET");
  else snprintf(v.word, sizeof v.word, "--");
  v.color = g >= 3 ? COLOR_RED : g >= 1 ? COLOR_AMBER : COLOR_GRAY;
  v.bar = g >= 3 ? COLOR_RED35 : COLOR_AMBER35;
  // "FLARE X10.5" is 63 px: drop the decimals ("FLARE X10"), then cut
  if (d.xray[0]) {
    char a[20], b[20];
    snprintf(a, sizeof a, "FLARE %s", d.xray);
    snprintf(b, sizeof b, "%s", a);
    if (char *dot = strchr(b, '.')) *dot = 0;
    const char *cands[] = {a, b};
    pickFit(cands, 2, v.flare, sizeof v.flare);
  } else {
    snprintf(v.flare, sizeof v.flare, "FLARE --");
  }
  double lat, lon;
  if (ctxLocation(c, lat, lon) && d.kp >= 0) {
    auroraText(auroraChance(geomagneticLatitude(lat, lon), d.kp), v.aurora, sizeof v.aurora, v.auroraColor);
  } else {
    snprintf(v.aurora, sizeof v.aurora, "AURORA --");
    v.auroraColor = COLOR_GRAY;
  }
  v.bright = !(c.demo || spaceInterrupts(c)) || pulseBright(c.msInScreen);   // pulses only while interrupting
  return true;
}

void drawSpace(Frame &f, const SpaceView &v, int page) {
  f.clear();
  drawBar(f, page == 0 && !v.bright ? dim35(v.bar) : v.bar);
  drawTextCentered(f, "SPACE WX", ROW0, COLOR_WHITE);
  if (page == 0) {
    drawText(f, v.kp, 1, ROW1, COLOR_WHITE);
    drawTextRight(f, v.g, 62, ROW1, v.color);
    drawTextCentered(f, v.word, ROW2, v.color);
  } else {
    drawTextCentered(f, v.flare, ROW1, COLOR_WHITE);
    drawTextCentered(f, v.aurora, ROW2, v.auroraColor);
  }
}

static bool spaceAvailable(const ScreenCtx &c) {
  return c.demo || (dataFresh(c.data, FEED_SPACE, c.now.epoch) && spaceAlertActive(c.s, c.data.space));
}

static void spaceRender(Frame &f, const ScreenCtx &c) {
  SpaceView v;
  buildSpace(c, v);
  drawSpace(f, v, c.page);
}

// Ambient tier: interrupts once when the Kp or flare level first reaches the alert setting or rises (spaceInterrupts,
// core/events), then comes round in the rotation while the alert lasts.
const ScreenDef SCREEN_SPACE = {"space", "Space weather alert", Tier::Ambient, 10, spaceAvailable, spaceRender, "[]",
                                twoPages, false, false, nullptr, spaceInterrupts};
