// Power-on greeting: tools/mockups/ham.py boot(stage) (assets/mockups/raw/boot_raw.png = stage 2, boot.gif timing
// 900 / 900 / 1800 ms). Calls = station.prevCalls then station.call, one per row (F5, centred, y = 1, 10, 19); the
// current stage is lit in the theme color, the others dim gray. More than 3 calls: the 3-row window follows the lit
// call. Bottom: "LICENSED <year of station.licensedDate>" (F3, gray).
#include <stdio.h>

#include "../colors.h"
#include "registry.h"

static bool bootAvailable(const ScreenCtx &) { return true; }

static void bootRender(Frame &f, const ScreenCtx &c) {
  const Settings &s = c.s;
  f.clear();
  const int n = bootStageCount(s);
  const int stage = bootStageAt(s, c.msInScreen);
  int start = stage - 2;
  if (start > n - 3) start = n - 3;
  if (start < 0) start = 0;
  for (int row = 0; row < 3; row++) {
    const int idx = start + row;
    if (idx >= n) break;
    const std::string &call = idx < (int)s.prevCalls.size() ? s.prevCalls[idx] : s.call;
    drawTextCentered(f, call.c_str(), 1 + row * 9, idx == stage ? themeColor(s.theme) : COLOR_BOOT_DIM, FONT_F5);
  }
  char lic[24];
  snprintf(lic, sizeof lic, "LICENSED %d", s.licensedYear);
  drawTextCentered(f, lic, 27, COLOR_GRAY);
}

const ScreenDef SCREEN_BOOT = {"boot", "Power-on greeting", Tier::Ambient, 8, bootAvailable, bootRender, "[]"};
