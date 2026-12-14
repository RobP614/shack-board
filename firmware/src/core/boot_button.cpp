#include "boot_button.h"

BootAction BootButton::update(uint32_t nowMs, bool down) {
  if (down) {
    BootAction late = BootAction::None;
    if (!down_) {
      down_ = true;
      fired_ = false;
      since_ = nowMs;
      if (pending_ && nowMs - releasedMs_ >= DOUBLE_GAP_MS) {   // the gap ended unseen: that was a single press
        pending_ = false;
        late = BootAction::ShortPress;
      }
      second_ = pending_;   // the second press of a double press
      wasPending_ = pending_;
      pending_ = false;
    }
    held_ = nowMs - since_;
    if (!fired_ && held_ >= holdMs_) {   // a hold always wins: a first short press before it is dropped
      fired_ = true;
      second_ = false;
      return BootAction::Reset;
    }
    return late;
  }
  if (!down_) {
    if (pending_ && nowMs - releasedMs_ >= DOUBLE_GAP_MS) {   // no second press came: the single press, late
      pending_ = false;
      return BootAction::ShortPress;
    }
    return BootAction::None;
  }
  const uint32_t held = nowMs - since_;
  const bool wasFired = fired_, second = second_;
  down_ = false;
  held_ = 0;
  second_ = false;
  if (held < DEBOUNCE_MS) {   // contact bounce: as if it never happened (a waiting single press keeps waiting)
    pending_ = wasPending_;
    return BootAction::None;
  }
  if (wasFired || held >= shortMaxMs_) return BootAction::None;   // a hold let go (counting down, or after Reset)
  if (second) return BootAction::DoublePress;
  pending_ = true;
  releasedMs_ = nowMs;
  return BootAction::None;
}
