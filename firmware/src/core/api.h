#pragma once
// The HTTP API of ARCHITECTURE section 4, portable: the board's web server (hal/web.cpp) and the simulator
// (sim/main.cpp) both forward every /api/* request here, so they answer identically.
#include <stdint.h>

#include <string>
#include <utility>
#include <vector>

#include "app.h"
#include "panel_reinit.h"

struct HttpReply {
  int status = 200;
  std::string contentType = "application/json";
  std::string body;
  std::vector<std::pair<std::string, std::string>> headers;
};

// Heap figures (bytes) for /api/status "heap" (the board; 0 in the simulator).
struct HeapStatus {
  uint32_t internalFree = 0, internalLargest = 0, internalMin = 0;   // internal RAM: free, largest block, low-water mark
  uint32_t psramFree = 0, psramLargest = 0;
  bool tlsInPsram = false;   // mbedTLS allocations go to PSRAM (hal/memory.h)
};

struct PlatformStatus {
  bool wifiUp = false;
  std::string ssid, ip;
  int rssi = 0;
  uint32_t uptimeS = 0;
  uint32_t heapFree = 0;      // internal RAM free (= heap.internalFree; kept for older pages)
  HeapStatus heap;
  uint32_t selfHealRestarts = 0;   // since power-on (core/self_heal.h)
  bool safeMode = false;
  Clock clock;
  std::string wsjtxListen;   // what the WSJT-X listener is bound to ("224.0.0.1:2237"), "" = not listening
  bool audioOk = false;      // codec + I2S came up (hal/audio)
  std::string audioError;    // why not, or the last playback error ("" = none)
  PanelStatus panel;         // panel self-heal counters and the latest register check (core/panel_reinit.h)
};

// What only the platform can do. Reboot / factory reset / update check are requests: the platform acts after the
// reply has been sent.
class Platform {
 public:
  virtual ~Platform() {}
  virtual PlatformStatus status() = 0;
  virtual bool saveSettings(const std::string &json) = 0;   // write settings.tmp, rename to settings.json
  virtual void requestReboot() = 0;
  virtual void requestFactoryReset() = 0;                   // erase settings + WiFi, reboot
  virtual void requestUpdateCheck() = 0;
  // Plays the Test chime at `volume` (0-100, already validated; the page sends the saved one if none is given), ignoring the chime switches (setup page button). false = no audio.
  virtual bool chimeTest(int /*volume*/) { return false; }
  virtual void settingsApplied(const Settings &before, const Settings &after) { (void)before; (void)after; }
};

// `authorization` = the request's Authorization header ("" if none). `nowMs` = millis().
HttpReply apiHandle(App &app, Platform &platform, const std::string &method, const std::string &path,
                    const std::string &body, const std::string &authorization, uint32_t nowMs);

// true if no page password is set, or `authorization` is "Basic base64(admin:<password>)".
bool apiAuthorized(const Settings &s, const std::string &authorization);
