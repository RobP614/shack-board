#pragma once
// New Wi-Fi credentials: when the setup portal comes back. Portable: the caller passes the time and the WiFi state,
// net.cpp does the WiFi and portal calls and stores the verified flag (NVS "sb"/"okssid").
//
// "Verified" = the saved network has connected at least once. Only unverified credentials (a mistyped password, a
// 5 GHz-only network, a network name typed wrong) ever bring the portal back:
//   - saved network, unverified, portal closed: NEW_WIFI_GIVEUP_MS to connect (from boot, or from the portal closing),
//     then OpenPortal
//   - portal open with saved unverified credentials (reopened above, or a portal save that failed): ClosePortal after
//     NEW_WIFI_PORTAL_IDLE_MS without a phone joined to the portal network, or NEW_WIFI_PORTAL_MAX_MS after it
//     opened whatever happens; the saved network is then tried again, and the cycle repeats until it connects or a
//     network that works is entered. The saved network is kept throughout (the portal does not erase it).
//   - the first connect: Verified (store it). From then on this unit does nothing: a verified network that drops
//     (router reboot, outage, power cut) is WifiRecovery's (reconnect every 30 s, restart after 15 min) and never
//     reopens the portal.
//   - no saved network: nothing (the portal net.cpp opens for first setup stays open until it is used).
#include <stdint.h>

enum class NewWifiAction : uint8_t {
  None,
  OpenPortal,    // open the setup portal; the saved network stays saved
  ClosePortal,   // close the portal and try the saved network again
  Verified,      // first connect with these credentials: store them as verified
};

class NewWifiGuard {
 public:
  // At boot. `verified` = the saved network (if any) has connected before (the stored flag).
  void begin(bool verified) {
    *this = NewWifiGuard();
    verified_ = verified;
  }
  // Every loop. up = STA connected; hasSaved = there is a saved network; portalOpen = the setup portal is up;
  // phoneJoined = at least one device is joined to the portal network.
  NewWifiAction update(uint32_t nowMs, bool up, bool hasSaved, bool portalOpen, bool phoneJoined);
  bool verified() const { return verified_; }
  // The portal is open because the saved network has not connected (the panel's CHECK PASSWORD page).
  bool savedNetworkFailed() const { return inPortal_; }
  // Portal openings for unverified credentials since boot (serial status).
  uint32_t reopens() const { return reopens_; }

 private:
  bool verified_ = false;
  bool attempting_ = false;   // portal closed, timing the attempt with the saved network
  bool inPortal_ = false;     // portal open with saved unverified credentials, timing it
  bool reopened_ = false;     // this unit opened the portal (keeps the close/retry cycle even if hasSaved reads false)
  uint32_t attemptSince_ = 0, portalSince_ = 0, idleSince_ = 0;
  uint32_t reopens_ = 0;
};
