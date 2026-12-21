#pragma once
// The logbook counter (PHASE4_PLAN, Rob's decisions): total = settings.startTotal + contacts WSJT-X has logged since
// Dad last typed his total on the setup page. Portable: pure state + JSON strings; the HAL reads/writes
// /logbook.json (hal/storage.h) and the app feeds it the QSO Logged events and the settings changes.
#include <stdint.h>

#include <string>
#include <vector>

#include "settings.h"
#include "wsjtx.h"

constexpr int LOGBOOK_RECENT = 8;            // dedupe memory
constexpr int LOGBOOK_DEDUPE_S = 120;        // same call + band within 2 minutes counts once

// What the screens and /api/status show.
struct LogbookInfo {
  uint32_t total = 0;
  bool hasConfirmed = false;   // showConfirmed && startConfirmed > 0
  uint32_t confirmed = 0;
  uint32_t next = 0;           // smallest multiple of `milestone` strictly greater than total
  uint32_t toGo = 0;           // next - total (always >= 1)
  float frac = 0;              // 0..1 progress from the previous milestone to `next`
  uint32_t wsjtxAdded = 0;
  // Today (local date, station.tz): contacts WSJT-X logged and the last call worked ("My station today" screen).
  // Filled in by eventsUpdate (it needs the clock), not by info().
  uint32_t today = 0;
  char lastCall[16] = "";
};

class Logbook {
 public:
  // Counted at most once per contact. `nowMs` is only the fallback clock when WSJT-X sent no time (`nowEpoch` the
  // fallback date for today's count, 0 = unknown). Returns true if it counted in the total. Ignored while WSJT-X is
  // disabled. Today's count (qsosToday) goes up even when countWsjtx is off: it is not part of the total.
  bool onLogged(const WsjtxLoggedQso &q, const Settings &s, uint32_t nowMs, int64_t nowEpoch = 0);
  // Contacts logged on the local date of `now` (0 if `now` is 0 or none yet that day), and the last call of them.
  uint32_t qsosToday(const Settings &s, int64_t now) const;
  const char *lastCallToday() const { return todayCall_; }
  // Dad changed startTotal: his new number already includes what WSJT-X logged, so the added count restarts at 0.
  // Never raises a milestone.
  void onSettingsApplied(const Settings &before, const Settings &after);

  LogbookInfo info(const Settings &s) const;
  uint32_t total(const Settings &s) const;
  uint32_t wsjtxAdded() const { return added_; }

  // Raised once when a WSJT-X-logged contact takes the total across a multiple of `milestone` (value = the multiple
  // reached). Runtime only: a reboot never re-raises it. 0 = never.
  uint32_t milestoneSeq = 0, milestoneValue = 0;

  // The license anniversary alert (screens/anniversary.cpp) was shown in this local year: not again after a restart.
  int anniversaryYear() const { return anniversaryYear_; }
  void setAnniversaryYear(int y) {
    if (y != anniversaryYear_) dirty_ = true;
    anniversaryYear_ = y;
  }

  // Persistence: dirty() after any change; the HAL writes toJson() and calls clearDirty().
  bool dirty() const { return dirty_; }
  void clearDirty() { dirty_ = false; }
  std::string toJson() const;
  // false = the text is not a usable file (state is reset to defaults); true = loaded.
  bool fromJson(const char *json, size_t n);
  void reset();   // factory reset: defaults, nothing to persist

  // Math (static: the screens and the tests use it directly).
  static uint32_t nextMilestone(uint32_t total, uint32_t milestone);   // 0 if milestone == 0
  static std::string label(uint32_t n);                                  // 10000 -> "10K", 1500000 -> "1.5M"

 private:
  uint32_t added_ = 0, lastMilestone_ = 0;
  int anniversaryYear_ = 0;
  int32_t todayKey_ = 0;   // local date yyyymmdd of todayQsos_
  uint32_t todayQsos_ = 0;
  char todayCall_[16] = "";
  // "CALL|BAND|epochS", oldest first, at most LOGBOOK_RECENT
  std::vector<std::string> recent_;
  bool dirty_ = false;
};
