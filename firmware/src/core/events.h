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
// already shown; it waits (quiet hours, other alerts) until the day ends.
struct AnniversaryAlert {
  bool active = false, shown = false;
  uint32_t shownMs = 0;
  int year = 0;   // local calendar year of the anniversary (2029)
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
  KeyRing severeChimed;             // severe weather alerts (event + onset) already chimed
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
// Years licensed to celebrate on local date y-m-d: a multiple of 5 and at least 50, on the month and day of
// station.licensedDate (29 February: 28 February in other years); else 0.
int anniversaryYearsOn(const Settings &s, int y, int m, int d);
// The same for the local date at `epoch` (station.tz); 0 without a valid time.
int anniversaryYearsAt(const Settings &s, bool haveTime, int64_t epoch, int *localYear = nullptr);
// "2027-02-06T18:00Z" -> epoch s; false if malformed.
bool parseUtcStamp(const char *s, int64_t &out);
