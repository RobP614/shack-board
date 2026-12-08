#pragma once
// Which screen is up (ARCHITECTURE section 2): power-on greeting, then the playlist (enabled screens from settings,
// by `order`, each for its `dwell`, skipping unavailable ones), plus "show now". Alert-tier screens (severe weather,
// space weather) come first in the playlist while they are available, and one that becomes available interrupts the
// current screen at once (SPEC section 6; the full tier rules are Phase 5). A screen with several pages shows them in
// turn within its dwell (registry.h). Portable; the caller passes millis().
#include <stdint.h>

#include <string>

#include "screens/registry.h"

struct ScreenPick {
  const ScreenDef *def = nullptr;
  uint32_t msInScreen = 0;
  int page = 0;   // 0-based (registry.h paging rules)
};

class Rotation {
 public:
  // playBoot: start with the power-on greeting (once, for its full sequence), then the playlist.
  void begin(uint32_t nowMs, bool playBoot);
  ScreenPick update(uint32_t nowMs, const ScreenCtx &probe);
  // Shows `id` for its dwell, then resumes the playlist after the screen it interrupted. false = unknown id.
  bool showNow(const char *id, uint32_t nowMs, const Settings &s);
  bool booting() const { return booting_; }

 private:
  const ScreenDef *next(const ScreenCtx &probe, const ScreenDef *after) const;
  bool inPlaylist(const ScreenDef *d, const ScreenCtx &probe) const;
  uint32_t dwellMs(const ScreenDef *d, const Settings &s) const;
  uint32_t screenMs(const ScreenDef *d, const ScreenCtx &probe) const;   // dwell stretched to cover every page
  ScreenPick pick(const ScreenDef *d, uint32_t el, const ScreenCtx &probe) const;
  uint32_t alertMask(const ScreenCtx &probe) const;   // bit i = registry screen i is an available alert screen
  uint32_t alertMask_ = 0;
  const ScreenDef *cur_ = nullptr;
  const ScreenDef *resumeAfter_ = nullptr;   // playlist position to continue from after boot / show-now
  uint32_t since_ = 0;
  bool booting_ = false;
  bool showing_ = false;
};
