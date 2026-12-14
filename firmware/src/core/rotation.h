#pragma once
// Which screen is up (ARCHITECTURE sections 2 and 9, SPEC section 6): the power-on greeting, then the playlist
// (enabled screens from settings, by `order`, each for its `dwell`, skipping unavailable ones), plus "show now".
//   tier 1 (Alert)   interrupts the playlist. A holding alert (ScreenDef::holds: ON AIR) stays up for as long as it
//                    is available, ahead of everything else except a preempting alert (ScreenDef::preemptsHold:
//                    CALLING YOU, LOGGED, severe), which runs over it for its dwell when it arrives; then the hold returns.
//                    Any other alert interrupts once when it becomes
//                    available and stays for its dwell (severe, space weather, CALLING YOU, LOGGED); several at once
//                    queue in registry order. While available they also come first in the playlist.
//   tier 2 (Live)    in the playlist, by `order`, only while available (decodes while WSJT-X is active).
//   tier 3 (Ambient) the playlist.
// Quiet hours (display.quietStart..quietEnd in station.tz, settings.h quietHoursAt): the playlist is the clock alone
// (even when it is switched off), live screens are skipped, and alerts follow display.quietAlerts: Show / Chime =
// they interrupt as in the day (and ON AIR holds) but do not come round again in the playlist; Mute = no alerts.
// After an interrupt the playlist resumes where it left off: the interrupted screen comes back with the time it had
// left (and on the page it was on). The greeting and "show now" are never interrupted; alerts that arrive meanwhile
// wait and show afterwards if still available. A screen with several pages shows them in turn within its dwell
// (registry.h). Pinned (BOOT pressed twice, pin()): the playlist is the pinned screen alone, a new turn every time
// its dwell is over (pages and spots keep moving); alerts still interrupt and then it comes back. The pin ends after
// PIN_MS, on unpin(), or as soon as the screen has nothing to show or the quiet hours start (then the clock alone, as
// usual). Portable; the caller passes millis().
#include <stdint.h>

#include <string>

#include "screens/registry.h"

constexpr uint32_t PIN_MS = 60UL * 60 * 1000;   // a pin lasts an hour at most

struct ScreenPick {
  const ScreenDef *def = nullptr;
  uint32_t msInScreen = 0;
  int page = 0;   // 0-based (registry.h paging rules)
  // Changes every time a screen starts a new turn (playlist step, alert, show now); a screen resumed after an
  // interrupt keeps its turn. The spot screens show their next spot on each new turn (core/events.h).
  uint32_t turn = 0;
};

class Rotation {
 public:
  // playBoot: start with the power-on greeting (once, for its full sequence), then the playlist.
  void begin(uint32_t nowMs, bool playBoot);
  ScreenPick update(uint32_t nowMs, const ScreenCtx &probe);
  // Shows `id` for its dwell, then resumes the playlist after the screen it interrupted. false = unknown id.
  bool showNow(const char *id, uint32_t nowMs, const Settings &s);
  bool booting() const { return booting_; }
  bool interrupted() const { return interrupt_; }   // an alert is up over the playlist
  // Pins the screen on the panel (with an alert up: the playlist screen it interrupted; "show now": the shown
  // screen). nullptr = nothing to pin (the greeting is playing).
  const ScreenDef *pin(uint32_t nowMs);
  void unpin() { pinned_ = nullptr; }
  const ScreenDef *pinned() const { return pinned_; }

 private:
  const ScreenDef *next(const ScreenCtx &probe, const ScreenDef *after) const;
  bool inPlaylist(const ScreenDef *d, const ScreenCtx &probe) const;
  uint32_t dwellMs(const ScreenDef *d, const Settings &s) const;
  uint32_t screenMs(const ScreenDef *d, const ScreenCtx &probe) const;   // dwell stretched to cover every page
  ScreenPick pick(const ScreenDef *d, uint32_t el, const ScreenCtx &probe) const;
  uint32_t alertMask(const ScreenCtx &probe) const;   // bit i = registry screen i is an available, enabled alert
  const ScreenDef *holding(const ScreenCtx &probe) const;   // an available holding alert, or nullptr
  void startInterrupt(const ScreenDef *d, uint32_t nowMs);
  void resume(uint32_t nowMs, const ScreenCtx &probe);
  uint32_t alertMask_ = 0, pending_ = 0;
  const ScreenDef *cur_ = nullptr;
  const ScreenDef *resumeAfter_ = nullptr;   // playlist position to continue from after boot / show-now
  const ScreenDef *paused_ = nullptr;        // the playlist screen an interrupt cut short ...
  uint32_t pausedEl_ = 0;                    // ... and how long it had been up
  uint32_t since_ = 0;
  uint32_t turn_ = 0, pausedTurn_ = 0;   // ScreenPick::turn
  void newTurn(uint32_t nowMs) {
    since_ = nowMs;
    turn_++;
  }
  bool quiet_ = false;   // inside the quiet hours (set at the start of each update)
  bool booting_ = false;
  bool showing_ = false;
  bool interrupt_ = false;
  const ScreenDef *pinned_ = nullptr;
  uint32_t pinnedAt_ = 0;
  bool pinHolds(const ScreenCtx &probe) const;   // the pinned screen still has something to show
};
