// Clock screen: tools/mockups/ham.py clock() (assets/mockups/raw/clock_raw.png).
//   navy header (rows 0-8) with the call in F5, big time in F5 x2 at y=10, bottom line at y=26:
//   bigTime utc  : "UTC" (teal) left, local time + zone (gray) right, e.g. "4:34P EST"
//   bigTime local: zone [+ AM/PM] (teal) left, "21:34 UTC" (gray) right
// No valid time yet: "--:--" in both places.
#include <stdio.h>

#include "../colors.h"
#include "registry.h"

static bool clockAvailable(const ScreenCtx &) { return true; }

static void clockRender(Frame &f, const ScreenCtx &c) {
  const Settings &s = c.s;
  f.clear();
  f.rect(0, 0, 63, 8, COLOR_NAVY);
  drawTextCentered(f, s.call.c_str(), 1, themeColor(s.theme), FONT_F5);

  char big[8], left[16], right[24];
  const bool valid = c.now.valid();
  const LocalTime u = utcTime(c.now.epoch);
  const LocalTime l = tzLocal(s.tzRule, c.now.epoch);
  if (s.bigTime == BigTime::Utc) {
    char loc[8];
    if (valid) {
      formatHHMM24(u, big, sizeof big);
      formatLocalShort(l, s.clock24, loc, sizeof loc);
    } else {
      snprintf(big, sizeof big, "--:--");
      snprintf(loc, sizeof loc, "--:--");
    }
    snprintf(left, sizeof left, "UTC");
    snprintf(right, sizeof right, "%s %s", loc, valid ? l.abbr : s.tzRule.stdName);
  } else {
    char utc[8];
    if (valid) {
      if (s.clock24) snprintf(big, sizeof big, "%02d:%02d", l.hour, l.minute);
      else snprintf(big, sizeof big, "%d:%02d", hour12(l.hour), l.minute);
      formatHHMM24(u, utc, sizeof utc);
    } else {
      snprintf(big, sizeof big, "--:--");
      snprintf(utc, sizeof utc, "--:--");
    }
    const char *abbr = valid ? l.abbr : s.tzRule.stdName;
    if (s.clock24 || !valid) snprintf(left, sizeof left, "%s", abbr);
    else snprintf(left, sizeof left, "%s %s", abbr, l.hour >= 12 ? "PM" : "AM");
    snprintf(right, sizeof right, "%s UTC", utc);
  }
  drawTextCentered(f, big, 10, COLOR_WHITE, FONT_F5, 2);
  drawText(f, left, 1, 26, COLOR_TEAL);
  drawTextRight(f, right, 62, 26, COLOR_GRAY);
}

const ScreenDef SCREEN_CLOCK = {"clock", "Clock", Tier::Ambient, 20, clockAvailable, clockRender, "[]"};
