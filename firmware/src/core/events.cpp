#include "events.h"

#include <stdio.h>
#include <string.h>

#include "chime.h"
#include "feeds.h"
#include "rotation.h"
#include "schedule.h"
#include "screens/views.h"

// ---------------------------------------------------------------- settings -> schedule structs
int netDefsFrom(const Settings &s, NetDef *out, int max) {
  static const char *const DAYS[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
  int n = 0;
  for (const NetCfg &c : s.nets) {
    if (n >= max) break;
    NetDef &d = out[n++];
    memset(&d, 0, sizeof d);
    snprintf(d.name, sizeof d.name, "%s", c.name.c_str());
    d.day = -2;   // unknown day: nextNet ignores the entry
    if (c.day == "daily") d.day = -1;
    for (int i = 0; i < 7; i++)
      if (c.day == DAYS[i]) d.day = (int8_t)i;
    d.minuteOfDay = (int16_t)(c.timeMin >= 0 && c.timeMin < 1440 ? c.timeMin : -1);
    snprintf(d.freq, sizeof d.freq, "%s", c.freq.c_str());
    d.offset = c.offset == "+" ? '+' : c.offset == "-" ? '-' : 0;
    snprintf(d.tone, sizeof d.tone, "%s", c.tone.c_str());
  }
  return n;
}

int anniversaryYearsOn(const Settings &s, int y, int m, int d) {
  int ly, lm, ld;
  if (!parseDate(s.licensedDate.c_str(), ly, lm, ld)) return 0;
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  if (lm == 2 && ld == 29 && !leap) ld = 28;   // licensed on 29 February: 28 February in other years
  const int n = y - ly;
  return m == lm && d == ld && n >= 50 && n % 5 == 0 ? n : 0;
}

int anniversaryYearsAt(const Settings &s, bool haveTime, int64_t epoch, int *localYear) {
  if (!haveTime) return 0;
  const LocalTime t = tzLocal(s.tzRule, epoch);
  if (localYear) *localYear = t.year;
  return anniversaryYearsOn(s, t.year, t.month, t.day);
}

bool parseUtcStamp(const char *s, int64_t &out) {
  int y, mo, d, h, mi;
  char z = 0;
  if (!s || strlen(s) != 17 || sscanf(s, "%4d-%2d-%2dT%2d:%2d%c", &y, &mo, &d, &h, &mi, &z) != 6 || z != 'Z') return false;
  if (y < 2000 || y > 2199 || mo < 1 || mo > 12 || d < 1 || h > 23 || mi > 59 || h < 0 || mi < 0) return false;
  const int64_t days = daysFromCivil(y, mo, d);
  int yy, mm, dd;
  civilFromDays(days, yy, mm, dd);
  if (yy != y || mm != mo || dd != d) return false;   // 2026-02-30
  out = days * 86400 + h * 3600 + mi * 60;
  return true;
}

int contestDefsFrom(const Settings &s, ContestDef *out, int max) {
  int n = 0;
  for (const OwnContest &c : s.ownContests) {
    if (n >= max) break;
    ContestDef d;
    memset(&d, 0, sizeof d);
    snprintf(d.name, sizeof d.name, "%s", c.name.c_str());
    if (!parseUtcStamp(c.start.c_str(), d.startEpoch) || !parseUtcStamp(c.end.c_str(), d.endEpoch)) continue;
    out[n++] = d;
  }
  return n;
}

// ---------------------------------------------------------------- alerts
static void spotAlertUpdate(SpotAlert &a, KeyRing &done, SpotKind k, const ScreenDef &def, const DataStore &d,
                            const ScreenCtx &c, int64_t t) {
  const Settings &s = c.s;
  if (a.active) {
    const bool over = (a.shown && c.nowMs - a.shownMs >= alertShowMs(def, c)) || !feedEnabled(spotFeed(k), s) ||
                      !spotFresh(a.spot, t, s.maxSpotAgeMin);
    if (over) {
      a.active = false;
      return;   // the rotation sees no alert for one frame, so the next watched spot is a new alert (rising edge)
    }
  }
  if (a.active || !t) return;
  const Spot *o[SPOTS_MAX];
  const int n = freshSpots(d, s, k, t, o);
  for (int i = 0; i < n; i++) {
    if (!spotWatched(k, *o[i], s)) break;   // watched spots come first
    const uint32_t key = spotKey(*o[i]);
    if (done.has(key)) continue;            // never the same spot twice
    a = SpotAlert();
    a.active = true;
    a.firedMs = c.nowMs;
    a.spot = *o[i];
    if (k == SpotKind::Pota) potaWatched(a.spot, s, &a.park);
    done.add(key);
    return;
  }
}

static void noticesUpdate(NoticeAlerts &na, const DataStore &d, const Settings &s, const Clock &now, uint32_t nowMs);

void eventsUpdate(DataStore &d, const Settings &s, const Clock &now, uint32_t nowMs, const Logbook &lb) {
  BoardEvents &ev = d.ev;
  ev.logbook = lb.info(s);
  const int64_t t = now.valid() ? now.epoch : 0;
  ev.logbook.today = lb.qsosToday(s, t);
  snprintf(ev.logbook.lastCall, sizeof ev.logbook.lastCall, "%s", ev.logbook.today ? lb.lastCallToday() : "");
  ScreenCtx c{s, now, d, 0, false};
  c.nowMs = nowMs;

  noticesUpdate(ev.notices, d, s, now, nowMs);
  spotAlertUpdate(ev.potaWatch, ev.potaAlerted, SpotKind::Pota, SCREEN_POTA_WATCH, d, c, t);
  spotAlertUpdate(ev.dxWatch, ev.dxAlerted, SpotKind::Dx, SCREEN_DX_WATCH, d, c, t);

  NetAlert &na = ev.netSoon;
  if (na.active) {
    const bool over = (na.shown && nowMs - na.shownMs >= alertShowMs(SCREEN_NET_SOON, c)) || !t ||
                      t >= na.start + NET_LIVE_WINDOW_S || s.netAlertMin <= 0 || na.index >= (int)s.nets.size();
    if (over) na.active = false;
  }
  if (!na.active && t && s.netAlertMin > 0 && !s.nets.empty()) {
    NetDef defs[NETS_MAX];
    const int n = netDefsFrom(s, defs, NETS_MAX);
    NextNet nn;
    if (nextNet(defs, (size_t)n, t, s.tzRule, nn) && !nn.live && nn.secsUntil <= s.netAlertMin * 60) {
      const uint32_t key = (uint32_t)nn.startEpoch * 31u + (uint32_t)nn.index;
      if (!ev.netAlerted.has(key)) {
        na = NetAlert();
        na.active = true;
        na.start = nn.startEpoch;
        na.index = nn.index;
        ev.netAlerted.add(key);
      }
    }
  }

  int year = 0;
  ev.anniversaryYears = anniversaryYearsAt(s, now.valid(), t, &year);
  AnniversaryAlert &an = ev.anniversary;
  if (!ev.anniversaryYears) {
    an = AnniversaryAlert();
  } else if (an.year != year) {   // a new anniversary day: once, unless shown before a restart
    an = AnniversaryAlert();
    an.year = year;
    an.active = lb.anniversaryYear() != year;
  } else if (an.active && an.shown && nowMs - an.shownMs >= alertShowMs(SCREEN_ANNIVERSARY, c)) {
    an.active = false;
  }

  MilestoneAlert &m = ev.milestone;
  if (lb.milestoneSeq != m.seq) {
    m = MilestoneAlert();
    m.active = lb.milestoneValue > 0;
    m.value = lb.milestoneValue;
    m.seq = lb.milestoneSeq;
    m.firedMs = nowMs;
  }
  if (m.active) {
    const bool over = m.shown ? nowMs - m.shownMs >= alertShowMs(SCREEN_MILESTONE, c) : nowMs - m.firedMs >= MILESTONE_MAX_WAIT_MS;
    if (over) m.active = false;
  }
}

// An alert slot on the panel for the first time: remember when (its time runs from now) and chime.
// Chimes are silent during the silent hours (alerts.silentStart..silentEnd, core/chime.h chimeNightOf).
static bool chimeNight(const ScreenCtx &c) { return chimeNightOf(c.s, c.now.valid(), c.now.epoch); }

template <typename A>
static void firstShown(A &a, ChimeKind k, const ScreenCtx &c) {
  if (!a.active || a.shown) return;
  a.shown = true;
  a.shownMs = c.nowMs;
  chimeRequest(k, c.nowMs, chimeNight(c));
}

static bool hasWord(const char *s, const char *word) {
  const size_t n = strlen(word);
  for (const char *p = s; *p; p++) {
    size_t i = 0;
    while (i < n && p[i] && (p[i] & ~0x20) == word[i]) i++;
    if (i == n && (p == s || p[-1] == ' ') && (p[n] == 0 || p[n] == ' ')) return true;
  }
  return false;
}

bool alertIsWatch(const WxAlert &a) { return hasWord(a.event, "WATCH"); }

static uint32_t eventKey(const WxAlert &a) {
  uint32_t h = 2166136261u;
  for (const char *p = a.event; *p; p++) h = (h ^ (uint8_t)(*p & ~0x20)) * 16777619u;
  return h ? h : 1;
}

static NoticeSeen *seenFor(NoticeAlerts &na, uint32_t key) {
  for (NoticeSeen &e : na.severe)
    if (e.used && e.key == key) return &e;
  return nullptr;
}
static const NoticeSeen *seenFor(const NoticeAlerts &na, uint32_t key) {
  return seenFor(const_cast<NoticeAlerts &>(na), key);
}

// A warning or watch the severe screen shows that has not interrupted yet at its severity.
static bool severeIsNew(const NoticeAlerts &na, const WxAlert &a) {
  if (!alertIsWarning(a) && !alertIsWatch(a)) return false;
  const NoticeSeen *e = seenFor(na, eventKey(a));
  return !e || a.sev > e->level;
}

static bool severeHasNew(const ScreenCtx &c) {
  const WxAlert *a[3];
  const int n = activeAlerts(c, a);
  for (int i = 0; i < n; i++)
    if (severeIsNew(c.data.ev.notices, *a[i])) return true;
  return false;
}

bool severeInterrupts(const ScreenCtx &c) {
  if (c.demo) return false;
  const NoticeAlerts &na = c.data.ev.notices;
  if (na.severeAlerting && c.nowMs - na.severeMs < alertShowMs(SCREEN_SEVERE, c)) return true;
  return severeHasNew(c);
}

static int flareRank(char c) { return c == 'C' ? 2 : c == 'X' ? 4 : 3; }

void spaceLevels(const Settings &s, const SpaceData &d, int &kp, int &flare) {
  kp = flare = -1;
  if (d.kp >= 0 && d.kp + 1e-6f >= (float)s.kThreshold) kp = (int)(d.kp + 1e-6f);
  const int r = xrayRank(d.xray);
  if (r >= 0 && r >= flareRank(s.flareClass)) flare = r;
}

static bool spaceHasNew(const ScreenCtx &c) {
  int kp, fl;
  spaceLevels(c.s, c.data.space, kp, fl);
  const NoticeAlerts &na = c.data.ev.notices;
  return kp > na.spaceKp || fl > na.spaceFlare;
}

bool spaceInterrupts(const ScreenCtx &c) {
  if (c.demo) return false;
  const NoticeAlerts &na = c.data.ev.notices;
  if (na.spaceAlerting && c.nowMs - na.spaceMs < alertShowMs(SCREEN_SPACE, c)) return true;
  return spaceHasNew(c);
}

// Keeps the seen list current: notices still in a fresh feed stay; ones gone for 6 h are forgotten (a later notice
// of the same kind is new). A stale or missing feed ages nothing. Space levels reset after 6 h with the alert off.
static void noticesUpdate(NoticeAlerts &na, const DataStore &d, const Settings &s, const Clock &now, uint32_t nowMs) {
  const int64_t t = now.valid() ? now.epoch : 0;
  const bool fresh = dataFresh(d, FEED_ALERTS, t);
  for (NoticeSeen &e : na.severe) {
    if (!e.used) continue;
    bool present = !fresh;
    for (int i = 0; i < d.alerts.n && !present; i++) present = eventKey(d.alerts.a[i]) == e.key;
    if (fresh && nowMs - e.lastMs >= NOTICE_FORGET_MS) e = NoticeSeen();   // gone 6 h (back now: a new notice)
    else if (present) e.lastMs = nowMs;
  }
  int kp, fl;
  spaceLevels(s, d.space, kp, fl);
  const bool spaceFresh = dataFresh(d, FEED_SPACE, t);
  if (spaceFresh && (na.spaceKp >= 0 || na.spaceFlare >= 0) && nowMs - na.spaceActiveMs >= NOTICE_FORGET_MS)
    na.spaceKp = na.spaceFlare = -1;   // 6 h with the alert off
  if (!spaceFresh || kp >= 0 || fl >= 0) na.spaceActiveMs = nowMs;
}

bool alertIsWarning(const WxAlert &a) {
  static const char kWord[] = "WARNING";
  const size_t n = sizeof kWord - 1;
  for (const char *p = a.event; *p; p++) {
    size_t i = 0;
    while (i < n && p[i] && (p[i] & ~0x20) == kWord[i]) i++;
    if (i != n) continue;
    const bool startOk = p == a.event || p[-1] == ' ';
    const bool endOk = p[n] == 0 || p[n] == ' ';
    if (startOk && endOk) return true;
  }
  return false;
}

void eventsShown(DataStore &d, const ScreenPick &p, const ScreenCtx &c) {
  if (!p.def) return;
  BoardEvents &ev = d.ev;
  const ScreenDef *def = p.def;
  if (def == &SCREEN_POTA || def == &SCREEN_DX_SPOT) {   // tier 2: the next spot on each new turn
    const SpotKind k = def == &SCREEN_POTA ? SpotKind::Pota : SpotKind::Dx;
    SpotCycle &cy = k == SpotKind::Pota ? ev.potaCycle : ev.dxCycle;
    if (p.turn != cy.turn || !cy.have) {
      cy.turn = p.turn;
      const Spot *o[SPOTS_MAX];
      cy.advance(o, freshSpots(d, c.s, k, c.now.valid() ? c.now.epoch : 0, o));
    }
  } else if (def == &SCREEN_POTA_WATCH) {
    firstShown(ev.potaWatch, ChimeKind::Watch, c);
  } else if (def == &SCREEN_DX_WATCH) {
    firstShown(ev.dxWatch, ChimeKind::Watch, c);
  } else if (def == &SCREEN_NET_SOON) {
    firstShown(ev.netSoon, ChimeKind::Net, c);
  } else if (def == &SCREEN_MILESTONE) {
    firstShown(ev.milestone, ChimeKind::Milestone, c);
  } else if (def == &SCREEN_ANNIVERSARY) {
    firstShown(ev.anniversary, ChimeKind::Milestone, c);   // only while it is the alert (active, not yet shown)
  } else if (def == &SCREEN_DECODE_CALL) {
    const uint32_t seq = d.wsjtx.callingSeq;
    if (seq && seq != ev.chimedCallingSeq) {
      ev.chimedCallingSeq = seq;
      chimeRequest(ChimeKind::Calling, c.nowMs, chimeNight(c));
    }
  } else if (def == &SCREEN_SEVERE) {
    NoticeAlerts &na = ev.notices;
    const WxAlert *a[3];
    const int n = activeAlerts(c, a);
    bool fresh = false, warning = false;   // only a new or raised warning chimes
    for (int i = 0; i < n; i++)
      if (severeIsNew(na, *a[i])) {
        fresh = true;
        warning |= alertIsWarning(*a[i]);
      }
    if (fresh) {
      na.severeAlerting = true;
      na.severeMs = c.nowMs;
      if (warning) chimeRequest(ChimeKind::Severe, c.nowMs, chimeNight(c));
    }
    for (int i = 0; i < n; i++) {   // every notice on the screen counts as shown, at its severity
      const uint32_t key = eventKey(*a[i]);
      NoticeSeen *e = seenFor(na, key);
      if (!e) {
        e = &na.severe[0];   // a free entry, else the one longest out of the feed
        for (NoticeSeen &x : na.severe) {
          if (!x.used) {
            e = &x;
            break;
          }
          if (c.nowMs - x.lastMs > c.nowMs - e->lastMs) e = &x;
        }
        *e = NoticeSeen();
        e->used = true;
        e->key = key;
      }
      if (a[i]->sev > e->level) e->level = a[i]->sev;
      e->lastMs = c.nowMs;
    }
  } else if (def == &SCREEN_SPACE) {
    NoticeAlerts &na = ev.notices;
    int kp, fl;
    spaceLevels(c.s, d.space, kp, fl);
    if (kp > na.spaceKp || fl > na.spaceFlare) {
      na.spaceAlerting = true;
      na.spaceMs = c.nowMs;
      chimeRequest(ChimeKind::Space, c.nowMs, chimeNight(c));
    }
    if (kp > na.spaceKp) na.spaceKp = kp;
    if (fl > na.spaceFlare) na.spaceFlare = fl;
    na.spaceActiveMs = c.nowMs;
  }
}
