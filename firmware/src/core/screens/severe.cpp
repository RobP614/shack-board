// Severe weather: tools/mockups/v2.py severe(). NWS alerts from /v1/alerts for the station location
// (location.nwsAlerts, filtered by location.nwsLevel). A new or raised warning / watch interrupts once; otherwise it is
// an ordinary rotation screen while a notice is in effect (owner decision 2026-12-20). Red for Extreme / Severe, amber
// for Moderate / Minor. Two pages per alert (up to 3 alerts take turns): the event in up to three B8 rows (the last,
// the event type, in the alert color), then UNTIL / FROM, the time and the day. The 2-px side rails pulse full <-> 35 %
// at 1 Hz for the first 10 s of an interrupt, then hold (steady in the rotation) (docs/LEGIBILITY.md section 7).
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

// v2.py NWS_SHORT: every word of the NWS event list wider than 58 px in B8.
static const struct {
  const char *word, *shortForm;
} NWS_SHORT[] = {{"THUNDERSTORM", "T-STORM"}, {"TEMPERATURE", "TEMP"},      {"CONDITIONS", "CONDX"},
                 {"ADMINISTRATIVE", "ADMIN"},  {"ENFORCEMENT", "ENFORCE"},   {"RADIOLOGICAL", "RADIATION"},
                 {"STAGNATION", "STAGNANT"},   {"EARTHQUAKE", "QUAKE"},      {"EVACUATION", "EVACUATE"},
                 {"HYDROLOGIC", "HYDRO"},      {"DEPRESSION", "DEPRESSN"},   {"STATEMENT", "STATEMNT"}};

int wrapEvent(const char *s, char lines[3][32], int maxW) {
  char all[8][32];
  int n = 0;
  char word[32];
  while (s && *s) {
    while (*s == ' ') s++;
    if (!*s) break;
    size_t len = 0;
    while (s[len] && s[len] != ' ') len++;
    snprintf(word, sizeof word, "%.*s", (int)(len < sizeof word ? len : sizeof word - 1), s);
    s += len;
    for (char *p = word; *p; p++)
      if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 'a' + 'A');
    for (const auto &e : NWS_SHORT)
      if (!strcmp(word, e.word)) snprintf(word, sizeof word, "%s", e.shortForm);
    if (textWidth(word) > maxW) {   // not in the table: cut it to fit rather than overflow
      char cut[32];
      fitText(word, cut, sizeof cut, maxW);
      snprintf(word, sizeof word, "%s", cut);
    }
    if (n > 0) {
      char joined[64];
      snprintf(joined, sizeof joined, "%s %s", all[n - 1], word);
      if (strlen(joined) < 32 && textWidth(joined) <= maxW) {
        snprintf(all[n - 1], 32, "%s", joined);
        continue;
      }
    }
    if (n < 8) snprintf(all[n++], 32, "%s", word);
    else snprintf(all[7], 32, "%s", word);   // keep the last word as the event type
  }
  // more than 3 rows: the first two and the row with the event type (v2.py event_rows)
  static const char *const TYPES[] = {"WARNING", "WATCH", "ADVISORY", "STATEMNT", "EMERGENCY", "ALERT", "OUTLOOK", "MESSAGE"};
  int last = n - 1;
  bool done = false;
  for (int i = n - 1; i >= 2 && !done; i--) {
    char row[32];
    snprintf(row, sizeof row, "%s", all[i]);
    bool found = false;
    for (char *tok = strtok(row, " "); tok && !found; tok = strtok(nullptr, " "))
      for (const char *t : TYPES) found |= !strcmp(tok, t);
    if (found) {
      last = i;
      done = true;
    }
  }
  const int keep[3] = {0, 1, last};
  const int out = n < 3 ? n : 3;
  for (int i = 0; i < out; i++) snprintf(lines[i], 32, "%s", all[n <= 3 ? i : keep[i]]);
  return out;
}

int activeAlerts(const ScreenCtx &c, const WxAlert *out[3]) {
  const AlertsData &a = c.data.alerts;
  int n = 0;
  for (int i = 0; i < a.n && n < 3; i++) {
    const WxAlert &x = a.a[i];
    if (!c.demo && x.ends > 0 && c.now.valid() && x.ends <= c.now.epoch) continue;   // expired
    if (c.s.nwsLevel == NwsLevel::Warnings && !alertIsWarning(x)) continue;          // location.nwsLevel
    if (c.s.nwsLevel == NwsLevel::Watches && !alertIsWarning(x) && !alertIsWatch(x)) continue;
    out[n++] = &x;
  }
  return n;
}

// "UNTIL" / "6:00 PM" / "TUE" ("TODAY" for the same local day).
static void fmtWhen(const ScreenCtx &c, const char *word, int64_t t, SevereView &v) {
  static const char *const DOW[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  const LocalTime a = tzLocal(c.s.tzRule, t), b = tzLocal(c.s.tzRule, c.now.epoch);
  snprintf(v.when[0], sizeof v.when[0], "%s", word);
  fmtLocalLong(c.s, t, v.when[1], sizeof v.when[1]);
  const bool today = a.year == b.year && a.month == b.month && a.day == b.day;
  snprintf(v.when[2], sizeof v.when[2], "%s", today ? "TODAY" : DOW[a.wday % 7]);
  v.nWhen = 3;
}

bool buildSevere(const ScreenCtx &c, SevereView &v, int page) {
  const WxAlert *list[3];
  const int n = activeAlerts(c, list);
  if (!n) return false;
  const WxAlert &x = *list[(page / 2) % n];
  v.nEvent = wrapEvent(x.event, v.event);
  if (c.now.valid() && x.onset > c.now.epoch) {
    fmtWhen(c, "FROM", x.onset, v);
  } else if (x.ends > 0 && c.now.valid()) {
    fmtWhen(c, "UNTIL", x.ends, v);
  } else {
    snprintf(v.when[0], sizeof v.when[0], "UNTIL");
    snprintf(v.when[1], sizeof v.when[1], "FURTHER");
    snprintf(v.when[2], sizeof v.when[2], "NOTICE");
    v.nWhen = 3;
  }
  v.color = x.sev >= 3 ? COLOR_RED : COLOR_AMBER;
  v.bright = !(c.demo || severeInterrupts(c)) || pulseBright(c.msInScreen);   // pulses only while interrupting
  return true;
}

void drawSevere(Frame &f, const SevereView &v, int page) {
  f.clear();
  const uint32_t rc = v.bright ? v.color : dim35(v.color);
  f.rect(0, 0, 1, 31, rc);
  f.rect(62, 0, 63, 31, rc);
  const bool event = page % 2 == 0;
  const int n = event ? v.nEvent : v.nWhen;
  const int y0 = ROW0 + (3 - n) * 5;
  for (int i = 0; i < n; i++) {
    const uint32_t col = event ? (i == n - 1 ? v.color : COLOR_WHITE) : (i == 0 ? COLOR_GRAY : COLOR_WHITE);
    drawTextCentered(f, event ? v.event[i] : v.when[i], y0 + i * 11, col);
  }
}

static bool severeAvailable(const ScreenCtx &c) {
  if (c.demo) return true;
  double la, lo;
  const WxAlert *list[3];
  return c.s.nwsAlerts && ctxLocation(c, la, lo) && dataFresh(c.data, FEED_ALERTS, c.now.epoch) &&
         activeAlerts(c, list) > 0;
}

static void severeRender(Frame &f, const ScreenCtx &c) {
  SevereView v;
  if (!buildSevere(c, v, c.page)) return drawNotice(f, "NO ALERTS");
  drawSevere(f, v, c.page);
}

static int severePages(const ScreenCtx &c) {
  const WxAlert *list[3];
  const int n = activeAlerts(c, list);
  return 2 * (n < 1 ? 1 : n);
}

// Ambient tier: it interrupts once per new or raised warning / watch (severeInterrupts, core/events), then comes round
// in the rotation. preemptsHold: a new warning never waits behind a CQ run.
const ScreenDef SCREEN_SEVERE = {"severe", "Severe weather alert", Tier::Ambient, 10, severeAvailable, severeRender, "[]",
                                 severePages, false, true, nullptr, severeInterrupts};
