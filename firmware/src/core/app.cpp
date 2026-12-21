#include "app.h"

#include "astro.h"
#include "brightness.h"
#include "config.h"
#include "screens/system.h"

void App::begin(uint32_t nowMs, bool playBoot) { rotation_.begin(nowMs, playBoot); }

WsjtxParse App::wsjtxPacket(const uint8_t *p, size_t n, uint32_t nowMs) {
  const uint32_t seq = data.wsjtx.loggedSeq;
  const WsjtxParse r = data.wsjtx.packet(p, n, nowMs, settings.get());
  if (data.wsjtx.loggedSeq != seq) {   // today's date if WSJT-X sent no time: the last valid clock, moved on
    const int64_t epoch = clockEpoch_ ? clockEpoch_ + (int64_t)((nowMs - clockMs_) / 1000) : 0;
    logbook.onLogged(data.wsjtx.logged, settings.get(), nowMs, epoch);
  }
  return r;
}

void App::setDemo(bool on, uint32_t nowMs) {
  if (on && !demo_) {
    demoMode_.begin(nowMs);
    demoFeedData(demoData_, demoMode_.fakeEpoch(nowMs));
    demoWsjtx(demoData_.wsjtx, nowMs);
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

void App::showAddress(uint32_t nowMs, const char *host, const char *ip) {
  addressHost_ = host ? host : "";
  addressIp_ = ip ? ip : "";
  addressPending_ = true;
  addressOn_ = false;
  addressSince_ = nowMs;
}

PinChange App::togglePin(uint32_t nowMs) {
  if (demo_ || test_ || overlay_ != Overlay::None) return PinChange::None;
  PinChange r = PinChange::Unpinned;
  if (rotation_.pinned()) rotation_.unpin();
  else r = rotation_.pin(nowMs) ? PinChange::Pinned : PinChange::None;
  if (r != PinChange::None) {
    pinNotice_ = r;
    pinNoticeSince_ = nowMs;
  }
  return r;
}

// Priority: BOOT held (reset countdown, RESETTING), WIFI RESET (3 quick power-cycles) > OTA progress > test pattern (asked for over USB, e.g. first light
// before WiFi) > WiFi setup > safe mode > demo > PINNED / UNPINNED (2 s) > setup page address (alerts first) >
// no-WiFi notice (4 s a minute) > rotation.
void App::tick(uint32_t nowMs, const Clock &clock) {
  const Settings &s = settings.get();
  if (clock.valid()) {
    clockEpoch_ = clock.epoch;
    clockMs_ = nowMs;
  }
  if (overlayChanged_) {
    overlayChanged_ = false;
    overlaySince_ = nowMs;
  }
  if (overlay_ == Overlay::Resetting) {
    renderResetting(frame);
    screenId_ = "resetting";
    return;
  }
  if (overlay_ == Overlay::PowerReset) {
    renderPowerReset(frame);
    screenId_ = "power-reset";
    return;
  }
  if (overlay_ == Overlay::BootHold) {
    renderBootHold(frame, value_, BOOT_HOLD_MS);
    screenId_ = "boot-hold";
    return;
  }
  if (overlay_ == Overlay::Updating) {
    renderUpdating(frame, (int)value_);
    screenId_ = "updating";
    return;
  }
  if (test_) {
    ScreenCtx ctx{s, clock, data, 0, false};
    ctx.page = testPage_;
    ctx.nowMs = nowMs;
    SCREEN_TEST.render(frame, ctx);
    screenId_ = SCREEN_TEST.id;
    return;
  }
  if (overlay_ == Overlay::WifiSetup) {
    renderWifiSetupPage(frame, (int)((nowMs - overlaySince_) / SYSTEM_PAGE_MS), value_ != 0, WIFI_AP_SSID);
    screenId_ = "wifi-setup";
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
    ctx.nowMs = nowMs;
    p.def->render(frame, ctx);
    screenId_ = p.def->id;
    return;
  }
  ScreenCtx probe{s, clock, data, 0, false};
  probe.nowMs = nowMs;
  eventsUpdate(data, s, clock, nowMs, logbook);           // Phase 4 alerts raised / expired before the pick
  const ScreenPick p = rotation_.update(nowMs, probe);   // keeps running under the notice
  ScreenCtx ctx{s, clock, data, p.msInScreen, false};
  ctx.page = p.page;
  ctx.nowMs = nowMs;
  if (pinNotice_ != PinChange::None) {
    if (nowMs - pinNoticeSince_ < PIN_NOTICE_MS) {
      renderPinNotice(frame, pinNotice_ == PinChange::Pinned);
      screenId_ = pinNotice_ == PinChange::Pinned ? "pinned" : "unpinned";
      return;
    }
    pinNotice_ = PinChange::None;
  }
  if (addressPending_ && !rotation_.booting()) {   // after the power-on greeting
    addressPending_ = false;
    addressOn_ = true;
    addressSince_ = nowMs;
  }
  if (addressOn_ && nowMs - addressSince_ >= ADDRESS_SHOW_MS) addressOn_ = false;
  if (addressOn_ && p.def->tier != Tier::Alert && !rotation_.interrupted()) {   // any interrupt first
    const char *host = addressHost_.c_str();
    renderAddress(frame, addressPage(nowMs - addressSince_, host), host, addressIp_.c_str());
    screenId_ = "address";
    return;
  }
  if (overlay_ == Overlay::NoWifi && noWifiNoticeDue(value_)) {
    renderNoWifi(frame, value_);
    screenId_ = "no-wifi";
    return;
  }
  eventsShown(data, p, ctx);   // new spot turn; an alert's first frame on the panel starts its time and plays its chime
  if (data.ev.anniversary.shown) logbook.setAnniversaryYear(data.ev.anniversary.year);   // not again after a restart
  p.def->render(frame, ctx);
  screenId_ = p.def->id;
}

uint8_t App::brightnessTarget(const Clock &clock) const {
  const Settings &s = settings.get();
  const bool have = clock.valid();
  if (have && s.haveLocation) return brightnessForSun(sunAltitude(clock.epoch, s.lat, s.lon), s.brightDay, s.brightNight);
  int minute = 0;
  if (have) {
    const LocalTime t = tzLocal(s.tzRule, clock.epoch);
    minute = t.hour * 60 + t.minute;
  }
  return brightnessForClock(have, minute, s.brightDay, s.brightNight);
}
