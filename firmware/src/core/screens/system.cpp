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

void renderWifiFailed(Frame &f) {
  f.clear();
  drawBar(f, COLOR_AMBER35);
  drawTextCentered(f, "WIFI FAILED", ROW0, COLOR_WHITE);
  drawTextCentered(f, "CHECK THE", ROW1, COLOR_WHITE);
  drawTextCentered(f, "PASSWORD", ROW2, COLOR_YELLOW);
}

void renderWifiSetupPage(Frame &f, int p, bool savedFailed, const char *ssid) {
  if (p < 0) p = 0;
  if (!savedFailed) return renderWifiSetup(f, p % 2, ssid);
  p %= 3;
  if (p == 0) renderWifiFailed(f);
  else renderWifiSetup(f, p - 1, ssid);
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

// v2.py split_ip(): wider than a row -> split after the second dot.
static int splitIp(const char *ip, char a[24], char b[24]) {
  snprintf(a, 24, "%s", ip);
  b[0] = 0;
  if (textWidth(ip) <= TEXT_W) return 1;
  int dots = 0;
  for (int i = 0; ip[i]; i++) {
    if (ip[i] != '.' || ++dots != 2) continue;
    snprintf(a, 24, "%.*s", i + 1, ip);
    snprintf(b, 24, "%s", ip + i + 1);
    return 2;
  }
  return 1;
}

static void upperName(const char *host, char *out, size_t n) {
  size_t i = 0;
  for (; host[i] && i + 1 < n; i++) out[i] = (host[i] >= 'a' && host[i] <= 'z') ? (char)(host[i] - 32) : host[i];
  out[i] = 0;
}

bool addressNameFits(const char *host) {
  char up[40];
  upperName(host, up, sizeof up);
  return up[0] && textWidth(up) <= TEXT_W;
}

int addressPage(uint32_t msIn, const char *host) {
  if (!addressNameFits(host)) return 1;
  return (int)((msIn / ADDRESS_PAGE_MS) % 2);
}

void renderAddress(Frame &f, int page, const char *host, const char *ip) {
  f.clear();
  drawBar(f, COLOR_NAVY);
  if (page % 2 == 0) {
    char up[40];
    upperName(host, up, sizeof up);
    drawTextCentered(f, "SETUP PAGE", ROW0, COLOR_WHITE);
    drawTextCentered(f, up, ROW1, COLOR_YELLOW);
    drawTextCentered(f, ".LOCAL", ROW2, COLOR_YELLOW);
    return;
  }
  drawTextCentered(f, "IP ADDRESS", ROW0, COLOR_WHITE);
  char a[24], b[24];
  if (splitIp(ip, a, b) == 1) {
    drawTextCentered(f, a, ROW1 + 5, COLOR_YELLOW);
  } else {
    drawTextCentered(f, a, ROW1, COLOR_YELLOW);
    drawTextCentered(f, b, ROW2, COLOR_YELLOW);
  }
}

void renderBootHold(Frame &f, uint32_t heldMs, uint32_t holdMs) {
  const uint32_t left = heldMs >= holdMs ? 0 : holdMs - heldMs;
  unsigned secs = (unsigned)((left + 999) / 1000);
  if (secs < 1) secs = 1;
  f.clear();
  drawBar(f, COLOR_AMBER35);
  drawTextCentered(f, "HOLD TO", ROW0, COLOR_WHITE);
  drawTextCentered(f, "RESET WIFI", ROW1, COLOR_WHITE);
  char t[20];
  snprintf(t, sizeof t, "%u SECOND%s", secs, secs == 1 ? "" : "S");
  drawTextCentered(f, t, ROW2, COLOR_YELLOW);
}

void renderPowerReset(Frame &f) {
  f.clear();
  drawBar(f, COLOR_RED35);
  drawTextCentered(f, "WIFI RESET", ROW0, COLOR_WHITE);
  drawTextCentered(f, "POWERED ON", ROW1, COLOR_WHITE);
  drawTextCentered(f, "3 TIMES", ROW2, COLOR_YELLOW);
}

void renderPinNotice(Frame &f, bool pinned) {
  f.clear();
  drawBar(f, COLOR_NAVY);
  drawTextCentered(f, pinned ? "PINNED" : "UNPINNED", ROW0, COLOR_WHITE);
  drawTextCentered(f, pinned ? "SCREEN" : "BACK TO THE", ROW1, COLOR_WHITE);
  drawTextCentered(f, pinned ? "FOR 1 HOUR" : "ROTATION", ROW2, pinned ? COLOR_YELLOW : COLOR_WHITE);
}

void renderResetting(Frame &f) {
  f.clear();
  drawBar(f, COLOR_RED35);
  drawTextCentered(f, "RESETTING", ROW0, COLOR_WHITE);
  drawTextCentered(f, "WIFI AND", ROW1, COLOR_WHITE);
  drawTextCentered(f, "PASSWORD", ROW2, COLOR_WHITE);
}
