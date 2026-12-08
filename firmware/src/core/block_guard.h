#pragma once
// Ported from the Bills Board unchanged.
// Supervision of tasks that are inside a long blocking call (TLS/DNS/flash erase) and therefore taken off the
// task watchdog. Portable: the caller passes the time. enter/leave run in the blocked task, overdue() in the
// loop task. Slots hold a 32-bit start time (0 = not blocked); aligned 32-bit access is atomic on the ESP32.
#include <stdint.h>

class BlockGuard {
 public:
  static constexpr int SLOTS = 4;
  void enter(int slot, uint32_t nowMs) {
    if (slot >= 0 && slot < SLOTS) since_[slot] = nowMs ? nowMs : 1;
  }
  void leave(int slot) {
    if (slot >= 0 && slot < SLOTS) since_[slot] = 0;
  }
  // First slot that has been blocked for more than maxMs, or -1.
  int overdue(uint32_t nowMs, uint32_t maxMs) const {
    for (int i = 0; i < SLOTS; i++) {
      const uint32_t s = since_[i];
      if (s && (uint32_t)(nowMs - s) > maxMs) return i;
    }
    return -1;
  }
  bool blocked(int slot) const { return slot >= 0 && slot < SLOTS && since_[slot] != 0; }

 private:
  volatile uint32_t since_[SLOTS] = {0, 0, 0, 0};
};
