// Nets and contests (Phase 4): tools/mockups/v2.py net(), net_soon(), contest(); docs/LEGIBILITY.md "Phase 4 screens".
//   net        tier 3: the next of his nets (nets.list, local time with DST, core/schedule.h nextNet). Bar NET + day
//              word (TODAY / TMRW / MON..SUN). Page 1 the name and the time (a countdown in the last hour, ON NOW for
//              its first 10 minutes); page 2 frequency + offset and the tone. Not in the rotation without nets.
//   net_soon   tier 1: nets.alertMin minutes before a net (0 = off), once per occurrence (core/events.cpp). Bar
//              NET SOON (teal 35 %, pulsing on both pages for the first 10 s), the countdown in yellow. Chime: Net.
//   contest    tier 3, off by default: the next (or running) contest from the built-in list (contests.builtin) and
//              his own (contests.own). Shown from 30 days before; CONTEST ON with the time left while it runs.
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "../schedule.h"
#include "views.h"

static int64_t nowEpoch(const ScreenCtx &c) { return c.now.valid() ? c.now.epoch : 0; }

// Demo mode with no nets set up: the mockup's net (v2.py net() defaults).
static int netsFor(const ScreenCtx &c, NetDef *defs) {
  int n = netDefsFrom(c.s, defs, NETS_MAX);
  if (n == 0 && c.demo) {
    NetDef &d = defs[0];
    memset(&d, 0, sizeof d);
    snprintf(d.name, sizeof d.name, "ARES NET");
    d.day = 3;   // Wednesday
    d.minuteOfDay = 20 * 60;
    snprintf(d.freq, sizeof d.freq, "146.940");
    d.offset = '-';
    snprintf(d.tone, sizeof d.tone, "100.0");
    n = 1;
  }
  return n;
}

static void netFields(const NetDef &d, NetView &v) {
  v.nRows = nameRows(d.name, v.rows);
  snprintf(v.freq, sizeof v.freq, "%s", d.freq);
  v.offset[0] = d.offset;
  v.offset[1] = 0;
  if (d.tone[0]) snprintf(v.tone, sizeof v.tone, "PL %s", d.tone);
  else v.tone[0] = 0;
}

bool buildNet(const ScreenCtx &c, NetView &v) {
  v.primary = themeColor(c.s.theme);
  NetDef defs[NETS_MAX];
  const int n = netsFor(c, defs);
  const int64_t now = nowEpoch(c);
  NextNet nn;
  if (!n || !now || !nextNet(defs, (size_t)n, now, c.s.tzRule, nn)) return false;
  netFields(defs[nn.index], v);
  netDayWord(nn.startEpoch, now, c.s.tzRule, v.day, sizeof v.day);
  netTimeText(nn.startEpoch, now, c.s.tzRule, c.s.clock24, v.when, sizeof v.when);
  return true;
}

bool buildNetSoon(const ScreenCtx &c, NetView &v) {
  NetDef defs[NETS_MAX];
  const int n = netsFor(c, defs);
  const NetAlert &a = c.data.ev.netSoon;
  v.primary = themeColor(c.s.theme);
  v.alert = true;
  v.bright = pulseBright(c.msInScreen);
  if (c.demo && n) {   // the mockup: 5 minutes to go
    netFields(defs[0], v);
    netSoonText(300, v.when, sizeof v.when);
    return true;
  }
  if (!a.active || a.index < 0 || a.index >= n || !nowEpoch(c)) return false;
  netFields(defs[a.index], v);
  netSoonText(a.start - nowEpoch(c), v.when, sizeof v.when);
  return true;
}

int netPages(const NetView &v) { return v.nRows == 1 && !v.freq[0] && !v.tone[0] ? 1 : 2; }

// v2.py _net_pages(). A frequency left empty on the setup page drops its line (it would be blank).
void drawNet(Frame &f, const NetView &v, int page) {
  f.clear();
  const uint32_t barc = v.alert ? COLOR_TEAL35 : COLOR_NAVY;
  drawBar(f, v.bright ? barc : dim35(barc));
  const char *head = v.alert ? "NET SOON" : "NET";
  if (v.day[0]) {
    drawText(f, head, 1, ROW0, COLOR_WHITE);
    drawTextRight(f, v.day, 62, ROW0, COLOR_WHITE);
  } else {
    drawTextCentered(f, head, ROW0, COLOR_WHITE);
  }
  const uint32_t wcol = v.alert ? COLOR_YELLOW : COLOR_WHITE;
  struct Line {
    const char *s;
    uint32_t c;
    bool freq;
  } lines[2];
  int n = 0;
  const bool haveFreq = v.freq[0] != 0;
  if (page % 2 == 0) {
    for (int i = 0; i < v.nRows; i++) lines[n++] = {v.rows[i], COLOR_WHITE, false};
    if (v.nRows == 1) lines[n++] = {v.when, wcol, false};
  } else if (v.nRows == 1) {
    if (haveFreq) lines[n++] = {"", 0, true};
    if (v.tone[0]) lines[n++] = {v.tone, COLOR_GRAY, false};
  } else {
    lines[n++] = {v.when, wcol, false};
    if (haveFreq) lines[n++] = {"", 0, true};   // the tone drops: it is in the radio's memory channel
  }
  for (int i = 0; i < n; i++) {
    const int y = n == 1 ? ROW1 + 5 : (i == 0 ? ROW1 : ROW2);   // a lone line centres between rows 2 and 3
    if (lines[i].freq) drawFreqLine(f, v.freq, v.offset, y, v.primary);
    else drawTextCentered(f, lines[i].s, y, lines[i].c);
  }
}

static bool netAvailable(const ScreenCtx &c) {
  if (c.demo) return true;
  NetView v;
  return buildNet(c, v);
}

static void netRender(Frame &f, const ScreenCtx &c) {
  NetView v;
  if (!buildNet(c, v)) return drawNotice(f, "NO NETS", "SET UP");
  drawNet(f, v, c.page);
}

static int netPageCount(const ScreenCtx &c) {
  NetView v;
  return buildNet(c, v) ? netPages(v) : 1;
}

const ScreenDef SCREEN_NET = {"net", "Next net", Tier::Ambient, 8, netAvailable, netRender, "[]", netPageCount};

static bool netSoonAvailable(const ScreenCtx &c) {
  if (c.demo) return true;
  const NetAlert &a = c.data.ev.netSoon;
  return a.active && (!a.shown || c.nowMs - a.shownMs < alertShowMs(SCREEN_NET_SOON, c));
}

static void netSoonRender(Frame &f, const ScreenCtx &c) {
  NetView v;
  if (!buildNetSoon(c, v)) return drawNotice(f, "NO NET", "SOON");
  drawNet(f, v, c.page);
}

static int netSoonPageCount(const ScreenCtx &c) {
  NetView v;
  return buildNetSoon(c, v) ? netPages(v) : 1;
}

const ScreenDef SCREEN_NET_SOON = {"net_soon", "Net starting soon", Tier::Alert, 10, netSoonAvailable, netSoonRender,
                                   "[]", netSoonPageCount};

// ---------------------------------------------------------------- contest
bool buildContest(const ScreenCtx &c, ContestView &v) {
  if (c.demo && c.s.ownContests.empty()) {   // the mockup (his own contests, when set, show as they are)
    v.nRows = nameRows("CQ WW CW", v.rows);
    snprintf(v.when, sizeof v.when, "IN 3 DAYS");
    v.live = false;
    return true;
  }
  const int64_t now = nowEpoch(c);
  if (!now) return false;
  ContestDef own[OWN_CONTESTS_MAX];
  const int n = contestDefsFrom(c.s, own, OWN_CONTESTS_MAX);
  NextContest nc;
  if (!nextContest(own, (size_t)n, c.s.contestsBuiltin, now, nc)) return false;
  if (!nc.live && nc.secs > CONTEST_SHOW_AHEAD_S) return false;
  v.nRows = nameRows(nc.name, v.rows);
  v.live = nc.live;
  fmtContestWhen(nc.secs, nc.live, v.when, sizeof v.when);
  return true;
}

void drawContest(Frame &f, const ContestView &v, int page) {
  f.clear();
  drawBar(f, v.live ? COLOR_GREEN35 : COLOR_NAVY);
  drawTextCentered(f, v.live ? "CONTEST ON" : "CONTEST", ROW0, COLOR_WHITE);
  const uint32_t col = v.live ? COLOR_GREEN : COLOR_WHITE;
  if (v.nRows == 1) {
    drawTextCentered(f, v.rows[0], ROW1, COLOR_YELLOW);
    drawTextCentered(f, v.when, ROW2, col);
  } else if (page % 2 == 0) {
    drawTextCentered(f, v.rows[0], ROW1, COLOR_YELLOW);
    drawTextCentered(f, v.rows[1], ROW2, COLOR_YELLOW);
  } else {
    drawTextCentered(f, v.when, ROW1 + 5, col);
  }
}

static bool contestAvailable(const ScreenCtx &c) {
  ContestView v;
  return buildContest(c, v);
}

static void contestRender(Frame &f, const ScreenCtx &c) {
  ContestView v;
  if (!buildContest(c, v)) return drawNotice(f, "NO CONTEST", "SOON");
  drawContest(f, v, c.page);
}

static int contestPages(const ScreenCtx &c) {
  ContestView v;
  return buildContest(c, v) ? v.nRows : 1;
}

const ScreenDef SCREEN_CONTEST = {"contest", "Next contest", Tier::Ambient, 8, contestAvailable, contestRender, "[]",
                                  contestPages};
