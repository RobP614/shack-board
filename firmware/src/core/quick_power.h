#pragma once
// Three quick power-cycles open Wi-Fi setup (SPEC section 5), for when the BOOT button is out of reach. Portable: the
// HAL keeps the count in NVS (it must survive a power loss, so not RTC memory) and passes millis() and the reset
// reason.
//   - a "quick run" is a power-on boot that stays on at least QUICK_RUN_MIN_MS (not a plug bounce; by then the panel
//     is lit) and is switched off before QUICK_RUN_MAX_MS of uptime
//   - the count goes up when a power-on boot reaches QUICK_RUN_MIN_MS and back to 0 at QUICK_RUN_MAX_MS
//   - any boot that is not a power-on (OTA restart, self-heal restart, crash, reset button, Wi-Fi reset) sets it to 0
//   - the power-on that follows QUICK_POWER_CYCLES - 1 quick runs in a row is the trigger: the count goes to 0 and
//     main shows WIFI RESET / POWERED ON / 3 TIMES, forgets the saved Wi-Fi (as BOOT held 5 s, but the page password
//     is kept) and restarts into the setup portal
#include <stdint.h>

#include "crash_guard.h"

constexpr uint32_t QUICK_RUN_MIN_MS = 2000;
constexpr uint32_t QUICK_RUN_MAX_MS = 10000;
constexpr uint8_t QUICK_POWER_CYCLES = 3;
constexpr uint32_t POWER_RESET_SHOW_MS = 3000;   // WIFI RESET stays up this long before the reset happens

class QuickPower {
 public:
  // Once per boot with the stored count and this boot's reset reason. true = open Wi-Fi setup now.
  bool begin(uint8_t stored, ResetReason reason);
  // Every loop with this boot's uptime. true = the count to store changed: store value().
  bool update(uint32_t uptimeMs);
  uint8_t value() const { return value_; }

 private:
  uint8_t value_ = 0, base_ = 0;
  bool counting_ = false;   // a power-on boot whose run is still being measured
  bool marked_ = false;     // QUICK_RUN_MIN_MS reached: this run is counted
  bool dirty_ = false;
};
