// Adapted from the Bills Board render.py wifi_setup() / updating screens, in the ham palette.
#include "system.h"

#include <stdio.h>

#include "../colors.h"
#include "config.h"

void renderWifiSetup(Frame &f) {
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NAVY);
  drawTextCentered(f, "WIFI SETUP", 1, COLOR_WHITE);
  drawTextCentered(f, "ON PHONE JOIN", 9, COLOR_GRAY);
  drawTextCentered(f, WIFI_AP_SSID, 15, COLOR_YELLOW);
  drawTextCentered(f, "SETUP PAGE", 21, COLOR_GRAY);
  drawTextCentered(f, "OPENS BY ITSELF", 27, COLOR_GRAY);
}

void renderSafeMode(Frame &f, const Settings &s) {
  f.clear();
  f.rect(0, 0, 63, 8, COLOR_NAVY);
  drawTextCentered(f, s.call.c_str(), 1, themeColor(s.theme), FONT_F5);
  drawTextCentered(f, "SAFE MODE", 13, COLOR_YELLOW);
  drawTextCentered(f, "RECOVERING", 21, COLOR_GRAY);
}

void renderUpdating(Frame &f, int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NAVY);
  drawTextCentered(f, "UPDATING", 1, COLOR_WHITE);
  drawTextCentered(f, "DO NOT UNPLUG", 10, COLOR_GRAY);
  f.rect(2, 18, 61, 21, COLOR_DGRAY);
  if (pct > 0) f.rect(2, 18, 2 + (59 * pct) / 100, 21, COLOR_GREEN);
  char t[8];
  snprintf(t, sizeof t, "%d%%", pct);
  drawTextCentered(f, t, 25, COLOR_WHITE);
}
