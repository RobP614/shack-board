#pragma once
// Everything the board shows, in one portable object shared by the ESP32 firmware and the Mac simulator:
// settings, rotation, demo, test pattern and the overlays (WiFi setup, safe mode, OTA progress). The HAL feeds it the
// clock and millis(), calls tick(), and pushes `frame` to the panel.
#include <stdint.h>

#include <string>

#include "demo.h"
#include "rotation.h"
#include "settings.h"

enum class Overlay : uint8_t { None, WifiSetup, SafeMode, Updating };

class App {
 public:
  SettingsStore settings;
  Frame frame;
  // Relay feed data and the poll schedule. On the board the fetch task (core 0) writes these under the data lock
  // (hal/fetch.h); everything else reads them on the loop task under the same lock.
  DataStore data;
  FeedRunner feeds;

  void begin(uint32_t nowMs, bool playBoot);
  // Renders `frame` for this moment. `clock` is the real wall clock (ignored while demo mode runs).
  void tick(uint32_t nowMs, const Clock &clock);

  void setDemo(bool on, uint32_t nowMs);
  bool demo() const { return demo_; }
  void setTestPattern(bool on) { test_ = on; }
  bool testPattern() const { return test_; }
  // Shows a registered screen now (ends demo / test pattern). false = unknown id.
  bool showNow(const char *id, uint32_t nowMs);
  void setOverlay(Overlay o, int pct = 0) { overlay_ = o; pct_ = pct; }
  Overlay overlay() const { return overlay_; }

  // Id of what is on the panel ("clock", "boot", "test", "wifi-setup", "safe-mode", "updating").
  const std::string &screenId() const { return screenId_; }
  // Day/night brightness target from the settings and the clock (1..BRIGHTNESS_CAP).
  uint8_t brightnessTarget(const Clock &clock) const;

 private:
  Rotation rotation_;
  DemoMode demoMode_;
  DataStore demoData_;   // fixture data for demo mode (demoFeedData)
  bool demo_ = false, test_ = false;
  Overlay overlay_ = Overlay::None;
  int pct_ = 0;
  std::string screenId_ = "boot";
};
