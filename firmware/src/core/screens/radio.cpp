// Band conditions (tools/mockups/ham.py bands(), assets/mockups/raw/bands_raw.png; data /v1/bands) and space weather
// (ham.py space(), design in style: assets/mockups/raw/space_raw.png; data /v1/space). Space is an alert screen:
// it is in rotation (first) only while Kp >= alerts.kThreshold or the X-ray class >= alerts.flareClass.
#include <math.h>
#include <stdio.h>

#include "../colors.h"
#include "views.h"

// ---------------------------------------------------------------- bands
bool buildBands(const ScreenCtx &c, BandsView &v) {
  const BandsData &b = c.data.bands;
  if (b.sfi >= 0) snprintf(v.sfi, sizeof v.sfi, "%d", b.sfi);
  if (b.k >= 0) snprintf(v.k, sizeof v.k, "%d", b.k);
  for (int i = 0; i < BAND_ROWS; i++) {
    v.day[i] = b.day[i];
    v.night[i] = b.night[i];
  }
  return true;
}

static uint32_t ratingColor(char r) {
  switch (r) {
    case 'G': return COLOR_GREEN;
    case 'F': return COLOR_YELLOW;
    case 'P': return COLOR_RED;
    default: break;
  }
  return COLOR_DGRAY;
}

void drawBands(Frame &f, const BandsView &v) {
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NAVY);
  char hdr[20];
  snprintf(hdr, sizeof hdr, "SFI%s K%s", v.sfi, v.k);
  drawText(f, hdr, 1, 1, COLOR_WHITE);
  drawText(f, "D", 45, 1, COLOR_YELLOW);
  drawText(f, "N", 56, 1, COLOR_TEAL);
  for (int i = 0; i < BAND_ROWS; i++) {
    const int y = 8 + i * 6;
    drawText(f, BAND_NAMES[i], 1, y, COLOR_WHITE);
    f.rect(43, y, 49, y + 4, ratingColor(v.day[i]));
    f.rect(54, y, 60, y + 4, ratingColor(v.night[i]));
  }
}

static bool bandsAvailable(const ScreenCtx &c) { return c.demo || dataFresh(c.data, FEED_BANDS, c.now.epoch); }

static void bandsRender(Frame &f, const ScreenCtx &c) {
  BandsView v;
  buildBands(c, v);
  drawBands(f, v);
}

const ScreenDef SCREEN_BANDS = {"bands", "Band conditions", Tier::Ambient, 8, bandsAvailable, bandsRender, "[]"};

// ---------------------------------------------------------------- space
static int flareClassRank(char c) { return c == 'C' ? 2 : c == 'X' ? 4 : 3; }

bool spaceAlertActive(const Settings &s, const SpaceData &d) {
  if (d.kp >= 0 && d.kp + 1e-6f >= (float)s.kThreshold) return true;
  const int r = xrayRank(d.xray);
  return r >= 0 && r >= flareClassRank(s.flareClass);
}

static uint32_t scaleColor(int level) { return level >= 3 ? COLOR_RED : level >= 1 ? COLOR_AMBER : COLOR_GRAY; }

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
  snprintf(v.g, sizeof v.g, "G%d", g < 0 ? 0 : g);
  v.gColor = scaleColor(g);
  static const char *const STORM[] = {"", "MINOR STORM", "MODERATE STORM", "STRONG STORM", "SEVERE STORM", "EXTREME STORM"};
  if (g >= 1 && g <= 5) snprintf(v.storm, sizeof v.storm, "%s", STORM[g]);
  else if (d.kp >= 4) snprintf(v.storm, sizeof v.storm, "ACTIVE FIELD");
  else if (d.kp >= 0) snprintf(v.storm, sizeof v.storm, "QUIET FIELD");
  else snprintf(v.storm, sizeof v.storm, "KP UNKNOWN");
  v.stormColor = v.gColor;
  if (d.xray[0]) snprintf(v.flare, sizeof v.flare, "FLARE %s", d.xray);
  else snprintf(v.flare, sizeof v.flare, "FLARE --");
  snprintf(v.r, sizeof v.r, "R%d", d.r < 0 ? 0 : d.r);
  v.rColor = scaleColor(d.r);
  double lat, lon;
  if (ctxLocation(c, lat, lon) && d.kp >= 0) {
    const Aurora a = auroraChance(geomagneticLatitude(lat, lon), d.kp);
    snprintf(v.aurora, sizeof v.aurora, "AURORA %s", auroraWord(a));
    v.auroraColor = auroraColor(a);
  } else {
    snprintf(v.aurora, sizeof v.aurora, "AURORA --");
    v.auroraColor = COLOR_GRAY;
  }
  v.bar = (g >= 3 || d.r >= 3) ? COLOR_RED35 : COLOR_AMBER35;
  v.on = (c.msInScreen % ALERT_FLASH_PERIOD_MS) < ALERT_FLASH_ON_MS;
  return true;
}

void drawSpace(Frame &f, const SpaceView &v) {
  f.clear();
  if (v.on) f.rect(0, 0, 63, 6, v.bar);
  drawTextCentered(f, "SPACE WEATHER", 1, COLOR_WHITE);
  drawText(f, v.kp, 1, 9, COLOR_WHITE);
  drawTextRight(f, v.g, 62, 9, v.gColor);
  drawText(f, v.storm, 1, 15, v.stormColor);
  drawText(f, v.flare, 1, 21, COLOR_WHITE);
  drawTextRight(f, v.r, 62, 21, v.rColor);
  drawText(f, v.aurora, 1, 27, v.auroraColor);
}

static bool spaceAvailable(const ScreenCtx &c) {
  return c.demo || (dataFresh(c.data, FEED_SPACE, c.now.epoch) && spaceAlertActive(c.s, c.data.space));
}

static void spaceRender(Frame &f, const ScreenCtx &c) {
  SpaceView v;
  buildSpace(c, v);
  drawSpace(f, v);
}

const ScreenDef SCREEN_SPACE = {"space", "Space weather alert", Tier::Alert, 10, spaceAvailable, spaceRender, "[]"};
