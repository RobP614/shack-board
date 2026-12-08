#pragma once
// Demo mode (serial `d`, POST /api/demo, env demo): cycles every registered screen with fixture data and a fake clock
// that starts at the clock mockup's time (2026-12-07 21:34 UTC = 4:34 PM EST) and runs 60x fast.
#include <stdint.h>

#include "rotation.h"

constexpr int64_t DEMO_EPOCH = 1796679240;     // 2026-12-07 21:34:00 UTC
constexpr uint32_t DEMO_DWELL_MS = 6000;       // per screen, split between its pages like the rotation (2 pages: 2 x 4 s);
                                               // the greeting: its full sequence + 1 s
constexpr int DEMO_CLOCK_SPEED = 60;           // fake seconds per real second

// Fixture feed data for every screen (weather, forecast, alerts, bands, space), fresh at `epoch`. Matches the mockup
// inputs: 34 F rain, WNW 12, RH 71; MON/TUE/WED 38/27 clear, 33/22 cloudy, 41/30 rain; SFI 152 K2; Kp 6.3 G2,
// M1.2 R1; a Winter Storm Warning until 6 PM Tuesday.
void demoFeedData(DataStore &d, int64_t epoch);
void demoRefresh(DataStore &d, int64_t epoch);   // keeps the fixture "fresh" as the fake clock runs
// WSJT-X fixture (the v2.py onair / decodes / decodes_compact / decode_call / logged inputs): one client on
// 14.074 FT8 (20M), transmitting; decodes CQ JA1XYZ PM95 (-12), W2MXL K9ABC -12 (-07, calling him),
// CQ DX EA8AB IL18 (+03, watch list), K1ABC W9XYZ R-07 (-10); K9ABC calling; K9ABC logged. Screens in demo mode
// ignore the ages, so `nowMs` only stamps it.
void demoWsjtx(WsjtxState &w, uint32_t nowMs);

class DemoMode {
 public:
  void begin(uint32_t nowMs) { start_ = stepStart_ = nowMs; idx_ = 0; }
  // Screen to show now; `clockOut` gets the fake clock. `data` = the demo fixture (page counts may depend on it).
  ScreenPick update(uint32_t nowMs, const Settings &s, const DataStore &data, Clock &clockOut);
  // How long demo mode shows `d` (exposed for tests and the simulator).
  static uint32_t stepMs(const ScreenDef *d, const ScreenCtx &c);
  int64_t fakeEpoch(uint32_t nowMs) const { return DEMO_EPOCH + (int64_t)(nowMs - start_) * DEMO_CLOCK_SPEED / 1000; }

 private:
  uint32_t start_ = 0, stepStart_ = 0;
  size_t idx_ = 0;
};
