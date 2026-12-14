#pragma once
// Self-heal restarts (belt and braces: the board is a gift and must never sit stuck). Portable decision logic; the
// HAL (hal/health.cpp) samples the inputs once a second and does the restart.
//
//   RelayStuck: WiFi is up and relay polls are being made but none has succeeded for HEAL_RELAY_STUCK_MS (e.g. TLS
//               out of memory for good). At most one such restart per HEAL_MIN_GAP_S: if the relay itself is down a
//               restart cannot help, so the board waits an hour before trying again.
//   LowMemory:  the largest free internal-RAM block has stayed below HEAL_LOW_BLOCK_BYTES for HEAL_LOW_MEM_MS.
//               Also at most one per HEAL_MIN_GAP_S, so a board that is short of memory right after boot cannot loop.
//
// A self-heal restart is a clean software reset: settings and the logbook are on flash, and the crash guard never
// counts a software reset as a crash (crash_guard.h). Never while an update is downloading, a new image is waiting
// to validate (a reset would roll it back; the rollback gate decides that), or the WiFi setup portal is open.
#include <stdint.h>

enum class HealReason : uint8_t { None = 0, RelayStuck = 1, LowMemory = 2 };
const char *healReasonName(HealReason r);   // "none" "relay stuck" "low memory"

constexpr uint32_t HEAL_RELAY_STUCK_MS = 15UL * 60 * 1000;
constexpr uint32_t HEAL_LOW_MEM_MS = 10UL * 60 * 1000;
constexpr uint32_t HEAL_LOW_BLOCK_BYTES = 20 * 1024;
constexpr uint32_t HEAL_MIN_GAP_S = 60 * 60;

struct HealInputs {
  uint32_t nowMs = 0;
  bool wifiUp = false;
  bool relayFailing = false;      // at least one relay poll made, and the latest one failed
  bool busy = false;              // OTA download, pending verify, or setup portal open: never restart now
  uint32_t largestInternal = 0;   // heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
  // Seconds since the last self-heal restart for each reason (crashSinceHealS; UINT32_MAX = never).
  uint32_t sinceRelayHealS = UINT32_MAX;
  uint32_t sinceMemHealS = UINT32_MAX;
};

class SelfHeal {
 public:
  // Call about once a second. Returns the reason to restart now, or None.
  HealReason update(const HealInputs &in);
  uint32_t relayStuckForMs(uint32_t nowMs) const { return stuckSince_ ? nowMs - stuckSince_ : 0; }
  uint32_t lowMemForMs(uint32_t nowMs) const { return lowSince_ ? nowMs - lowSince_ : 0; }
  // A restart is due but held back by the hourly limit (the HAL logs the first time it is held).
  bool relayHeld() const { return relayHeld_; }
  bool memHeld() const { return memHeld_; }

 private:
  uint32_t stuckSince_ = 0, lowSince_ = 0;   // millis(), 0 = condition not active
  bool relayHeld_ = false, memHeld_ = false;
};
