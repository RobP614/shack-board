#include "self_heal.h"

const char *healReasonName(HealReason r) {
  switch (r) {
    case HealReason::None: return "none";
    case HealReason::RelayStuck: return "relay stuck";
    case HealReason::LowMemory: return "low memory";
  }
  return "?";
}

HealReason SelfHeal::update(const HealInputs &in) {
  const uint32_t now = in.nowMs ? in.nowMs : 1;   // 0 means "not active"

  // Relay: the clock runs only while WiFi is up and the polls fail; a good poll or a WiFi drop (WiFi recovery's
  // business) starts it over.
  if (in.wifiUp && in.relayFailing) {
    if (!stuckSince_) stuckSince_ = now;
  } else {
    stuckSince_ = 0;
    relayHeld_ = false;
  }
  if (in.largestInternal < HEAL_LOW_BLOCK_BYTES) {
    if (!lowSince_) lowSince_ = now;
  } else {
    lowSince_ = 0;
    memHeld_ = false;
  }

  if (in.busy) return HealReason::None;   // the timers keep running; act once the update / portal is done
  if (lowSince_ && now - lowSince_ >= HEAL_LOW_MEM_MS) {
    if (in.sinceMemHealS >= HEAL_MIN_GAP_S) return HealReason::LowMemory;
    memHeld_ = true;
  }
  if (stuckSince_ && now - stuckSince_ >= HEAL_RELAY_STUCK_MS) {
    if (in.sinceRelayHealS >= HEAL_MIN_GAP_S) return HealReason::RelayStuck;
    relayHeld_ = true;
  }
  return HealReason::None;
}
