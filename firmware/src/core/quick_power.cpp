#include "quick_power.h"

bool QuickPower::begin(uint8_t stored, ResetReason reason) {
  counting_ = marked_ = false;
  if (stored >= QUICK_POWER_CYCLES) stored = 0;   // never written: a damaged value must not reset the Wi-Fi
  if (reason != ResetReason::PowerOn) {   // not a power-cycle: the run of quick power-ons is broken
    value_ = 0;
    dirty_ = stored != 0;
    return false;
  }
  if (stored >= QUICK_POWER_CYCLES - 1) {   // the third power-on in a row
    value_ = 0;
    dirty_ = true;
    return true;
  }
  base_ = value_ = stored;
  counting_ = true;
  dirty_ = false;
  return false;
}

bool QuickPower::update(uint32_t uptimeMs) {
  if (counting_ && !marked_ && uptimeMs >= QUICK_RUN_MIN_MS) {
    marked_ = true;
    value_ = (uint8_t)(base_ + 1);
    dirty_ = true;
  }
  if (counting_ && uptimeMs >= QUICK_RUN_MAX_MS) {   // on long enough: not a quick power-cycle
    counting_ = false;
    value_ = 0;
    dirty_ = true;
  }
  const bool d = dirty_;
  dirty_ = false;
  return d;
}
