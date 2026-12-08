// Power-on greeting: tools/mockups/v2.py boot_stage() / boot_end(). Calls = station.prevCalls then station.call, one
// per text row (B8, centred): the lit call in the theme color, earlier ones grey, later ones dark grey; 900 ms each.
// More than 3 calls: the 3-row window follows the lit call. Then boot_end for 2.5 s: the call at 2x (B8 at 1x when 2x
// is wider than 62 px) over "SINCE <year of station.licensedDate>". Calls too wide for a row are cut to fit.
#include <stdio.h>

#include "../colors.h"
#include "views.h"

static bool bootAvailable(const ScreenCtx &) { return true; }

void drawBootStage(Frame &f, const char *const *calls, int n, int stage, uint32_t primary) {
  f.clear();
  int start = stage - 2;
  if (start > n - 3) start = n - 3;
  if (start < 0) start = 0;
  static const int rows[3] = {ROW0, ROW1, ROW2};
  for (int row = 0; row < 3; row++) {
    const int i = start + row;
    if (i >= n) break;
    drawTextCentered(f, calls[i], rows[row], i == stage ? primary : i < stage ? COLOR_GRAY : COLOR_DGRAY);
  }
}

void drawBootEnd(Frame &f, const char *call, int year, uint32_t primary) {
  f.clear();
  if (textWidth(call, FONT_B8, 2) <= TEXT_W) {
    drawTextCentered(f, call, 2, primary, FONT_B8, 2);
  } else {
    char fit[16];
    fitText(call, fit, sizeof fit, TEXT_W);
    drawTextCentered(f, fit, 6, primary);
  }
  char since[16];
  snprintf(since, sizeof since, "SINCE %d", year);
  drawTextCentered(f, since, 22, COLOR_WHITE);
}

static void bootRender(Frame &f, const ScreenCtx &c) {
  const Settings &s = c.s;
  const int n = bootStageCount(s);
  const int stage = bootStageAt(s, c.msInScreen);
  const uint32_t primary = themeColor(s.theme);
  if (stage >= n) {
    drawBootEnd(f, s.call.c_str(), s.licensedYear, primary);
    return;
  }
  char buf[8][16];
  const char *calls[8];
  for (int i = 0; i < n && i < 8; i++) {
    fitText(i < (int)s.prevCalls.size() ? s.prevCalls[i].c_str() : s.call.c_str(), buf[i], sizeof buf[i], TEXT_W);
    calls[i] = buf[i];
  }
  drawBootStage(f, calls, n < 8 ? n : 8, stage, primary);
}

const ScreenDef SCREEN_BOOT = {"boot", "Power-on greeting", Tier::Ambient, 8, bootAvailable, bootRender, "[]", nullptr};
