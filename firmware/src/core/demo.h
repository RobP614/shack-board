#pragma once
// Demo mode (serial `d`, POST /api/demo, env demo): cycles every registered screen with fixture data and a fake clock
// that starts at the clock mockup's time (2026-12-07 21:34 UTC = 4:34 PM EST) and runs 60x fast.
#include <stdint.h>

#include "rotation.h"

constexpr int64_t DEMO_EPOCH = 1796679240;     // 2026-12-07 21:34:00 UTC
constexpr uint32_t DEMO_DWELL_MS = 6000;       // per screen (the greeting: its full sequence + 1 s)
constexpr int DEMO_CLOCK_SPEED = 60;           // fake seconds per real second

class DemoMode {
 public:
  void begin(uint32_t nowMs) { start_ = stepStart_ = nowMs; idx_ = 0; }
  // Screen to show now; `clockOut` gets the fake clock.
  ScreenPick update(uint32_t nowMs, const Settings &s, Clock &clockOut);
  int64_t fakeEpoch(uint32_t nowMs) const { return DEMO_EPOCH + (int64_t)(nowMs - start_) * DEMO_CLOCK_SPEED / 1000; }

 private:
  uint32_t start_ = 0, stepStart_ = 0;
  size_t idx_ = 0;
};
