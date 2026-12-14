#include "boot_button.h"

BootAction BootButton::update(uint32_t nowMs, bool down) {
  if (down) {
    if (!down_) {
      down_ = true;
      fired_ = false;
      since_ = nowMs;
    }
    held_ = nowMs - since_;
    if (!fired_ && held_ >= holdMs_) {
      fired_ = true;
      return BootAction::Reset;
    }
    return BootAction::None;
  }
  if (!down_) return BootAction::None;
  const uint32_t held = nowMs - since_;
  const bool wasFired = fired_;
  down_ = false;
  held_ = 0;
  if (!wasFired && held >= DEBOUNCE_MS && held < shortMaxMs_) return BootAction::ShortPress;
  return BootAction::None;
}
