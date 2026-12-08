#include "wifi_recovery.h"

#include "config.h"

WifiAction WifiRecovery::update(uint32_t nowMs, bool up, bool canAct) {
  if (up || !canAct) {
    downSince_ = 0;
    kicks_ = 0;
    return WifiAction::None;
  }
  if (!downSince_) {
    downSince_ = nowMs ? nowMs : 1;
    lastKick_ = downSince_;   // first reconnect WIFI_RECONNECT_AFTER_MS from now
    return WifiAction::None;
  }
  const uint32_t down = nowMs - downSince_;
  if (down >= WIFI_RESTART_AFTER_MS) return WifiAction::Restart;
  if (down >= WIFI_RECONNECT_AFTER_MS && (uint32_t)(nowMs - lastKick_) >= WIFI_RECONNECT_EVERY_MS) {
    lastKick_ = nowMs;
    kicks_++;
    return WifiAction::Reconnect;
  }
  return WifiAction::None;
}

uint32_t WifiRecovery::downForMs(uint32_t nowMs) const { return downSince_ ? nowMs - downSince_ : 0; }
