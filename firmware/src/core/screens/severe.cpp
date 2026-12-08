// Severe weather: tools/mockups/ham.py severe() (design in style, assets/mockups/raw/severe_raw.png). NWS alerts from
// /v1/alerts for the station location (location.nwsAlerts). Alert screen: first in rotation while an alert is in
// effect. Red for Extreme / Severe, amber for Moderate / Minor; the 35 % header bar flashes 600 / 400 ms. Several
// alerts take turns every 5 s ("ALERT 1 OF 2").
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

int activeAlerts(const ScreenCtx &c, const WxAlert *out[3]) {
  const AlertsData &a = c.data.alerts;
  int n = 0;
  for (int i = 0; i < a.n && n < 3; i++) {
    const WxAlert &x = a.a[i];
    if (!c.demo && x.ends > 0 && c.now.valid() && x.ends <= c.now.epoch) continue;   // expired
    out[n++] = &x;
  }
  return n;
}

// "6:00P" today, "6:00P TUE" another day.
static void fmtWhen(const ScreenCtx &c, int64_t t, char *out, size_t n) {
  char hm[12];
  fmtLocal(c.s, t, hm, sizeof hm);
  const LocalTime a = tzLocal(c.s.tzRule, t), b = tzLocal(c.s.tzRule, c.now.epoch);
  static const char *const DOW[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  if (a.year == b.year && a.month == b.month && a.day == b.day) snprintf(out, n, "%s", hm);
  else snprintf(out, n, "%s %s", hm, DOW[a.wday % 7]);
}

bool buildSevere(const ScreenCtx &c, SevereView &v) {
  const WxAlert *list[3];
  const int n = activeAlerts(c, list);
  if (!n) return false;
  const int idx = (int)((c.msInScreen / ALERT_CYCLE_MS) % (uint32_t)n);
  const WxAlert &x = *list[idx];
  if (n > 1) snprintf(v.header, sizeof v.header, "ALERT %d OF %d", idx + 1, n);
  snprintf(v.event, sizeof v.event, "%s", x.event);
  char w[16];
  if (c.now.valid() && x.onset > c.now.epoch) {
    fmtWhen(c, x.onset, w, sizeof w);
    snprintf(v.when, sizeof v.when, "FROM %s", w);
  } else if (x.ends > 0 && c.now.valid()) {
    fmtWhen(c, x.ends, w, sizeof w);
    snprintf(v.when, sizeof v.when, "UNTIL %s", w);
  } else {
    snprintf(v.when, sizeof v.when, "IN EFFECT NOW");
  }
  const bool red = x.sev >= 3;
  v.color = red ? COLOR_RED : COLOR_AMBER;
  v.bar = red ? COLOR_RED35 : COLOR_AMBER35;
  v.on = (c.msInScreen % ALERT_FLASH_PERIOD_MS) < ALERT_FLASH_ON_MS;
  return true;
}

void drawSevere(Frame &f, const SevereView &v) {
  f.clear();
  if (v.on) f.rect(0, 0, 63, 6, v.bar);
  drawTextCentered(f, v.header, 1, COLOR_WHITE);
  char lines[3][32];
  const int n = wrapText(v.event, lines, 3);
  const int y0 = 9 + (3 - n) * 3;
  for (int i = 0; i < n; i++) drawTextCentered(f, lines[i], y0 + i * 6, COLOR_WHITE);
  drawTextCentered(f, v.when, 27, v.color);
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
  if (!buildSevere(c, v)) {
    f.clear();
    drawTextCentered(f, "NO ALERTS", 13, COLOR_GRAY);
    return;
  }
  drawSevere(f, v);
}

const ScreenDef SCREEN_SEVERE = {"severe", "Severe weather alert", Tier::Alert, 10, severeAvailable, severeRender, "[]"};
