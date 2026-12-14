#pragma once
// The BOOT button on the controller (GPIO0, active low), read by the loop task. Portable: the HAL passes millis() and
// whether the button is down; the native tests drive it directly.
//   short press (released between DEBOUNCE_MS and shortMaxMs): ShortPress (main: show the address screen again),
//     reported DOUBLE_GAP_MS after the release, once no second press has started by then
//   two short presses, the second starting less than DOUBLE_GAP_MS after the first is released: DoublePress, when the
//     second is released, and no ShortPress (main: pin or unpin the screen on the panel)
//   held past shortMaxMs: counting() (the panel shows the countdown); released before holdMs: back to normal
//   held holdMs: Reset, once (main: RESETTING for RESETTING_SHOW_MS, then forget WiFi + page password and restart)
#include <stdint.h>

enum class BootAction : uint8_t { None, ShortPress, DoublePress, Reset };

class BootButton {
 public:
  static constexpr uint32_t DEBOUNCE_MS = 30;
  static constexpr uint32_t DOUBLE_GAP_MS = 400;
  BootButton(uint32_t holdMs, uint32_t shortMaxMs) : holdMs_(holdMs), shortMaxMs_(shortMaxMs) {}
  BootAction update(uint32_t nowMs, bool down);
  bool counting() const { return down_ && !fired_ && held_ >= shortMaxMs_; }   // countdown on the panel
  uint32_t heldMs() const { return down_ ? held_ : 0; }
  uint32_t holdMs() const { return holdMs_; }

 private:
  uint32_t holdMs_, shortMaxMs_;
  uint32_t since_ = 0, held_ = 0;
  uint32_t releasedMs_ = 0;   // when the waiting single press was let go
  bool down_ = false, fired_ = false;
  bool pending_ = false;      // a short press waiting to see if a second one follows
  bool second_ = false;       // this press started inside the double-press gap
  bool wasPending_ = false;   // pending_ before this press (restored if it turns out to be contact bounce)
};
