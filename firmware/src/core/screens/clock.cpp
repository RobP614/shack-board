// Clock screen: tools/mockups/v2.py clock() (display.clockStyle "callsign", the default) and clock_big() ("big").
//   callsign: navy bar with the call (theme color), the big time in B12 + its label (teal), a grey B8 line below
//   big     : the big time in B16, label bottom left (teal), the other time bottom right (grey); no call
// station.bigTime picks which time is big: UTC (label "UTC", local time below) or local (label AM/PM or the zone,
// "21:34 UTC" below). Text that would not fit drops in a fixed order (see buildClock). No valid time: "--:--".
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

static bool clockAvailable(const ScreenCtx &) { return true; }

void buildClock(const ScreenCtx &c, ClockView &v) {
  const Settings &s = c.s;
  v.big = s.clockStyle == ClockStyle::Big;
  v.primary = themeColor(s.theme);
  // the call: as typed; "W2MXL/QRP" too wide -> "W2MXL"; still too wide -> cut to fit
  char base[16];
  snprintf(base, sizeof base, "%s", s.call.c_str());
  if (char *slash = strchr(base, '/')) *slash = 0;
  const char *calls[] = {s.call.c_str(), base};
  pickFit(calls, 2, v.call, sizeof v.call);

  const bool valid = c.now.valid();
  const LocalTime u = utcTime(c.now.epoch), l = tzLocal(s.tzRule, c.now.epoch);
  const char *abbr = valid ? l.abbr : s.tzRule.stdName;
  char utc[8] = "--:--", loc[8] = "--:--", locShort[8] = "--:--";   // 21:34 / 4:34 or 16:34 / 4:34P or 16:34
  const char *ampm = valid && l.hour >= 12 ? "PM" : "AM";
  if (valid) {
    formatHHMM24(u, utc, sizeof utc);
    if (s.clock24) snprintf(loc, sizeof loc, "%02d:%02d", l.hour, l.minute);
    else snprintf(loc, sizeof loc, "%d:%02d", hour12(l.hour), l.minute);
    formatLocalShort(l, s.clock24, locShort, sizeof locShort);
  }
  char a[24], b[24], d[24];
  if (s.bigTime == BigTime::Utc) {
    snprintf(v.time, sizeof v.time, "%s", utc);
    snprintf(v.label, sizeof v.label, "UTC");
    if (v.big) {   // v2 clock_big: "4:34P" / "16:34"
      const char *cands[] = {locShort};
      pickFit(cands, 1, v.sub, sizeof v.sub, 56 - textWidth(v.label));
    } else if (s.clock24 || !valid) {   // "16:34 EST" -> "16:34"
      snprintf(a, sizeof a, "%s %s", loc, abbr);
      const char *cands[] = {a, loc};
      pickFit(cands, 2, v.sub, sizeof v.sub);
    } else {   // "4:34 PM EST" -> "4:34P EST" -> "4:34 PM" -> "4:34P"
      snprintf(a, sizeof a, "%s %s %s", loc, ampm, abbr);
      snprintf(b, sizeof b, "%s %s", locShort, abbr);
      snprintf(d, sizeof d, "%s %s", loc, ampm);
      const char *cands[] = {a, b, d, locShort};
      pickFit(cands, 4, v.sub, sizeof v.sub);
    }
  } else {
    snprintf(v.time, sizeof v.time, "%s", loc);
    snprintf(v.label, sizeof v.label, "%s", s.clock24 || !valid ? abbr : ampm);
    snprintf(a, sizeof a, "%s UTC", utc);
    snprintf(b, sizeof b, "%sZ", utc);
    const char *cands[] = {a, b, utc};
    pickFit(cands, 3, v.sub, sizeof v.sub, v.big ? 56 - textWidth(v.label) : TEXT_W);
  }
  if (!v.big) {   // the label after the B12 time must fit too
    char lab[8];
    fitText(v.label, lab, sizeof lab, TEXT_W - 3 - textWidth(v.time, FONT_B12));
    snprintf(v.label, sizeof v.label, "%s", lab);
  }
}

void drawClock(Frame &f, const ClockView &v) {
  f.clear();
  if (v.big) {   // v2.py clock_big()
    drawTextCentered(f, v.time, 2, COLOR_WHITE, FONT_B16, 1, FRAME_W / 2, 2);
    drawText(f, v.label, 2, 23, COLOR_TEAL);
    drawTextRight(f, v.sub, 61, 23, COLOR_GRAY);
    return;
  }
  drawBar(f, COLOR_NAVY);   // v2.py clock()
  drawTextCentered(f, v.call, ROW0, v.primary);
  const int w = textWidth(v.time, FONT_B12) + 3 + textWidth(v.label);
  int x = (FRAME_W - w) / 2;
  x = drawText(f, v.time, x, VAL_Y, COLOR_WHITE, FONT_B12) + 2;
  drawText(f, v.label, x, VAL_Y + 4, COLOR_TEAL);
  drawTextCentered(f, v.sub, SUB_Y, COLOR_GRAY);
}

static void clockRender(Frame &f, const ScreenCtx &c) {
  ClockView v;
  buildClock(c, v);
  drawClock(f, v);
}

const ScreenDef SCREEN_CLOCK = {"clock", "Clock", Tier::Ambient, 20, clockAvailable, clockRender, "[]", nullptr};
