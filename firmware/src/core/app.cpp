#include "app.h"

#include "brightness.h"
#include "screens/system.h"

void App::begin(uint32_t nowMs, bool playBoot) { rotation_.begin(nowMs, playBoot); }

void App::setDemo(bool on, uint32_t nowMs) {
  if (on && !demo_) {
    demoMode_.begin(nowMs);
    demoFeedData(demoData_, demoMode_.fakeEpoch(nowMs));
  }
  demo_ = on;
  if (on) test_ = false;
}

bool App::showNow(const char *id, uint32_t nowMs) {
  if (!rotation_.showNow(id, nowMs, settings.get())) return false;
  demo_ = false;
  test_ = false;
  return true;
}

// Priority: OTA progress > WiFi setup > test pattern > safe mode > demo > rotation.
void App::tick(uint32_t nowMs, const Clock &clock) {
  const Settings &s = settings.get();
  if (overlay_ == Overlay::Updating) {
    renderUpdating(frame, pct_);
    screenId_ = "updating";
    return;
  }
  if (overlay_ == Overlay::WifiSetup) {
    renderWifiSetup(frame);
    screenId_ = "wifi-setup";
    return;
  }
  if (test_) {
    ScreenCtx ctx{s, clock, data, 0, false};
    ctx.page = testPage_;
    SCREEN_TEST.render(frame, ctx);
    screenId_ = SCREEN_TEST.id;
    return;
  }
  if (overlay_ == Overlay::SafeMode) {
    renderSafeMode(frame, s);
    screenId_ = "safe-mode";
    return;
  }
  if (demo_) {
    Clock fake;
    const ScreenPick p = demoMode_.update(nowMs, s, demoData_, fake);
    demoRefresh(demoData_, fake.epoch);
    ScreenCtx ctx{s, fake, demoData_, p.msInScreen, true};
    ctx.page = p.page;
    p.def->render(frame, ctx);
    screenId_ = p.def->id;
    return;
  }
  const ScreenCtx probe{s, clock, data, 0, false};
  const ScreenPick p = rotation_.update(nowMs, probe);
  ScreenCtx ctx{s, clock, data, p.msInScreen, false};
  ctx.page = p.page;
  p.def->render(frame, ctx);
  screenId_ = p.def->id;
}

uint8_t App::brightnessTarget(const Clock &clock) const {
  const Settings &s = settings.get();
  const bool have = clock.valid();
  int minute = 0;
  if (have) {
    const LocalTime t = tzLocal(s.tzRule, clock.epoch);
    minute = t.hour * 60 + t.minute;
  }
  return ::brightnessTarget(have, minute, s.brightDay, s.brightNight, s.quietStartMin, s.quietEndMin);
}
