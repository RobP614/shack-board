#pragma once
// Everything the board shows, in one portable object shared by the ESP32 firmware and the Mac simulator:
// settings, rotation, demo, test pattern and the overlays (WiFi setup, safe mode, OTA progress). The HAL feeds it the
// clock and millis(), calls tick(), and pushes `frame` to the panel.
#include <stdint.h>

#include <string>

#include "demo.h"
#include "logbook.h"
#include "rotation.h"
#include "settings.h"

// WifiSetup: the portal is open (value 1 = because the saved network has never connected: the WIFI FAILED page comes
// before the two setup pages). NoWifi: the saved network is down (value = how long, ms); the notice takes the panel
// for 4 s a minute (screens/system.h), the rotation runs in between. SafeMode: crash guard. Updating: value = percent.
// BootHold: BOOT is being held (value = ms held; the reset countdown). Resetting: BOOT was held long enough.
enum class Overlay : uint8_t { None, WifiSetup, NoWifi, SafeMode, Updating, BootHold, Resetting, PowerReset };
enum class PinChange : uint8_t { None, Pinned, Unpinned };

class App {
 public:
  SettingsStore settings;
  Frame frame;
  // Relay feed data and the poll schedule. On the board the fetch task (core 0) writes these under the data lock
  // (hal/fetch.h); everything else reads them on the loop task under the same lock.
  DataStore data;
  FeedRunner feeds;
  // Logbook counter (startTotal + WSJT-X logged QSOs). The HAL persists it whenever logbook.dirty().
  Logbook logbook;

  void begin(uint32_t nowMs, bool playBoot);
  // One WSJT-X datagram (copied off the UDP callback by the HAL; never parsed there). Loop task, under the data lock.
  WsjtxParse wsjtxPacket(const uint8_t *p, size_t n, uint32_t nowMs);
  // Renders `frame` for this moment. `clock` is the real wall clock (ignored while demo mode runs).
  void tick(uint32_t nowMs, const Clock &clock);

  void setDemo(bool on, uint32_t nowMs);
  bool demo() const { return demo_; }
  // The hardware test card (TEST_PAGES pages). Turning it on starts at page 1 (the first-light pattern);
  // nextTestPage() steps through the pages and turns the card off after the last one (serial `t`).
  void setTestPattern(bool on) {
    test_ = on;
    testPage_ = 0;
  }
  bool testPattern() const { return test_; }
  int testPage() const { return testPage_; }
  void nextTestPage() {
    if (!test_) setTestPattern(true);
    else if (++testPage_ >= TEST_PAGES) setTestPattern(false);
  }
  // Shows a registered screen now (ends demo / test pattern). false = unknown id.
  bool showNow(const char *id, uint32_t nowMs);
  void setOverlay(Overlay o, uint32_t value = 0) {
    if (o != overlay_) overlayChanged_ = true;
    overlay_ = o;
    value_ = value;
  }
  Overlay overlay() const { return overlay_; }
  // The setup page address (screens/system.h renderAddress) for ADDRESS_SHOW_MS: after WiFi connects at power-on and
  // on a short BOOT press. `host` is the bare name ("w2mxl"). It waits for the power-on greeting to finish and gives
  // way to alert screens (the address keeps counting down under them).
  void showAddress(uint32_t nowMs, const char *host, const char *ip);
  bool addressShowing() const { return addressOn_; }
  // BOOT pressed twice: pins the screen on the panel for PIN_MS (core/rotation.h), or unpins it, and shows PINNED /
  // UNPINNED for PIN_NOTICE_MS. None (nothing changes) during the greeting, demo mode, the test card or an overlay.
  PinChange togglePin(uint32_t nowMs);
  const ScreenDef *pinnedScreen() const { return rotation_.pinned(); }

  // Id of what is on the panel ("clock", "boot", "test", "wifi-setup", "no-wifi", "safe-mode", "updating", "address",
  // "boot-hold", "resetting").
  const std::string &screenId() const { return screenId_; }
  // The power-on greeting is playing (the panel self-heal timer waits for it to end, core/panel_reinit.h).
  bool greetingPlaying() const { return rotation_.booting(); }
  // Brightness target from the settings, the clock and the sun at the station (core/brightness.h; 1..BRIGHTNESS_CAP).
  uint8_t brightnessTarget(const Clock &clock) const;

 private:
  Rotation rotation_;
  DemoMode demoMode_;
  DataStore demoData_;   // fixture data for demo mode (demoFeedData)
  bool demo_ = false, test_ = false;
  int testPage_ = 0;
  Overlay overlay_ = Overlay::None;
  uint32_t value_ = 0;
  bool overlayChanged_ = false;
  uint32_t overlaySince_ = 0;   // millis() when the current overlay started (WiFi setup pages)
  bool addressPending_ = false, addressOn_ = false;
  uint32_t addressSince_ = 0;
  std::string addressHost_, addressIp_;
  PinChange pinNotice_ = PinChange::None;
  uint32_t pinNoticeSince_ = 0;
  std::string screenId_ = "boot";
  int64_t clockEpoch_ = 0;   // the last valid wall clock tick() saw, and when (Logbook::onLogged's fallback date)
  uint32_t clockMs_ = 0;
};
