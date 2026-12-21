// My station today (2026-12-20 owner decision H): tools/mockups/v2.py today(). From WSJT-X data only; nothing leaves
// the house.
//   today   tier 3. Page "TODAY": the contacts WSJT-X logged since local midnight (Logbook::qsosToday, kept across a
//           restart; counted even when logbook.countWsjtx is off) and the last call worked. Page "LAST 15 MIN": the
//           distinct stations heard on the current band in the last 15 minutes and the farthest of them that sent a
//           grid square, in km or miles (location.units), from the station location (WsjtxState::heard, runtime
//           only). A page with nothing to say is skipped; with neither, the screen is out of the rotation.
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

bool buildToday(const ScreenCtx &c, TodayView &v) {
  v = TodayView();
  uint32_t qsos = c.data.ev.logbook.today;
  const char *last = c.data.ev.logbook.lastCall;
  WsjtxHeardSummary h = c.data.wsjtx.heard(c.nowMs);
  if (c.demo) {   // sample figures: demo.cpp logged K9ABC; FN20 to JA1XYZ's PM95 is 10,877 km (square centres)
    qsos = DEMO_TODAY_QSOS;
    last = "K9ABC";
    h = WsjtxHeardSummary();
    h.count = DEMO_TODAY_HEARD;
    h.km = DEMO_TODAY_FAR_KM;
    snprintf(h.band, sizeof h.band, "20M");
  } else if (!c.s.wsjtxEnabled) {
    return false;
  }
  v.haveQsos = qsos > 0;
  v.haveHeard = h.count > 0;
  if (!v.haveQsos && !v.haveHeard) return false;
  fmtThousands(qsos, v.qsos, sizeof v.qsos);
  if (*last) {
    char a[24], base[16];
    snprintf(a, sizeof a, "LAST %s", last);
    baseCall(last, base, sizeof base);
    const char *cands[] = {a, last, base};
    pickFit(cands, 3, v.last, sizeof v.last);
  }
  fmtThousands((uint32_t)h.count, v.heard, sizeof v.heard);
  if (h.km >= 0) {
    const bool mi = c.s.units == Units::Us;
    const uint32_t d = (uint32_t)(mi ? h.km * 0.621371 + 0.5 : h.km);
    const char *u = mi ? "MI" : "KM";
    char n[16], a[24], b[24], cc[24], dd[24];
    fmtThousands(d, n, sizeof n);
    snprintf(a, sizeof a, "FAR %s %s", n, u);
    snprintf(b, sizeof b, "FAR %s%s", n, u);
    snprintf(cc, sizeof cc, "FAR %u%s", (unsigned)d, u);
    snprintf(dd, sizeof dd, "%u%s", (unsigned)d, u);
    const char *cands[] = {a, b, cc, dd};
    pickFit(cands, 4, v.far, sizeof v.far);
  } else if (h.band[0]) {
    snprintf(v.far, sizeof v.far, "ON %s", h.band);
  }
  return true;
}

int todayPages(const TodayView &v) { return (v.haveQsos ? 1 : 0) + (v.haveHeard ? 1 : 0); }

void drawToday(Frame &f, const TodayView &v, int page) {
  f.clear();
  drawBar(f, COLOR_NAVY);
  const bool qsoPage = v.haveQsos && (page % 2 == 0 || !v.haveHeard);
  const char *num = qsoPage ? v.qsos : v.heard;
  const char *label = qsoPage ? "QSOS" : "HEARD";
  drawTextCentered(f, qsoPage ? "TODAY" : "LAST 15 MIN", ROW0, COLOR_WHITE);
  const int w = textWidth(num, FONT_B12) + 3 + textWidth(label);
  int x = (FRAME_W - w) / 2;
  x = drawText(f, num, x, VAL_Y, COLOR_WHITE, FONT_B12) + 2;
  drawText(f, label, x, VAL_Y + 4, COLOR_TEAL);
  drawTextCentered(f, qsoPage ? v.last : v.far, SUB_Y, COLOR_GRAY);
}

static bool todayAvailable(const ScreenCtx &c) {
  TodayView v;
  return buildToday(c, v);
}

static void todayRender(Frame &f, const ScreenCtx &c) {
  TodayView v;
  if (!buildToday(c, v)) return drawNotice(f, "NOTHING", "YET");
  drawToday(f, v, c.page);
}

static int todayPageCount(const ScreenCtx &c) {
  TodayView v;
  return buildToday(c, v) ? todayPages(v) : 1;
}

const ScreenDef SCREEN_TODAY = {"today", "My station today", Tier::Ambient, 10, todayAvailable, todayRender, "[]",
                                todayPageCount};
