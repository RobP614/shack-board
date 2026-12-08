// System screens: tools/mockups/v2.py wifi_setup(), no_wifi(), safe_mode(), updating(), under docs/LEGIBILITY.md
// (B8, at most three rows, two pages). They replace the S5 versions adapted from the Bills Board.
#include "system.h"

#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "../wsjtx.h"
#include "views.h"

int splitName(const char *s, char a[24], char b[24]) {
  snprintf(a, 24, "%s", s);
  b[0] = 0;
  if (textWidth(s) <= TEXT_W) return 1;
  for (int i = (int)strlen(s) - 1; i > 0; i--) {
    if (s[i] != '-') continue;
    char head[24];
    snprintf(head, sizeof head, "%.*s", i + 1, s);
    if (textWidth(head) <= TEXT_W) {
      snprintf(a, 24, "%s", head);
      snprintf(b, 24, "%s", s + i + 1);
      return 2;
    }
  }
  return 1;
}

void renderWifiSetup(Frame &f, int page, const char *ssid) {
  f.clear();
  drawBar(f, COLOR_NAVY);
  if (page % 2 == 0) {
    drawTextCentered(f, "WIFI SETUP", ROW0, COLOR_WHITE);
    drawTextCentered(f, "ON A PHONE", ROW1, COLOR_WHITE);
    drawTextCentered(f, "JOIN WIFI", ROW2, COLOR_WHITE);
    return;
  }
  drawTextCentered(f, "JOIN WIFI", ROW0, COLOR_WHITE);
  char a[24], b[24], fa[24], fb[24];
  const int n = splitName(ssid, a, b);
  fitText(a, fa, sizeof fa, TEXT_W);
  fitText(b, fb, sizeof fb, TEXT_W);
  if (n == 1) {
    drawTextCentered(f, fa, ROW1 + 5, COLOR_YELLOW);
  } else {
    drawTextCentered(f, fa, ROW1, COLOR_YELLOW);
    drawTextCentered(f, fb, ROW2, COLOR_YELLOW);
  }
}

void renderNoWifi(Frame &f, uint32_t downMs) {
  f.clear();
  drawBar(f, COLOR_AMBER35);
  drawTextCentered(f, "NO WIFI", ROW0, COLOR_WHITE);
  drawTextCentered(f, "RETRYING", ROW1, COLOR_WHITE);
  char t[20];
  const uint32_t min = downMs / 60000;
  if (min < 100) snprintf(t, sizeof t, "DOWN %u MIN", (unsigned)(min < 1 ? 1 : min));
  else snprintf(t, sizeof t, "DOWN %u HR", (unsigned)(downMs / 3600000));
  drawTextCentered(f, t, ROW2, COLOR_GRAY);
}

void renderSafeMode(Frame &f, const Settings &s) {
  f.clear();
  drawBar(f, COLOR_NAVY);
  char call[16];
  if (textWidth(s.call.c_str()) <= TEXT_W) snprintf(call, sizeof call, "%s", s.call.c_str());
  else {   // "VE3/W2MXL/P": the home call, then whole glyphs
    char base[16];
    baseCall(s.call.c_str(), base, sizeof base);
    fitText(base, call, sizeof call, TEXT_W);
  }
  drawTextCentered(f, call, ROW0, themeColor(s.theme));
  drawTextCentered(f, "SAFE MODE", ROW1, COLOR_YELLOW);
  drawTextCentered(f, "RECOVERING", ROW2, COLOR_GRAY);
}

void renderUpdating(Frame &f, int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  f.clear();
  drawBar(f, COLOR_NAVY);
  drawTextCentered(f, "UPDATING", ROW0, COLOR_WHITE);
  drawTextCentered(f, "LEAVE IT ON", ROW1, COLOR_WHITE);
  const int x0 = 2, y0 = 25, x1 = 36, y1 = 28;   // v2.py UPD_TRACK
  f.rect(x0, y0, x1, y1, COLOR_DGRAY);
  if (pct > 0) {
    const int fill = x0 + (x1 - x0) * pct / 100;
    f.rect(x0, y0, fill < x0 + 1 ? x0 + 1 : fill, y1, COLOR_GREEN);   // never narrower than 2 px
  }
  char t[8];
  snprintf(t, sizeof t, "%d%%", pct);
  drawTextRight(f, t, 62, ROW2, COLOR_WHITE);
}

bool noWifiNoticeDue(uint32_t downMs) {
  return downMs >= NO_WIFI_AFTER_MS && (downMs - NO_WIFI_AFTER_MS) % NO_WIFI_EVERY_MS < NO_WIFI_SHOW_MS;
}
