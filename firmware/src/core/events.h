#pragma once
// Board events (Phase 4): what the Phase 4 screens show that is not a relay reply, kept in DataStore::ev.
//   - which spot pota / dx_spot show this turn (one per turn, no repeats until every fresh spot had a turn)
//   - the tier-1 alerts raised once per occurrence: a watched POTA / DX spot (never the same spot twice), the next
//     net nets.alertMin minutes before it starts (once per occurrence), a logbook milestone (Logbook::milestoneSeq)
//   - a snapshot of the logbook numbers for the logbook screen
//   - the chime for each alert, played when the alert first comes up on the panel (CALLING YOU, severe weather,
//     watched spot, net, milestone), so it sounds with the picture: once per occurrence, never on a rotation return
// App::tick calls eventsUpdate() before the rotation picks and eventsShown() with what it picked (not in demo mode).
// Portable, native-tested.
#include <stdint.h>

#include "logbook.h"
#include "spots.h"

struct NetAlert {
  bool active = false, shown = false;
  uint32_t shownMs = 0;
  int64_t start = 0;   // epoch s of the net occurrence
  int index = -1;      // into settings nets
};

struct MilestoneAlert {
  bool active = false, shown = false;
  uint32_t firedMs = 0, shownMs = 0;
  uint32_t value = 0;   // the milestone just crossed (10000)
  uint32_t seq = 0;     // Logbook::milestoneSeq it came from
};

// The license anniversary (screens/anniversary.cpp): raised once on the day, unless /logbook.json says this year's was
// already shown; it waits (other alerts) until the day ends.
struct AnniversaryAlert {
  bool active = false, shown = false;
  uint32_t shownMs = 0;
  int year = 0;   // local calendar year of the anniversary (2029)
};

// Severe weather and space weather (owner decision 2026-12-20): each interrupts once when a notice is new or its level
// rises, then comes round as an ordinary rotation screen (ambient tier with ScreenDef::alertNow). eventsShown records
// what was on the panel; a level at or below the recorded one never interrupts again.
//   - NWS: a warning or watch (advisories and statements never interrupt) whose event name was not shown before, or
//     was shown at a lower severity. Entries are forgotten 6 h after the notice left the feed.
//   - space: the whole Kp (at or above alerts.kThreshold) or flare class (at or above alerts.flareClass) above the
//     highest shown. Both reset after 6 h with the alert off.
struct NoticeSeen {
  uint32_t key = 0;     // hash of the event name
  uint8_t level = 0;    // highest WxAlert::sev shown
  uint32_t lastMs = 0;  // last tick the notice was in the feed
  bool used = false;
};
constexpr int NOTICES_SEEN = 8;
constexpr uint32_t NOTICE_FORGET_MS = 6UL * 3600 * 1000;
struct NoticeAlerts {
  NoticeSeen severe[NOTICES_SEEN];
  bool severeAlerting = false;   // the screen is interrupting: since severeMs, for its dwell
  uint32_t severeMs = 0;
  int spaceKp = -1, spaceFlare = -1;   // highest whole Kp / flare rank (C 2, M 3, X 4) shown; -1 = none
  bool spaceAlerting = false;
  uint32_t spaceMs = 0, spaceActiveMs = 0;
};

constexpr uint32_t MILESTONE_MAX_WAIT_MS = 3600UL * 1000;   // a milestone not shown within an hour (screen off) lapses
constexpr int NETS_MAX = 8;            // schema nets.list maxItems
constexpr int OWN_CONTESTS_MAX = 8;    // schema contests.own maxItems

struct BoardEvents {
  SpotCycle potaCycle, dxCycle;
  SpotAlert potaWatch, dxWatch;
  KeyRing potaAlerted, dxAlerted;   // spotKey()s already alerted
  NetAlert netSoon;
  KeyRing netAlerted;               // net occurrences already announced
  MilestoneAlert milestone;
  AnniversaryAlert anniversary;
  int anniversaryYears = 0;         // today is the anniversary: years licensed (60); else 0
  LogbookInfo logbook;              // Logbook::info() at the last tick
  uint32_t chimedCallingSeq = 0;    // CALLING YOU occurrence (WsjtxState::callingSeq) already chimed
  NoticeAlerts notices;             // severe and space weather: what already interrupted
};

struct DataStore;
struct Settings;
struct Clock;
struct ScreenPick;
struct ScreenCtx;

// Raises and expires the alerts, snapshots the logbook. Loop task, data lock held.
void eventsUpdate(DataStore &d, const Settings &s, const Clock &now, uint32_t nowMs, const Logbook &lb);
// The rotation picked `p` for this frame: start a new spot turn, mark an alert shown and chime for it.
void eventsShown(DataStore &d, const ScreenPick &p, const ScreenCtx &c);

// Settings nets -> schedule NetDefs (core/schedule.h); returns the count (at most `max`).
struct NetDef;
int netDefsFrom(const Settings &s, NetDef *out, int max);
// Settings own contests -> ContestDefs; entries with bad dates are skipped.
struct ContestDef;
int contestDefsFrom(const Settings &s, ContestDef *out, int max);
// An NWS warning (its event name has the word WARNING, any case: "Tornado Warning"), not a watch, advisory or
// statement. Only warnings chime (alerts.chimeSevere); every alert still shows on the severe screen.
struct WxAlert;
bool alertIsWarning(const WxAlert &a);
// An NWS watch (the word WATCH: "Tornado Watch").
bool alertIsWatch(const WxAlert &a);
// Severe weather / space weather should interrupt now: a new or raised notice not yet shown, or the interrupt that
// started showing it is still within its dwell. Never in demo mode. (ScreenDef::alertNow of severe / space.)
bool severeInterrupts(const ScreenCtx &c);
bool spaceInterrupts(const ScreenCtx &c);
// Space weather levels now: whole Kp when at or above alerts.kThreshold, flare rank when at or above alerts.flareClass,
// else -1 each.
struct SpaceData;
void spaceLevels(const Settings &s, const SpaceData &d, int &kp, int &flare);
// Years licensed to celebrate on local date y-m-d: a multiple of 5 and at least 50, on the month and day of
// station.licensedDate (29 February: 28 February in other years); else 0.
int anniversaryYearsOn(const Settings &s, int y, int m, int d);
// The same for the local date at `epoch` (station.tz); 0 without a valid time.
int anniversaryYearsAt(const Settings &s, bool haveTime, int64_t epoch, int *localYear = nullptr);
// "2027-02-06T18:00Z" -> epoch s; false if malformed.
bool parseUtcStamp(const char *s, int64_t &out);
