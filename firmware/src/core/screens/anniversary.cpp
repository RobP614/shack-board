// anniversary (Phase 5, tools/mockups/v2.py anniversary): on the anniversary of station.licensedDate (local date in
// station.tz) when the years licensed are a multiple of 5 and at least 50 (1969 -> 2029: 60).
//   - once that day it interrupts like a tier-1 alert (ScreenDef::alertNow), for its dwell, with the milestone chime
//     and the yellow bar pulsing; the year it was shown is kept in /logbook.json (Logbook::anniversaryYear), so a
//     restart does not show it as an alert again
//   - for the rest of the day it is an ambient screen in the rotation (steady bar)
// Ambient tier, so quiet hours hold the alert until they end (the clock alone, core/rotation.cpp). Demo mode: 60 years.
#include "views.h"

void drawAnniversary(Frame &f, int years, int sinceYear, uint32_t primary, bool bright) {
  f.clear();
  drawBar(f, bright ? COLOR_YELLOW35 : dim35(COLOR_YELLOW35));
  char since[16], n[8];
  snprintf(since, sizeof since, "SINCE %d", sinceYear);
  snprintf(n, sizeof n, "%d", years);
  drawTextCentered(f, since, ROW0, COLOR_WHITE);
  const int w = textWidth(n, FONT_B12) + 3 + textWidth("YEARS");
  const int x = drawText(f, n, (FRAME_W - w) / 2, VAL_Y, COLOR_YELLOW, FONT_B12) + 2;
  drawText(f, "YEARS", x, VAL_Y + 4, COLOR_WHITE);
  drawTextCentered(f, "LICENSED", SUB_Y, primary);
}

static bool anniversaryAvailable(const ScreenCtx &c) { return c.demo || c.data.ev.anniversaryYears > 0; }

// The once-a-day alert: raised by eventsUpdate, over when it has been up for its dwell.
static bool anniversaryInterrupts(const ScreenCtx &c) {
  const AnniversaryAlert &a = c.data.ev.anniversary;
  return !c.demo && a.active && (!a.shown || c.nowMs - a.shownMs < alertShowMs(SCREEN_ANNIVERSARY, c));
}

static void anniversaryRender(Frame &f, const ScreenCtx &c) {
  const int years = c.data.ev.anniversaryYears > 0 ? c.data.ev.anniversaryYears : 60;   // demo: 60
  const int since = c.data.ev.anniversaryYears > 0 ? c.s.licensedYear : 1969;
  const bool alert = c.demo || anniversaryInterrupts(c);
  drawAnniversary(f, years, since, themeColor(c.s.theme), !alert || pulseBright(c.msInScreen));
}

const ScreenDef SCREEN_ANNIVERSARY = {"anniversary", "License anniversary", Tier::Ambient, 10, anniversaryAvailable,
                                      anniversaryRender, "[]", nullptr, false, false, nullptr, anniversaryInterrupts};
