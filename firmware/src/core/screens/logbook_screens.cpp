// Logbook and milestone (Phase 4): tools/mockups/v2.py logbook(), milestone(); docs/LEGIBILITY.md "Phase 4 screens".
//   logbook    tier 3: the QSO total (core/logbook.h: logbook.startTotal + contacts WSJT-X logged), "N TO 10K" and a
//              progress bar to the next milestone; page 2 the confirmed count when he entered one (else one page). From
//              10,000 the QSOS label drops and the total centres alone. Not in the rotation while the total is 0.
//   milestone  tier 1, ~10 s, once per milestone crossed (Logbook::milestoneSeq; not again after a reboot). The number
//              in B12 over QSOS! between two stars that pulse. Chime: Milestone.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

void logbookTogo(uint32_t n, const char *target, char *out, size_t sz) {
  char num[16];
  fmtThousands(n, num, sizeof num);
  char c[3][40];
  snprintf(c[0], sizeof c[0], "%s TO %s", num, target);
  snprintf(c[1], sizeof c[1], "%s TO GO", num);
  snprintf(c[2], sizeof c[2], "NEXT %s", target);
  for (int i = 0; i < 3; i++)
    if (textWidth(c[i]) <= TEXT_W) {
      snprintf(out, sz, "%s", c[i]);
      return;
    }
  snprintf(out, sz, "%s", c[2]);
}

void logbookCfm(uint32_t n, char *out, size_t sz) {
  char num[16];
  fmtThousands(n, num, sizeof num);
  snprintf(out, sz, "%s CFM", num);
  if (textWidth(out) > TEXT_W) snprintf(out, sz, "%.1fM CFM", n / 1e6);
}

bool buildLogbook(const ScreenCtx &c, LogbookView &v) {
  LogbookInfo li = c.data.ev.logbook;
  if (c.demo && !li.total) {   // obviously sample figures: 1,234 QSOS, 8,766 TO 10K, 567 CFM
    li = LogbookInfo();
    li.total = DEMO_LOGBOOK_TOTAL;
    li.hasConfirmed = true;
    li.confirmed = DEMO_LOGBOOK_CONFIRMED;
    li.next = 10000;
    li.toGo = 10000 - DEMO_LOGBOOK_TOTAL;
  }
  if (!li.total) return false;
  v.primary = themeColor(c.s.theme);
  fmtThousands(li.total, v.total, sizeof v.total);
  if (textWidth(v.total, FONT_B12) > TEXT_W) {   // beyond 9 digits: never overflow
    char cut[16];
    fitText(v.total, cut, sizeof cut, TEXT_W, FONT_B12);
    snprintf(v.total, sizeof v.total, "%s", cut);
  }
  if (li.next) logbookTogo(li.toGo, Logbook::label(li.next).c_str(), v.togo, sizeof v.togo);
  if (li.hasConfirmed) logbookCfm(li.confirmed, v.cfm, sizeof v.cfm);
  v.frac = li.next ? (double)li.total / (double)li.next : 0;
  return true;
}

void drawLogbook(Frame &f, const LogbookView &v, int page) {
  f.clear();
  const int w = textWidth(v.total, FONT_B12) + 3 + textWidth("QSOS");
  if (w <= TEXT_W) {
    const int x = drawText(f, v.total, (FRAME_W - w) / 2, 1, COLOR_WHITE, FONT_B12) + 2;
    drawText(f, "QSOS", x, 5, v.primary);
  } else {
    drawTextCentered(f, v.total, 1, COLOR_WHITE, FONT_B12);
  }
  const bool p2 = page % 2 == 1 && v.cfm[0];
  drawTextCentered(f, p2 ? v.cfm : v.togo, 16, p2 ? COLOR_GRAY : COLOR_GREEN);
  f.rect(2, 27, 61, 30, COLOR_DGRAY);
  if (v.frac > 0) {
    const int fill = (int)(59 * fmin(1.0, v.frac));
    f.rect(2, 27, 2 + (fill > 1 ? fill : 1), 30, COLOR_GREEN);   // at least 2 px (rule 2)
  }
}

static bool logbookAvailable(const ScreenCtx &c) { return c.demo || c.data.ev.logbook.total > 0; }

static void logbookRender(Frame &f, const ScreenCtx &c) {
  LogbookView v;
  if (!buildLogbook(c, v)) return drawNotice(f, "NO QSOS", "YET");
  drawLogbook(f, v, c.page);
}

static int logbookPages(const ScreenCtx &c) {
  LogbookView v;
  return buildLogbook(c, v) && v.cfm[0] ? 2 : 1;
}

const ScreenDef SCREEN_LOGBOOK = {"logbook", "Logbook total", Tier::Ambient, 8, logbookAvailable, logbookRender, "[]",
                                  logbookPages};

// ---------------------------------------------------------------- milestone
void drawMilestone(Frame &f, const char *n, bool bright) {
  f.clear();
  drawTextCentered(f, n, 3, COLOR_YELLOW, FONT_B12);
  const uint32_t sc = bright ? COLOR_YELLOW : COLOR_YELLOW35;
  drawStar(f, 2, 19, sc);
  drawStar(f, 48, 19, sc);
  drawTextCentered(f, "QSOS!", 20, COLOR_WHITE);
}

static bool milestoneAvailable(const ScreenCtx &c) {
  if (c.demo) return true;
  const MilestoneAlert &m = c.data.ev.milestone;
  return m.active && (!m.shown || c.nowMs - m.shownMs < alertShowMs(SCREEN_MILESTONE, c));
}

static void milestoneRender(Frame &f, const ScreenCtx &c) {
  const uint32_t value = c.demo && !c.data.ev.milestone.value ? 10000 : c.data.ev.milestone.value;
  char n[16];
  fmtThousands(value, n, sizeof n);
  drawMilestone(f, n, pulseBright(c.msInScreen));
}

const ScreenDef SCREEN_MILESTONE = {"milestone", "Logbook milestone", Tier::Alert, 10, milestoneAvailable,
                                    milestoneRender, "[]", nullptr};
