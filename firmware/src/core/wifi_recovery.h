#pragma once
// Ported from the Bills Board. WiFi outage recovery timing, portable: the caller passes the time and the link state, net.cpp
// does the WiFi calls. The core's auto-reconnect can give up for good when the access point disappears (router
// reboot), so while the link stays down the board kicks the connection itself and, as a last resort, restarts.
#include <stdint.h>

enum class WifiAction : uint8_t {
  None,
  Reconnect,   // WiFi.disconnect() + WiFi.begin() (stored network)
  Restart,     // ESP.restart(): down for WIFI_RESTART_AFTER_MS
};

class WifiRecovery {
 public:
  // Call every loop iteration. `up` = STA connected. `canAct` = there are saved credentials and the setup portal is
  // closed; while it is false (or the link is up) nothing is done and the outage timer is cleared, so the portal
  // logic for never-verified credentials is left alone. Reconnect: first after WIFI_RECONNECT_AFTER_MS down, then
  // every WIFI_RECONNECT_EVERY_MS. Restart: from WIFI_RESTART_AFTER_MS down (returned on every call from then on).
  WifiAction update(uint32_t nowMs, bool up, bool canAct);
  uint32_t downForMs(uint32_t nowMs) const;   // length of the current tracked outage, 0 if none
  uint32_t reconnects() const { return kicks_; }   // Reconnect actions in the current outage

 private:
  uint32_t downSince_ = 0;   // 0 = not tracking an outage
  uint32_t lastKick_ = 0;
  uint32_t kicks_ = 0;
};

// Rising edge of a boolean, e.g. "the WiFi link just came up". The first true counts as an edge.
class RisingEdge {
 public:
  bool update(bool v) {
    const bool edge = v && !last_;
    last_ = v;
    return edge;
  }

 private:
  bool last_ = false;
};
