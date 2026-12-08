#include "demo.h"

ScreenPick DemoMode::update(uint32_t nowMs, const Settings &s, Clock &clockOut) {
  clockOut.epoch = fakeEpoch(nowMs);
  clockOut.source = TimeSource::Ntp;
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  for (;;) {
    const ScreenDef *d = all[idx_ % n];
    const uint32_t dwell = d == &SCREEN_BOOT ? bootDurationMs(s) + 1000 : DEMO_DWELL_MS;
    if (nowMs - stepStart_ < dwell) return {d, nowMs - stepStart_};
    stepStart_ += dwell;
    idx_ = (idx_ + 1) % n;
  }
}
